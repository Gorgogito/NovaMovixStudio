#include "ai/Depth.h"

#include "ai/Onnx.h"

#include <algorithm>
#include <cmath>

namespace movix::ai {

namespace {

onnx::Model& depthModel()
{
    static onnx::Model& m = *new onnx::Model;
    return m;
}

int roundTo14(double v)
{
    return std::max(14, int(std::lround(v / 14.0)) * 14);
}

} // namespace

bool depthFrame(const std::string& modelPath, const uint8_t* rgba, int width, int height, DepthRange& range, std::vector<uint8_t>& depth,
                std::string* error)
{
    if (!rgba || width < 8 || height < 8) {
        if (error)
            *error = "El fotograma no sirve para estimar la profundidad.";
        return false;
    }
    onnx::Model& s = depthModel();
    if (!s.loaded() || s.path() != modelPath) {
        std::string why;
        if (!s.load(modelPath, true, &why)) {
            if (error)
                *error = "No se pudo cargar el modelo de profundidad: " + why;
            return false;
        }
    }
    // Lado corto de 364 (múltiplo de 14, como pide el modelo), el largo proporcional y como mucho 700.
    const double scale = 364.0 / std::min(width, height);
    const int w = std::min(700, roundTo14(width * scale)), h = std::min(700, roundTo14(height * scale));
    constexpr float mean[3] = {0.485f, 0.456f, 0.406f}, stdev[3] = {0.229f, 0.224f, 0.225f};
    std::vector<float> input(size_t(3) * size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y) {
        const double fy = std::clamp((y + 0.5) * height / h - 0.5, 0.0, double(height - 1));
        const int y0 = int(fy), y1 = std::min(y0 + 1, height - 1);
        const float wy = float(fy - y0);
        for (int x = 0; x < w; ++x) {
            const double fx = std::clamp((x + 0.5) * width / w - 0.5, 0.0, double(width - 1));
            const int x0 = int(fx), x1 = std::min(x0 + 1, width - 1);
            const float wx = float(fx - x0);
            for (int c = 0; c < 3; ++c) {
                auto px = [&](int xx, int yy) { return float(rgba[(size_t(yy) * size_t(width) + size_t(xx)) * 4 + size_t(c)]); };
                const float v = (px(x0, y0) * (1 - wx) + px(x1, y0) * wx) * (1 - wy) + (px(x0, y1) * (1 - wx) + px(x1, y1) * wx) * wy;
                input[size_t(c) * size_t(w) * size_t(h) + size_t(y) * size_t(w) + size_t(x)] = (v / 255.0f - mean[c]) / stdev[c];
            }
        }
    }
    try {
        std::vector<Ort::Value> inputs;
        inputs.push_back(onnx::tensor(input, {1, 3, h, w}));
        auto outputs = s.run({s.inputs().at(0)}, inputs, {s.outputs().at(0)});
        const auto shape = outputs[0].GetTensorTypeAndShapeInfo().GetShape();
        const int oh = int(shape[shape.size() - 2]), ow = int(shape.back());
        std::vector<float> out(outputs[0].GetTensorData<float>(), outputs[0].GetTensorData<float>() + size_t(ow) * size_t(oh));
        // Rango robusto (percentiles 2 y 98), suavizado entre fotogramas.
        std::vector<float> sorted = out;
        const size_t a = sorted.size() * 2 / 100, b = std::min(sorted.size() - 1, sorted.size() * 98 / 100);
        std::nth_element(sorted.begin(), sorted.begin() + std::ptrdiff_t(a), sorted.end());
        const float lo = sorted[a];
        std::nth_element(sorted.begin(), sorted.begin() + std::ptrdiff_t(b), sorted.end());
        const float hi = std::max(sorted[b], lo + 1e-3f);
        if (!range.valid) {
            range = {true, lo, hi};
        } else {
            range.lo = range.lo * 0.8f + lo * 0.2f;
            range.hi = range.hi * 0.8f + hi * 0.2f;
        }
        const float span = std::max(range.hi - range.lo, 1e-3f);
        for (float& v : out)
            v = std::clamp((v - range.lo) / span, 0.0f, 1.0f);
        resizePlane(out.data(), ow, oh, depth, width, height);
        return true;
    } catch (const std::exception& e) {
        if (error)
            *error = std::string("La estimación de profundidad falló: ") + e.what();
        return false;
    }
}

bool estimateDepth(const std::string& modelPath, const std::string& mediaPath, TimeUs from, TimeUs to, const std::string& output,
                   MatteResult& result, std::string* error, const ProgressFn& progress, const CancelFn& cancel, bool still)
{
    DepthRange range;
    return writeMatte(
        mediaPath, from, to, output,
        [&](const uint8_t* rgba, int w, int h, TimeUs, std::vector<uint8_t>& depth, std::string* err) {
            return depthFrame(modelPath, rgba, w, h, range, depth, err);
        },
        result, error, progress, cancel, still);
}

} // namespace movix::ai
