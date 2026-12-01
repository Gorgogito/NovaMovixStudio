#pragma once

#include "media/VideoFrame.h"

#include <cstdint>

struct AVStream;

// Orientación de un video: los móviles guardan la imagen tal como la capta el sensor y anotan en el
// archivo cómo girarla (o reflejarla) para verla.
namespace movix::media {

// De la imagen guardada a la que se ve: x' = a·x + c·y, y' = b·x + d·y, con un giro de 0, 90, 180 o
// 270 grados, con o sin reflejo.
struct Orientation {
    int a = 1, b = 0, c = 0, d = 1;
    bool identity() const { return a == 1 && d == 1; }
    bool swapsAxes() const { return a == 0; } // el ancho pasa a ser el alto
    bool operator==(const Orientation&) const = default;
};

// A partir de la matriz de presentación de FFmpeg (3×3 en coma fija); la identidad si no es un giro
// recto.
Orientation orientationFromMatrix(const std::int32_t matrix[9]);
// La anotada en el flujo de video.
Orientation orientationOf(const AVStream* stream);
// Coloca el fotograma (en memoria) como se ve.
void applyOrientation(VideoFrame& frame, const Orientation& orientation);

} // namespace movix::media
