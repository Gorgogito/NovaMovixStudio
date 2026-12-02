#include "media/Retouch.h"

#include "media/FrameConvert.h"

#include <algorithm>
#include <cmath>

namespace movix::media {

namespace {

float luma(const float* p)
{
    return 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2];
}

float smoothstep(float a, float b, float x)
{
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Cuánto se parece el color a la piel (0..1): rojo por encima del verde y del azul, ni oscuro ni gris.
float skinness(const float* p)
{
    const float rg = std::clamp((p[0] - p[1]) / 0.04f, 0.0f, 1.0f);
    const float rb = std::clamp((p[0] - p[2]) / 0.06f, 0.0f, 1.0f);
    const float bright = std::clamp((p[0] - 0.15f) / 0.1f, 0.0f, 1.0f);
    return rg * rb * bright;
}

void retouchOne(std::vector<float>& px, int w, int h, const OvalRegion& r, const RetouchOptions& o)
{
    const double cx = double(r.x) * w, cy = double(r.y) * h, rx = double(r.width) * w / 2, ry = double(r.height) * h / 2;
    if (rx < 2 || ry < 2)
        return;
    const int x0 = std::max(0, int(std::floor(cx - rx * 1.1))), x1 = std::min(w, int(std::ceil(cx + rx * 1.1)));
    const int y0 = std::max(0, int(std::floor(cy - ry * 1.1))), y1 = std::min(h, int(std::ceil(cy + ry * 1.1)));
    const int bw = x1 - x0, bh = y1 - y0;
    if (bw < 3 || bh < 3)
        return;
    const double faceSize = 2 * std::max(rx, ry);
    const int radius = std::max(2, int(faceSize * 0.03));
    const int step = std::max(1, radius / 4);
    const float sigmaS = float(radius) * 0.6f;
    const float sigmaR = 0.04f + 0.14f * float(o.smooth);
    const float amount = float(0.3 + 0.7 * o.smooth);
    auto at = [&](int x, int y) { return px.data() + (size_t(y) * size_t(w) + size_t(x)) * 4; };

    // Se trabaja sobre una copia de la caja: el filtro lee siempre los valores originales.
    std::vector<float> src(size_t(bw) * size_t(bh) * 4);
    for (int y = 0; y < bh; ++y)
        std::copy_n(at(x0, y0 + y), size_t(bw) * 4, src.begin() + std::ptrdiff_t(size_t(y) * size_t(bw) * 4));
    auto s = [&](int x, int y) { return src.data() + (size_t(y) * size_t(bw) + size_t(x)) * 4; };

    // Mapa de piel de la IA en esta caja (muestreo bilineal si su tamaño no coincide con el del fotograma).
    std::vector<float> skinBox;
    if (o.skin && o.skinWidth > 0 && o.skinHeight > 0) {
        skinBox.resize(size_t(bw) * size_t(bh));
        for (int y = 0; y < bh; ++y) {
            const double fy = std::clamp((y0 + y + 0.5) * o.skinHeight / h - 0.5, 0.0, double(o.skinHeight - 1));
            const int ya = int(fy), yb = std::min(ya + 1, o.skinHeight - 1);
            const float wy = float(fy - ya);
            for (int x = 0; x < bw; ++x) {
                const double fx = std::clamp((x0 + x + 0.5) * o.skinWidth / w - 0.5, 0.0, double(o.skinWidth - 1));
                const int xa = int(fx), xb = std::min(xa + 1, o.skinWidth - 1);
                const float wx = float(fx - xa);
                auto m = [&](int xx, int yy) { return float(o.skin[size_t(yy) * size_t(o.skinWidth) + size_t(xx)]); };
                skinBox[size_t(y) * size_t(bw) + size_t(x)] = ((m(xa, ya) * (1 - wx) + m(xb, ya) * wx) * (1 - wy) + (m(xa, yb) * (1 - wx) + m(xb, yb) * wx) * wy) / 255.0f;
            }
        }
    }

    // Luminancia del entorno amplio (desenfoque de caja): lo que la supera es un brillo.
    std::vector<float> wide(size_t(bw) * size_t(bh)), tmp(wide.size());
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x)
            wide[size_t(y) * size_t(bw) + size_t(x)] = luma(s(x, y));
    const int big = std::max(radius * 3, int(faceSize * 0.08));
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                float sum = 0;
                for (int i = -big; i <= big; ++i)
                    sum += wide[size_t(y) * size_t(bw) + size_t(std::clamp(x + i, 0, bw - 1))];
                tmp[size_t(y) * size_t(bw) + size_t(x)] = sum / float(2 * big + 1);
            }
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                float sum = 0;
                for (int i = -big; i <= big; ++i)
                    sum += tmp[size_t(std::clamp(y + i, 0, bh - 1)) * size_t(bw) + size_t(x)];
                wide[size_t(y) * size_t(bw) + size_t(x)] = sum / float(2 * big + 1);
            }
        break; // una pasada (caja separable) basta
    }

    for (int y = 0; y < bh; ++y) {
        for (int x = 0; x < bw; ++x) {
            const double dx = (x0 + x + 0.5 - cx) / rx, dy = (y0 + y + 0.5 - cy) / ry;
            const float d = float(std::sqrt(dx * dx + dy * dy));
            const float feather = 1.0f - smoothstep(0.7f, 1.0f, d);
            if (feather <= 0.0f)
                continue;
            const float* c = s(x, y);
            const float m = feather * (skinBox.empty() ? skinness(c) : skinBox[size_t(y) * size_t(bw) + size_t(x)]);
            if (m <= 0.0f)
                continue;
            // Filtro bilateral con muestras cada `step` píxeles.
            float sum[3] = {0, 0, 0}, wsum = 0;
            for (int j = -radius; j <= radius; j += step) {
                const int yy = std::clamp(y + j, 0, bh - 1);
                for (int i = -radius; i <= radius; i += step) {
                    const int xx = std::clamp(x + i, 0, bw - 1);
                    const float* q = s(xx, yy);
                    const float ds = float(i * i + j * j) / (2 * sigmaS * sigmaS);
                    const float dr = ((q[0] - c[0]) * (q[0] - c[0]) + (q[1] - c[1]) * (q[1] - c[1]) + (q[2] - c[2]) * (q[2] - c[2])) /
                                     (2 * sigmaR * sigmaR);
                    // Con el mapa de la IA, lo que no es piel (pelo, ojos, labios) apenas cuenta.
                    const float wgt = std::exp(-ds - dr) * (skinBox.empty() ? 1.0f : 0.05f + 0.95f * skinBox[size_t(yy) * size_t(bw) + size_t(xx)]);
                    for (int k = 0; k < 3; ++k)
                        sum[k] += q[k] * wgt;
                    wsum += wgt;
                }
            }
            float* out = at(x0 + x, y0 + y);
            float blurred[3];
            for (int k = 0; k < 3; ++k) {
                blurred[k] = sum[k] / wsum;
                out[k] = c[k] + (blurred[k] - c[k]) * m * amount;
            }
            // Brillos: lo que supera a su entorno se baja.
            const float excess = std::max(0.0f, luma(c) - wide[size_t(y) * size_t(bw) + size_t(x)] - 0.03f);
            if (excess > 0.0f && o.shine > 0.0)
                for (int k = 0; k < 3; ++k)
                    out[k] = std::max(0.0f, out[k] - excess * float(o.shine) * m * 0.9f);
        }
    }
}

} // namespace

std::shared_ptr<VideoFrame> retouchFaces(const VideoFrame& frame, const std::vector<OvalRegion>& regions, const RetouchOptions& options)
{
    if (frame.onGpu() || frame.width <= 0 || frame.height <= 0)
        return nullptr;
    std::vector<float> px;
    if (!frameToRgbaF(frame, px))
        return nullptr;
    for (const OvalRegion& r : regions)
        retouchOne(px, frame.width, frame.height, r, options);
    auto out = std::make_shared<VideoFrame>();
    out->format = PixelFormat::RGBA16F;
    out->width = frame.width;
    out->height = frame.height;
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
