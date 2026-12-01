#include "media/Pixelate.h"

#include <QFloat16>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace movix::media {

namespace {

// Un plano de `channels` valores intercalados por píxel; promedia en `Sum` y respeta los canales
// a partir de `averaged` (el alfa).
template <typename Sample, typename Sum>
void mosaic(Sample* plane, int width, int height, int channels, int averaged, double cx, double cy, double rx, double ry, int block)
{
    if (width <= 0 || height <= 0 || rx <= 0 || ry <= 0)
        return;
    const int left = std::max(0, int(std::floor(cx - rx))), right = std::min(width, int(std::ceil(cx + rx)));
    const int top = std::max(0, int(std::floor(cy - ry))), bottom = std::min(height, int(std::ceil(cy + ry)));
    for (int by = top; by < bottom; by += block) {
        for (int bx = left; bx < right; bx += block) {
            const int endX = std::min(width, bx + block), endY = std::min(height, by + block);
            Sum total[4] = {};
            for (int y = by; y < endY; ++y)
                for (int x = bx; x < endX; ++x) {
                    const Sample* p = plane + (size_t(y) * size_t(width) + size_t(x)) * size_t(channels);
                    for (int c = 0; c < averaged; ++c)
                        total[c] += Sum(float(p[c]));
                }
            const int count = (endX - bx) * (endY - by);
            for (int y = by; y < endY; ++y)
                for (int x = bx; x < endX; ++x) {
                    // Solo dentro del óvalo (por el centro del píxel).
                    const double dx = (x + 0.5 - cx) / rx, dy = (y + 0.5 - cy) / ry;
                    if (dx * dx + dy * dy > 1.0)
                        continue;
                    Sample* p = plane + (size_t(y) * size_t(width) + size_t(x)) * size_t(channels);
                    for (int c = 0; c < averaged; ++c)
                        p[c] = Sample(float(total[c] / Sum(count)));
                }
        }
    }
}

} // namespace

std::shared_ptr<VideoFrame> pixelate(const VideoFrame& frame, const std::vector<OvalRegion>& regions, int blocks)
{
    if (frame.onGpu() || frame.width <= 0 || frame.height <= 0)
        return nullptr;
    auto out = std::make_shared<VideoFrame>(frame);
    const int w = out->width, h = out->height;
    for (const OvalRegion& r : regions) {
        const double cx = double(r.x) * w, cy = double(r.y) * h, rx = double(r.width) * w / 2, ry = double(r.height) * h / 2;
        // Cuadros pares: en NV12 el color va a la mitad de resolución.
        const int block = std::max(2, int(std::lround(2 * std::max(rx, ry) / std::max(1, blocks))) & ~1);
        switch (out->format) {
        case PixelFormat::NV12:
            mosaic<uint8_t, double>(out->y.data(), w, h, 1, 1, cx, cy, rx, ry, block);
            mosaic<uint8_t, double>(out->uv.data(), out->chromaWidth(), out->chromaHeight(), 2, 2, cx / 2, cy / 2, rx / 2, ry / 2,
                                    std::max(1, block / 2));
            break;
        case PixelFormat::P016:
            mosaic<uint16_t, double>(reinterpret_cast<uint16_t*>(out->y.data()), w, h, 1, 1, cx, cy, rx, ry, block);
            mosaic<uint16_t, double>(reinterpret_cast<uint16_t*>(out->uv.data()), out->chromaWidth(), out->chromaHeight(), 2, 2,
                                     cx / 2, cy / 2, rx / 2, ry / 2, std::max(1, block / 2));
            break;
        case PixelFormat::RGBA: mosaic<uint8_t, double>(out->rgba.data(), w, h, 4, 3, cx, cy, rx, ry, block); break;
        case PixelFormat::RGBA16F:
            mosaic<qfloat16, double>(reinterpret_cast<qfloat16*>(out->rgba.data()), w, h, 4, 3, cx, cy, rx, ry, block);
            break;
        }
    }
    return out;
}

} // namespace movix::media
