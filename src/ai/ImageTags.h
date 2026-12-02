#pragma once

#include "ai/Speech.h"
#include "media/Time.h"
#include "media/VideoFrame.h"

#include <QString>

#include <string>
#include <vector>

// Etiquetas por el contenido de la imagen (playa, perro, coche…) con CLIP ViT-B/32: el codificador
// de imagen (ONNX) da un vector por fotograma y se compara con los vectores de unas 200 etiquetas
// calculados de antemano (tools/make_clip_labels.py, guardados en src/ai/clip).
namespace movix::ai {

struct ContentTag {
    QString name; // en español
    float probability = 0;
};

// Nombres de las etiquetas conocidas.
std::vector<QString> contentTagNames();

// Vector (normalizado) de CLIP de un fotograma.
bool clipImageEmbedding(const std::string& modelPath, const media::VideoFrame& frame, std::vector<float>& embedding,
                        std::string* error = nullptr);

// Las etiquetas más probables de un vector (como mucho `maxTags`, cada una con al menos `minProbability`
// entre todas las etiquetas), de mayor a menor.
std::vector<ContentTag> contentTagsOf(const std::vector<float>& embedding, int maxTags = 5, float minProbability = 0.12f);

// Etiquetas de un medio de imagen o de video: promedia el vector de hasta 6 fotogramas repartidos
// por el medio.
bool tagMedia(const std::string& modelPath, const std::string& mediaPath, std::vector<ContentTag>& tags,
              std::string* error = nullptr, const CancelFn& cancel = {});

} // namespace movix::ai
