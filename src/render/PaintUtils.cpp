#include "render/PaintUtils.h"

#include <QLinearGradient>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <vector>

namespace movix::render {

namespace {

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

} // namespace

QBrush gradientBrush(std::uint32_t color, std::uint32_t color2, double angle, const QRectF& area)
{
    if ((color2 >> 24) == 0)
        return fromArgb(color);
    const double a = angle * std::numbers::pi / 180.0;
    const QPointF direction(std::cos(a), std::sin(a));
    const double half = (std::abs(direction.x()) * area.width() + std::abs(direction.y()) * area.height()) / 2;
    QLinearGradient gradient(area.center() - direction * half, area.center() + direction * half);
    gradient.setColorAt(0.0, fromArgb(color));
    gradient.setColorAt(1.0, fromArgb(color2));
    return gradient;
}

// Con un alcance grande el brillo se calcula reducido.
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

std::shared_ptr<const media::VideoFrame> toFrame(const QImage& image)
{
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    auto frame = std::make_shared<media::VideoFrame>();
    frame->format = media::PixelFormat::RGBA;
    frame->width = rgba.width();
    frame->height = rgba.height();
    const size_t row = size_t(rgba.width()) * 4;
    frame->rgba.resize(row * size_t(rgba.height()));
    for (int y = 0; y < rgba.height(); ++y)
        std::memcpy(frame->rgba.data() + size_t(y) * row, rgba.constScanLine(y), row);
    return frame;
}

} // namespace movix::render
