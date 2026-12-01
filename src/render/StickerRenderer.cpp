#include "render/GraphicsRenderer.h"

#include "core/Shapes.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>

#include <thorvg.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <mutex>

namespace movix::render {

namespace {

constexpr qint64 kMaxStickerBytes = 32 * 1024 * 1024;

// ThorVG comparte estado entre sus objetos y los dibujan varios hilos (visor, exportación y
// miniaturas): todas las llamadas van bajo este cerrojo.
std::mutex g_thorvg;

void initialize() // con g_thorvg tomado
{
    // No se termina nunca: destruirlo al salir no aporta nada y el orden de cierre es delicado.
    static const bool done = (tvg::Initializer::init(0), true);
    (void)done;
}

// Una animación Lottie leída, con su propio lienzo.
struct Lottie {
    std::unique_ptr<tvg::Animation> animation;
    std::unique_ptr<tvg::SwCanvas> canvas; // se destruye antes que la animación
    double width = 0.0, height = 0.0, seconds = 0.0, frames = 0.0;
    bool added = false;

    ~Lottie()
    {
        canvas.reset();
        animation.reset();
    }
};

QString stickerFile(const std::string& source)
{
    if (const core::BuiltinSticker* builtin = core::findBuiltinSticker(source))
        return QStringLiteral(":/movix/stickers/%1.json").arg(QString::fromStdString(builtin->id));
    return QString::fromStdString(source);
}

std::unique_ptr<Lottie> loadLottie(const std::string& source) // con g_thorvg tomado
{
    initialize();
    QFile file(stickerFile(source));
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > kMaxStickerBytes)
        return nullptr;
    const QByteArray data = file.readAll();
    // Las imágenes externas de la animación se buscan junto a su archivo.
    const QByteArray folder = source.rfind(core::kBuiltinStickerPrefix, 0) == 0
                                  ? QByteArray()
                                  : QFileInfo(file.fileName()).absolutePath().toUtf8() + '/';
    auto lottie = std::make_unique<Lottie>();
    lottie->animation.reset(tvg::Animation::gen());
    if (!lottie->animation)
        return nullptr;
    tvg::Picture* picture = lottie->animation->picture();
    if (picture->load(data.constData(), uint32_t(data.size()), "lot", folder.isEmpty() ? nullptr : folder.constData(), true)
        != tvg::Result::Success)
        return nullptr;
    float w = 0, h = 0;
    picture->size(&w, &h);
    lottie->width = w;
    lottie->height = h;
    lottie->seconds = lottie->animation->duration();
    lottie->frames = lottie->animation->totalFrame();
    lottie->canvas.reset(tvg::SwCanvas::gen());
    if (!(w > 0) || !(h > 0) || !(lottie->seconds > 0) || !(lottie->frames > 0) || !lottie->canvas)
        return nullptr;
    return lottie;
}

} // namespace

struct QtGraphicsRenderer::Stickers {
    struct Entry {
        std::unique_ptr<Lottie> lottie; // nullptr: no se pudo leer (no se reintenta)
        // El último dibujo, por si se pide otra vez (una foto fija o el visor en pausa).
        int width = 0, height = 0;
        double size = 0.0, frame = -1.0;
        std::shared_ptr<const media::VideoFrame> image;
        std::uint64_t lastUse = 0;
    };
    std::map<std::string, Entry> entries;
    std::uint64_t tick = 0;
};

QtGraphicsRenderer::QtGraphicsRenderer() = default;

QtGraphicsRenderer::~QtGraphicsRenderer()
{
    if (m_stickers) {
        const std::lock_guard lock(g_thorvg);
        m_stickers.reset();
    }
}

std::shared_ptr<const media::VideoFrame> QtGraphicsRenderer::sticker(const core::StickerStyle& style, int w, int h, double seconds)
{
    if (w <= 0 || h <= 0)
        return nullptr;
    const std::lock_guard lock(g_thorvg);
    if (!m_stickers)
        m_stickers = std::make_unique<Stickers>();
    auto [it, added] = m_stickers->entries.try_emplace(style.source);
    Stickers::Entry& e = it->second;
    if (added)
        e.lottie = loadLottie(style.source);
    e.lastUse = ++m_stickers->tick;
    if (m_stickers->entries.size() > 24) { // se olvida el que lleva más tiempo sin usarse
        auto oldest = std::min_element(m_stickers->entries.begin(), m_stickers->entries.end(),
                                       [](const auto& a, const auto& b) { return a.second.lastUse < b.second.lastUse; });
        m_stickers->entries.erase(oldest);
    }
    if (!e.lottie)
        return nullptr;
    Lottie& l = *e.lottie;

    double t = std::max(0.0, seconds);
    if (style.loop)
        t = std::fmod(t, l.seconds);
    // Fotograma de la animación, a décimas.
    const double number = std::clamp(std::round(t / l.seconds * l.frames * 10.0) / 10.0, 0.0, std::max(0.0, l.frames - 1.0));
    if (e.image && e.width == w && e.height == h && e.size == style.size && e.frame == number)
        return e.image;

    auto frame = std::make_shared<media::VideoFrame>();
    frame->format = media::PixelFormat::RGBA;
    frame->width = w;
    frame->height = h;
    frame->rgba.assign(size_t(w) * size_t(h) * 4, 0);

    const double scale = std::max(1.0, style.size * h) / std::max(l.width, l.height);
    const double pw = l.width * scale, ph = l.height * scale;
    tvg::Picture* picture = l.animation->picture();
    // Se dibuja directamente en el fotograma: RGBA sin premultiplicar, que es lo que espera el
    // compositor.
    auto* pixels = reinterpret_cast<std::uint32_t*>(frame->rgba.data());
    if (l.canvas->target(pixels, uint32_t(w), uint32_t(w), uint32_t(h), tvg::ColorSpace::ABGR8888S) != tvg::Result::Success)
        return nullptr;
    picture->size(float(pw), float(ph));
    picture->translate(float((w - pw) / 2), float((h - ph) / 2));
    l.animation->frame(float(number)); // «condición insuficiente» si ya está en él: no es un error
    if (!l.added) {
        if (l.canvas->add(picture) != tvg::Result::Success)
            return nullptr;
        l.added = true;
    }
    l.canvas->update();
    if (l.canvas->draw(true) != tvg::Result::Success)
        return nullptr;
    l.canvas->sync();

    e.width = w;
    e.height = h;
    e.size = style.size;
    e.frame = number;
    e.image = frame;
    return frame;
}

std::optional<StickerInfo> stickerInfo(const std::string& source)
{
    const std::lock_guard lock(g_thorvg);
    const auto lottie = loadLottie(source);
    if (!lottie)
        return std::nullopt;
    return StickerInfo{lottie->width, lottie->height, lottie->seconds};
}

} // namespace movix::render
