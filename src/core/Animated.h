#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace movix::core {

enum class Interpolation { Linear, Hold, Smooth, Bezier };

// Curva de un tramo Bézier, de (0, 0) a (1, 1) con dos tiradores: x es la fracción del tiempo
// (0..1) e y la del cambio de valor, que puede salirse de 0..1 (anticipación o rebote).
struct BezierEase {
    double x1 = 0.42, y1 = 0.0;
    double x2 = 0.58, y2 = 1.0;
    bool operator==(const BezierEase&) const = default;
};

inline constexpr double kBezierMinY = -1.0, kBezierMaxY = 2.0; // alcance de los tiradores en y

// La curva con los tiradores dentro de sus límites.
BezierEase clamped(BezierEase b);
// Fracción del cambio recorrida en la fracción `t` (0..1) de un tramo; `bezier` solo se usa con
// Interpolation::Bezier. Con Hold es 0.
double easeValue(Interpolation interp, const BezierEase& bezier, double t);
// Las dos mitades de una curva partida en el instante `t` (0..1), cada una de (0, 0) a (1, 1): juntas
// recorren el mismo camino.
std::pair<BezierEase, BezierEase> splitBezier(const BezierEase& bezier, double t);
// La curva recorrida al revés (clip invertido).
BezierEase mirrored(const BezierEase& bezier);

// Keyframe de una propiedad. `frame` es relativo al inicio del clip, así que los keyframes se
// mueven con él al desplazarlo por la línea de tiempo.
struct Keyframe {
    std::int64_t frame = 0;
    double value = 0.0;
    Interpolation interp = Interpolation::Linear; // cómo se llega al keyframe siguiente
    BezierEase bezier{};                          // la curva, si es Bézier
    bool operator==(const Keyframe&) const = default;
};

// Tras insertar `keys[i]`: si cae dentro de un tramo Bézier, el tramo se parte en dos curvas que
// juntas siguen el mismo camino. Sirve para cualquier lista de keyframes (valores, color, formas).
template <class Key>
void splitSegmentAt(std::vector<Key>& keys, std::size_t i)
{
    if (i == 0 || i + 1 >= keys.size() || keys[i - 1].interp != Interpolation::Bezier)
        return;
    const double t = double(keys[i].frame - keys[i - 1].frame) / double(keys[i + 1].frame - keys[i - 1].frame);
    const auto [before, after] = splitBezier(keys[i - 1].bezier, t);
    keys[i - 1].bezier = before;
    keys[i].interp = Interpolation::Bezier;
    keys[i].bezier = after;
}

// Valor animable: constante (`value`) o definido por keyframes ordenados.
struct Animated {
    double value = 0.0;
    std::vector<Keyframe> keys;

    Animated() = default;
    Animated(double v) : value(v) {} // NOLINT: conversión implícita deseada (Animated x = 1.0)

    bool isAnimated() const { return !keys.empty(); }
    // Valor en el fotograma `rel` (relativo al clip). Antes del primer keyframe y después del
    // último se mantiene su valor. Con una curva Bézier puede salirse de los valores de sus
    // extremos: quien tenga un intervalo válido debe acotarlo.
    double at(std::int64_t rel) const { return atTime(double(rel)); }
    // Lo mismo entre fotogramas (desenfoque de movimiento).
    double atTime(double rel) const;

    // Edición: crea o actualiza el keyframe de `rel`; quitarlo; consultar si existe.
    void setKey(std::int64_t rel, double v, Interpolation interp = Interpolation::Linear);
    // Crea un keyframe en `rel` sin deformar la curva Bézier en la que caiga (`interp` es la del
    // nuevo si no cae en una). Si ya existe, solo cambia su valor.
    void insertKey(std::int64_t rel, double v, Interpolation interp = Interpolation::Linear);
    bool removeKey(std::int64_t rel);
    const Keyframe* keyAt(std::int64_t rel) const;
    // Fija el valor en `rel`: si está animado actualiza/crea el keyframe; si no, el valor base.
    void set(std::int64_t rel, double v);

    bool operator==(const Animated&) const = default;
};

} // namespace movix::core
