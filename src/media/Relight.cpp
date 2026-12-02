#include "media/Relight.h"

#include "media/FrameConvert.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace movix::media {

namespace {

constexpr int kGridWidth = 480;
constexpr float kStrength = 1.6f;

// Desenfoque de caja de radio `r` sobre un plano.
void boxBlur(std::vector<float>& plane, int w, int h, int r)
{
    std::vector<float> tmp(plane.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float sum = 0;
            for (int i = -r; i <= r; ++i)
                sum += plane[size_t(y) * size_t(w) + size_t(std::clamp(x + i, 0, w - 1))];
            tmp[size_t(y) * size_t(w) + size_t(x)] = sum / float(2 * r + 1);
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float sum = 0;
            for (int i = -r; i <= r; ++i)
                sum += tmp[size_t(std::clamp(y + i, 0, h - 1)) * size_t(w) + size_t(x)];
            plane[size_t(y) * size_t(w) + size_t(x)] = sum / float(2 * r + 1);
        }
}

} // namespace

std::shared_ptr<VideoFrame> relight(const VideoFrame& frame, const uint8_t* depth, int dw, int dh, const RelightOptions& o)
{
    if (frame.onGpu() || frame.width <= 0 || frame.height <= 0 || !depth || dw <= 0 || dh <= 0)
        return nullptr;
    std::vector<float> px;
    if (!frameToRgbaF(frame, px))
        return nullptr;
    const int W = frame.width, H = frame.height;

    // Rejilla de trabajo: la profundidad reducida (promedio por celdas) a unos 480 de ancho.
    const int gw = std::min(dw, kGridWidth);
    const int gh = std::max(2, int(std::lround(double(gw) * dh / dw)));
    std::vector<float> z(size_t(gw) * size_t(gh));
    for (int y = 0; y < gh; ++y) {
        const int sy0 = y * dh / gh, sy1 = std::min(dh, std::max(sy0 + 1, (y + 1) * dh / gh));
        for (int x = 0; x < gw; ++x) {
            const int sx0 = x * dw / gw, sx1 = std::min(dw, std::max(sx0 + 1, (x + 1) * dw / gw));
            float sum = 0;
            int n = 0;
            for (int yy = sy0; yy < sy1; ++yy)
                for (int xx = sx0; xx < sx1; ++xx, ++n)
                    sum += depth[size_t(yy) * size_t(dw) + size_t(xx)];
            z[size_t(y) * size_t(gw) + size_t(x)] = sum / float(std::max(1, n)) / 255.0f;
        }
    }
    boxBlur(z, gw, gh, 2);
    boxBlur(z, gw, gh, 2);

    const double az = o.azimuth * std::numbers::pi / 180.0, el = std::clamp(o.elevation, 5.0, 90.0) * std::numbers::pi / 180.0;
    const float lx = float(std::cos(el) * std::cos(az)), ly = float(-std::cos(el) * std::sin(az)), lz = float(std::sin(el));
    const float slopeScale = float(std::clamp(o.relief, 0.0, 1.0) * 0.5 * gw);
    const float intensity = float(std::clamp(o.intensity, -1.0, 1.0));
    const float maxColor = std::max({o.color[0], o.color[1], o.color[2], 1e-3f});

    // Ganancia por canal en cada punto de la rejilla.
    std::vector<float> gain(size_t(gw) * size_t(gh) * 3);
    auto Z = [&](int xx, int yy) { return z[size_t(std::clamp(yy, 0, gh - 1)) * size_t(gw) + size_t(std::clamp(xx, 0, gw - 1))]; };
    for (int y = 0; y < gh; ++y)
        for (int x = 0; x < gw; ++x) {
            const float hx = (Z(x + 1, y) - Z(x - 1, y)) * 0.5f * slopeScale;
            const float hy = (Z(x, y + 1) - Z(x, y - 1)) * 0.5f * slopeScale;
            const float inv = 1.0f / std::sqrt(hx * hx + hy * hy + 1.0f);
            const float ndl = (-hx * lx - hy * ly + lz) * inv;
            const float delta = intensity * (ndl - lz);
            float* g = &gain[(size_t(y) * size_t(gw) + size_t(x)) * 3];
            for (int k = 0; k < 3; ++k)
                g[k] = delta >= 0 ? 1.0f + kStrength * delta * (o.color[size_t(k)] / maxColor) : std::max(0.05f, 1.0f + kStrength * delta);
        }

    // Se aplica con interpolación bilineal de la rejilla al fotograma.
    for (int y = 0; y < H; ++y) {
        const float fy = std::clamp((y + 0.5f) * float(gh) / float(H) - 0.5f, 0.0f, float(gh - 1));
        const int y0 = int(fy), y1 = std::min(y0 + 1, gh - 1);
        const float wy = fy - float(y0);
        for (int x = 0; x < W; ++x) {
            const float fx = std::clamp((x + 0.5f) * float(gw) / float(W) - 0.5f, 0.0f, float(gw - 1));
            const int x0 = int(fx), x1 = std::min(x0 + 1, gw - 1);
            const float wx = fx - float(x0);
            float* p = &px[(size_t(y) * size_t(W) + size_t(x)) * 4];
            for (int k = 0; k < 3; ++k) {
                auto G = [&](int xx, int yy) { return gain[(size_t(yy) * size_t(gw) + size_t(xx)) * 3 + size_t(k)]; };
                const float g = (G(x0, y0) * (1 - wx) + G(x1, y0) * wx) * (1 - wy) + (G(x0, y1) * (1 - wx) + G(x1, y1) * wx) * wy;
                p[k] *= g;
            }
        }
    }
    auto out = std::make_shared<VideoFrame>();
    out->format = PixelFormat::RGBA16F;
    out->width = W;
    out->height = H;
    out->sampleAspect = frame.sampleAspect;
    out->pts = frame.pts;
    out->duration = frame.duration;
    out->colorSpace = frame.colorSpace;
    out->transfer = frame.transfer;
    out->fullRange = true;
    floatToHalf(px, out->rgba);
    return out;
}

} // namespace movix::media
