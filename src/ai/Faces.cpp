#include "ai/Faces.h"

#include "ai/Onnx.h"
#include "media/FrameConvert.h"
#include "media/ImageDecoder.h"
#include "media/VideoDecoder.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

namespace movix::ai {

namespace {

constexpr int kLongSide = 960;
constexpr float kWeak = 0.35f;            // detección dudosa
constexpr TimeUs kLostAfter = 500'000;    // sin verla este tiempo, la cara se da por perdida
constexpr float kOverlap = 0.25f;         // parte común para considerarla la misma

float overlap(const core::FaceKey& a, const DetectedFace& b)
{
    const float w = std::min(a.x + a.width / 2, b.x + b.width / 2) - std::max(a.x - a.width / 2, b.x - b.width / 2);
    const float h = std::min(a.y + a.height / 2, b.y + b.height / 2) - std::max(a.y - a.height / 2, b.y - b.height / 2);
    if (w <= 0 || h <= 0)
        return 0;
    const float common = w * h;
    return common / (a.width * a.height + b.width * b.height - common);
}

// Quita las detecciones repetidas de una misma cara (supresión de no máximos).
void suppress(std::vector<DetectedFace>& faces)
{
    std::sort(faces.begin(), faces.end(), [](const DetectedFace& a, const DetectedFace& b) { return a.score > b.score; });
    std::vector<DetectedFace> kept;
    for (const DetectedFace& f : faces)
        if (std::none_of(kept.begin(), kept.end(), [&](const DetectedFace& k) {
                return overlap({0, k.x, k.y, k.width, k.height}, f) > 0.3f;
            }))
            kept.push_back(f);
    faces = std::move(kept);
}

onnx::Model* model(const std::string& path, std::string* error)
{
    // No se destruyen: ONNX Runtime no debe cerrarse al salir del proceso.
    static std::map<std::string, std::unique_ptr<onnx::Model>>* cache = new std::map<std::string, std::unique_ptr<onnx::Model>>;
    auto& entry = (*cache)[path];
    if (!entry) {
        auto loaded = std::make_unique<onnx::Model>();
        // En la CPU: es diminuto y así no ocupa la tarjeta gráfica.
        if (!loaded->load(path, false, error))
            return nullptr;
        entry = std::move(loaded);
    }
    return entry.get();
}

} // namespace

bool detectFaces(const std::string& modelPath, const media::VideoFrame& frame, float threshold, std::vector<DetectedFace>& faces,
                 std::string* error)
{
    faces.clear();
    const double aspect = frame.displayAspect();
    const int longest = std::min(kLongSide, std::max(frame.width, frame.height));
    // Se deshace el aspecto de píxel: la cara se ve con sus proporciones.
    const int w = std::max(32, aspect >= 1 ? longest : int(std::lround(longest * aspect)));
    const int h = std::max(32, aspect >= 1 ? int(std::lround(longest / aspect)) : longest);
    std::vector<uint8_t> rgba;
    if (!media::frameToRgba(frame, w, h, rgba)) {
        if (error)
            *error = "No se pudo leer la imagen.";
        return false;
    }
    // El modelo pide múltiplos de 32: se rellena a la derecha y abajo.
    const int pw = (w + 31) / 32 * 32, ph = (h + 31) / 32 * 32;
    std::vector<float> input(size_t(3) * size_t(pw) * size_t(ph), 0.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t* p = rgba.data() + (size_t(y) * size_t(w) + size_t(x)) * 4;
            for (int c = 0; c < 3; ++c) // en orden azul, verde, rojo
                input[(size_t(c) * size_t(ph) + size_t(y)) * size_t(pw) + size_t(x)] = float(p[2 - c]);
        }
    onnx::Model* net = model(modelPath, error);
    if (!net)
        return false;
    try {
        std::vector<Ort::Value> inputs;
        inputs.push_back(onnx::tensor(input, {1, 3, ph, pw}));
        const std::vector<std::string> names{"cls_8", "cls_16", "cls_32", "obj_8", "obj_16", "obj_32", "bbox_8", "bbox_16", "bbox_32"};
        const auto outputs = net->run(net->inputs(), inputs, names);
        for (int level = 0; level < 3; ++level) {
            const int stride = 8 << level, cols = pw / stride, rows = ph / stride;
            const float* cls = outputs[size_t(level)].GetTensorData<float>();
            const float* obj = outputs[size_t(3 + level)].GetTensorData<float>();
            const float* box = outputs[size_t(6 + level)].GetTensorData<float>();
            if (outputs[size_t(level)].GetTensorTypeAndShapeInfo().GetElementCount() < size_t(cols) * size_t(rows))
                throw Ort::Exception("salida inesperada del modelo", ORT_FAIL);
            for (int r = 0; r < rows; ++r)
                for (int c = 0; c < cols; ++c) {
                    const size_t i = size_t(r) * size_t(cols) + size_t(c);
                    const float score = std::sqrt(std::clamp(cls[i], 0.0f, 1.0f) * std::clamp(obj[i], 0.0f, 1.0f));
                    if (score < threshold)
                        continue;
                    DetectedFace f;
                    f.x = (float(c) + box[i * 4]) * float(stride) / float(w);
                    f.y = (float(r) + box[i * 4 + 1]) * float(stride) / float(h);
                    f.width = std::exp(box[i * 4 + 2]) * float(stride) / float(w);
                    f.height = std::exp(box[i * 4 + 3]) * float(stride) / float(h);
                    f.score = score;
                    if (std::isfinite(f.x + f.y + f.width + f.height) && f.width > 0 && f.height > 0 && f.width < 2 && f.height < 2)
                        faces.push_back(f);
                }
        }
    } catch (const Ort::Exception& e) {
        if (error)
            *error = std::string("Falló el detector de caras: ") + e.what();
        return false;
    }
    suppress(faces);
    return true;
}

void FaceTracker::add(TimeUs time, const std::vector<DetectedFace>& faces)
{
    std::vector<bool> used(m_tracks.size(), false);
    std::vector<DetectedFace> ordered = faces;
    std::sort(ordered.begin(), ordered.end(), [](const DetectedFace& a, const DetectedFace& b) { return a.score > b.score; });
    for (const DetectedFace& f : ordered) {
        int best = -1;
        float bestValue = 0;
        for (size_t i = 0; i < m_tracks.size(); ++i) {
            const core::FaceKey& last = m_tracks[i].path.keys.back();
            if (used[i] || time - last.time > kLostAfter)
                continue;
            // Coinciden en buena parte o, si se movió deprisa, quedó cerca y con un tamaño parecido.
            const float common = overlap(last, f);
            const float distance = std::hypot((f.x - last.x) / std::max(last.width, 1e-4f), (f.y - last.y) / std::max(last.height, 1e-4f));
            const float size = f.width / std::max(last.width, 1e-4f);
            float value = common >= kOverlap ? 1.0f + common : 0.0f;
            if (value == 0.0f && distance < 1.0f && size > 0.6f && size < 1.7f)
                value = 1.0f - distance * 0.5f;
            if (value > bestValue) {
                bestValue = value;
                best = int(i);
            }
        }
        if (best < 0) {
            m_tracks.push_back({});
            used.push_back(false);
            best = int(m_tracks.size()) - 1;
        }
        used[size_t(best)] = true;
        m_tracks[size_t(best)].path.keys.push_back({time, f.x, f.y, f.width, f.height});
        m_tracks[size_t(best)].best = std::max(m_tracks[size_t(best)].best, f.score);
    }
}

std::vector<core::FaceTrack> FaceTracker::tracks() const
{
    std::vector<core::FaceTrack> out;
    for (const Track& t : m_tracks)
        if (t.best >= m_sure)
            out.push_back(t.path);
    return out;
}

bool analyzeFaces(const std::string& modelPath, const std::string& mediaPath, TimeUs from, TimeUs to, core::FaceData& out,
                  std::string* error, const ProgressFn& progress, const CancelFn& cancel)
{
    out = {};
    media::VideoDecoder decoder;
    if (!decoder.open(mediaPath, {}, error))
        return false;
    const bool whole = to <= from;
    if (whole)
        to = std::max(decoder.duration(), from);
    if (from > 0)
        decoder.seek(from);
    FaceTracker tracker;
    std::vector<DetectedFace> faces;
    int frames = 0;
    TimeUs last = from;
    auto look = [&](const media::VideoFrame& frame, TimeUs time) {
        if (frames > 0 && time <= last)
            return true;
        if (!detectFaces(modelPath, frame, kWeak, faces, error))
            return false;
        tracker.add(time, faces);
        last = time;
        if (++frames % 5 == 0) {
            if (cancel && cancel()) {
                if (error)
                    *error = "cancelado";
                return false;
            }
            if (progress && to > from)
                progress(std::clamp(double(time - from) / double(to - from), 0.0, 1.0));
        }
        return true;
    };
    // El fotograma que se muestra en `from` suele haber empezado antes: es el último anterior.
    decltype(decoder.decodeNext()) before{};
    while (auto frame = decoder.decodeNext()) {
        if (frame->pts < from) {
            before = std::move(frame);
            continue;
        }
        if (before && frame->pts > from && !look(*before, from))
            return false;
        before = {};
        if (!whole && frame->pts >= to)
            break;
        if (!look(*frame, frame->pts))
            return false;
    }
    if (before && !look(*before, from)) // `from` cae en el último fotograma
        return false;
    if (frames == 0) {
        if (error)
            *error = "El archivo no tiene imagen.";
        return false;
    }
    out.from = from;
    out.to = std::max(to, last);
    out.tracks = tracker.tracks();
    return true;
}

bool analyzeStillFaces(const std::string& modelPath, const std::string& imagePath, core::FaceData& out, std::string* error)
{
    out = {};
    // Con el mismo lector que usa el motor al dibujar la imagen.
    const auto frame = media::decodeImageRgba(imagePath, error);
    if (!frame)
        return false;
    std::vector<DetectedFace> faces;
    if (!detectFaces(modelPath, *frame, kWeak, faces, error))
        return false;
    FaceTracker tracker;
    tracker.add(0, faces);
    out.tracks = tracker.tracks();
    return true;
}

} // namespace movix::ai
