#pragma once

#include "color/ColorMath.h"
#include "core/Effects.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// Corrección de color automática: a partir de píxeles de la señal del clip (0..1, sin corregir)
// calcula los valores de la corrección básica (exposición, balance de blancos, puntos negro y blanco,
// intensidad), comprobándolos con la misma matemática que aplica la GPU.
namespace movix::color {

// RGBA de 8 bits → muestras (como mucho `maxSamples`, repartidas por igual).
std::vector<Rgb> samplesFromRgba(const std::vector<std::uint8_t>& rgba, std::size_t maxSamples = 3000);

// Corrige exposición, color y contraste de un clip: pone el balance de blancos por «mundo gris»
// en los tonos medios, lleva la mediana de luminancia hacia un valor medio y estira el negro y el
// blanco si la imagen no los usa. Conserva de `base` lo demás (ruedas, curvas, HSL, LUT).
core::ColorGrade autoGrade(const std::vector<Rgb>& pixels, const core::ColorGrade& base = {});

// Visión nocturna: como autoGrade, pero para tomas oscuras: levanta las sombras, contiene las luces
// (faroles, pantallas) y lleva la mediana de luminancia a un valor visible. Conserva de `base` lo demás.
core::ColorGrade nightGrade(const std::vector<Rgb>& pixels, const core::ColorGrade& base = {});

// Reducción de ruido de la imagen (0..1) que conviene tras `nightGrade`: cuanto más se aclara, más ruido sale.
double nightDenoise(const core::ColorGrade& grade);

// Acerca el aspecto de `source` al de `reference`: iguala luminancia media, balance de color,
// contraste y saturación medios con la corrección básica. Conserva de `base` lo demás.
core::ColorGrade matchGrade(const std::vector<Rgb>& source, const std::vector<Rgb>& reference, const core::ColorGrade& base = {});

} // namespace movix::color
