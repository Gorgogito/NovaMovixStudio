#include "ai/ImageTags.h"

#include "ai/Onnx.h"
#include "media/FrameConvert.h"
#include "media/VideoDecoder.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace movix::ai {

namespace {

constexpr int kSize = 224;
constexpr int kSamples = 6;
constexpr float kScale = 100.0f; // la temperatura de CLIP

struct Labels {
    int dim = 0;
    std::vector<QString> names;
    std::vector<float> vectors; // names.size() × dim, normalizados
    bool ok() const { return dim > 0 && !names.empty() && vectors.size() == names.size() * size_t(dim); }
};

const Labels& labels()
{
    static const Labels loaded = [] {
        Labels l;
        QFile json(QStringLiteral(":/movix/clip/labels.json")), bin(QStringLiteral(":/movix/clip/vectors.bin"));
        if (!json.open(QIODevice::ReadOnly) || !bin.open(QIODevice::ReadOnly))
            return l;
        const QJsonObject o = QJsonDocument::fromJson(json.readAll()).object();
        l.dim = o["dim"].toInt();
        for (const QJsonValue& v : o["labels"].toArray())
            l.names.push_back(v.toString());
        const QByteArray data = bin.readAll();
        l.vectors.resize(size_t(data.size()) / sizeof(float));
        std::memcpy(l.vectors.data(), data.constData(), l.vectors.size() * sizeof(float));
        return l;
    }();
    return loaded;
}

onnx::Model& visionModel()
{
    static onnx::Model& m = *new onnx::Model;
    return m;
}

} // namespace

std::vector<QString> contentTagNames()
{
    return labels().names;
}

bool clipImageEmbedding(const std::string& modelPath, const media::VideoFrame& frame, std::vector<float>& embedding, std::string* error)
{
    if (!labels().ok()) {
        if (error)
            *error = "Faltan los datos de las etiquetas.";
        return false;
    }
    // Lado corto a 224 y recorte central, como el preprocesado de CLIP.
    const double scale = double(kSize) / std::min(frame.width, frame.height);
    const int w = std::max(kSize, int(std::lround(frame.width * scale))), h = std::max(kSize, int(std::lround(frame.height * scale)));
    std::vector<uint8_t> rgba;
    if (!media::frameToRgba(frame, w, h, rgba)) {
        if (error)
            *error = "No se pudo convertir el fotograma.";
        return false;
    }
    const int offX = (w - kSize) / 2, offY = (h - kSize) / 2;
    constexpr float mean[3] = {0.48145466f, 0.4578275f, 0.40821073f}, stdev[3] = {0.26862954f, 0.26130258f, 0.27577711f};
    std::vector<float> input(size_t(3) * kSize * kSize);
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x) {
            const uint8_t* p = &rgba[(size_t(y + offY) * size_t(w) + size_t(x + offX)) * 4];
            for (int c = 0; c < 3; ++c)
                input[size_t(c) * kSize * kSize + size_t(y) * kSize + size_t(x)] = (float(p[c]) / 255.0f - mean[c]) / stdev[c];
        }
    onnx::Model& m = visionModel();
    if (!m.loaded() || m.path() != modelPath) {
        std::string why;
        if (!m.load(modelPath, true, &why)) {
            if (error)
                *error = "No se pudo cargar el modelo de etiquetas: " + why;
            return false;
        }
    }
    try {
        std::vector<Ort::Value> inputs;
        inputs.push_back(onnx::tensor(input, {1, 3, kSize, kSize}));
        auto outputs = m.run({m.inputs().at(0)}, inputs, {m.outputs().at(0)});
        const float* e = outputs[0].GetTensorData<float>();
        const size_t n = size_t(labels().dim);
        embedding.assign(e, e + n);
        double norm = 0;
        for (float v : embedding)
            norm += double(v) * v;
        norm = std::sqrt(std::max(norm, 1e-12));
        for (float& v : embedding)
            v = float(v / norm);
        return true;
    } catch (const std::exception& e) {
        if (error)
            *error = std::string("La clasificación de la imagen falló: ") + e.what();
        return false;
    }
}

std::vector<ContentTag> contentTagsOf(const std::vector<float>& embedding, int maxTags, float minProbability)
{
    std::vector<ContentTag> out;
    const Labels& l = labels();
    if (!l.ok() || embedding.size() != size_t(l.dim))
        return out;
    std::vector<float> logits(l.names.size());
    float best = -1e30f;
    for (size_t i = 0; i < l.names.size(); ++i) {
        float dot = 0;
        for (int k = 0; k < l.dim; ++k)
            dot += l.vectors[i * size_t(l.dim) + size_t(k)] * embedding[size_t(k)];
        logits[i] = kScale * dot;
        best = std::max(best, logits[i]);
    }
    double sum = 0;
    for (float& v : logits) {
        v = std::exp(v - best);
        sum += v;
    }
    std::vector<size_t> order(logits.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return logits[a] > logits[b]; });
    for (size_t i = 0; i < order.size() && int(out.size()) < maxTags; ++i) {
        const float p = float(logits[order[i]] / sum);
        if (p < minProbability)
            break;
        out.push_back({l.names[order[i]], p});
    }
    return out;
}

bool tagMedia(const std::string& modelPath, const std::string& mediaPath, std::vector<ContentTag>& tags, std::string* error,
              const CancelFn& cancel)
{
    tags.clear();
    media::VideoDecoder decoder;
    if (!decoder.open(mediaPath, {}, error))
        return false;
    const TimeUs duration = decoder.duration();
    std::vector<float> sum;
    int used = 0;
    for (int i = 0; i < kSamples; ++i) {
        if (cancel && cancel()) {
            if (error)
                *error = "cancelado";
            return false;
        }
        if (duration > 0) {
            decoder.seek(TimeUs(double(duration) * (i + 0.5) / kSamples));
        } else if (i > 0) {
            break; // imagen fija: un solo fotograma
        }
        const auto frame = decoder.decodeNext();
        if (!frame)
            continue;
        std::vector<float> e;
        if (!clipImageEmbedding(modelPath, *frame, e, error))
            return false;
        if (sum.empty())
            sum.assign(e.size(), 0.0f);
        for (size_t k = 0; k < e.size(); ++k)
            sum[k] += e[k];
        ++used;
    }
    if (used == 0) {
        if (error)
            *error = "No se pudo leer ningún fotograma del medio.";
        return false;
    }
    double norm = 0;
    for (float v : sum)
        norm += double(v) * v;
    norm = std::sqrt(std::max(norm, 1e-12));
    for (float& v : sum)
        v = float(v / norm);
    tags = contentTagsOf(sum);
    return true;
}

} // namespace movix::ai
