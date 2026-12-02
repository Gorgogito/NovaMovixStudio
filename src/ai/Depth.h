#pragma once

#include "ai/Speech.h"
#include "ai/Vision.h"
#include "media/Time.h"

#include <cstdint>
#include <string>
#include <vector>

// Profundidad relativa de cada fotograma con Depth Anything V2 Small (ONNX, Apache-2.0). Sirve para
// reiluminar: más claro = más cerca.
namespace movix::ai {

// Escala de un video: el rango de la profundidad se suaviza de un fotograma al siguiente para que
// la imagen no parpadee.
struct DepthRange {
    bool valid = false;
    float lo = 0, hi = 1;
};

// Profundidad (0..255, `width` × `height`) de un fotograma RGBA.
bool depthFrame(const std::string& modelPath, const uint8_t* rgba, int width, int height, DepthRange& range,
                std::vector<uint8_t>& depth, std::string* error = nullptr);

// Mapa de profundidad de todo el tramo [from, to) del medio (to <= from: hasta el final), como video en
// escala de grises (H.264) al mismo ritmo que la fuente.
bool estimateDepth(const std::string& modelPath, const std::string& mediaPath, TimeUs from, TimeUs to, const std::string& output,
                   MatteResult& result, std::string* error = nullptr, const ProgressFn& progress = {}, const CancelFn& cancel = {}, bool still = false);

} // namespace movix::ai
