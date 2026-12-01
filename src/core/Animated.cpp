#include "core/Animated.h"

#include <algorithm>
#include <cmath>

namespace movix::core {

namespace {

// Una coordenada de la cúbica de Bézier de extremos 0 y 1 y puntos de control a y b.
double cubic(double a, double b, double u)
{
    const double v = 1.0 - u;
    return 3.0 * v * v * u * a + 3.0 * v * u * u * b + u * u * u;
}

// Parámetro de la curva cuya x es `t`. Con x1 y x2 en 0..1, x(u) no decrece: bisección.
double parameterAt(const BezierEase& b, double t)
{
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 48; ++i) {
        const double mid = (lo + hi) / 2;
        (cubic(b.x1, b.x2, mid) < t ? lo : hi) = mid;
    }
    return (lo + hi) / 2;
}

} // namespace

BezierEase clamped(BezierEase b)
{
    auto limit = [](double v, double lo, double hi) { return std::isfinite(v) ? std::clamp(v, lo, hi) : lo; };
    b.x1 = limit(b.x1, 0.0, 1.0);
    b.x2 = limit(b.x2, 0.0, 1.0);
    b.y1 = limit(b.y1, kBezierMinY, kBezierMaxY);
    b.y2 = limit(b.y2, kBezierMinY, kBezierMaxY);
    return b;
}

double easeValue(Interpolation interp, const BezierEase& bezier, double t)
{
    switch (interp) {
    case Interpolation::Hold: return 0.0;
    case Interpolation::Smooth: return t * t * (3.0 - 2.0 * t); // suavizado al entrar y salir
    case Interpolation::Bezier:
        if (t <= 0.0 || t >= 1.0)
            return std::clamp(t, 0.0, 1.0);
        return cubic(bezier.y1, bezier.y2, parameterAt(bezier, t));
    case Interpolation::Linear: break;
    }
    return t;
}

std::pair<BezierEase, BezierEase> splitBezier(const BezierEase& b, double t)
{
    const double u = parameterAt(b, std::clamp(t, 0.0, 1.0));
    struct Point {
        double x, y;
    };
    auto mix = [u](Point a, Point c) { return Point{a.x + (c.x - a.x) * u, a.y + (c.y - a.y) * u}; };
    // De Casteljau.
    const Point p0{0, 0}, p1{b.x1, b.y1}, p2{b.x2, b.y2}, p3{1, 1};
    const Point q0 = mix(p0, p1), q1 = mix(p1, p2), q2 = mix(p2, p3);
    const Point r0 = mix(q0, q1), r1 = mix(q1, q2);
    const Point s = mix(r0, r1);
    // Cada mitad, llevada a su propio cuadro. Si no avanza en una coordenada (la curva pasa por el
    // valor de un extremo), no se puede representar: esa coordenada queda en proporción.
    auto unit = [](double v, double from, double to, double fallback) {
        return std::abs(to - from) < 1e-6 ? fallback : (v - from) / (to - from);
    };
    const BezierEase before{unit(q0.x, 0, s.x, 1.0 / 3), unit(q0.y, 0, s.y, 1.0 / 3), unit(r0.x, 0, s.x, 2.0 / 3),
                            unit(r0.y, 0, s.y, 2.0 / 3)};
    const BezierEase after{unit(r1.x, s.x, 1, 1.0 / 3), unit(r1.y, s.y, 1, 1.0 / 3), unit(q2.x, s.x, 1, 2.0 / 3),
                           unit(q2.y, s.y, 1, 2.0 / 3)};
    return {clamped(before), clamped(after)};
}

BezierEase mirrored(const BezierEase& b)
{
    return clamped({1.0 - b.x2, 1.0 - b.y2, 1.0 - b.x1, 1.0 - b.y1});
}

double Animated::atTime(double rel) const
{
    if (keys.empty())
        return value;
    if (rel <= double(keys.front().frame))
        return keys.front().value;
    if (rel >= double(keys.back().frame))
        return keys.back().value;
    // Primer keyframe posterior a `rel`.
    auto next = std::upper_bound(keys.begin(), keys.end(), rel, [](double f, const Keyframe& k) { return f < double(k.frame); });
    const Keyframe& b = *next;
    const Keyframe& a = *(next - 1);
    const double t = (rel - double(a.frame)) / double(b.frame - a.frame);
    return a.value + (b.value - a.value) * easeValue(a.interp, a.bezier, t);
}

void Animated::setKey(std::int64_t rel, double v, Interpolation interp)
{
    auto it = std::lower_bound(keys.begin(), keys.end(), rel, [](const Keyframe& k, std::int64_t f) { return k.frame < f; });
    if (it != keys.end() && it->frame == rel) {
        it->value = v;
        it->interp = interp;
        return;
    }
    keys.insert(it, Keyframe{rel, v, interp});
}

void Animated::insertKey(std::int64_t rel, double v, Interpolation interp)
{
    auto it = std::lower_bound(keys.begin(), keys.end(), rel, [](const Keyframe& k, std::int64_t f) { return k.frame < f; });
    if (it != keys.end() && it->frame == rel) {
        it->value = v;
        return;
    }
    it = keys.insert(it, Keyframe{rel, v, interp});
    splitSegmentAt(keys, std::size_t(it - keys.begin()));
}

bool Animated::removeKey(std::int64_t rel)
{
    auto it = std::find_if(keys.begin(), keys.end(), [&](const Keyframe& k) { return k.frame == rel; });
    if (it == keys.end())
        return false;
    // Al quitar el último keyframe, el valor constante pasa a ser el suyo (la propiedad no salta).
    if (keys.size() == 1)
        value = it->value;
    keys.erase(it);
    return true;
}

const Keyframe* Animated::keyAt(std::int64_t rel) const
{
    for (const Keyframe& k : keys)
        if (k.frame == rel)
            return &k;
    return nullptr;
}

void Animated::set(std::int64_t rel, double v)
{
    if (keys.empty()) {
        value = v;
        return;
    }
    insertKey(rel, v);
}

} // namespace movix::core
