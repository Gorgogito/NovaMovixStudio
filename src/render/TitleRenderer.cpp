#include "render/TitleRenderer.h"

#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QTextBoundaryFinder>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <vector>

namespace movix::render {

namespace {

QColor fromArgb(std::uint32_t c)
{
    return QColor::fromRgba(QRgb(c));
}

int codePointCount(QStringView s)
{
    int n = 0;
    for (const QChar c : s)
        n += c.isLowSurrogate() ? 0 : 1;
    return n;
}

// Los primeros `n` puntos de código (sin partir pares sustitutos).
QString leftCodePoints(const QString& s, int n, int& used)
{
    qsizetype i = 0;
    used = 0;
    while (i < s.size() && used < n) {
        i += s[i].isHighSurrogate() && i + 1 < s.size() ? 2 : 1;
        ++used;
    }
    return s.left(i);
}

// El texto ya colocado en el lienzo.
struct TextShape {
    QPainterPath shown; // lo que se dibuja (con la máquina de escribir, solo lo ya escrito)
    QRectF ink;         // lo que ocupan las letras del texto completo
    QRectF box;         // donde va el recuadro de fondo
};

// Bloque de líneas centrado en el lienzo, recto o en arco; cada línea alineada dentro del bloque.
// La posición de cada letra es la que tiene en el texto completo: con la máquina de escribir los
// caracteres aparecen en su sitio, sin que el resto se mueva.
TextShape layoutText(const core::TitleStyle& s, const QFont& font, double spacing, QSizeF canvas, int visibleChars)
{
    const QFontMetricsF metrics(font);
    const QStringList lines = QString::fromStdString(s.text).split(QLatin1Char('\n'));
    // El avance incluye la separación que sigue a la última letra: no cuenta para centrar.
    auto widthOf = [&](const QString& line) { return line.isEmpty() ? 0.0 : metrics.horizontalAdvance(line) - spacing; };
    double blockWidth = 0;
    for (const QString& line : lines)
        blockWidth = std::max(blockWidth, widthOf(line));
    const double lineHeight = metrics.lineSpacing();
    const double blockHeight = lineHeight * double(lines.size());
    const double left = (canvas.width() - blockWidth) / 2;
    const double top = (canvas.height() - blockHeight) / 2;

    const bool curved = std::abs(s.curve) >= 0.5 && blockWidth > 0;
    // En arco, la primera línea sigue una circunferencia cuyo arco mide el ancho del bloque; las demás
    // son concéntricas. Curva positiva: el centro queda abajo.
    const double side = s.curve > 0 ? 1.0 : -1.0;
    const double radius = curved ? blockWidth / (std::abs(s.curve) * std::numbers::pi / 180.0) : 0.0;
    const QPointF center(canvas.width() / 2, top + metrics.ascent() + side * radius);

    TextShape shape;
    QPainterPath full;
    shape.shown.setFillRule(Qt::WindingFill); // las letras pueden solaparse
    full.setFillRule(Qt::WindingFill);
    int remaining = visibleChars < 0 ? INT32_MAX : visibleChars;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QString& line = lines[i];
        double offset = 0;
        if (s.align == 1)
            offset = (blockWidth - widthOf(line)) / 2;
        else if (s.align == 2)
            offset = blockWidth - widthOf(line);
        const double baseline = top + double(i) * lineHeight + metrics.ascent();
        if (!curved) {
            full.addText(QPointF(left + offset, baseline), font, line);
            int used = 0;
            const QString shown = leftCodePoints(line, std::max(0, remaining), used);
            if (remaining > 0)
                shape.shown.addText(QPointF(left + offset, baseline), font, shown);
            remaining -= used + 1; // el salto de línea también cuenta
            continue;
        }
        const double r = std::max(radius - side * double(i) * lineHeight, lineHeight * 0.5);
        QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, line);
        for (qsizetype from = 0, to = graphemes.toNextBoundary(); to > from; from = to, to = graphemes.toNextBoundary()) {
            const QString letter = line.mid(from, to - from);
            const double a = metrics.horizontalAdvance(line.left(from)), b = metrics.horizontalAdvance(line.left(to));
            const double along = offset + (a + b - spacing) / 2 - blockWidth / 2; // desde el centro del bloque
            const double angle = along / r;
            QPainterPath glyph;
            glyph.addText(QPointF(-(b - a - spacing) / 2, 0), font, letter);
            QTransform place;
            place.translate(center.x() + r * std::sin(angle), center.y() - side * r * std::cos(angle));
            place.rotateRadians(side * angle);
            const QPainterPath placed = place.map(glyph);
            full.addPath(placed);
            const int count = codePointCount(letter);
            if (remaining >= count)
                shape.shown.addPath(placed);
            remaining -= count;
        }
        remaining -= 1;
    }

    if (curved) {
        // Centrado por lo que ocupa; al cerrarse en círculo, por el centro del círculo (así gira
        // sin bambolearse), pasando poco a poco de uno a otro.
        const double toCircle = std::clamp((std::abs(s.curve) - 180.0) / 180.0, 0.0, 1.0);
        const QPointF anchor = full.boundingRect().center() * (1.0 - toCircle) + center * toCircle;
        const QPointF delta = QPointF(canvas.width() / 2, canvas.height() / 2) - anchor;
        full.translate(delta);
        shape.shown.translate(delta);
        shape.ink = full.boundingRect();
        shape.box = shape.ink;
    } else {
        shape.ink = full.boundingRect();
        shape.box = QRectF(left, top, blockWidth, blockHeight);
    }
    return shape;
}

// Media móvil de radio `r` a lo largo de `count` valores separados `stride` (fuera hay ceros).
void boxBlur(float* data, int count, int stride, int r, std::vector<float>& line)
{
    line.resize(size_t(count));
    for (int i = 0; i < count; ++i)
        line[size_t(i)] = data[i * stride];
    float sum = 0;
    for (int i = 0; i < std::min(r, count); ++i)
        sum += line[size_t(i)];
    for (int i = 0; i < count; ++i) {
        if (i + r < count)
            sum += line[size_t(i + r)];
        if (i - r - 1 >= 0)
            sum -= line[size_t(i - r - 1)];
        data[i * stride] = sum / float(2 * r + 1);
    }
}

// Brillo alrededor del texto: su silueta, ensanchada `spread` píxeles, desenfocada y teñida. Con un
// alcance grande se calcula reducida.
void drawGlow(QPainter& painter, const QPainterPath& path, double reach, double spread, QColor color, QSize canvas)
{
    const int step = std::max(1, int(reach / 8.0));
    const double margin = 2.0 * reach + spread;
    const QRect area = path.boundingRect().adjusted(-margin, -margin, margin, margin).toAlignedRect().intersected(
        QRect(QPoint(0, 0), canvas));
    if (area.isEmpty())
        return;
    const int w = (area.width() + step - 1) / step, h = (area.height() + step - 1) / step;
    QImage silhouette(w, h, QImage::Format_ARGB32_Premultiplied);
    silhouette.fill(Qt::transparent);
    {
        QPainter p(&silhouette);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(1.0 / step, 1.0 / step);
        p.translate(-area.topLeft());
        p.setPen(QPen(Qt::white, std::max(0.0, 2.0 * spread), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::white);
        p.drawPath(path);
    }
    std::vector<float> alpha(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(silhouette.constScanLine(y));
        for (int x = 0; x < w; ++x)
            alpha[size_t(y) * size_t(w) + size_t(x)] = float(qAlpha(row[x])) / 255.0f;
    }
    // Tres medias móviles seguidas se parecen a un desenfoque gaussiano.
    const int r = std::max(1, int(std::lround(reach / step / 2.0)));
    std::vector<float> line;
    for (int pass = 0; pass < 3; ++pass) {
        for (int y = 0; y < h; ++y)
            boxBlur(alpha.data() + size_t(y) * size_t(w), w, 1, r, line);
        for (int x = 0; x < w; ++x)
            boxBlur(alpha.data() + x, h, w, r, line);
    }
    const float strength = 2.0f * float(color.alphaF()); // reforzado: se nota junto a las letras
    for (int y = 0; y < h; ++y) {
        auto* row = reinterpret_cast<QRgb*>(silhouette.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const float a = std::min(1.0f, alpha[size_t(y) * size_t(w) + size_t(x)] * strength);
            row[x] = qRgba(int(std::lround(float(color.red()) * a)), int(std::lround(float(color.green()) * a)),
                           int(std::lround(float(color.blue()) * a)), int(std::lround(255.0f * a)));
        }
    }
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(QRectF(area.topLeft(), QSizeF(w * step, h * step)), silhouette);
}

// Color liso o degradado que cruza lo que ocupa el texto en la dirección pedida.
QBrush textBrush(const core::TitleStyle& s, const QRectF& area)
{
    if ((s.color2 >> 24) == 0)
        return fromArgb(s.color);
    const double a = s.gradientAngle * std::numbers::pi / 180.0;
    const QPointF direction(std::cos(a), std::sin(a));
    const double half = (std::abs(direction.x()) * area.width() + std::abs(direction.y()) * area.height()) / 2;
    QLinearGradient gradient(area.center() - direction * half, area.center() + direction * half);
    gradient.setColorAt(0.0, fromArgb(s.color));
    gradient.setColorAt(1.0, fromArgb(s.color2));
    return gradient;
}

} // namespace

std::shared_ptr<const media::VideoFrame> QtTitleRenderer::render(const core::TitleStyle& s, int w, int h, int visibleChars)
{
    QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

        QFont font(QString::fromStdString(s.font));
        const double pixelSize = std::max(1.0, s.size * h);
        font.setPixelSize(int(std::lround(pixelSize)));
        font.setBold(s.bold);
        font.setItalic(s.italic);
        const double spacing = s.spacing * pixelSize;
        if (spacing != 0.0)
            font.setLetterSpacing(QFont::AbsoluteSpacing, spacing);
        const TextShape shape = layoutText(s, font, spacing, QSizeF(w, h), visibleChars);

        if ((s.background >> 24) != 0) {
            const double pad = pixelSize * 0.3;
            painter.setPen(Qt::NoPen);
            painter.setBrush(fromArgb(s.background));
            painter.drawRoundedRect(shape.box.adjusted(-pad, -pad * 0.6, pad, pad * 0.6), pad * 0.5, pad * 0.5);
        }
        if (s.glow > 0 && (s.glowColor >> 24) != 0) {
            const double reach = s.glow * pixelSize;
            drawGlow(painter, shape.shown, reach, s.outline * pixelSize + reach * 0.12, fromArgb(s.glowColor), image.size());
        }
        if (s.shadow) {
            const double offset = std::max(1.0, pixelSize * 0.05);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0, 0, 0, 150));
            painter.drawPath(shape.shown.translated(offset, offset));
        }
        if (s.outline > 0) {
            QPen pen(fromArgb(s.outlineColor), 2.0 * s.outline * pixelSize, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter.strokePath(shape.shown, pen); // el relleno posterior tapa la mitad interior del trazo
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(textBrush(s, shape.ink));
        painter.drawPath(shape.shown);
    }

    // RGBA sin premultiplicar, como esperan el compositor y la mezcla "sobre".
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    auto frame = std::make_shared<media::VideoFrame>();
    frame->format = media::PixelFormat::RGBA;
    frame->width = w;
    frame->height = h;
    frame->rgba.resize(size_t(w) * size_t(h) * 4);
    for (int row = 0; row < h; ++row)
        std::memcpy(frame->rgba.data() + size_t(row) * size_t(w) * 4, rgba.constScanLine(row), size_t(w) * 4);
    return frame;
}

bool writeTitlePng(const core::TitleStyle& style, int width, int height, const QString& path)
{
    if (width <= 0 || height <= 0 || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    const auto frame = QtTitleRenderer().render(style, width, height);
    const QImage image(frame->rgba.data(), frame->width, frame->height, frame->width * 4, QImage::Format_RGBA8888);
    return image.save(path, "PNG");
}

} // namespace movix::render
