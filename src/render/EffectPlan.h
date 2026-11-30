#pragma once

#include "core/ClipEffects.h"

#include <QSize>

#include <array>
#include <vector>

// Traduce la pila de efectos de una capa a pasadas de sombreador sobre texturas intermedias.
namespace movix::render {

enum class FxProgram { Filter, Color, Style, Distort }; // un sombreador por programa
inline constexpr int kFxProgramCount = 4;

// Operaciones de effect_filter.frag.
enum class FxFilter { Copy, Gaussian, Directional, Zoom, Spin, Sharpen, Bright, Glow, SoftFocus, TiltShift };

struct FxPass {
    FxProgram program = FxProgram::Color;
    int kind = 0;          // FxFilter en el programa de filtros; core::FxType en los demás
    int divide = 1;        // la salida mide la imagen de la capa dividida entre esto
    bool original = false; // lee además la imagen que entró al efecto (antes de su primera pasada)
    bool endsEffect = false; // última pasada de su efecto
    std::array<float, 4> p{};
    std::array<float, 4> c0{}, c1{}; // colores del efecto (RGB)
};

// Pasadas para aplicar `effects` en orden a una imagen de tamaño `size`. Cada una lee la salida de la
// anterior (la primera, la imagen de la capa). Las medidas de los efectos son relativas al alto,
// para que la vista previa y la exportación se vean igual. Los que no cambian nada no dan pasadas.
std::vector<FxPass> planEffects(const std::vector<core::FxState>& effects, QSize size);

} // namespace movix::render
