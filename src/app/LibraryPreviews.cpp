#include "LibraryPreviews.h"

#include "core/Animations.h"
#include "core/ClipEffects.h"
#include "core/Edits.h"
#include "core/Layouts.h"
#include "core/ProjectFile.h"
#include "core/Shapes.h"
#include "core/Timeline.h"
#include "core/Transitions.h"
#include "render/OffscreenRenderer.h"
#include "render/GraphicsRenderer.h"

#include <QPainter>
#include <QPainterPath>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <numbers>

namespace movix::app {

namespace {

constexpr int kStillFrame = 7;
constexpr double kStillProgress = 0.4; // en el que casi todas las transiciones muestran los dos clips

// Imágenes de muestra: un atardecer con montañas (saliente) y una ciudad de noche (entrante).
QImage sample(int which)
{
    constexpr int w = 2 * kPreviewWidth, h = 2 * kPreviewHeight;
    QImage image(w, h, QImage::Format_RGBA8888);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    QLinearGradient sky(0, 0, 0, h);
    if (which == 0) {
        sky.setColorAt(0.0, QColor(36, 66, 142));
        sky.setColorAt(0.62, QColor(247, 160, 96));
        sky.setColorAt(1.0, QColor(120, 70, 60));
        p.fillRect(image.rect(), sky);
        p.setBrush(QColor(255, 242, 200));
        p.drawEllipse(QPointF(w * 0.68, h * 0.40), h * 0.15, h * 0.15);
        QPainterPath hills;
        hills.moveTo(0, h);
        hills.lineTo(0, h * 0.70);
        hills.cubicTo(w * 0.18, h * 0.42, w * 0.30, h * 0.50, w * 0.45, h * 0.72);
        hills.cubicTo(w * 0.62, h * 0.52, w * 0.80, h * 0.55, w, h * 0.68);
        hills.lineTo(w, h);
        p.fillPath(hills, QColor(52, 62, 78));
        p.fillRect(QRectF(0, h * 0.80, w, h * 0.20), QColor(46, 112, 62));
        const QColor blocks[] = {QColor(214, 52, 52), QColor(238, 204, 52), QColor(48, 128, 222), QColor(236, 236, 236)};
        for (int i = 0; i < 4; ++i) {
            p.setBrush(blocks[i]);
            p.drawRoundedRect(QRectF(w * (0.08 + 0.095 * i), h * 0.62, w * 0.07, h * 0.28), 5, 5);
        }
    } else {
        sky.setColorAt(0.0, QColor(10, 16, 44));
        sky.setColorAt(1.0, QColor(40, 118, 140));
        p.fillRect(image.rect(), sky);
        p.setBrush(QColor(225, 240, 255));
        p.drawEllipse(QPointF(w * 0.24, h * 0.24), h * 0.09, h * 0.09);
        for (int i = 0; i < 9; ++i) {
            const double x = w * (0.02 + 0.108 * i), top = h * (0.34 + 0.07 * ((i * 5) % 6));
            p.fillRect(QRectF(x, top, w * 0.09, h - top), QColor(22 + i % 3 * 8, 24, 58 + i % 4 * 10));
            p.setBrush(QColor(255, 206, 92));
            for (double y = top + h * 0.05; y < h * 0.95; y += h * 0.085)
                for (int c = 0; c < 3; ++c)
                    if ((i + c + int(y)) % 3)
                        p.drawRect(QRectF(x + w * (0.012 + 0.026 * c), y, w * 0.013, h * 0.032));
        }
    }
    p.end();
    return image;
}

std::shared_ptr<const media::VideoFrame> frameOf(const QImage& image)
{
    auto f = std::make_shared<media::VideoFrame>();
    f->format = media::PixelFormat::RGBA;
    f->width = image.width();
    f->height = image.height();
    f->rgba.resize(size_t(f->width) * size_t(f->height) * 4);
    for (int y = 0; y < f->height; ++y)
        std::memcpy(f->rgba.data() + size_t(y) * size_t(f->width) * 4, image.constScanLine(y), size_t(f->width) * 4);
    return f;
}

engine::FrameBundle emptyBundle()
{
    engine::FrameBundle b;
    b.canvasWidth = kPreviewWidth;
    b.canvasHeight = kPreviewHeight;
    return b;
}

engine::LayerFrame imageLayer(core::Id id, std::shared_ptr<const media::VideoFrame> frame)
{
    engine::LayerFrame layer;
    layer.clipId = id;
    layer.frame = std::move(frame);
    return layer;
}

// Los huecos de una pantalla dividida, numerados y de colores.
QImage layoutSample(const core::SplitLayout& layout)
{
    constexpr int w = 2 * kPreviewWidth, h = 2 * kPreviewHeight;
    QImage image(w, h, QImage::Format_RGBA8888);
    image.fill(QColor(14, 16, 24));
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor colors[] = {QColor(76, 96, 190), QColor(214, 108, 66), QColor(52, 150, 112), QColor(158, 82, 168),
                             QColor(188, 150, 52), QColor(60, 138, 170)};
    QFont font = p.font();
    font.setBold(true);
    for (size_t i = 0; i < layout.cells.size(); ++i) {
        const core::LayoutCell& c = layout.cells[i];
        const QRectF cell = QRectF(c.x * w, c.y * h, c.width * w, c.height * h).adjusted(3, 3, -3, -3);
        p.setPen(Qt::NoPen);
        p.setBrush(colors[i % std::size(colors)]);
        p.drawRoundedRect(cell, 6, 6);
        font.setPixelSize(std::max(14, int(std::min(cell.width(), cell.height()) * 0.4)));
        p.setFont(font);
        p.setPen(QColor(255, 255, 255, 220));
        // En imagen sobre imagen, el número del fondo en un sitio que no tapen los recuadros.
        const bool covered = i == 0 && layout.cells.size() > 1 && c.width >= 1.0 && c.height >= 1.0;
        p.drawText(covered ? QRectF(w * 0.3, h * 0.2, w * 0.4, h * 0.4) : cell, Qt::AlignCenter, QString::number(i + 1));
    }
    p.end();
    return image;
}

core::TransitionType builtInType(const QString& name)
{
    using T = core::TransitionType;
    static const std::pair<const char*, T> kNames[] = {
        {"dissolve", T::Dissolve},   {"dipToBlack", T::DipToBlack}, {"wipeLeft", T::WipeLeft}, {"wipeRight", T::WipeRight},
        {"pushLeft", T::PushLeft},   {"pushRight", T::PushRight},   {"slideLeft", T::SlideLeft}};
    for (const auto& [text, type] : kNames)
        if (name == QLatin1String(text))
            return type;
    return T::None;
}

} // namespace

QString titlePreviewData(const core::Project& project)
{
    return QString::fromLatin1(qCompress(core::serializeProject(project, QStringLiteral("titulo.mxproj")))
                                   .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString stickerPreviewKey(const QString& source)
{
    return QString::fromLatin1(source.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

PreviewRenderer::PreviewRenderer() = default;
PreviewRenderer::~PreviewRenderer() = default;

bool PreviewRenderer::build(const QString& kind, const QString& key, int index, engine::FrameBundle& bundle)
{
    if (!m_samples[0])
        for (int i = 0; i < 2; ++i)
            m_samples[i] = frameOf(sample(i));
    const int at = index < 0 ? kStillFrame : index;
    bundle = emptyBundle();

    if (kind == QLatin1String("fx")) {
        const core::FxDef* def = core::findEffect(key.toStdString());
        if (!def)
            return false;
        engine::LayerFrame layer = imageLayer(1, m_samples[0]);
        // La muestra se mece un poco para que se note cómo actúa el efecto en movimiento.
        layer.transform.scale = 1.12;
        layer.transform.x = 0.05 * std::sin(2.0 * std::numbers::pi * at / kPreviewFrames);
        layer.effects = core::effectsAt({core::ClipEffect{def->id, true, {}}}, 0);
        layer.effectTime = at / 10.0;
        bundle.layers = {layer};
        return true;
    }

    if (kind == QLatin1String("tr")) {
        // Quieta al principio y al final, para que se vean los dos clips.
        const double progress = index < 0 ? kStillProgress : std::clamp((index - 2) / double(kPreviewFrames - 5), 0.0, 1.0);
        if (key.startsWith(QLatin1String("gl:"))) {
            const std::string name = key.mid(3).toStdString();
            if (!core::findTransition(name))
                return false;
            auto side = [&](int i) {
                auto b = std::make_shared<engine::FrameBundle>(emptyBundle());
                b->layers = {imageLayer(core::Id(i + 1), m_samples[i])};
                return b;
            };
            engine::LayerFrame mix;
            mix.clipId = 3;
            mix.nested = side(0);
            mix.nestedTo = side(1);
            mix.transition = name;
            mix.progress = progress;
            mix.rawSignal = true;
            bundle.layers = {mix};
            return true;
        }
        const core::TransitionType type = builtInType(key);
        if (type == core::TransitionType::None)
            return false;
        core::VideoLayer a, b;
        bool drawA = true, drawB = true;
        core::applyTransition(type, progress, a, b, drawA, drawB);
        const core::VideoLayer* sides[] = {&a, &b};
        for (int i = 0; i < 2; ++i) {
            if (!(i == 0 ? drawA : drawB))
                continue;
            engine::LayerFrame layer = imageLayer(core::Id(i + 1), m_samples[i]);
            layer.transform = sides[i]->transform;
            layer.opacity = sides[i]->opacity;
            layer.crop = sides[i]->crop;
            bundle.layers.push_back(layer);
        }
        return true;
    }

    if (kind == QLatin1String("anim")) {
        const qsizetype colon = key.indexOf(QLatin1Char(':'));
        const QString slot = key.left(colon);
        const core::AnimationDef* def = colon > 0 ? core::findAnimation(key.mid(colon + 1).toStdString()) : nullptr;
        const bool combo = slot == QLatin1String("combo"), leaving = slot == QLatin1String("out");
        if (!def || def->combo != combo || (!combo && !leaving && slot != QLatin1String("in")))
            return false;
        core::VideoLayer v;
        if (combo) {
            // Un ciclo completo o, en las que recorren el clip, de principio a fin.
            const double phase = def->timed() ? (index < 0 ? 0.1 : double(index) / kPreviewFrames)
                                              : (index < 0 ? 0.5 : double(index) / (kPreviewFrames - 1));
            core::applyPose(core::comboPose(*def, phase), v);
        } else {
            // La entrada se queda un momento en su sitio al final; la salida, al principio.
            constexpr double kMove = kPreviewFrames - 5;
            const double t = index < 0 ? (leaving ? 0.45 : 0.6)
                                       : std::clamp((leaving ? index - 4 : index + 1) / kMove, 0.0, 1.0);
            core::applyPose(core::animationPose(*def, t, leaving), v);
        }
        engine::LayerFrame background = imageLayer(1, m_samples[1]);
        background.opacity = 0.3;
        engine::LayerFrame layer = imageLayer(2, m_samples[0]);
        layer.transform = v.transform;
        layer.opacity = v.opacity;
        layer.crop = v.crop;
        layer.effects = v.effects;
        layer.effectTime = at / 10.0;
        bundle.layers = {background, layer};
        return true;
    }

    if (kind == QLatin1String("layout")) {
        const core::SplitLayout* layout = core::findSplitLayout(key.toStdString());
        if (!layout)
            return false;
        bundle.layers = {imageLayer(1, frameOf(layoutSample(*layout)))};
        return true;
    }

    const bool shape = kind == QLatin1String("shape"), sticker = kind == QLatin1String("sticker");
    if (kind == QLatin1String("title") || shape || sticker) {
        const QString wanted = kind + QLatin1Char(':') + key;
        if (wanted != m_titleKey && (shape || sticker)) {
            // Un proyecto pequeño con el clip: dos segundos (los stickers, tres).
            core::Project p = core::Project::createDefault();
            p.settings.width = 2 * kPreviewWidth;
            p.settings.height = 2 * kPreviewHeight;
            const core::Id track = p.videoTracks[0].id;
            if (shape) {
                const core::ShapePreset* preset = core::findShapePreset(key.toStdString());
                if (!preset)
                    return false;
                core::ShapeStyle style = preset->style;
                if (preset->fullWidth)
                    style.width = double(p.settings.width) / p.settings.height;
                const core::Id id = core::edit::placeShape(p, track, 0, 60, style);
                core::Clip* c = p.findClip(id);
                if (!c)
                    return false;
                c->transform.x = preset->x;
                c->transform.y = preset->y;
                c->transform.rotation = preset->rotation;
                for (size_t i = 0; i < preset->animations.size(); ++i)
                    if (!preset->animations[i].type.empty())
                        core::edit::setAnimation(p, id, core::AnimationSlot(i), preset->animations[i].type, 0);
            } else {
                core::StickerStyle style;
                style.source = QString::fromUtf8(QByteArray::fromBase64(key.toLatin1(), QByteArray::Base64UrlEncoding)).toStdString();
                style.size = 0.85;
                if (!render::stickerInfo(style.source))
                    return false;
                core::edit::placeSticker(p, track, 0, 90, style);
            }
            m_title = std::move(p);
            m_titleKey = wanted;
        } else if (wanted != m_titleKey) {
            const QByteArray packed = QByteArray::fromBase64(key.toLatin1(), QByteArray::Base64UrlEncoding);
            auto loaded = core::deserializeProject(qUncompress(packed), QStringLiteral("titulo.mxproj"));
            if (!loaded.project)
                return false;
            m_title = std::move(*loaded.project);
            m_titleKey = wanted;
        }
        if (!m_sources) {
            m_sources = std::make_unique<engine::VideoSources>(false);
            m_sources->setGraphicsRenderer(std::make_shared<render::QtGraphicsRenderer>());
        }
        const core::FramePos duration = std::max<core::FramePos>(1, m_title.duration());
        const core::FramePos frame = index < 0 ? duration / 2 : core::FramePos(index) * (duration - 1) / (kPreviewFrames - 1);
        bundle = m_sources->build(m_title, frame);
        engine::LayerFrame background = imageLayer(0, m_samples[sticker ? 1 : 0]);
        background.opacity = sticker ? 0.35 : 0.45;
        bundle.layers.insert(bundle.layers.begin(), background);
        return true;
    }
    return false;
}

QImage PreviewRenderer::render(const QString& id)
{
    const qsizetype first = id.indexOf(QLatin1Char('/')), last = id.lastIndexOf(QLatin1Char('/'));
    if (m_failed || first < 0 || last <= first)
        return {};
    const QString kind = id.left(first), key = id.mid(first + 1, last - first - 1), mode = id.mid(last + 1);
    const bool strip = mode == QLatin1String("strip");
    if (!strip && mode != QLatin1String("still"))
        return {};
    if (!m_renderer) {
        m_renderer = std::make_unique<render::OffscreenRenderer>();
        if (!m_renderer->init(kPreviewWidth, kPreviewHeight)) {
            m_failed = true;
            m_renderer.reset();
            return {};
        }
    }
    const int frames = strip ? kPreviewFrames : 1;
    QImage out(kPreviewWidth * frames, kPreviewHeight, QImage::Format_RGBA8888);
    std::vector<uint8_t> rgba;
    for (int i = 0; i < frames; ++i) {
        engine::FrameBundle bundle;
        if (!build(kind, key, strip ? i : -1, bundle) || !m_renderer->render(bundle, rgba))
            return {};
        for (int y = 0; y < kPreviewHeight; ++y)
            std::memcpy(out.scanLine(y) + i * kPreviewWidth * 4, rgba.data() + size_t(y) * kPreviewWidth * 4, size_t(kPreviewWidth) * 4);
    }
    return out;
}

// --- Proveedor ------------------------------------------------------------------------------------

class LibraryPreviewProvider::Response : public QQuickImageResponse {
public:
    explicit Response(QString id) : m_id(std::move(id)) {}
    QQuickTextureFactory* textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_image.isNull() ? QStringLiteral("Sin miniatura") : QString(); }
    void cancel() override { m_cancelled = true; }

    QString m_id;
    QImage m_image;
    std::atomic<bool> m_cancelled = false;
};

LibraryPreviewProvider::LibraryPreviewProvider()
{
    m_cache.setMaxCost(64 * 1024 * 1024); // bytes
}

LibraryPreviewProvider::~LibraryPreviewProvider()
{
    {
        QMutexLocker lock(&m_mutex);
        m_stop = true;
        m_wake.wakeAll();
    }
    if (m_thread)
        m_thread->wait();
}

QQuickImageResponse* LibraryPreviewProvider::requestImageResponse(const QString& id, const QSize&)
{
    auto* response = new Response(id);
    QMutexLocker lock(&m_mutex);
    if (!m_thread) {
        m_thread.reset(QThread::create([this] { run(); }));
        m_thread->start(QThread::LowPriority);
    }
    m_queue.push_back(response);
    m_wake.wakeOne();
    return response;
}

void LibraryPreviewProvider::run()
{
    PreviewRenderer renderer; // la GPU se usa y se libera en este hilo
    for (;;) {
        Response* response = nullptr;
        {
            QMutexLocker lock(&m_mutex);
            while (m_queue.empty() && !m_stop)
                m_wake.wait(&m_mutex);
            if (m_queue.empty())
                return;
            response = m_queue.front();
            m_queue.pop_front();
            if (m_stop)
                response->m_cancelled = true;
        }
        if (!response->m_cancelled) {
            if (const QImage* cached = m_cache.object(response->m_id)) {
                response->m_image = *cached;
            } else {
                response->m_image = renderer.render(response->m_id);
                if (!response->m_image.isNull())
                    m_cache.insert(response->m_id, new QImage(response->m_image), int(response->m_image.sizeInBytes()));
            }
        }
        emit response->finished(); // siempre, también si se canceló: así la libera quien la pidió
    }
}

} // namespace movix::app
