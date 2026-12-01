#include "core/Animations.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <numbers>

namespace movix::core {

namespace {

constexpr double kPi = std::numbers::pi;

// Instante de una entrada o una salida.
struct Moment {
    double h;    // cuánto falta para estar en su sitio, suavizado: 0 = en reposo, 1 = oculto
    double p;    // presencia lineal: 0 = oculto, 1 = en su sitio
    double side; // −1 al entrar, +1 al salir: lo que se mueve sigue el mismo sentido en las dos
    double rest() const { return 1.0 - p; } // lo que falta, sin suavizar (la fuerza de un efecto)
};

using Move = void (*)(AnimationPose&, const Moment&);
using Loop = void (*)(AnimationPose&, double phase);

struct Entry {
    AnimationDef def;
    Move move = nullptr; // entrada y salida
    Loop loop = nullptr; // combinadas
};

// Añade un efecto propio con los primeros parámetros dados (el resto, por defecto).
void effect(AnimationPose& pose, FxType type, std::initializer_list<double> values)
{
    FxState state;
    state.type = type;
    const FxDef& def = effectCatalog()[size_t(type)];
    for (size_t i = 0; i < def.params.size(); ++i)
        state.values[i] = def.params[i].def;
    size_t i = 0;
    for (double v : values) {
        if (i < def.params.size())
            state.values[i] = std::clamp(v, def.params[i].min, def.params[i].max);
        ++i;
    }
    pose.effects.push_back(state);
}

// Opacidad que llega a 1 antes que el resto del movimiento (a 1/`speed` del recorrido).
double appear(const Moment& m, double speed) { return std::min(1.0, m.p * speed); }

double easeOutBack(double t)
{
    constexpr double c1 = 1.70158, c3 = c1 + 1.0;
    return 1.0 + c3 * std::pow(t - 1.0, 3.0) + c1 * std::pow(t - 1.0, 2.0);
}

double easeOutBounce(double t)
{
    constexpr double n = 7.5625, d = 2.75;
    if (t < 1.0 / d)
        return n * t * t;
    if (t < 2.0 / d) {
        t -= 1.5 / d;
        return n * t * t + 0.75;
    }
    if (t < 2.5 / d) {
        t -= 2.25 / d;
        return n * t * t + 0.9375;
    }
    t -= 2.625 / d;
    return n * t * t + 0.984375;
}

double easeOutElastic(double t) { return std::pow(2.0, -10.0 * t) * std::sin((10.0 * t - 0.75) * 2.0 * kPi / 3.0) + 1.0; }

double fraction(double v) { return v - std::floor(v); }
double wave(double phase) { return std::sin(2.0 * kPi * phase); }

// Número fijo en [−1, 1] para cada paso: el temblor es el mismo en la vista previa y al exportar.
double noise(double step, std::uint64_t axis)
{
    std::uint64_t h = (std::uint64_t(std::int64_t(step)) * 0x9E3779B97F4A7C15ull) ^ (axis * 0xBF58476D1CE4E5B9ull);
    h ^= h >> 30;
    h *= 0x94D049BB133111EBull;
    h ^= h >> 31;
    return double(h >> 11) / double(1ull << 52) - 1.0;
}

// Golpe de latido: sube y baja entre `from` y `to` del ciclo.
double beat(double phase, double from, double to)
{
    return phase > from && phase < to ? std::sin(kPi * (phase - from) / (to - from)) : 0.0;
}

std::vector<Entry> buildEntries()
{
    const char* basic = "Básicas";
    const char* slide = "Deslizar";
    const char* turn = "Zoom y giro";
    const char* bouncy = "Con rebote";
    const char* blur = "Desenfoque";
    const char* curtain = "Cortinas";
    const char* style = "Estilo";
    const char* loopCat = "En bucle";
    const char* camera = "Movimiento de cámara";

    std::vector<Entry> list;
    auto move = [&](const char* id, const char* name, const char* category, Move f, double seconds = 0.6) {
        list.push_back({{id, name, category, false, seconds}, f, nullptr});
    };
    auto loop = [&](const char* id, const char* name, const char* category, double seconds, Loop f) {
        list.push_back({{id, name, category, true, seconds}, nullptr, f});
    };

    // --- Entrada y salida ---
    move("fade", "Fundido", basic, [](AnimationPose& a, const Moment& m) { a.opacity = m.p; });
    move("fadeUp", "Subir suave", basic, [](AnimationPose& a, const Moment& m) { a.y = -m.side * 0.2 * m.h, a.opacity = m.p; });
    move("fadeDown", "Bajar suave", basic, [](AnimationPose& a, const Moment& m) { a.y = m.side * 0.2 * m.h, a.opacity = m.p; });
    move("fadeLeft", "Izquierda suave", basic, [](AnimationPose& a, const Moment& m) { a.x = -m.side * 0.2 * m.h, a.opacity = m.p; });
    move("fadeRight", "Derecha suave", basic, [](AnimationPose& a, const Moment& m) { a.x = m.side * 0.2 * m.h, a.opacity = m.p; });

    move("slideLeft", "Hacia la izquierda", slide, [](AnimationPose& a, const Moment& m) { a.x = -m.side * m.h; });
    move("slideRight", "Hacia la derecha", slide, [](AnimationPose& a, const Moment& m) { a.x = m.side * m.h; });
    move("slideUp", "Hacia arriba", slide, [](AnimationPose& a, const Moment& m) { a.y = -m.side * m.h; });
    move("slideDown", "Hacia abajo", slide, [](AnimationPose& a, const Moment& m) { a.y = m.side * m.h; });

    move("zoomIn", "Acercar", turn, [](AnimationPose& a, const Moment& m) { a.scale = 1.0 + m.side * 0.7 * m.h, a.opacity = m.p; });
    move("zoomOut", "Alejar", turn, [](AnimationPose& a, const Moment& m) { a.scale = 1.0 - m.side * 0.7 * m.h, a.opacity = m.p; });
    move("spinRight", "Girar a la derecha", turn, [](AnimationPose& a, const Moment& m) {
        a.rotation = m.side * 180.0 * m.h, a.scale = 1.0 - 0.6 * m.h, a.opacity = m.p;
    });
    move("spinLeft", "Girar a la izquierda", turn, [](AnimationPose& a, const Moment& m) {
        a.rotation = -m.side * 180.0 * m.h, a.scale = 1.0 - 0.6 * m.h, a.opacity = m.p;
    });
    move("swirl", "Remolino", turn, [](AnimationPose& a, const Moment& m) {
        effect(a, FxType::Swirl, {m.side * 360.0 * m.rest(), 100.0});
        a.opacity = appear(m, 1.5);
    });

    move("pop", "Emergente", bouncy, [](AnimationPose& a, const Moment& m) {
        a.scale = std::max(0.001, easeOutBack(m.p)), a.opacity = appear(m, 4.0);
    });
    move("bounce", "Caer y rebotar", bouncy, [](AnimationPose& a, const Moment& m) {
        a.y = easeOutBounce(m.p) - 1.0, a.opacity = appear(m, 6.0);
    }, 1.0);
    move("elastic", "Elástico", bouncy, [](AnimationPose& a, const Moment& m) {
        a.x = 0.6 * (1.0 - easeOutElastic(m.p)), a.opacity = appear(m, 5.0);
    }, 1.0);

    move("blur", "Desenfocar", blur, [](AnimationPose& a, const Moment& m) {
        effect(a, FxType::GaussianBlur, {100.0 * m.rest()});
        a.opacity = appear(m, 2.0);
    });
    move("zoomBlur", "Zoom borroso", blur, [](AnimationPose& a, const Moment& m) {
        effect(a, FxType::ZoomBlur, {100.0 * m.h});
        a.scale = 1.0 + 0.3 * m.h, a.opacity = appear(m, 2.0);
    });
    move("spinBlur", "Giro borroso", blur, [](AnimationPose& a, const Moment& m) {
        effect(a, FxType::SpinBlur, {100.0 * m.h});
        a.rotation = m.side * 30.0 * m.h, a.opacity = appear(m, 2.0);
    });
    move("whipLeft", "Latigazo a la izquierda", blur, [](AnimationPose& a, const Moment& m) {
        effect(a, FxType::DirectionalBlur, {100.0 * m.h, 0.0});
        a.x = -m.side * m.h;
    }, 0.4);
    move("whipRight", "Latigazo a la derecha", blur, [](AnimationPose& a, const Moment& m) {
        effect(a, FxType::DirectionalBlur, {100.0 * m.h, 0.0});
        a.x = m.side * m.h;
    }, 0.4);

    // Cortinas: lo visible avanza en el sentido del nombre (al entrar descubre; al salir tapa).
    move("wipeRight", "Barrido a la derecha", curtain, [](AnimationPose& a, const Moment& m) {
        (m.side < 0 ? a.right : a.left) = m.side < 0 ? m.p : 1.0 - m.p;
    });
    move("wipeLeft", "Barrido a la izquierda", curtain, [](AnimationPose& a, const Moment& m) {
        (m.side < 0 ? a.left : a.right) = m.side < 0 ? 1.0 - m.p : m.p;
    });
    move("wipeDown", "Barrido hacia abajo", curtain, [](AnimationPose& a, const Moment& m) {
        (m.side < 0 ? a.bottom : a.top) = m.side < 0 ? m.p : 1.0 - m.p;
    });
    move("wipeUp", "Barrido hacia arriba", curtain, [](AnimationPose& a, const Moment& m) {
        (m.side < 0 ? a.top : a.bottom) = m.side < 0 ? 1.0 - m.p : m.p;
    });
    move("openHorizontal", "Abrir a los lados", curtain, [](AnimationPose& a, const Moment& m) {
        a.left = 0.5 * m.h, a.right = 1.0 - 0.5 * m.h;
    });
    move("openVertical", "Abrir arriba y abajo", curtain, [](AnimationPose& a, const Moment& m) {
        a.top = 0.5 * m.h, a.bottom = 1.0 - 0.5 * m.h;
    });

    move("pixelate", "Pixelado", style, [](AnimationPose& a, const Moment& m) {
        effect(a, FxType::Pixelate, {100.0 * m.rest()});
        a.opacity = appear(m, 2.0);
    });
    move("glitch", "Interferencia", style, [](AnimationPose& a, const Moment& m) {
        effect(a, FxType::Glitch, {100.0 * m.rest(), 100.0});
        a.opacity = appear(m, 3.0);
    });
    move("rgbSplit", "Colores separados", style, [](AnimationPose& a, const Moment& m) {
        effect(a, FxType::RgbSplit, {100.0 * m.rest(), 0.0});
        a.opacity = appear(m, 2.5);
    });
    move("blink", "Parpadeo", style, [](AnimationPose& a, const Moment& m) { a.opacity = int(m.p * 7.0) % 2 ? 1.0 : 0.0; });
    move("wave", "Ondulación", style, [](AnimationPose& a, const Moment& m) {
        effect(a, FxType::Wave, {100.0 * m.rest(), 30.0, 60.0});
        a.opacity = appear(m, 2.0);
    });

    // --- Combinadas en bucle ---
    loop("heartbeat", "Latido", loopCat, 1.0, [](AnimationPose& a, double c) {
        const double f = fraction(c);
        a.scale = 1.0 + 0.09 * (beat(f, 0.0, 0.18) + 0.6 * beat(f, 0.22, 0.4));
    });
    loop("breathe", "Respiración", loopCat, 3.0, [](AnimationPose& a, double c) { a.scale = 1.0 + 0.03 * (1.0 - std::cos(2.0 * kPi * c)); });
    loop("sway", "Balanceo", loopCat, 2.0, [](AnimationPose& a, double c) { a.rotation = 6.0 * wave(c); });
    loop("float", "Flotar", loopCat, 2.5, [](AnimationPose& a, double c) { a.y = -0.025 * wave(c); });
    loop("swing", "Vaivén", loopCat, 2.0, [](AnimationPose& a, double c) { a.x = 0.05 * wave(c); });
    loop("hop", "Saltitos", loopCat, 0.8, [](AnimationPose& a, double c) { a.y = -0.08 * std::abs(std::sin(kPi * c)); });
    loop("spin", "Giro continuo", loopCat, 3.0, [](AnimationPose& a, double c) { a.rotation = 360.0 * fraction(c); });
    loop("flash", "Intermitente", loopCat, 0.8, [](AnimationPose& a, double c) { a.opacity = fraction(c) < 0.6 ? 1.0 : 0.15; });
    loop("shake", "Temblor", loopCat, 1.0, [](AnimationPose& a, double c) {
        const double step = std::floor(c * 12.0);
        a.x = 0.012 * noise(step, 1), a.y = 0.012 * noise(step, 2), a.rotation = noise(step, 3);
        a.scale = 1.05; // para que no asomen los bordes
    });
    loop("zoomHit", "Golpe de zoom", loopCat, 1.0, [](AnimationPose& a, double c) {
        const double e = std::pow(1.0 - fraction(c), 3.0);
        a.scale = 1.0 + 0.15 * e;
        if (e > 0.01)
            effect(a, FxType::ZoomBlur, {40.0 * e});
    });
    loop("glitchBursts", "Ráfagas de interferencia", loopCat, 1.5, [](AnimationPose& a, double c) {
        if (fraction(c) < 0.25)
            effect(a, FxType::Glitch, {70.0, 100.0});
    });
    loop("glowPulse", "Pulso de brillo", loopCat, 1.5, [](AnimationPose& a, double c) {
        const double s = std::pow(std::sin(kPi * c), 2.0);
        if (s > 0.01)
            effect(a, FxType::Glow, {100.0 * s, 35.0, 50.0});
    });

    // --- Combinadas que recorren el clip ---
    loop("slowZoomIn", "Acercamiento lento", camera, 0.0, [](AnimationPose& a, double t) { a.scale = 1.0 + 0.2 * t; });
    loop("slowZoomOut", "Alejamiento lento", camera, 0.0, [](AnimationPose& a, double t) { a.scale = 1.2 - 0.2 * t; });
    loop("panLeft", "Paneo a la izquierda", camera, 0.0, [](AnimationPose& a, double t) { a.scale = 1.15, a.x = 0.06 * (1.0 - 2.0 * t); });
    loop("panRight", "Paneo a la derecha", camera, 0.0, [](AnimationPose& a, double t) { a.scale = 1.15, a.x = -0.06 * (1.0 - 2.0 * t); });
    loop("panUp", "Paneo hacia arriba", camera, 0.0, [](AnimationPose& a, double t) { a.scale = 1.15, a.y = 0.06 * (1.0 - 2.0 * t); });
    loop("panDown", "Paneo hacia abajo", camera, 0.0, [](AnimationPose& a, double t) { a.scale = 1.15, a.y = -0.06 * (1.0 - 2.0 * t); });
    return list;
}

const std::vector<Entry>& entries()
{
    static const std::vector<Entry> list = buildEntries();
    return list;
}

const Entry* entryOf(const AnimationDef& def)
{
    for (const Entry& e : entries())
        if (e.def.id == def.id)
            return &e;
    return nullptr;
}

} // namespace

const std::vector<AnimationDef>& animationCatalog()
{
    static const std::vector<AnimationDef> catalog = [] {
        std::vector<AnimationDef> c;
        for (const Entry& e : entries())
            c.push_back(e.def);
        return c;
    }();
    return catalog;
}

const AnimationDef* findAnimation(std::string_view id)
{
    for (const AnimationDef& d : animationCatalog())
        if (d.id == id)
            return &d;
    return nullptr;
}

AnimationPose animationPose(const AnimationDef& def, double t, bool leaving)
{
    AnimationPose pose;
    const Entry* e = entryOf(def);
    t = std::clamp(t, 0.0, 1.0);
    const double p = leaving ? 1.0 - t : t;
    if (!e || !e->move || p >= 1.0)
        return pose;
    // La entrada desacelera al llegar y la salida acelera al irse.
    const double h = std::pow(1.0 - p, 3.0);
    e->move(pose, {leaving ? std::pow(t, 3.0) : h, p, leaving ? 1.0 : -1.0});
    return pose;
}

AnimationPose comboPose(const AnimationDef& def, double phase)
{
    AnimationPose pose;
    if (const Entry* e = entryOf(def); e && e->loop)
        e->loop(pose, def.timed() ? phase : std::clamp(phase, 0.0, 1.0));
    return pose;
}

} // namespace movix::core
