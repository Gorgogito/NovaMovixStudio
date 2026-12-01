#include "render/GraphicsRenderer.h"

#include "core/Shapes.h"
#include "render/PaintUtils.h"

#include <QPainterPathStroker>
#include <QPolygonF>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <vector>

namespace movix::render {

namespace {

// El contorno en píxeles del lienzo.
QPainterPath outlinePath(const core::ShapeStyle& s, QSizeF canvas)
{
    const std::vector<core::PathPoint> points = core::shapeOutline(s);
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    if (points.size() < 2)
        return path;
    const double w = s.width * canvas.height(), h = s.height * canvas.height();
    const QPointF center(canvas.width() / 2, canvas.height() / 2);
    auto at = [&](double x, double y) { return center + QPointF(x * w, y * h); };
    auto segment = [&](const core::PathPoint& a, const core::PathPoint& b) {
        if (a.outX == 0 && a.outY == 0 && b.inX == 0 && b.inY == 0)
            path.lineTo(at(b.x, b.y));
        else
            path.cubicTo(at(a.x + a.outX, a.y + a.outY), at(b.x + b.inX, b.y + b.inY), at(b.x, b.y));
    };
    path.moveTo(at(points.front().x, points.front().y));
    for (size_t i = 1; i < points.size(); ++i)
        segment(points[i - 1], points[i]);
    if (core::shapeIsClosed(s)) {
        segment(points.back(), points.front());
        path.closeSubpath();
    }
    return path;
}

// El primer `fraction` (0..1) de la longitud del contorno.
QPainterPath trimmed(const QPainterPath& path, double fraction)
{
    // Se aplana ampliado para que las curvas no se noten hechas de rectas.
    constexpr double kScale = 4.0;
    const QList<QPolygonF> polygons = path.toSubpathPolygons(QTransform::fromScale(kScale, kScale));
    double total = 0;
    for (const QPolygonF& p : polygons)
        for (qsizetype i = 1; i < p.size(); ++i)
            total += QLineF(p[i - 1], p[i]).length();
    double left = total * std::clamp(fraction, 0.0, 1.0);
    QPainterPath out;
    for (const QPolygonF& p : polygons) {
        if (p.size() < 2 || left <= 0)
            continue;
        out.moveTo(p.front() / kScale);
        for (qsizetype i = 1; i < p.size() && left > 0; ++i) {
            const QLineF line(p[i - 1], p[i]);
            const double length = line.length();
            out.lineTo((length <= left || length <= 0 ? line.p2() : line.pointAt(left / length)) / kScale);
            left -= length;
        }
    }
    return out;
}

} // namespace

std::shared_ptr<const media::VideoFrame> QtGraphicsRenderer::shape(const core::ShapeStyle& s, int w, int h, double progress)
{
    QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    const QPainterPath path = outlinePath(s, QSizeF(w, h));
    if (!path.isEmpty()) {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        progress = std::clamp(progress, 0.0, 1.0);
        const bool drawing = progress < 1.0;
        // El relleno aparece cuando el trazo va por su último tramo.
        const double fillAlpha = drawing ? std::clamp((progress - 0.6) / 0.4, 0.0, 1.0) : 1.0;
        const bool fills = core::shapeIsClosed(s) && (s.fill >> 24) != 0;
        const double strokeWidth = s.strokeWidth * h;
        const QPainterPath line = drawing ? trimmed(path, progress) : path;

        QPen pen(Qt::NoPen);
        if (strokeWidth > 0 && (s.stroke >> 24) != 0) {
            pen = QPen(fromArgb(s.stroke), strokeWidth, Qt::SolidLine, Qt::RoundCap, Qt::MiterJoin);
            pen.setMiterLimit(3.0);
            if (s.dash > 0) {
                pen.setCapStyle(Qt::FlatCap);
                pen.setDashPattern({s.dash, s.dash}); // en grosores del trazo
            }
        } else if (drawing && (s.fill >> 24) != 0) {
            // Sin contorno, mientras se dibuja se traza con el color del relleno.
            QColor color = fromArgb(s.fill);
            color.setAlphaF(float(color.alphaF() * (1.0 - fillAlpha)));
            pen = QPen(color, 0.006 * h, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        }

        // Lo que se ve, para el brillo y la sombra.
        QPainterPath silhouette;
        silhouette.setFillRule(Qt::WindingFill);
        if (fills && fillAlpha > 0)
            silhouette.addPath(path);
        if (pen.style() != Qt::NoPen && pen.color().alpha() > 0) {
            QPainterPathStroker stroker(pen);
            silhouette.addPath(stroker.createStroke(line));
        }
        if (!silhouette.isEmpty()) {
            if (s.glow > 0 && (s.glowColor >> 24) != 0) {
                const double reach = s.glow * 0.25 * h;
                drawGlow(painter, silhouette, reach, reach * 0.12, fromArgb(s.glowColor), image.size());
            }
            if (s.shadow) {
                const double offset = 0.012 * h;
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(0, 0, 0, 110));
                painter.drawPath(silhouette.translated(offset, offset));
            }
        }
        if (fills && fillAlpha > 0) {
            painter.setOpacity(fillAlpha);
            painter.fillPath(path, gradientBrush(s.fill, s.fill2, s.gradientAngle, path.boundingRect()));
            painter.setOpacity(1.0);
        }
        if (pen.style() != Qt::NoPen)
            painter.strokePath(line, pen);
    }
    return toFrame(image);
}

} // namespace movix::render
