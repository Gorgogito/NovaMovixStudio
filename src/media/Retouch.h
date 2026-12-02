#pragma once

#include "media/Pixelate.h"
#include "media/VideoFrame.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace movix::media {

struct RetouchOptions {
    double smooth = 0.6; // suavizado de la piel, 0..1
    double shine = 0.5;  // reducción de brillos, 0..1
    // Mapa de piel hecho con IA (0..255, `skinWidth` × `skinHeight`, el fotograma entero): lo que retoca
    // es lo que marca, no lo que tiene color de piel. Sin él se adivina por el color.
    const std::uint8_t* skin = nullptr;
    int skinWidth = 0, skinHeight = 0;
};

// Retoque de piel dentro de cada óvalo: suavizado que conserva los bordes (ojos, labios, pelo) y
// limitado a los tonos de piel, y reducción de los brillos. Fuera de los óvalos no cambia nada.
// Devuelve un fotograma RGBA16F con la señal del original; nullptr si está en la GPU.
std::shared_ptr<VideoFrame> retouchFaces(const VideoFrame& frame, const std::vector<OvalRegion>& regions,
                                         const RetouchOptions& options);

} // namespace movix::media
