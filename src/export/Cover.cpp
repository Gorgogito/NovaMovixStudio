#include "export/Cover.h"

#include "core/Timeline.h"
#include "export/Exporter.h"
#include "render/GraphicsRenderer.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFont>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QLocale>
#include <QPainter>
#include <QRadialGradient>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace movix::exporting {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("Cover", text);
}

QColor argb(std::uint32_t c, int alpha = -1)
{
    QColor color = QColor::fromRgba(c);
    if (alpha >= 0)
        color.setAlpha(alpha);
    return color;
}

// Cómo es cada diseño: el estilo de las letras y el hueco que pueden ocupar (fracciones del lienzo).
struct Look {
    core::TitleStyle style;
    QRectF area;
    Qt::Alignment align = Qt::AlignLeft | Qt::AlignBottom;
    bool upper = false;
    double largest = 0.2; // altura de letra máxima, en fracción del lado menor
};

Look lookFor(const QString& design, std::uint32_t accent)
{
    Look k;
    k.style.shadow = false;
    if (design == QLatin1String("recuadro")) {
        k.style.font = "Segoe UI";
        k.style.color = qGray(accent) > 150 ? 0xFF101420 : 0xFFFFFFFF;
        k.style.background = accent;
        k.style.align = 0;
        k.area = {0.07, 0.35, 0.76, 0.55};
        k.largest = 0.15;
    } else if (design == QLatin1String("lateral")) {
        k.style.font = "Segoe UI";
        k.style.align = 0;
        k.area = {0.085, 0.14, 0.46, 0.72};
        k.align = Qt::AlignLeft | Qt::AlignVCenter;
        k.largest = 0.16;
    } else if (design == QLatin1String("cine")) {
        k.style.font = "Georgia";
        k.style.bold = false;
        k.style.color = 0xFFF6F1E7;
        k.style.spacing = 0.06;
        k.style.shadow = true;
        k.area = {0.1, 0.2, 0.8, 0.6};
        k.align = Qt::AlignCenter;
        k.upper = true;
        k.largest = 0.15;
    } else if (design == QLatin1String("neon")) {
        k.style.font = "Segoe UI";
        k.style.glow = 0.35;
        k.style.glowColor = accent;
        k.area = {0.08, 0.16, 0.84, 0.68};
        k.align = Qt::AlignCenter;
        k.largest = 0.2;
    } else { // impacto
        k.style.font = "Impact";
        k.style.bold = false;
        k.style.color2 = accent;
        k.style.outline = 0.07;
        k.style.align = 0;
        k.area = {0.05, 0.3, 0.8, 0.64}; // a la derecha, abajo, los sitios de videos ponen la duración
        k.upper = true;
        k.largest = 0.27;
    }
    return k;
}

// Reparte las palabras en `count` líneas con la más larga lo más corta posible.
QStringList breakInto(const QStringList& words, int count, const QFontMetricsF& metrics)
{
    const int n = int(words.size());
    std::vector<std::vector<double>> best(size_t(count) + 1, std::vector<double>(size_t(n) + 1, 1e18));
    std::vector<std::vector<int>> from(size_t(count) + 1, std::vector<int>(size_t(n) + 1, 0));
    best[0][0] = 0;
    for (int line = 1; line <= count; ++line)
        for (int end = line; end <= n; ++end)
            for (int start = line - 1; start < end; ++start) {
                const double width = std::max(best[size_t(line) - 1][size_t(start)],
                                              metrics.horizontalAdvance(words.mid(start, end - start).join(u' ')));
                if (width < best[size_t(line)][size_t(end)]) {
                    best[size_t(line)][size_t(end)] = width;
                    from[size_t(line)][size_t(end)] = start;
                }
            }
    QStringList lines;
    for (int line = count, end = n; line > 0; --line) {
        const int start = from[size_t(line)][size_t(end)];
        lines.prepend(words.mid(start, end - start).join(u' '));
        end = start;
    }
    return lines;
}

QFont fontOf(const core::TitleStyle& style, double pixels)
{
    QFont font(QString::fromStdString(style.font));
    font.setPixelSize(std::max(1, int(std::lround(pixels))));
    font.setBold(style.bold);
    font.setItalic(style.italic);
    if (style.spacing != 0.0)
        font.setLetterSpacing(QFont::AbsoluteSpacing, style.spacing * pixels);
    return font;
}

QSizeF blockSize(const QStringList& lines, const core::TitleStyle& style, double pixels)
{
    const QFontMetricsF metrics(fontOf(style, pixels));
    double width = 0;
    for (const QString& line : lines)
        width = std::max(width, metrics.horizontalAdvance(line) - style.spacing * pixels);
    return {width, metrics.lineSpacing() * double(lines.size())};
}

// El texto en las líneas y al tamaño en que mejor llena `room`. Devuelve su altura de letra en píxeles.
double fitText(const QString& text, const core::TitleStyle& style, QSizeF room, double largest, QStringList& lines)
{
    constexpr double kProbe = 100.0;
    std::vector<QStringList> options;
    const QString clean = text.trimmed();
    if (clean.contains(u'\n')) {
        QStringList given;
        for (const QString& line : clean.split(u'\n'))
            if (!line.trimmed().isEmpty())
                given.append(line.simplified());
        options.push_back(given);
    } else {
        const QStringList words = clean.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        const QFontMetricsF metrics(fontOf(style, kProbe));
        for (int n = 1; n <= std::min<int>(5, int(words.size())); ++n)
            options.push_back(breakInto(words, n, metrics));
    }
    double size = 0;
    for (const QStringList& option : options) {
        const QSizeF block = blockSize(option, style, kProbe);
        const double fits = std::min({largest, kProbe * room.width() / std::max(1.0, block.width()),
                                      kProbe * room.height() / std::max(1.0, block.height())});
        if (fits > size * 1.15) { // una línea más, solo si se nota (evita las de una palabra suelta)
            size = fits;
            lines = option;
        }
    }
    return size;
}

// Lo que hace legible el título, según el diseño, sobre la imagen ya recortada.
void drawShade(QPainter& p, const QString& design, QSize size)
{
    const QRectF all(QPointF(0, 0), QSizeF(size));
    if (design == QLatin1String("lateral")) {
        QLinearGradient g(0, 0, size.width() * 0.75, 0);
        g.setColorAt(0, QColor(8, 9, 14, 235));
        g.setColorAt(0.6, QColor(8, 9, 14, 190));
        g.setColorAt(1, QColor(8, 9, 14, 0));
        p.fillRect(all, g);
    } else if (design == QLatin1String("cine")) {
        p.fillRect(all, QColor(0, 0, 0, 90));
        QRadialGradient g(all.center(), std::hypot(size.width(), size.height()) / 2);
        g.setColorAt(0.35, QColor(0, 0, 0, 0));
        g.setColorAt(1, QColor(0, 0, 0, 190));
        p.fillRect(all, g);
    } else if (design == QLatin1String("neon")) {
        p.fillRect(all, QColor(6, 6, 20, 120));
    } else if (design != QLatin1String("recuadro")) {
        QLinearGradient g(0, size.height() * 0.3, 0, size.height());
        g.setColorAt(0, QColor(0, 0, 0, 0));
        g.setColorAt(1, QColor(0, 0, 0, 190));
        p.fillRect(all, g);
    }
}

// Diferencia media (0..255) entre dos imágenes del mismo tamaño, reducidas a una cuadrícula en grises.
double difference(const QImage& a, const QImage& b)
{
    const QSize grid(16, 9);
    const QImage x = a.scaled(grid, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
    const QImage y = b.scaled(grid, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
    double sum = 0;
    for (int j = 0; j < grid.height(); ++j)
        for (int i = 0; i < grid.width(); ++i)
            sum += std::abs(int(x.constScanLine(j)[i]) - int(y.constScanLine(j)[i]));
    return sum / (grid.width() * grid.height());
}

} // namespace

const std::vector<CoverDesign>& coverDesigns()
{
    static const std::vector<CoverDesign> list{{QStringLiteral("impacto"), tr("Impacto"), 0xFFFFD23F},
                                               {QStringLiteral("recuadro"), tr("Recuadro"), 0xFFFF3D57},
                                               {QStringLiteral("lateral"), tr("Lateral"), 0xFF7C6CFF},
                                               {QStringLiteral("cine"), tr("Cine"), 0xFFC9A45C},
                                               {QStringLiteral("neon"), tr("Neón"), 0xFF21D4FD}};
    return list;
}

QRectF coverCrop(QSize image, QSize target, QPointF focus)
{
    if (image.isEmpty() || target.isEmpty())
        return {};
    const double scale = std::max(double(target.width()) / image.width(), double(target.height()) / image.height());
    const double w = target.width() / scale, h = target.height() / scale;
    return {(image.width() - w) * std::clamp(focus.x(), 0.0, 1.0), (image.height() - h) * std::clamp(focus.y(), 0.0, 1.0), w, h};
}

QImage renderCover(const QImage& background, const CoverOptions& options)
{
    const QSize size = options.size;
    if (background.isNull() || size.isEmpty())
        return {};
    const auto& designs = coverDesigns();
    auto found = std::find_if(designs.begin(), designs.end(), [&](const CoverDesign& d) { return d.id == options.design; });
    const CoverDesign& design = found == designs.end() ? designs.front() : *found;
    const std::uint32_t accent = options.accent ? options.accent : design.accent;

    QImage cover(size, QImage::Format_RGB32);
    cover.fill(Qt::black);
    QPainter p(&cover);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    // QPainter pierde detalle al reducir mucho: primero se reduce con un filtro de área.
    const QImage part = background.copy(coverCrop(background.size(), size, options.focus).toAlignedRect().intersected(background.rect()));
    p.drawImage(QPoint(0, 0), part.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    if (options.text.trimmed().isEmpty())
        return cover;

    Look look = lookFor(design.id, accent);
    if (size.height() > size.width()) { // vertical: a todo el ancho y lejos de los botones de abajo
        look.area = {0.08, look.align.testFlag(Qt::AlignBottom) ? 0.35 : 0.2, 0.84, look.align.testFlag(Qt::AlignBottom) ? 0.45 : 0.6};
        if (design.id == QLatin1String("lateral"))
            look.area.setWidth(0.7);
    }
    drawShade(p, design.id, size);

    QRectF area(look.area.x() * size.width(), look.area.y() * size.height(), look.area.width() * size.width(), look.area.height() * size.height());
    const double largest = look.largest * std::min(size.width(), size.height());
    QStringList lines;
    const double pixels = fitText(look.upper ? QLocale(QLocale::Spanish).toUpper(options.text) : options.text, look.style, area.size(), largest, lines);
    if (pixels < 1.0)
        return cover;
    const QSizeF block = blockSize(lines, look.style, pixels);
    QPointF center = area.center();
    if (look.align.testFlag(Qt::AlignLeft))
        center.setX(area.left() + block.width() / 2);
    if (look.align.testFlag(Qt::AlignBottom))
        center.setY(area.bottom() - block.height() / 2);

    if (design.id == QLatin1String("lateral")) { // la barra de color junto al texto
        const double bar = size.width() * 0.012;
        p.setPen(Qt::NoPen);
        p.setBrush(argb(accent));
        p.drawRoundedRect(QRectF(area.left() - bar * 2.6, center.y() - block.height() / 2, bar, block.height()), bar / 2, bar / 2);
    } else if (design.id == QLatin1String("cine")) { // dos líneas finas
        p.setPen(QPen(argb(accent), std::max(1.0, size.height() * 0.004)));
        const double half = std::min(block.width() / 2, size.width() * 0.16), gap = block.height() / 2 + pixels * 0.25;
        for (const double y : {center.y() - gap, center.y() + gap})
            p.drawLine(QPointF(center.x() - half, y), QPointF(center.x() + half, y));
    }

    look.style.text = lines.join(u'\n').toStdString();
    look.style.size = pixels / size.height();
    render::QtGraphicsRenderer graphics;
    const auto title = graphics.render(look.style, size.width(), size.height());
    const QImage letters(title->rgba.data(), title->width, title->height, qsizetype(title->width) * 4, QImage::Format_RGBA8888);
    p.drawImage(center - QPointF(size.width() / 2.0, size.height() / 2.0), letters); // el título sale centrado en su lienzo
    return cover;
}

bool saveCover(const QImage& cover, const QString& path, qint64 maxBytes, QString* error)
{
    const bool png = path.endsWith(QLatin1String(".png"), Qt::CaseInsensitive);
    QByteArray bytes;
    for (int quality = 95; quality >= 50; quality -= 9) {
        bytes.clear();
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        if (!cover.save(&buffer, png ? "PNG" : "JPG", png ? -1 : quality))
            bytes.clear();
        if (png || maxBytes <= 0 || bytes.size() <= maxBytes)
            break;
    }
    QSaveFile file(path); // si falla, lo que hubiera con ese nombre sigue intacto
    if (!bytes.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit())
        return true;
    if (error)
        *error = tr("No se pudo guardar la miniatura en «%1».").arg(QDir::toNativeSeparators(path));
    return false;
}

double frameScore(const QImage& source)
{
    if (source.isNull())
        return 0.0;
    const QImage image = source.convertToFormat(QImage::Format_RGB32);
    const int w = image.width(), h = image.height();
    double sum = 0, squares = 0, color = 0, edges = 0;
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        const QRgb* above = y > 0 ? reinterpret_cast<const QRgb*>(image.constScanLine(y - 1)) : nullptr;
        for (int x = 0; x < w; ++x) {
            const int luma = qGray(row[x]);
            sum += luma;
            squares += double(luma) * luma;
            color += std::max({qRed(row[x]), qGreen(row[x]), qBlue(row[x])}) - std::min({qRed(row[x]), qGreen(row[x]), qBlue(row[x])});
            if (x > 0 && above)
                edges += std::abs(luma - qGray(row[x - 1])) + std::abs(luma - qGray(above[x]));
        }
    }
    const double n = double(w) * h, mean = sum / n;
    const double contrast = std::sqrt(std::max(0.0, squares / n - mean * mean));
    // Cada parte satura: una textura muy fina o un color chillón no compensan un fotograma casi negro.
    const double exposure = std::clamp(std::min(mean, 255.0 - mean) / 70.0, 0.0, 1.0);
    return exposure * (std::min(1.0, contrast / 60.0) + std::min(1.0, edges / n / 14.0) + 0.5 * std::min(1.0, color / n / 80.0)) / 2.5;
}

core::Project withoutTitles(core::Project project)
{
    project.forEachTrack([](core::Track& track) { std::erase_if(track.clips, [](const core::Clip& c) { return c.title.has_value(); }); });
    return project;
}

std::vector<FramePick> pickFrames(const core::Project& project, int count, const std::atomic<bool>& cancel, QString* error)
{
    constexpr int kSamples = 30;
    constexpr double kSame = 16.0; // dos fotogramas más parecidos que esto son «el mismo»
    const core::FramePos duration = project.duration();
    FrameGrabber grabber(project, QSize(320, std::max(2, int(std::lround(320.0 * project.settings.height / std::max(1, project.settings.width)))) / 2 * 2));
    if (duration <= 0 || !grabber.ready(error))
        return {};
    std::vector<FramePick> all;
    const int samples = int(std::min<core::FramePos>(kSamples, duration));
    for (int i = 0; i < samples; ++i) {
        if (cancel)
            return {};
        const core::FramePos frame = (2 * i + 1) * duration / (2 * samples);
        QImage image = grabber.grab(frame);
        if (!image.isNull())
            all.push_back({frame, frameScore(image), image});
    }
    std::stable_sort(all.begin(), all.end(), [](const FramePick& a, const FramePick& b) { return a.score > b.score; });
    std::vector<FramePick> chosen;
    for (const FramePick& pick : all) {
        if (int(chosen.size()) >= count)
            break;
        // Los casi negros o casi blancos solo entran si no hay otra cosa.
        if (!chosen.empty() && pick.score < 0.12)
            break;
        if (std::none_of(chosen.begin(), chosen.end(), [&](const FramePick& c) { return difference(c.image, pick.image) < kSame; }))
            chosen.push_back(pick);
    }
    std::sort(chosen.begin(), chosen.end(), [](const FramePick& a, const FramePick& b) { return a.frame < b.frame; });
    return chosen;
}

} // namespace movix::exporting
