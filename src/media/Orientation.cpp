#include "media/Orientation.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <utility>
#include <vector>

extern "C" {
#include <libavcodec/packet.h>
#include <libavformat/avformat.h>
}

namespace movix::media {

namespace {

// Un plano de width × height elementos de `Size` bytes (un píxel, o el par Cb/Cr).
template <int Size>
void turn(std::vector<uint8_t>& plane, int width, int height, const Orientation& o)
{
    if (plane.size() < size_t(width) * size_t(height) * Size)
        return;
    const int outW = o.swapsAxes() ? height : width, outH = o.swapsAxes() ? width : height;
    // Elemento del original que va a la esquina superior izquierda, y cuánto avanza al moverse un
    // elemento a la derecha o hacia abajo en el resultado.
    const std::ptrdiff_t x0 = o.a < 0 || o.b < 0 ? width - 1 : 0;
    const std::ptrdiff_t y0 = o.c < 0 || o.d < 0 ? height - 1 : 0;
    const std::ptrdiff_t first = y0 * width + x0;
    const std::ptrdiff_t right = std::ptrdiff_t(o.c) * width + o.a;
    const std::ptrdiff_t down = std::ptrdiff_t(o.d) * width + o.b;
    std::vector<uint8_t> out(size_t(outW) * size_t(outH) * Size);
    // Por bloques: al girar, las columnas se leen saltando filas y así no se vacía la caché.
    constexpr int kBlock = 64;
    for (int by = 0; by < outH; by += kBlock)
        for (int bx = 0; bx < outW; bx += kBlock)
            for (int y = by; y < std::min(outH, by + kBlock); ++y) {
                const uint8_t* src = plane.data() + (first + down * y + right * bx) * Size;
                uint8_t* dst = out.data() + (size_t(y) * size_t(outW) + size_t(bx)) * Size;
                for (int x = bx; x < std::min(outW, bx + kBlock); ++x, src += right * Size, dst += Size)
                    std::memcpy(dst, src, Size);
            }
    plane = std::move(out);
}

} // namespace

Orientation orientationFromMatrix(const std::int32_t m[9])
{
    const double values[4] = {m[0] / 65536.0, m[1] / 65536.0, m[3] / 65536.0, m[4] / 65536.0};
    int r[4];
    for (int i = 0; i < 4; ++i) {
        r[i] = int(std::lround(std::clamp(values[i], -1.0, 1.0)));
        if (std::abs(values[i] - r[i]) > 0.02)
            return {};
    }
    const Orientation o{r[0], r[1], r[2], r[3]};
    const bool straight = std::abs(o.a) + std::abs(o.c) == 1 && std::abs(o.b) + std::abs(o.d) == 1 && std::abs(o.a) == std::abs(o.d);
    return straight ? o : Orientation{};
}

Orientation orientationOf(const AVStream* stream)
{
    if (!stream || !stream->codecpar)
        return {};
    const AVPacketSideData* data = av_packet_side_data_get(stream->codecpar->coded_side_data, stream->codecpar->nb_coded_side_data,
                                                           AV_PKT_DATA_DISPLAYMATRIX);
    if (!data || data->size < 9 * sizeof(std::int32_t))
        return {};
    return orientationFromMatrix(reinterpret_cast<const std::int32_t*>(data->data));
}

void applyOrientation(VideoFrame& frame, const Orientation& o)
{
    if (o.identity() || frame.onGpu() || frame.width <= 0 || frame.height <= 0)
        return;
    const int w = frame.width, h = frame.height, cw = frame.chromaWidth(), ch = frame.chromaHeight();
    switch (frame.format) {
    case PixelFormat::NV12:
        turn<1>(frame.y, w, h, o);
        turn<2>(frame.uv, cw, ch, o);
        break;
    case PixelFormat::P016:
        turn<2>(frame.y, w, h, o);
        turn<4>(frame.uv, cw, ch, o);
        break;
    case PixelFormat::RGBA: turn<4>(frame.rgba, w, h, o); break;
    case PixelFormat::RGBA16F: turn<8>(frame.rgba, w, h, o); break;
    }
    if (o.swapsAxes()) {
        std::swap(frame.width, frame.height);
        if (frame.sampleAspect > 0)
            frame.sampleAspect = 1.0 / frame.sampleAspect;
    }
}

} // namespace movix::media
