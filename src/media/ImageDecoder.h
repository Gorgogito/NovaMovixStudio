#pragma once

#include "media/Orientation.h"
#include "media/VideoFrame.h"

#include <memory>
#include <string>

namespace movix::media {

// Decodifica una imagen fija (PNG, JPEG, WebP, BMP, TIFF...) a RGBA conservando la transparencia.
// Sale como se ve: si la foto trae orientación EXIF (las de móvil), ya viene girada.
std::shared_ptr<VideoFrame> decodeImageRgba(const std::string& path, std::string* error = nullptr);
// La orientación EXIF de una foto (la identidad si no trae o no se puede leer).
Orientation imageOrientation(const std::string& path);

} // namespace movix::media
