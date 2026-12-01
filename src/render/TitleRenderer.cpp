#include "render/GraphicsRenderer.h"

#include "render/PaintUtils.h"

#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QTextBoundaryFinder>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace movix::render {

namespace {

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
    // Cada palabra por separado (subtítulos dinámicos): sus letras y el hueco que ocupan.
    std::vector<QPainterPath> words;
    std::vector<QRectF> wordBoxes;
};

// Como core::countWords: separan los espacios, tabuladores y saltos de línea.
bool isWordSeparator(QChar c)
{
    return c == u' ' || c == u'\n' || c == u'\t' || c == u'\r';
}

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
            for (qsizetype from = 0; from < line.size();) {
                if (isWordSeparator(line[from])) {
                    ++from;
                    continue;
                }
                qsizetype to = from;
                while (to < line.size() && !isWordSeparator(line[to]))
                    ++to;
                const double x = left + offset + metrics.horizontalAdvance(line.left(from));
                const double width = metrics.horizontalAdvance(line.mid(from, to - from)) - spacing;
                QPainterPath word;
                word.setFillRule(Qt::WindingFill);
                word.addText(QPointF(x, baseline), font, line.mid(from, to - from));
                shape.words.push_back(word);
                // Ceñido a las letras (el ascenso de la fuente deja mucho aire arriba).
                const double rise = metrics.ascent() * 0.84;
                shape.wordBoxes.push_back(QRectF(x, baseline - rise, width, rise + metrics.descent() * 0.85));
                from = to;
            }
            int used = 0;
            const QString shown = leftCodePoints(line, std::max(0, remaining), used);
            if (remaining > 0)
                shape.shown.addText(QPointF(left + offset, baseline), font, shown);
            remaining -= used + 1; // el salto de línea también cuenta
            continue;
        }
        const double r = std::max(radius - side * double(i) * lineHeight, lineHeight * 0.5);
        QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, line);
        bool inWord = false;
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
            if (isWordSeparator(letter.front())) {
                inWord = false;
            } else {
                if (!inWord) {
                    shape.words.emplace_back();
                    shape.words.back().setFillRule(Qt::WindingFill);
                    inWord = true;
                }
                shape.words.back().addPath(placed);
            }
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
        for (QPainterPath& word : shape.words) {
            word.translate(delta);
            shape.wordBoxes.push_back(word.boundingRect());
        }
    } else {
        shape.ink = full.boundingRect();
        shape.box = QRectF(left, top, blockWidth, blockHeight);
    }
    return shape;
}

} // namespace

std::shared_ptr<const media::VideoFrame> QtGraphicsRenderer::render(const core::TitleStyle& s, int w, int h, int visibleChars,
                                                                    int activeWord)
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
        TextShape shape = layoutText(s, font, spacing, QSizeF(w, h), visibleChars);
        const core::WordEffect effect = s.wordEffect;
        const int words = int(shape.words.size());
        const int active = activeWord >= 0 && activeWord < words ? activeWord : -1;
        // La palabra agrandada se dibuja aparte, encima del resto.
        const bool popped = effect == core::WordEffect::Pop && active >= 0;
        if (effect == core::WordEffect::Reveal || popped) {
            QPainterPath visible;
            visible.setFillRule(Qt::WindingFill);
            const int last = effect == core::WordEffect::Reveal ? activeWord : words - 1;
            for (int i = 0; i < words && i <= last; ++i)
                if (!popped || i != active)
                    visible.addPath(shape.words[size_t(i)]);
            shape.shown = visible;
        }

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
        if (effect == core::WordEffect::Box && active >= 0) {
            const double pad = pixelSize * 0.12;
            painter.setPen(Qt::NoPen);
            painter.setBrush(fromArgb(s.highlightColor));
            painter.drawRoundedRect(shape.wordBoxes[size_t(active)].adjusted(-pad, -pad * 0.4, pad, pad * 0.4), pad * 1.4, pad * 1.4);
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
        painter.setBrush(gradientBrush(s.color, s.color2, s.gradientAngle, shape.ink));
        painter.drawPath(shape.shown);
        if (active >= 0 && (effect == core::WordEffect::Color || effect == core::WordEffect::Karaoke)) {
            painter.setBrush(fromArgb(s.highlightColor));
            for (int i = effect == core::WordEffect::Color ? active : 0; i <= active; ++i)
                painter.drawPath(shape.words[size_t(i)]);
        }
        if (popped) {
            const QRectF area = shape.wordBoxes[size_t(active)];
            const QPointF center = area.center();
            // Crece según el hueco que la separa de sus vecinas: una palabra larga, menos.
            const double room = QFontMetricsF(font).horizontalAdvance(QLatin1Char(' ')) + spacing;
            const double factor = std::clamp(1.0 + 0.9 * room / std::max(1.0, area.width()), 1.06, 1.16);
            QTransform grow;
            grow.translate(center.x(), center.y());
            grow.scale(factor, factor);
            grow.translate(-center.x(), -center.y());
            const QPainterPath word = grow.map(shape.words[size_t(active)]);
            if (s.outline > 0)
                painter.strokePath(word, QPen(fromArgb(s.outlineColor), 2.0 * s.outline * pixelSize, Qt::SolidLine, Qt::RoundCap,
                                              Qt::RoundJoin));
            painter.fillPath(word, fromArgb(s.highlightColor));
        }
    }

    return toFrame(image);
}

bool writeTitlePng(const core::TitleStyle& style, int width, int height, const QString& path)
{
    if (width <= 0 || height <= 0 || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    const auto frame = QtGraphicsRenderer().render(style, width, height);
    const QImage image(frame->rgba.data(), frame->width, frame->height, frame->width * 4, QImage::Format_RGBA8888);
    return image.save(path, "PNG");
}

} // namespace movix::render
