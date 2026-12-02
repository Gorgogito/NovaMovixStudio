#pragma once

#include "media/Pixelate.h"
#include "media/VideoFrame.h"

#include <memory>
#include <vector>

namespace movix::media {

struct RetouchOptions {
    double smooth = 0.6; // suavizado de la piel, 0..1
    double shine = 0.5;  // reducción de brillos, 0..1
};

// Retoque de piel dentro de cada óvalo: suavizado que conserva los bordes (ojos, labios, pelo) y
// limitado a los tonos de piel, y reducción de los brillos. Fuera de los óvalos no cambia nada.
// Devuelve un fotograma RGBA16F con la señal del original; nullptr si está en la GPU.
std::shared_ptr<VideoFrame> retouchFaces(const VideoFrame& frame, const std::vector<OvalRegion>& regions,
                                         const RetouchOptions& options);

} // namespace movix::media
