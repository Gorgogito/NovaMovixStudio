#pragma once

#include <array>
#include <cmath>

// Homografías (matrices 3 × 3 por filas) para colocar una imagen sobre un cuadrilátero cualquiera.
namespace movix::core {

using Mat3 = std::array<double, 9>;

inline Mat3 multiply(const Mat3& a, const Mat3& b)
{
    Mat3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k)
                r[size_t(i * 3 + j)] += a[size_t(i * 3 + k)] * b[size_t(k * 3 + j)];
    return r;
}

// Homografía que lleva el cuadrado unidad (0,0) (1,0) (1,1) (0,1) a las cuatro esquinas dadas, en ese orden.
inline Mat3 squareToQuad(const std::array<double, 4>& x, const std::array<double, 4>& y)
{
    const double dx1 = x[1] - x[2], dx2 = x[3] - x[2], dx3 = x[0] - x[1] + x[2] - x[3];
    const double dy1 = y[1] - y[2], dy2 = y[3] - y[2], dy3 = y[0] - y[1] + y[2] - y[3];
    double g = 0, h = 0;
    const double den = dx1 * dy2 - dx2 * dy1;
    if ((std::abs(dx3) > 1e-12 || std::abs(dy3) > 1e-12) && std::abs(den) > 1e-12) {
        g = (dx3 * dy2 - dx2 * dy3) / den;
        h = (dx1 * dy3 - dx3 * dy1) / den;
    }
    return {x[1] - x[0] + g * x[1], x[3] - x[0] + h * x[3], x[0], y[1] - y[0] + g * y[1], y[3] - y[0] + h * y[3], y[0], g, h, 1.0};
}

// Imagen del punto (u, v); `w` es la coordenada homogénea (la posición es x / w, y / w).
inline void project(const Mat3& m, double u, double v, double& x, double& y, double& w)
{
    x = m[0] * u + m[1] * v + m[2];
    y = m[3] * u + m[4] * v + m[5];
    w = m[6] * u + m[7] * v + m[8];
}

// Inversa; false si es singular.
inline bool invert(const Mat3& m, Mat3& out)
{
    const double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5], g = m[6], h = m[7], i = m[8];
    const double A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
    const double det = a * A + b * B + c * C;
    if (std::abs(det) < 1e-18)
        return false;
    const double s = 1.0 / det;
    out = {A * s, -(b * i - c * h) * s, (b * f - c * e) * s, B * s, (a * i - c * g) * s, -(a * f - c * d) * s,
           C * s, -(a * h - b * g) * s, (a * e - b * d) * s};
    return true;
}

} // namespace movix::core
