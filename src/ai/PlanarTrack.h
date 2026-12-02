#pragma once

#include "ai/Speech.h"
#include "media/Time.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

// Seguimiento planar: sigue un plano (una pantalla, un cartel, una pared) por los fotogramas de un
// medio y devuelve dónde están sus cuatro esquinas en cada uno, aunque se desplace, gire, cambie de
// tamaño o se incline con la perspectiva.
namespace movix::ai {

// Cuatro esquinas en fracciones del fotograma (x, y entre 0 y 1; y hacia abajo), en orden:
// arriba a la izquierda, arriba a la derecha, abajo a la derecha, abajo a la izquierda.
struct PlaneQuad {
    std::array<double, 4> x{}, y{};
};

struct PlaneKey {
    TimeUs time = 0;     // instante del medio
    PlaneQuad quad;
    float confidence = 1.0f; // correlación del plano con el del primer fotograma (0..1)
};

// Imagen en grises, de 0 a 255.
struct GrayImage {
    int w = 0, h = 0;
    std::vector<float> v;
};

// Seguidor de un plano sobre imágenes ya reducidas. Alinea la apariencia del plano en el primer
// fotograma con cada fotograma siguiente (Lucas–Kanade con una homografía de ocho parámetros, de
// mayor a menor resolución y tolerante a cambios de brillo). No adapta la plantilla: un plano que
// gira mucho o se tapa se pierde.
class PlaneTracker {
public:
    // `first`: primer fotograma; `start`: esquinas del plano en él.
    PlaneTracker(const GrayImage& first, const PlaneQuad& start);
    ~PlaneTracker();
    PlaneTracker(const PlaneTracker&) = delete;
    PlaneTracker& operator=(const PlaneTracker&) = delete;

    // Esquinas del plano en `frame` (de las mismas dimensiones que el primero); `confidence` (si no es
    // nulo) recibe cuánto se parece a la plantilla.
    PlaneQuad update(const GrayImage& frame, float* confidence = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

// Sigue el plano de `start` (esquinas en el primer fotograma del tramo) desde `from` hasta `to`
// (instantes del medio; to = 0: hasta el final). Devuelve una clave por fotograma.
bool trackPlane(const std::string& mediaPath, TimeUs from, TimeUs to, const PlaneQuad& start, std::vector<PlaneKey>& out,
                std::string* error = nullptr, const ProgressFn& progress = {}, const CancelFn& cancel = {});

} // namespace movix::ai
