#include "render/EffectPlan.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace movix::render {

namespace {

constexpr int kMaxDivide = 16;
constexpr float kGaussianTaps = 24.0f; // radio máximo, en píxeles de la textura reducida
constexpr double kLineTaps = 64.0;     // longitud máxima de un barrido, en los mismos píxeles

FxPass filterPass(FxFilter kind, int divide, std::array<float, 4> p = {})
{
    FxPass pass;
    pass.program = FxProgram::Filter;
    pass.kind = int(kind);
    pass.divide = divide;
    pass.p = p;
    return pass;
}

// Reduce a la mitad las veces que haga falta para que `length` píxeles quepan en `limit`.
int reduce(std::vector<FxPass>& out, double length, double limit, int divide = 1)
{
    while (length / divide > limit && divide < kMaxDivide) {
        divide *= 2;
        out.push_back(filterPass(FxFilter::Copy, divide));
    }
    return divide;
}

// Desenfoque gaussiano de `radius` píxeles de la imagen completa, partiendo de una reducción `divide`.
int gaussian(std::vector<FxPass>& out, double radius, int divide = 1)
{
    divide = reduce(out, radius, kGaussianTaps, divide);
    const float r = float(std::min<double>(radius / divide, kGaussianTaps));
    const float sigma = std::max(0.5f, r / 2.5f);
    const float taps = std::ceil(r);
    out.push_back(filterPass(FxFilter::Gaussian, divide, {1.0f, 0.0f, taps, sigma}));
    out.push_back(filterPass(FxFilter::Gaussian, divide, {0.0f, 1.0f, taps, sigma}));
    return divide;
}

std::array<float, 4> rgbOf(double argb)
{
    const auto v = std::uint32_t(argb);
    return {float((v >> 16) & 0xFF) / 255.0f, float((v >> 8) & 0xFF) / 255.0f, float(v & 0xFF) / 255.0f, 1.0f};
}

} // namespace

std::vector<FxPass> planEffects(const std::vector<core::FxState>& effects, QSize size)
{
    using core::FxType;
    std::vector<FxPass> out;
    const double w = std::max(1, size.width()), h = std::max(1, size.height());
    const double halfDiagonal = 0.5 * std::hypot(w, h);

    for (const core::FxState& e : effects) {
        const size_t first = out.size();
        const auto v = [&](int i) { return e.values[size_t(i)]; };
        auto combine = [&](FxFilter kind, std::array<float, 4> p) {
            FxPass pass = filterPass(kind, 1, p);
            pass.original = true;
            out.push_back(pass);
        };
        switch (e.type) {
        case FxType::GaussianBlur: {
            const double radius = v(0) / 100.0 * 0.08 * h;
            if (radius >= 0.5)
                gaussian(out, radius);
            break;
        }
        case FxType::DirectionalBlur: {
            const double length = v(0) / 100.0 * 0.25 * h;
            if (length < 1.0)
                break;
            const double angle = v(1) * std::numbers::pi / 180.0;
            const int divide = reduce(out, length, kLineTaps);
            out.push_back(filterPass(FxFilter::Directional, divide,
                                     {float(std::cos(angle) * length / w), float(std::sin(angle) * length / h)}));
            break;
        }
        case FxType::ZoomBlur:
        case FxType::SpinBlur: {
            const bool zoom = e.type == FxType::ZoomBlur;
            const double span = v(0) / 100.0 * (zoom ? 0.3 : 0.35); // fracción de distancia o radianes
            if (span <= 0.0)
                break;
            const int divide = reduce(out, span * halfDiagonal, kLineTaps);
            out.push_back(filterPass(zoom ? FxFilter::Zoom : FxFilter::Spin, divide,
                                     {float(span), float(v(1) / 100.0), float(v(2) / 100.0), float(w / h)}));
            break;
        }
        case FxType::TiltShift: {
            const double radius = v(0) / 100.0 * 0.03 * h;
            if (radius < 0.5)
                break;
            gaussian(out, radius);
            combine(FxFilter::TiltShift, {float(v(1) / 100.0), float(v(2) / 100.0)});
            break;
        }
        case FxType::Sharpen:
            if (v(0) > 0)
                out.push_back(filterPass(FxFilter::Sharpen, 1, {float(v(0) / 100.0 * 1.8), float(std::max(1.0, h / 720.0))}));
            break;
        case FxType::Glow: {
            if (v(0) <= 0)
                break;
            // Solo lo que supera el umbral, desenfocado en pequeño y sumado a la imagen.
            out.push_back(filterPass(FxFilter::Copy, 2));
            out.push_back(filterPass(FxFilter::Bright, 4, {float(v(1) / 100.0)}));
            gaussian(out, std::max(1.0, v(2) / 100.0 * 0.12 * h), 4);
            combine(FxFilter::Glow, {float(v(0) / 100.0 * 1.8)});
            break;
        }
        case FxType::SoftFocus:
            if (v(0) <= 0)
                break;
            gaussian(out, std::max(1.0, v(1) / 100.0 * 0.06 * h));
            combine(FxFilter::SoftFocus, {float(v(0) / 100.0)});
            break;
        default: {
            FxPass pass;
            pass.kind = int(e.type);
            pass.program = e.type >= FxType::Wave ? FxProgram::Distort
                           : e.type >= FxType::Pixelate ? FxProgram::Style
                                                        : FxProgram::Color;
            // Los números van en `p` en el orden del catálogo; los colores, aparte.
            const core::FxDef& def = core::effectCatalog()[size_t(e.type)];
            int number = 0, color = 0;
            for (size_t i = 0; i < def.params.size(); ++i) {
                if (def.params[i].kind == core::FxParamKind::Color)
                    (color++ == 0 ? pass.c0 : pass.c1) = rgbOf(e.values[i]);
                else
                    pass.p[size_t(number++)] = float(e.values[i]);
            }
            out.push_back(pass);
            break;
        }
        }
        if (out.size() > first)
            out.back().endsEffect = true;
    }
    return out;
}

} // namespace movix::render
