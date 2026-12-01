#pragma once

#include "media/VideoFrame.h"

#include <memory>
#include <vector>

namespace movix::media {

// Zona ovalada de una imagen: centro y tamaño en fracciones de su ancho y alto.
struct OvalRegion {
    float x = 0.5f, y = 0.5f, width = 0.1f, height = 0.1f;
};

// Copia del fotograma (en memoria: NV12, P016, RGBA o RGBA16F) con cada zona convertida en un
// mosaico de `blocks` cuadros a lo largo de su lado mayor. nullptr si el fotograma está en la GPU.
std::shared_ptr<VideoFrame> pixelate(const VideoFrame& frame, const std::vector<OvalRegion>& regions, int blocks);

} // namespace movix::media
