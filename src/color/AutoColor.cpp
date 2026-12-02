#include "color/AutoColor.h"

#include <algorithm>
#include <cmath>

namespace movix::color {

namespace {

constexpr float kGammaAuto = 2.2f;

float lumaOf(Rgb c)
{
    return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
}

Rgb clamp01(Rgb c)
{
    return {std::clamp(c.r, 0.0f, 1.0f), std::clamp(c.g, 0.0f, 1.0f), std::clamp(c.b, 0.0f, 1.0f)};
}

void clearBasic(core::ColorGrade& g)
{
    g.exposure = g.contrast = g.saturation = g.vibrance = g.temperature = g.tint = 0.0;
    g.highlights = g.shadows = g.whites = g.blacks = 0.0;
}

std::vector<Rgb> graded(const std::vector<Rgb>& in, const core::ColorGrade& g)
{
    const GradeEvaluator ev(g, nullptr);
    std::vector<Rgb> out;
    out.reserve(in.size());
    for (const Rgb& p : in)
        out.push_back(ev.apply(p));
    return out;
}

struct Stats {
    double mean[3] = {0, 0, 0};
    double luma = 0.0;   // media
    double median = 0.0; // de la luminancia
    double spread = 0.0; // desviación típica de la luminancia
    double chroma = 0.0; // media de máx − mín
    double low = 0.0;    // percentil 0,5 del canal más oscuro: hasta ahí se puede bajar el negro sin recortar
    double high = 0.0;   // percentil 99,5 del canal más claro
};

Stats statsOf(const std::vector<Rgb>& pixels)
{
    Stats s;
    if (pixels.empty())
        return s;
    std::vector<float> lumas, darkest, brightest;
    lumas.reserve(pixels.size());
    for (const Rgb& raw : pixels) {
        darkest.push_back(std::clamp(std::min({raw.r, raw.g, raw.b}), -0.5f, 1.5f));
        brightest.push_back(std::clamp(std::max({raw.r, raw.g, raw.b}), -0.5f, 1.5f));
        lumas.push_back(std::clamp(lumaOf(raw), -0.5f, 1.5f)); // sin recortar: así se ve cuánto se sale
        const Rgb p = clamp01(raw);
        s.mean[0] += p.r;
        s.mean[1] += p.g;
        s.mean[2] += p.b;
        s.chroma += std::max({p.r, p.g, p.b}) - std::min({p.r, p.g, p.b});
    }
    const double n = double(pixels.size());
    for (double& m : s.mean)
        m /= n;
    s.chroma /= n;
    for (float l : lumas)
        s.luma += std::clamp(l, 0.0f, 1.0f);
    s.luma /= n;
    for (float l : lumas) {
        const double d = std::clamp(l, 0.0f, 1.0f) - s.luma;
        s.spread += d * d;
    }
    s.spread = std::sqrt(s.spread / n);
    auto percentile = [&](double q, const std::vector<float>& from) {
        std::vector<float> v = from;
        const size_t k = std::min(v.size() - 1, size_t(q * double(v.size())));
        std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
        return double(v[k]);
    };
    s.median = std::clamp(percentile(0.5, lumas), 0.0, 1.0);
    s.low = percentile(0.005, darkest);
    s.high = percentile(0.995, brightest);
    return s;
}

// Valor de x en [lo, hi] con f(x) ≈ target, siendo f creciente.
template <class F>
double solve(F f, double target, double lo, double hi)
{
    for (int i = 0; i < 16; ++i) {
        const double mid = 0.5 * (lo + hi);
        (f(mid) < target ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

double safeLog(double v)
{
    return std::log(std::max(v, 1e-3));
}

} // namespace

std::vector<Rgb> samplesFromRgba(const std::vector<std::uint8_t>& rgba, std::size_t maxSamples)
{
    std::vector<Rgb> out;
    const size_t count = rgba.size() / 4;
    if (!count || !maxSamples)
        return out;
    const size_t step = std::max<size_t>(1, count / maxSamples);
    for (size_t i = 0; i < count; i += step)
        out.push_back({rgba[i * 4] / 255.0f, rgba[i * 4 + 1] / 255.0f, rgba[i * 4 + 2] / 255.0f});
    return out;
}

core::ColorGrade autoGrade(const std::vector<Rgb>& pixels, const core::ColorGrade& base)
{
    core::ColorGrade g = base;
    clearBasic(g);
    if (pixels.size() < 16)
        return g;

    // Balance de blancos: mundo gris en los tonos medios, en luz lineal. Se mide sobre el resultado
    // actual y se corrige un poco cada vez (un atardecer cálido no debe quedar gris).
    auto whiteBalance = [&]() {
        double lin[3] = {0, 0, 0};
        size_t mids = 0;
        for (const Rgb& p : graded(pixels, g)) {
            const float l = lumaOf(p);
            if (l < 0.15f || l > 0.85f)
                continue;
            lin[0] += std::pow(std::clamp(p.r, 0.0f, 1.0f), kGammaAuto);
            lin[1] += std::pow(std::clamp(p.g, 0.0f, 1.0f), kGammaAuto);
            lin[2] += std::pow(std::clamp(p.b, 0.0f, 1.0f), kGammaAuto);
            ++mids;
        }
        if (mids < 30)
            return;
        const double mr = std::max(lin[0] / double(mids), 1e-4), mg = std::max(lin[1] / double(mids), 1e-4),
                     mb = std::max(lin[2] / double(mids), 1e-4);
        const double q = mb / mr;
        g.temperature = std::clamp(g.temperature + (q - 1.0) / (0.6 * (q + 1.0)) * 0.6, -0.35, 0.35);
        const double ratio = (1.0 / mg) / (0.5 * (1.0 / mr + 1.0 / mb));
        g.tint = std::clamp(g.tint + (1.0 - ratio) / 0.6 * 0.6, -0.2, 0.2);
    };
    for (int i = 0; i < 3; ++i)
        whiteBalance();

    // Exposición: la mediana de luminancia hacia un valor medio (con una zona sin cambios).
    constexpr double kTarget = 0.45;
    const double current = statsOf(graded(pixels, g)).median;
    if (std::abs(current - kTarget) > 0.08) {
        core::ColorGrade t = g;
        const double e = solve([&](double x) { t.exposure = x; return statsOf(graded(pixels, t)).median; }, kTarget, -2.5, 2.5);
        g.exposure = std::clamp(e * 0.8, -1.5, 1.5);
    }

    // Negro y blanco: se estiran si la imagen no llega a ellos.
    const Stats afterExposure = statsOf(graded(pixels, g));
    const double bp = std::clamp(afterExposure.low - 0.02, 0.0, 0.15);
    if (afterExposure.low > 0.04 && bp > 0.01)
        g.blacks = -bp / 0.15;
    if (afterExposure.high < 0.92) {
        const double wp = std::clamp(afterExposure.high + 0.02, 0.7, 1.0);
        g.whites = (1.0 - wp) / 0.3;
    }

    // El estirado cambia las proporciones entre canales: se afina el balance.
    if (g.blacks != 0.0 || g.whites != 0.0)
        for (int i = 0; i < 2; ++i)
            whiteBalance();

    // Intensidad: un poco más de color si la imagen es apagada.
    const Stats finalStats = statsOf(graded(pixels, g));
    if (finalStats.chroma < 0.25)
        g.vibrance = std::min(0.3, (0.25 - finalStats.chroma) * 1.5);
    return g;
}

core::ColorGrade nightGrade(const std::vector<Rgb>& pixels, const core::ColorGrade& base)
{
    core::ColorGrade g = autoGrade(pixels, base);
    if (pixels.size() < 16)
        return g;
    g.shadows = 0.55;
    g.highlights = -0.25;
    g.exposure = 0.0;
    // La mediana, a un valor visible sin llegar a una imagen «de día».
    constexpr double kTarget = 0.36;
    if (statsOf(graded(pixels, g)).median < kTarget) {
        core::ColorGrade t = g;
        const double e = solve([&](double x) { t.exposure = x; return statsOf(graded(pixels, t)).median; }, kTarget, 0.0, 2.5);
        g.exposure = std::clamp(e, 0.0, 2.5);
    }
    // Lo oscuro pierde color al aclararse: se compensa un poco.
    g.vibrance = std::max(g.vibrance, 0.25);
    return g;
}

double nightDenoise(const core::ColorGrade& grade)
{
    return std::clamp(0.2 + 0.25 * std::max(0.0, grade.exposure) + 0.2 * std::max(0.0, grade.shadows), 0.0, 0.85);
}

core::ColorGrade matchGrade(const std::vector<Rgb>& source, const std::vector<Rgb>& reference, const core::ColorGrade& base)
{
    core::ColorGrade g = base;
    clearBasic(g);
    if (source.size() < 16 || reference.size() < 16)
        return g;
    const Stats target = statsOf(reference);
    auto measure = [&](const core::ColorGrade& t) { return statsOf(graded(source, t)); };
    auto warmth = [](const Stats& s) { return safeLog(s.mean[0]) - safeLog(s.mean[2]); };
    auto greenness = [](const Stats& s) { return safeLog(0.5 * (s.mean[0] + s.mean[2])) - safeLog(s.mean[1]); };
    for (int pass = 0; pass < 4; ++pass) {
        core::ColorGrade t = g;
        g.exposure = solve([&](double x) { t.exposure = x; return measure(t).luma; }, target.luma, -3.0, 3.0);
        t = g;
        g.temperature = solve([&](double x) { t.temperature = x; return warmth(measure(t)); }, warmth(target), -0.8, 0.8);
        t = g;
        g.tint = solve([&](double x) { t.tint = x; return greenness(measure(t)); }, greenness(target), -0.8, 0.8);
        t = g;
        g.contrast = solve([&](double x) { t.contrast = x; return measure(t).spread; }, target.spread, -0.8, 1.0);
        t = g;
        g.saturation = solve([&](double x) { t.saturation = x; return measure(t).chroma; }, target.chroma, -1.0, 1.0);
    }
    return g;
}

} // namespace movix::color
