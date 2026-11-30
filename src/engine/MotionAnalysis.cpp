#include "engine/MotionAnalysis.h"

#include "media/VideoDecoder.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace movix::engine {

namespace {

constexpr int kWidth = 320;       // ancho de trabajo
constexpr int kBlock = 32;        // lado de cada bloque
constexpr int kCoarseSearch = 14; // búsqueda en la imagen a la mitad (±28 píxeles de trabajo)
constexpr int kCols = 6, kRows = 4;
constexpr TimeUs kMargin = 500'000;

struct Gray {
    int width = 0, height = 0;
    std::vector<uint8_t> data;
    const uint8_t* row(int y) const { return data.data() + size_t(y) * size_t(width); }
};

// Reduce el plano de luma promediando áreas.
Gray shrink(const uint8_t* src, int width, int height, int outWidth, int outHeight)
{
    Gray g{outWidth, outHeight, std::vector<uint8_t>(size_t(outWidth) * size_t(outHeight))};
    for (int y = 0; y < outHeight; ++y) {
        const int y0 = int(int64_t(y) * height / outHeight), y1 = std::max(y0 + 1, int(int64_t(y + 1) * height / outHeight));
        for (int x = 0; x < outWidth; ++x) {
            const int x0 = int(int64_t(x) * width / outWidth), x1 = std::max(x0 + 1, int(int64_t(x + 1) * width / outWidth));
            unsigned sum = 0;
            for (int v = y0; v < y1; ++v)
                for (int u = x0; u < x1; ++u)
                    sum += src[size_t(v) * size_t(width) + size_t(u)];
            g.data[size_t(y) * size_t(outWidth) + size_t(x)] = uint8_t(sum / unsigned((y1 - y0) * (x1 - x0)));
        }
    }
    return g;
}

// Suma de diferencias entre el bloque de `a` en (x, y) y el de `b` desplazado (dx, dy).
int difference(const Gray& a, const Gray& b, int x, int y, int size, int dx, int dy)
{
    int sum = 0;
    for (int v = 0; v < size; ++v) {
        const uint8_t* p = a.row(y + v) + x;
        const uint8_t* q = b.row(y + dy + v) + x + dx;
        for (int u = 0; u < size; ++u)
            sum += std::abs(int(p[u]) - int(q[u]));
    }
    return sum;
}

bool textured(const Gray& g, int x, int y, int size)
{
    double sum = 0, squares = 0;
    for (int v = 0; v < size; ++v) {
        for (int u = 0; u < size; ++u) {
            const double p = g.row(y + v)[x + u];
            sum += p;
            squares += p * p;
        }
    }
    const double n = double(size) * size;
    return squares / n - (sum / n) * (sum / n) > 20.0;
}

struct Vector {
    double x, y;   // centro del bloque respecto del centro de la imagen
    double dx, dy; // cuánto se movió
};

// Mejor desplazamiento de un bloque: primero en la imagen a la mitad y luego afinado, con fracción
// de píxel por una parábola entre los vecinos.
bool matchBlock(const Gray& prev, const Gray& cur, const Gray& prevHalf, const Gray& curHalf, int x, int y, Vector& out)
{
    if (!textured(prev, x, y, kBlock))
        return false;
    const int hx = x / 2, hy = y / 2, size = kBlock / 2;
    int best = INT32_MAX, bx = 0, by = 0;
    for (int dy = std::max(-kCoarseSearch, -hy); dy <= std::min(kCoarseSearch, curHalf.height - size - hy); ++dy) {
        for (int dx = std::max(-kCoarseSearch, -hx); dx <= std::min(kCoarseSearch, curHalf.width - size - hx); ++dx) {
            const int d = difference(prevHalf, curHalf, hx, hy, size, dx, dy) + (std::abs(dx) + std::abs(dy));
            if (d < best) {
                best = d;
                bx = dx * 2;
                by = dy * 2;
            }
        }
    }
    auto inside = [&](int dx, int dy) {
        return x + dx >= 0 && y + dy >= 0 && x + dx + kBlock <= cur.width && y + dy + kBlock <= cur.height;
    };
    best = INT32_MAX;
    int fx = bx, fy = by;
    for (int dy = by - 2; dy <= by + 2; ++dy) {
        for (int dx = bx - 2; dx <= bx + 2; ++dx) {
            if (!inside(dx, dy))
                continue;
            const int d = difference(prev, cur, x, y, kBlock, dx, dy);
            if (d < best) {
                best = d;
                fx = dx;
                fy = dy;
            }
        }
    }
    if (best == INT32_MAX || best > 40 * kBlock * kBlock) // nada se parece (corte de plano)
        return false;
    auto refine = [&](int sx, int sy) {
        if (!inside(fx - sx, fy - sy) || !inside(fx + sx, fy + sy))
            return 0.0;
        const double lo = difference(prev, cur, x, y, kBlock, fx - sx, fy - sy);
        const double hi = difference(prev, cur, x, y, kBlock, fx + sx, fy + sy);
        const double curvature = lo + hi - 2.0 * best;
        return curvature > 0 ? std::clamp(0.5 * (lo - hi) / curvature, -0.5, 0.5) : 0.0;
    };
    out = {x + kBlock / 2.0 - prev.width / 2.0, y + kBlock / 2.0 - prev.height / 2.0, fx + refine(1, 0), fy + refine(0, 1)};
    return true;
}

struct Motion {
    double x = 0, y = 0, angle = 0; // píxeles de trabajo y radianes
};

double median(std::vector<double> v)
{
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(v.size() / 2), v.end());
    return v[v.size() / 2];
}

// Ajusta traslación + giro (dx = tx − a·y, dy = ty + a·x) descartando los vectores que no encajan.
Motion fit(const std::vector<Vector>& vectors)
{
    if (vectors.size() < 5)
        return {};
    std::vector<double> xs, ys;
    for (const Vector& v : vectors) {
        xs.push_back(v.dx);
        ys.push_back(v.dy);
    }
    Motion m{median(xs), median(ys), 0.0};
    size_t inliers = 0;
    for (int round = 0; round < 4; ++round) {
        std::vector<double> errors;
        for (const Vector& v : vectors)
            errors.push_back(std::hypot(v.dx - (m.x - m.angle * v.y), v.dy - (m.y + m.angle * v.x)));
        const double limit = std::max(1.0, 2.0 * median(errors));
        // Mínimos cuadrados sobre los que encajan, centrados en su punto medio.
        double cx = 0, cy = 0, cdx = 0, cdy = 0;
        inliers = 0;
        for (size_t i = 0; i < vectors.size(); ++i) {
            if (errors[i] > limit)
                continue;
            cx += vectors[i].x;
            cy += vectors[i].y;
            cdx += vectors[i].dx;
            cdy += vectors[i].dy;
            ++inliers;
        }
        if (inliers < 4)
            return {};
        cx /= double(inliers);
        cy /= double(inliers);
        cdx /= double(inliers);
        cdy /= double(inliers);
        double numerator = 0, denominator = 0;
        for (size_t i = 0; i < vectors.size(); ++i) {
            if (errors[i] > limit)
                continue;
            const double x = vectors[i].x - cx, y = vectors[i].y - cy;
            numerator += x * (vectors[i].dy - cdy) - y * (vectors[i].dx - cdx);
            denominator += x * x + y * y;
        }
        m.angle = denominator > 0 ? numerator / denominator : 0.0;
        m.x = cdx + m.angle * cy;
        m.y = cdy - m.angle * cx;
    }
    // Si casi nada concuerda (un cambio de plano), no es movimiento de la cámara.
    size_t agree = 0;
    for (const Vector& v : vectors)
        agree += std::hypot(v.dx - (m.x - m.angle * v.y), v.dy - (m.y + m.angle * v.x)) < 1.5 ? 1 : 0;
    return agree * 3 >= vectors.size() && agree >= 4 ? m : Motion{};
}

} // namespace

std::shared_ptr<const core::MotionTrack> analyzeMotion(const std::string& path, TimeUs from, TimeUs to,
                                                       const std::function<void(double)>& progress,
                                                       const std::function<bool()>& cancelled)
{
    media::VideoDecoder decoder;
    media::VideoDecoderOptions options;
    options.hardware = false;
    if (!decoder.open(path, options))
        return nullptr;
    const TimeUs begin = std::max<TimeUs>(0, from - kMargin), end = to + kMargin;
    if (begin > 0 && !decoder.seek(begin))
        return nullptr;

    auto track = std::make_shared<core::MotionTrack>();
    Gray previous, previousHalf;
    core::FrameMotion position;
    while (auto frame = decoder.decodeNext()) {
        if (cancelled && cancelled())
            return nullptr;
        if (frame->format != media::PixelFormat::NV12 || frame->y.empty() || frame->width < 2 * kBlock || frame->height < 2 * kBlock)
            return nullptr;
        const int width = std::min(kWidth, frame->width);
        const int height = std::max(kBlock * 2, int(std::lround(double(frame->height) * width / frame->width)));
        Gray current = shrink(frame->y.data(), frame->width, frame->height, width, height);
        Gray half = shrink(current.data.data(), width, height, width / 2, height / 2);

        double luma = 0;
        for (uint8_t v : current.data)
            luma += v;
        luma /= double(current.data.size());
        // De la señal limitada (16–235) a 0..1.
        position.luma = float(std::clamp(frame->fullRange ? luma / 255.0 : (luma - 16.0) / 219.0, 0.0, 1.0));

        if (previous.width == current.width && previous.height == current.height) {
            std::vector<Vector> vectors;
            const int spanX = width - kBlock - 8, spanY = height - kBlock - 8;
            for (int r = 0; r < kRows; ++r) {
                for (int c = 0; c < kCols; ++c) {
                    Vector v{};
                    const int x = 4 + spanX * c / (kCols - 1), y = 4 + std::max(0, spanY) * r / (kRows - 1);
                    if (x >= 0 && y >= 0 && x + kBlock <= width && y + kBlock <= height
                        && matchBlock(previous, current, previousHalf, half, x, y, v))
                        vectors.push_back(v);
                }
            }
            const Motion m = fit(vectors);
            position.x += float(m.x / width);
            position.y += float(m.y / height);
            position.angle += float(m.angle);
        }
        position.time = frame->pts;
        track->frames.push_back(position);
        previous = std::move(current);
        previousHalf = std::move(half);
        if (progress)
            progress(std::clamp(double(frame->pts - begin) / double(std::max<TimeUs>(1, end - begin)), 0.0, 1.0));
        if (frame->pts >= end)
            break;
    }
    if (track->frames.size() < 2)
        return nullptr;
    return track;
}

} // namespace movix::engine
