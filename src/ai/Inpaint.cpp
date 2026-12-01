#include "ai/Inpaint.h"

#include "ai/Onnx.h"
#include "ai/Vision.h"
#include "core/Edits.h"
#include "media/Encoder.h"
#include "media/FrameConvert.h"
#include "media/VideoDecoder.h"

#include <QDir>
#include <QFile>

#include <algorithm>
#include <cmath>

namespace movix::ai {

namespace {

constexpr int kSide = 512;      // lado fijo de LaMa
constexpr int kSmooth = 8;      // fotogramas a cada lado que comparten ventana (menos temblor)

onnx::Model& lama()
{
    static onnx::Model& m = *new onnx::Model; // sin destruir al salir (ver onnx::env)
    return m;
}

uint8_t clampByte(float v)
{
    return uint8_t(std::clamp(std::lround(v), 0L, 255L));
}

// Remuestreo bilineal de `channels` bytes por píxel.
void resizeBytes(const uint8_t* src, int sw, int sh, uint8_t* dst, int dw, int dh, int channels)
{
    const float fx = float(sw) / float(dw), fy = float(sh) / float(dh);
    for (int y = 0; y < dh; ++y) {
        const float sy = std::clamp((float(y) + 0.5f) * fy - 0.5f, 0.0f, float(sh - 1));
        const int y0 = int(sy), y1 = std::min(sh - 1, y0 + 1);
        const float ty = sy - float(y0);
        for (int x = 0; x < dw; ++x) {
            const float sx = std::clamp((float(x) + 0.5f) * fx - 0.5f, 0.0f, float(sw - 1));
            const int x0 = int(sx), x1 = std::min(sw - 1, x0 + 1);
            const float tx = sx - float(x0);
            for (int c = 0; c < channels; ++c) {
                const float a = src[(size_t(y0) * size_t(sw) + size_t(x0)) * size_t(channels) + size_t(c)];
                const float b = src[(size_t(y0) * size_t(sw) + size_t(x1)) * size_t(channels) + size_t(c)];
                const float d = src[(size_t(y1) * size_t(sw) + size_t(x0)) * size_t(channels) + size_t(c)];
                const float e = src[(size_t(y1) * size_t(sw) + size_t(x1)) * size_t(channels) + size_t(c)];
                const float top = a + (b - a) * tx, bottom = d + (e - d) * tx;
                dst[(size_t(y) * size_t(dw) + size_t(x)) * size_t(channels) + size_t(c)] = clampByte(top + (bottom - top) * ty);
            }
        }
    }
}

// Caja de la máscara (mask > 127): false si está vacía.
bool maskBox(const std::vector<uint8_t>& mask, int w, int h, int& x0, int& y0, int& x1, int& y1)
{
    x0 = w;
    y0 = h;
    x1 = y1 = -1;
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = mask.data() + size_t(y) * size_t(w);
        for (int x = 0; x < w; ++x)
            if (row[x] > 127) {
                x0 = std::min(x0, x);
                x1 = std::max(x1, x);
                y0 = std::min(y0, y);
                y1 = std::max(y1, y);
            }
    }
    return x1 >= 0;
}

// Ventana cuadrada (o la mayor que cabe) que envuelve la caja con contexto, dentro del fotograma.
Window windowForBox(int x0, int y0, int x1, int y1, int w, int h)
{
    const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
    const int want = std::max({int(std::lround(std::max(bw, bh) * 2.0)) + 32, 192});
    int ww = std::min(want, w), wh = std::min(want, h);
    // Si el objeto no cabe en la ventana cuadrada, se estira (LaMa tolera cierta deformación).
    ww = std::max(ww, std::min(w, bw + bw / 2 + 8));
    wh = std::max(wh, std::min(h, bh + bh / 2 + 8));
    Window out;
    out.width = ww;
    out.height = wh;
    out.x = std::clamp((x0 + x1) / 2 - ww / 2, 0, w - ww);
    out.y = std::clamp((y0 + y1) / 2 - wh / 2, 0, h - wh);
    return out;
}

Window mergedWindow(const Window& a, const Window& b, int w, int h)
{
    const int x0 = std::min(a.x, b.x), y0 = std::min(a.y, b.y);
    const int x1 = std::max(a.x + a.width, b.x + b.width), y1 = std::max(a.y + a.height, b.y + b.height);
    Window out;
    out.x = std::clamp(x0, 0, w - 1);
    out.y = std::clamp(y0, 0, h - 1);
    out.width = std::min(x1, w) - out.x;
    out.height = std::min(y1, h) - out.y;
    return out;
}

} // namespace

void dilateMask(std::vector<uint8_t>& mask, int w, int h, int radius)
{
    if (radius <= 0 || mask.size() < size_t(w) * size_t(h))
        return;
    std::vector<int> sums(size_t(std::max(w, h)) + 1);
    std::vector<uint8_t> tmp(mask.size());
    // Horizontal.
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = mask.data() + size_t(y) * size_t(w);
        sums[0] = 0;
        for (int x = 0; x < w; ++x)
            sums[size_t(x) + 1] = sums[size_t(x)] + (row[x] > 127 ? 1 : 0);
        for (int x = 0; x < w; ++x) {
            const int a = std::max(0, x - radius), b = std::min(w, x + radius + 1);
            tmp[size_t(y) * size_t(w) + size_t(x)] = sums[size_t(b)] - sums[size_t(a)] > 0 ? 255 : 0;
        }
    }
    // Vertical.
    for (int x = 0; x < w; ++x) {
        sums[0] = 0;
        for (int y = 0; y < h; ++y)
            sums[size_t(y) + 1] = sums[size_t(y)] + (tmp[size_t(y) * size_t(w) + size_t(x)] > 127 ? 1 : 0);
        for (int y = 0; y < h; ++y) {
            const int a = std::max(0, y - radius), b = std::min(h, y + radius + 1);
            mask[size_t(y) * size_t(w) + size_t(x)] = sums[size_t(b)] - sums[size_t(a)] > 0 ? 255 : 0;
        }
    }
}

Window windowAround(const std::vector<uint8_t>& mask, int width, int height)
{
    int x0, y0, x1, y1;
    if (mask.size() < size_t(width) * size_t(height) || !maskBox(mask, width, height, x0, y0, x1, y1))
        return {};
    return windowForBox(x0, y0, x1, y1, width, height);
}

bool inpaintFrame(const std::string& modelPath, uint8_t* rgba, int width, int height, const std::vector<uint8_t>& maskIn, Window window,
                  std::string* error)
{
    auto fail = [&](const std::string& message) {
        if (error)
            *error = message;
        return false;
    };
    if (width < 8 || height < 8 || maskIn.size() < size_t(width) * size_t(height))
        return fail("El fotograma no es válido.");
    std::vector<uint8_t> mask = maskIn;
    dilateMask(mask, width, height, std::max(3, std::min(width, height) / 90));
    if (window.empty())
        window = windowAround(mask, width, height);
    if (window.empty())
        return true; // nada que borrar
    window.x = std::clamp(window.x, 0, width - 1);
    window.y = std::clamp(window.y, 0, height - 1);
    window.width = std::clamp(window.width, 1, width - window.x);
    window.height = std::clamp(window.height, 1, height - window.y);

    onnx::Model& m = lama();
    std::string why;
    if (!m.load(modelPath, true, &why))
        return fail("No se pudo cargar el modelo de relleno: " + why);

    // La ventana a 512 × 512, con el hueco en negro.
    const int ww = window.width, wh = window.height;
    std::vector<uint8_t> crop(size_t(ww) * size_t(wh) * 4), cropMask(size_t(ww) * size_t(wh));
    for (int y = 0; y < wh; ++y) {
        std::copy_n(rgba + (size_t(window.y + y) * size_t(width) + size_t(window.x)) * 4, size_t(ww) * 4, crop.begin() + std::ptrdiff_t(y) * ww * 4);
        std::copy_n(mask.begin() + std::ptrdiff_t(size_t(window.y + y) * size_t(width) + size_t(window.x)), ww,
                    cropMask.begin() + std::ptrdiff_t(y) * ww);
    }
    std::vector<uint8_t> small(size_t(kSide) * kSide * 4), smallMask(size_t(kSide) * kSide);
    resizeBytes(crop.data(), ww, wh, small.data(), kSide, kSide, 4);
    resizeBytes(cropMask.data(), ww, wh, smallMask.data(), kSide, kSide, 1);
    const size_t plane = size_t(kSide) * kSide;
    std::vector<float> image(plane * 3), hole(plane);
    for (size_t i = 0; i < plane; ++i) {
        const bool masked = smallMask[i] > 127;
        hole[i] = masked ? 1.0f : 0.0f;
        for (size_t c = 0; c < 3; ++c)
            image[c * plane + i] = masked ? 0.0f : small[i * 4 + c] / 255.0f;
    }
    std::vector<uint8_t> filled(plane * 4);
    try {
        std::vector<Ort::Value> inputs;
        std::vector<std::string> names;
        size_t k = 0;
        for (const std::string& name : m.inputs()) {
            names.push_back(name);
            const bool isMask = name.find("mask") != std::string::npos || (k == 1 && name.find("image") == std::string::npos);
            ++k;
            if (isMask)
                inputs.push_back(onnx::tensor(hole, {1, 1, kSide, kSide}));
            else
                inputs.push_back(onnx::tensor(image, {1, 3, kSide, kSide}));
        }
        auto outputs = m.run(names, inputs, {m.outputs().at(0)});
        const float* o = outputs[0].GetTensorData<float>();
        float peak = 0.0f;
        for (size_t i = 0; i < plane * 3; ++i)
            peak = std::max(peak, o[i]);
        const float scale = peak > 2.0f ? 1.0f : 255.0f; // según el modelo, 0..255 o 0..1
        for (size_t i = 0; i < plane; ++i) {
            for (size_t c = 0; c < 3; ++c)
                filled[i * 4 + c] = clampByte(o[c * plane + i] * scale);
            filled[i * 4 + 3] = 255;
        }
    } catch (const std::exception& e) {
        return fail(std::string("El relleno falló: ") + e.what());
    }

    // De vuelta al tamaño de la ventana y mezclado solo dentro del hueco, con el borde suavizado.
    std::vector<uint8_t> back(size_t(ww) * size_t(wh) * 4);
    resizeBytes(filled.data(), kSide, kSide, back.data(), ww, wh, 4);
    std::vector<uint8_t> soft = cropMask;
    {
        // Desenfoque de caja de 3 píxeles para que no se note el borde.
        std::vector<uint8_t> blurred(soft.size());
        for (int y = 0; y < wh; ++y)
            for (int x = 0; x < ww; ++x) {
                int sum = 0, n = 0;
                for (int dy = -2; dy <= 2; ++dy)
                    for (int dx = -2; dx <= 2; ++dx) {
                        const int xx = std::clamp(x + dx, 0, ww - 1), yy = std::clamp(y + dy, 0, wh - 1);
                        sum += soft[size_t(yy) * size_t(ww) + size_t(xx)];
                        ++n;
                    }
                blurred[size_t(y) * size_t(ww) + size_t(x)] = uint8_t(sum / n);
            }
        soft = std::move(blurred);
    }
    for (int y = 0; y < wh; ++y)
        for (int x = 0; x < ww; ++x) {
            const float a = soft[size_t(y) * size_t(ww) + size_t(x)] / 255.0f;
            if (a <= 0.0f)
                continue;
            uint8_t* dst = rgba + (size_t(window.y + y) * size_t(width) + size_t(window.x + x)) * 4;
            const uint8_t* src = back.data() + (size_t(y) * size_t(ww) + size_t(x)) * 4;
            for (int c = 0; c < 3; ++c)
                dst[c] = clampByte(float(dst[c]) * (1.0f - a) + float(src[c]) * a);
        }
    return true;
}

bool eraseWithMask(const std::string& inpaintModel, const std::string& mediaPath, const std::string& maskVideo, TimeUs from, TimeUs to,
                   const std::string& output, VideoResult& result, std::string* error, const ProgressFn& progress,
                   const CancelFn& cancel)
{
    result = VideoResult{};
    auto canceled = [&] {
        if (cancel && cancel()) {
            if (error)
                *error = "cancelado";
            return true;
        }
        return false;
    };
    // 1) La caja de cada fotograma (ensanchada), para que ventanas vecinas compartan la misma.
    std::vector<Window> boxes;
    int w = 0, h = 0;
    {
        media::VideoDecoder masks;
        if (!masks.open(maskVideo, {}, error))
            return false;
        std::vector<uint8_t> rgba, gray;
        while (auto f = masks.decodeNext()) {
            if (canceled())
                return false;
            if (w == 0) {
                w = f->width & ~1;
                h = f->height & ~1;
            }
            if (!media::frameToRgba(*f, w, h, rgba)) {
                if (error)
                    *error = "No se pudo leer la máscara.";
                return false;
            }
            gray.resize(size_t(w) * size_t(h));
            for (size_t i = 0; i < gray.size(); ++i)
                gray[i] = rgba[i * 4];
            dilateMask(gray, w, h, std::max(3, std::min(w, h) / 90));
            boxes.push_back(windowAround(gray, w, h));
            if (progress)
                progress(0.05);
        }
    }
    if (boxes.empty() || w < 8 || h < 8) {
        if (error)
            *error = "La máscara no tiene fotogramas.";
        return false;
    }
    // Cada fotograma usa la unión de las ventanas cercanas: el relleno cambia menos de uno a otro.
    std::vector<Window> windows(boxes.size());
    for (size_t i = 0; i < boxes.size(); ++i) {
        Window u;
        for (size_t k = (i >= size_t(kSmooth) ? i - size_t(kSmooth) : 0); k < std::min(boxes.size(), i + size_t(kSmooth) + 1); ++k) {
            if (boxes[k].empty())
                continue;
            u = u.empty() ? boxes[k] : mergedWindow(u, boxes[k], w, h);
        }
        windows[i] = u;
    }

    // 2) Fuente y máscara en paralelo; se rellena y se escribe.
    media::VideoDecoder source, masks;
    if (!source.open(mediaPath, {}, error) || !masks.open(maskVideo, {}, error))
        return false;
    if (to <= from)
        to = source.duration();
    if (from > 0)
        source.seek(from);
    const core::Rational rate = core::edit::guessFrameRate(source.frameRate() > 0 ? source.frameRate() : 30.0);
    media::Encoder encoder;
    media::EncoderSettings settings;
    settings.path = output;
    settings.hasAudio = false;
    settings.video.codec = "libx264";
    settings.video.width = w;
    settings.video.height = h;
    settings.video.fpsNum = int(rate.num);
    settings.video.fpsDen = int(rate.den);
    settings.video.quality = 14;
    settings.video.preset = "medium";
    if (!encoder.open(settings, error))
        return false;
    std::vector<uint8_t> rgba, maskRgba, gray;
    size_t index = 0;
    const TimeUs span = std::max<TimeUs>(1, to - from);
    while (auto frame = source.decodeNext()) {
        if (frame->pts >= to)
            break;
        if (canceled()) {
            encoder.abort();
            return false;
        }
        const auto maskFrame = masks.decodeNext();
        if (!media::frameToRgba(*frame, w, h, rgba)) {
            encoder.abort();
            if (error)
                *error = "No se pudo convertir el fotograma.";
            return false;
        }
        if (maskFrame && index < windows.size() && !windows[index].empty() && media::frameToRgba(*maskFrame, w, h, maskRgba)) {
            gray.resize(size_t(w) * size_t(h));
            for (size_t i = 0; i < gray.size(); ++i)
                gray[i] = maskRgba[i * 4];
            if (!inpaintFrame(inpaintModel, rgba.data(), w, h, gray, windows[index], error)) {
                encoder.abort();
                return false;
            }
        }
        if (!encoder.writeVideo(rgba.data(), w * 4)) {
            if (error)
                *error = encoder.lastError();
            encoder.abort();
            return false;
        }
        ++result.frames;
        ++index;
        if (progress)
            progress(std::clamp(0.05 + 0.95 * double(frame->pts - from) / double(span), 0.0, 1.0));
    }
    if (result.frames == 0) {
        encoder.abort();
        if (error)
            *error = "El tramo no tiene fotogramas de video.";
        return false;
    }
    if (!encoder.finish(error))
        return false;
    result.output = output;
    result.width = w;
    result.height = h;
    result.fps = rate.value();
    return true;
}

bool eraseObject(const std::string& inpaintModel, const std::string& segmenterFolder, const std::string& mediaPath, TimeUs from,
                 TimeUs to, TimeUs at, double x, double y, const std::string& output, VideoResult& result, std::string* error,
                 const ProgressFn& progress, const CancelFn& cancel)
{
    // La máscara del objeto, a un archivo temporal junto a la salida.
    const std::string maskPath = output + ".mascara.mp4";
    MatteResult matte;
    if (!segmentObject(segmenterFolder, mediaPath, from, to, at, x, y, maskPath, matte, error,
                       [&](double p) { if (progress) progress(0.3 * p); }, cancel))
        return false;
    // La máscara empieza en el primer fotograma que se decodificó (`matte.start`); la fuente, igual.
    const bool ok = eraseWithMask(inpaintModel, mediaPath, maskPath, from, to, output, result, error,
                                  [&](double p) { if (progress) progress(0.3 + 0.7 * p); }, cancel);
    QFile::remove(QString::fromStdString(maskPath));
    return ok;
}

} // namespace movix::ai
