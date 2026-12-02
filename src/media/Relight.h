#pragma once

#include "media/VideoFrame.h"

#include <array>
#include <cstdint>
#include <memory>

namespace movix::media {

struct RelightOptions {
    double azimuth = 315.0;   // grados: de dónde llega la luz (0 = derecha, 90 = arriba, 180 = izquierda)
    double elevation = 45.0;  // grados sobre el plano de la imagen (90 = de frente a la cámara)
    double intensity = 0.6;   // -1..1: lo que mira a la luz se aclara y lo opuesto se oscurece (negativo, al revés)
    double relief = 0.5;      // 0..1: cuánto relieve se da a la profundidad
    std::array<float, 3> color = {1.0f, 1.0f, 1.0f}; // color de la luz (0..1)
};

// Reilumina un fotograma con un mapa de profundidad (8 bits, `depthWidth` × `depthHeight`, más claro =
// más cerca): saca las normales de la profundidad y aplica una luz direccional de forma que lo plano
// y de frente no cambia. Devuelve un fotograma RGBA16F con la señal del original; nullptr si el
// fotograma está en la GPU o no es válido.
std::shared_ptr<VideoFrame> relight(const VideoFrame& frame, const uint8_t* depth, int depthWidth, int depthHeight,
                                    const RelightOptions& options);

} // namespace movix::media
