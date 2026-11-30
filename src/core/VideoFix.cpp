#include "core/VideoFix.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace movix::core {

namespace {

constexpr double kFlickerSmoothing = 0.5; // segundos alrededor de cada fotograma

struct Sample {
    double x = 0, y = 0, angle = 0, luma = 0;
};

// El análisis en `t` (interpolado entre los dos fotogramas vecinos).
Sample sampleAt(const std::vector<FrameMotion>& f, TimeUs t)
{
    auto next = std::lower_bound(f.begin(), f.end(), t, [](const FrameMotion& m, TimeUs v) { return m.time < v; });
    if (next == f.begin())
        return {f.front().x, f.front().y, f.front().angle, f.front().luma};
    if (next == f.end())
        return {f.back().x, f.back().y, f.back().angle, f.back().luma};
    const FrameMotion& a = *(next - 1);
    const FrameMotion& b = *next;
    const double k = b.time > a.time ? double(t - a.time) / double(b.time - a.time) : 0.0;
    auto mix = [k](float u, float v) { return double(u) + (double(v) - double(u)) * k; };
    return {mix(a.x, b.x), mix(a.y, b.y), mix(a.angle, b.angle), mix(a.luma, b.luma)};
}

// Media ponderada (campana) alrededor de `t`. La ventana es simétrica y se encoge junto a los
// extremos del análisis: así un paneo uniforme queda igual y no se desplaza al principio ni al final.
Sample smoothed(const std::vector<FrameMotion>& f, TimeUs t, double seconds)
{
    const TimeUs reach = std::min({TimeUs(seconds * kUsPerSecond), std::max<TimeUs>(0, t - f.front().time),
                                   std::max<TimeUs>(0, f.back().time - t)});
    if (reach <= 0)
        return sampleAt(f, t);
    const double sigma = double(reach) / 2.0;
    Sample sum;
    double weights = 0;
    // Muestras simétricas respecto de `t`: no dependen de dónde caen los fotogramas.
    constexpr int kHalf = 24;
    for (int i = -kHalf; i <= kHalf; ++i) {
        const double offset = double(reach) * i / kHalf;
        const double w = std::exp(-offset * offset / (2 * sigma * sigma));
        const Sample s = sampleAt(f, t + TimeUs(offset));
        sum.x += w * s.x;
        sum.y += w * s.y;
        sum.angle += w * s.angle;
        sum.luma += w * s.luma;
        weights += w;
    }
    return {sum.x / weights, sum.y / weights, sum.angle / weights, sum.luma / weights};
}

} // namespace

bool MotionTrack::covers(TimeUs from, TimeUs to) const
{
    constexpr TimeUs kTolerance = kUsPerSecond / 2;
    return !frames.empty() && frames.front().time <= from + kTolerance && frames.back().time >= to - kTolerance;
}

double coverZoom(double x, double y, double angle, double aspect)
{
    // Con la imagen en W×H = aspect×1, girada y desplazada y después ampliada s veces, las cuatro
    // esquinas del cuadro deben seguir dentro de ella.
    const double c = std::cos(angle), s = std::sin(angle), tx = x * aspect, ty = y;
    const double dx = std::abs(c * tx + s * ty), dy = std::abs(-s * tx + c * ty); // desplazamiento sin girar
    const double ac = std::abs(c), as = std::abs(s);
    const double roomX = aspect - 2 * dx, roomY = 1.0 - 2 * dy;
    if (roomX <= 0 || roomY <= 0)
        return std::numeric_limits<double>::infinity();
    return std::max((aspect * ac + as) / roomX, (aspect * as + ac) / roomY);
}

double stabilizeZoom(const MotionTrack& motion, double smoothing, double aspect)
{
    double zoom = 1.0;
    if (smoothing <= 0 || motion.frames.size() < 2 || aspect <= 0)
        return zoom;
    for (const FrameMotion& f : motion.frames) {
        const Sample s = smoothed(motion.frames, f.time, smoothing);
        zoom = std::max(zoom, coverZoom(s.x - f.x, s.y - f.y, s.angle - f.angle, aspect));
        if (zoom >= kMaxStabilizeZoom)
            return kMaxStabilizeZoom;
    }
    return zoom;
}

FixAt fixAt(const VideoFix& fix, TimeUs time, double aspect)
{
    FixAt out;
    if (!fix.motion || fix.motion->frames.size() < 2)
        return out;
    const auto& frames = fix.motion->frames;
    if (fix.stabilize > 0) {
        const Sample raw = sampleAt(frames, time);
        const Sample steady = smoothed(frames, time, fix.stabilize);
        out.zoom = fix.zoom;
        out.x = steady.x - raw.x;
        out.y = steady.y - raw.y;
        out.angle = steady.angle - raw.angle;
        // Si la corrección pide más acercamiento del que hay, se aplica la parte que cabe.
        if (coverZoom(out.x, out.y, out.angle, aspect) > fix.zoom + 1e-9) {
            double lo = 0, hi = 1;
            for (int i = 0; i < 20; ++i) {
                const double k = (lo + hi) / 2;
                (coverZoom(out.x * k, out.y * k, out.angle * k, aspect) <= fix.zoom ? lo : hi) = k;
            }
            out.x *= lo;
            out.y *= lo;
            out.angle *= lo;
        }
    }
    if (fix.deflicker > 0) {
        const double raw = sampleAt(frames, time).luma;
        if (raw > 0.01) {
            const double target = smoothed(frames, time, kFlickerSmoothing).luma;
            out.gain = std::clamp(1.0 + fix.deflicker * (target / raw - 1.0), 0.5, 2.0);
        }
    }
    return out;
}

} // namespace movix::core
