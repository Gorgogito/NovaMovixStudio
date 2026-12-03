#include "ai/SkinParse.h"

#include "ai/Onnx.h"

#include <algorithm>
#include <cmath>

namespace movix::ai {

namespace {

onnx::Model& parsingModel()
{
    static onnx::Model& m = *new onnx::Model;
    return m;
}

constexpr int kSize = 512; // entrada del modelo
constexpr int kClasses = 19;

float smoothstep(float a, float b, float x)
{
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

bool skinMask(const std::string& modelPath, const uint8_t* rgba, int width, int height, const std::vector<core::FaceRegion>& regions,
              std::vector<uint8_t>& mask, std::string* error)
{
    mask.assign(size_t(std::max(width, 0)) * size_t(std::max(height, 0)), 0);
    if (!rgba || width < 8 || height < 8) {
        if (error)
            *error = "El fotograma no sirve para buscar la piel.";
        return false;
    }
    if (regions.empty())
        return true;
    onnx::Model& s = parsingModel();
    if (!s.loaded() || s.path() != modelPath) {
        std::string why;
        if (!s.load(modelPath, true, &why)) {
            if (error)
                *error = "No se pudo cargar el modelo de la piel: " + why;
            return false;
        }
    }
    constexpr float mean[3] = {0.485f, 0.456f, 0.406f}, stdev[3] = {0.229f, 0.224f, 0.225f};
    std::vector<float> input(size_t(3) * kSize * kSize);
    for (const core::FaceRegion& r : regions) {
        // Un cuadrado centrado en la cara y algo mayor que ella (el modelo se entrenó con la cabeza entera).
        const double cx = double(r.x) * width, cy = double(r.y) * height;
        const double side = std::max(double(r.width) * width, double(r.height) * height) * 1.35;
        if (side < 8)
            continue;
        const double left = cx - side / 2, top = cy - side / 2;
        for (int y = 0; y < kSize; ++y) {
            const double fy = std::clamp(top + (y + 0.5) * side / kSize - 0.5, 0.0, double(height - 1));
            const int y0 = int(fy), y1 = std::min(y0 + 1, height - 1);
            const float wy = float(fy - y0);
            for (int x = 0; x < kSize; ++x) {
                const double fx = std::clamp(left + (x + 0.5) * side / kSize - 0.5, 0.0, double(width - 1));
                const int x0 = int(fx), x1 = std::min(x0 + 1, width - 1);
                const float wx = float(fx - x0);
                for (int c = 0; c < 3; ++c) {
                    auto px = [&](int xx, int yy) { return float(rgba[(size_t(yy) * size_t(width) + size_t(xx)) * 4 + size_t(c)]); };
                    const float v = (px(x0, y0) * (1 - wx) + px(x1, y0) * wx) * (1 - wy) + (px(x0, y1) * (1 - wx) + px(x1, y1) * wx) * wy;
                    input[size_t(c) * kSize * kSize + size_t(y) * kSize + size_t(x)] = (v / 255.0f - mean[c]) / stdev[c];
                }
            }
        }
        try {
            std::vector<Ort::Value> inputs;
            inputs.push_back(onnx::tensor(input, {1, 3, kSize, kSize}));
            auto outputs = s.run({s.inputs().at(0)}, inputs, {s.outputs().at(0)});
            const auto shape = outputs[0].GetTensorTypeAndShapeInfo().GetShape();
            if (shape.size() != 4 || shape[1] != kClasses) {
                if (error)
                    *error = "El modelo de la piel devolvió un formato inesperado.";
                return false;
            }
            const int oh = int(shape[2]), ow = int(shape[3]);
            const float* logits = outputs[0].GetTensorData<float>();
            const size_t plane = size_t(oh) * size_t(ow);
            // Probabilidad de piel (piel, nariz y orejas) con softmax entre las 19 clases.
            std::vector<float> skin(plane);
            for (size_t i = 0; i < plane; ++i) {
                float peak = -1e30f;
                for (int c = 0; c < kClasses; ++c)
                    peak = std::max(peak, logits[size_t(c) * plane + i]);
                float sum = 0, own = 0;
                for (int c = 0; c < kClasses; ++c) {
                    const float e = std::exp(logits[size_t(c) * plane + i] - peak);
                    sum += e;
                    if (c == 1 || c == 7 || c == 8 || c == 10)
                        own += e;
                }
                skin[i] = own / sum;
            }
            // De vuelta al fotograma: solo los píxeles del cuadrado.
            const int x0 = std::max(0, int(std::floor(left))), x1 = std::min(width, int(std::ceil(left + side)));
            const int y0 = std::max(0, int(std::floor(top))), y1 = std::min(height, int(std::ceil(top + side)));
            for (int y = y0; y < y1; ++y) {
                const double fy = std::clamp((y + 0.5 - top) / side * oh - 0.5, 0.0, double(oh - 1));
                const int ya = int(fy), yb = std::min(ya + 1, oh - 1);
                const float wy = float(fy - ya);
                for (int x = x0; x < x1; ++x) {
                    const double fx = std::clamp((x + 0.5 - left) / side * ow - 0.5, 0.0, double(ow - 1));
                    const int xa = int(fx), xb = std::min(xa + 1, ow - 1);
                    const float wx = float(fx - xa);
                    const float p = (skin[size_t(ya) * size_t(ow) + size_t(xa)] * (1 - wx) + skin[size_t(ya) * size_t(ow) + size_t(xb)] * wx) * (1 - wy) +
                                    (skin[size_t(yb) * size_t(ow) + size_t(xa)] * (1 - wx) + skin[size_t(yb) * size_t(ow) + size_t(xb)] * wx) * wy;
                    uint8_t& out = mask[size_t(y) * size_t(width) + size_t(x)];
                    out = std::max(out, uint8_t(std::lround(smoothstep(0.15f, 0.85f, p) * 255.0f)));
                }
            }
        } catch (const std::exception& e) {
            if (error)
                *error = std::string("La búsqueda de la piel falló: ") + e.what();
            return false;
        }
    }
    return true;
}

void blendSkin(std::vector<uint8_t>& mask, const std::vector<uint8_t>& previous, float keep)
{
    if (mask.size() != previous.size())
        return;
    keep = std::clamp(keep, 0.0f, 1.0f);
    for (size_t i = 0; i < mask.size(); ++i)
        mask[i] = uint8_t(std::lround(mask[i] * (1.0f - keep) + previous[i] * keep));
}

bool analyzeSkin(const std::string& modelPath, const std::string& mediaPath, const core::FaceBlur& faces, TimeUs from, TimeUs to,
                 const std::string& output, MatteResult& result, std::string* error, const ProgressFn& progress, const CancelFn& cancel,
                 bool still)
{
    core::FaceBlur all = faces;
    all.excluded.clear();
    all.enabled = true;
    // Entre fotogramas parecidos se mezcla con el mapa anterior para que los bordes no parpadeen; si la cara
    // se movió mucho (o hay un corte) se parte de cero para no dejar rastro.
    std::vector<uint8_t> previous;
    std::vector<core::FaceRegion> before;
    return writeMatte(
        mediaPath, from, to, output,
        [&](const uint8_t* rgba, int w, int h, TimeUs pts, std::vector<uint8_t>& mask, std::string* err) {
            const std::vector<core::FaceRegion> regions = core::facesAt(all, still ? 0 : pts);
            if (!skinMask(modelPath, rgba, w, h, regions, mask, err))
                return false;
            bool steady = !previous.empty() && regions.size() == before.size();
            for (size_t i = 0; steady && i < regions.size(); ++i) {
                const double size = std::max<double>(regions[i].width, regions[i].height);
                steady = std::abs(regions[i].x - before[i].x) < size * 0.08 && std::abs(regions[i].y - before[i].y) < size * 0.08 &&
                         std::abs(regions[i].width - before[i].width) < size * 0.1;
            }
            if (steady)
                blendSkin(mask, previous, 0.45f);
            previous = mask;
            before = regions;
            return true;
        },
        result, error, progress, cancel, still);
}

} // namespace movix::ai
