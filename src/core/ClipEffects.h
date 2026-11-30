#pragma once

#include "core/Animated.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// Efectos propios de imagen de un clip de video: se apilan, sus parámetros admiten keyframes y los
// calcula el compositor en la GPU. Aquí, el catálogo y los datos; el dibujo está en movix_render.
namespace movix::core {

// En el mismo orden que el catálogo.
enum class FxType {
    // Desenfoque y nitidez
    GaussianBlur, DirectionalBlur, ZoomBlur, SpinBlur, TiltShift, Sharpen,
    // Color
    BlackWhite, Sepia, Negative, Tint, Duotone, TealOrange, Vintage, BleachBypass, ColorPop, HueShift, Posterize, Threshold,
    // Luz
    Vignette, Glow, SoftFocus, LightLeak, LensFlare, Spotlight, Strobe,
    // Estilo
    Pixelate, Halftone, NeonEdges, Sketch, Emboss, Cartoon, OilPaint, Mirror, Kaleidoscope, Tiles, CinemaBars,
    // Distorsión
    Wave, Ripple, Swirl, Bulge, Handheld, ZoomPulse,
    // Retro
    FilmGrain, Glitch, RgbSplit, Vhs, Scanlines, OldFilm,
};
inline constexpr int kFxTypeCount = int(FxType::OldFilm) + 1;
inline constexpr size_t kMaxFxParams = 4;

enum class FxParamKind {
    Number,
    Toggle, // 0 o 1
    Color,  // ARGB guardado como número; no se anima
};

struct FxParam {
    std::string key;  // nombre estable (archivo de proyecto)
    std::string name; // visible
    double min = 0.0;
    double max = 100.0;
    double def = 0.0;
    FxParamKind kind = FxParamKind::Number;
    int decimals = 0;
};

struct FxDef {
    FxType type;
    std::string id; // nombre estable
    std::string name;
    std::string category;
    std::vector<FxParam> params;
    const FxParam* param(std::string_view key) const;
};

const std::vector<FxDef>& effectCatalog();
const FxDef* findEffect(std::string_view id); // nullptr si no existe

// Efecto aplicado a un clip. Los parámetros que faltan toman su valor por defecto; un tipo que esta
// versión no conoce se conserva al guardar y no se dibuja.
struct ClipEffect {
    std::string type;
    bool enabled = true;
    std::map<std::string, Animated> params;
    bool operator==(const ClipEffect&) const = default;
};
inline constexpr size_t kMaxClipEffects = 16;

// Efecto evaluado en un fotograma, con los parámetros en el orden del catálogo.
struct FxState {
    FxType type = FxType::GaussianBlur;
    std::array<double, kMaxFxParams> values{};
    bool operator==(const FxState&) const = default;
};

// Efectos activos y conocidos en el fotograma `rel` (relativo al clip), con los valores dentro de
// su rango.
std::vector<FxState> effectsAt(const std::vector<ClipEffect>& effects, std::int64_t rel);

} // namespace movix::core
