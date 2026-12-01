#pragma once

#include "ai/Speech.h"
#include "ai/VideoAi.h"
#include "media/Time.h"

#include <cstdint>
#include <string>
#include <vector>

// Borrar objetos: el hueco que deja el objeto se rellena con LaMa (ONNX, entrada fija de 512 × 512).
// Se rellena solo una ventana alrededor del objeto (a su resolución, reducida a 512) y el resto del
// fotograma no se toca.
namespace movix::ai {

// Rellena en el sitio la parte de un fotograma RGBA (`width` × `height`) donde `mask` (una por
// píxel, 0..255) pasa de 127. La máscara se ensancha un poco para cubrir bordes y sombras suaves.
// `window` (x, y, ancho, alto): la parte del fotograma que se procesa; si es nula, la que envuelve
// la máscara con contexto.
struct Window {
    int x = 0, y = 0, width = 0, height = 0;
    bool empty() const { return width <= 0 || height <= 0; }
};
bool inpaintFrame(const std::string& modelPath, uint8_t* rgba, int width, int height, const std::vector<uint8_t>& mask,
                  Window window = {}, std::string* error = nullptr);

// Ensancha una máscara binaria (valores 0 o 255) `radius` píxeles.
void dilateMask(std::vector<uint8_t>& mask, int width, int height, int radius);

// Ventana que envuelve a la máscara (0 = vacía) con contexto alrededor, dentro del fotograma.
Window windowAround(const std::vector<uint8_t>& mask, int width, int height);

// Borra de un tramo [from, to) de un video el objeto señalado en (x, y) (fracciones del fotograma)
// en el instante `at`: lo segmenta y sigue con SAM 2 (`segmenterFolder`) y rellena cada fotograma con
// LaMa (`inpaintModel`). El resultado es un video nuevo, sin audio, a la resolución de la fuente.
bool eraseObject(const std::string& inpaintModel, const std::string& segmenterFolder, const std::string& mediaPath, TimeUs from,
                 TimeUs to, TimeUs at, double x, double y, const std::string& output, VideoResult& result,
                 std::string* error = nullptr, const ProgressFn& progress = {}, const CancelFn& cancel = {});

// Igual, con la máscara ya hecha: un video en escala de grises (la luma, de 0 a 255) del mismo
// tramo y ritmo que la fuente.
bool eraseWithMask(const std::string& inpaintModel, const std::string& mediaPath, const std::string& maskVideo, TimeUs from,
                   TimeUs to, const std::string& output, VideoResult& result, std::string* error = nullptr,
                   const ProgressFn& progress = {}, const CancelFn& cancel = {});

} // namespace movix::ai
