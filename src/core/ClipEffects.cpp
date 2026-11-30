#include "core/ClipEffects.h"

#include <algorithm>
#include <cassert>

namespace movix::core {

namespace {

FxParam number(const char* key, const char* name, double def, double min = 0.0, double max = 100.0, int decimals = 0)
{
    return {key, name, min, max, def, FxParamKind::Number, decimals};
}
FxParam amount(double def) { return number("amount", "Intensidad", def); }
FxParam toggle(const char* key, const char* name, bool def = false) { return {key, name, 0, 1, def ? 1.0 : 0.0, FxParamKind::Toggle, 0}; }
FxParam colorParam(const char* key, const char* name, std::uint32_t argb)
{
    return {key, name, 0, double(0xFFFFFFFFu), double(argb), FxParamKind::Color, 0};
}
FxParam centerX(double def = 50) { return number("x", "Centro horizontal", def); }
FxParam centerY(double def = 50) { return number("y", "Centro vertical", def); }

std::vector<FxDef> buildCatalog()
{
    const char* blur = "Desenfoque y nitidez";
    const char* colorCat = "Color";
    const char* light = "Luz";
    const char* style = "Estilo";
    const char* distort = "Distorsión";
    const char* retro = "Retro";
    using T = FxType;
    std::vector<FxDef> c{
        {T::GaussianBlur, "gaussianBlur", "Desenfoque", blur, {number("radius", "Radio", 25)}},
        {T::DirectionalBlur, "directionalBlur", "Desenfoque de movimiento", blur,
         {number("length", "Longitud", 30), number("angle", "Ángulo", 0, -180, 180)}},
        {T::ZoomBlur, "zoomBlur", "Desenfoque de zoom", blur, {amount(35), centerX(), centerY()}},
        {T::SpinBlur, "spinBlur", "Desenfoque giratorio", blur, {amount(30), centerX(), centerY()}},
        {T::TiltShift, "tiltShift", "Maqueta (tilt-shift)", blur,
         {amount(50), number("position", "Franja nítida", 50), number("width", "Ancho de la franja", 25)}},
        {T::Sharpen, "sharpen", "Nitidez", blur, {amount(40)}},

        {T::BlackWhite, "blackWhite", "Blanco y negro", colorCat, {amount(100)}},
        {T::Sepia, "sepia", "Sepia", colorCat, {amount(100)}},
        {T::Negative, "negative", "Negativo", colorCat, {amount(100)}},
        {T::Tint, "tint", "Teñir", colorCat, {colorParam("color", "Color", 0xFFFF8A3D), amount(50)}},
        {T::Duotone, "duotone", "Duotono", colorCat,
         {colorParam("shadows", "Color de las sombras", 0xFF2B1055), colorParam("highlights", "Color de las luces", 0xFFFFD166),
          amount(100)}},
        {T::TealOrange, "tealOrange", "Cine: turquesa y naranja", colorCat, {amount(60)}},
        {T::Vintage, "vintage", "Vintage", colorCat, {amount(70)}},
        {T::BleachBypass, "bleachBypass", "Sin blanqueo", colorCat, {amount(65)}},
        {T::ColorPop, "colorPop", "Aislar un color", colorCat,
         {colorParam("color", "Color que se conserva", 0xFFE02424), number("tolerance", "Tolerancia", 30), amount(100)}},
        {T::HueShift, "hueShift", "Girar tonos", colorCat, {number("angle", "Ángulo", 90, -180, 180)}},
        {T::Posterize, "posterize", "Posterizar", colorCat, {number("levels", "Niveles", 5, 2, 20)}},
        {T::Threshold, "threshold", "Blanco y negro puro", colorCat,
         {number("level", "Nivel", 50), number("softness", "Suavidad", 4)}},

        {T::Vignette, "vignette", "Viñeta", light, {amount(60), number("size", "Tamaño", 50), number("softness", "Suavidad", 60)}},
        {T::Glow, "glow", "Resplandor", light, {amount(60), number("threshold", "Umbral", 55), number("radius", "Radio", 40)}},
        {T::SoftFocus, "softFocus", "Enfoque suave", light, {amount(50), number("radius", "Radio", 30)}},
        {T::LightLeak, "lightLeak", "Fuga de luz", light,
         {amount(60), colorParam("color", "Color", 0xFFFF6A2A), number("speed", "Velocidad", 30)}},
        {T::LensFlare, "lensFlare", "Destello de lente", light, {amount(70), centerX(75), centerY(25)}},
        {T::Spotlight, "spotlight", "Foco", light,
         {centerX(), centerY(), number("size", "Tamaño", 35), number("darkness", "Oscuridad", 75)}},
        {T::Strobe, "strobe", "Luz intermitente", light, {amount(60), number("rate", "Destellos por segundo", 4, 0.5, 12, 1)}},

        {T::Pixelate, "pixelate", "Mosaico", style, {number("size", "Tamaño del bloque", 25)}},
        {T::Halftone, "halftone", "Trama de puntos", style, {number("size", "Tamaño del punto", 30), amount(100)}},
        {T::NeonEdges, "neonEdges", "Bordes de neón", style, {colorParam("color", "Color", 0xFF39E6FF), amount(60)}},
        {T::Sketch, "sketch", "Boceto a lápiz", style, {amount(100), number("strength", "Trazo", 50)}},
        {T::Emboss, "emboss", "Relieve", style, {amount(100), number("angle", "Ángulo de la luz", 135, -180, 180)}},
        {T::Cartoon, "cartoon", "Dibujo animado", style, {number("levels", "Tonos", 6, 2, 16), number("edges", "Contornos", 60)}},
        {T::OilPaint, "oilPaint", "Pintura al óleo", style, {number("radius", "Pincel", 40)}},
        {T::Mirror, "mirror", "Espejo", style,
         {toggle("vertical", "Reflejar arriba y abajo"), toggle("invert", "Usar la otra mitad"), number("position", "Eje", 50)}},
        {T::Kaleidoscope, "kaleidoscope", "Caleidoscopio", style,
         {number("segments", "Sectores", 6, 3, 16), number("angle", "Ángulo", 0, -180, 180)}},
        {T::Tiles, "tiles", "Multipantalla", style, {number("count", "Copias por lado", 2, 2, 8)}},
        {T::CinemaBars, "cinemaBars", "Barras de cine", style,
         {number("ratio", "Proporción de la imagen", 2.39, 1.0, 3.0, 2), colorParam("color", "Color", 0xFF000000), amount(100)}},

        {T::Wave, "wave", "Ondas", distort,
         {number("amplitude", "Amplitud", 30), number("frequency", "Frecuencia", 30), number("speed", "Velocidad", 30)}},
        {T::Ripple, "ripple", "Onda en el agua", distort,
         {number("amplitude", "Amplitud", 35), number("frequency", "Frecuencia", 40), number("speed", "Velocidad", 40)}},
        {T::Swirl, "swirl", "Remolino", distort, {number("angle", "Giro", 120, -360, 360), number("radius", "Radio", 60)}},
        {T::Bulge, "bulge", "Abombar o hundir", distort,
         {number("amount", "Intensidad", 50, -100, 100), number("radius", "Radio", 60), centerX(), centerY()}},
        {T::Handheld, "handheld", "Cámara en mano", distort, {amount(35), number("speed", "Velocidad", 40)}},
        {T::ZoomPulse, "zoomPulse", "Pulso de zoom", distort, {amount(35), number("bpm", "Pulsos por minuto", 120, 40, 200)}},

        {T::FilmGrain, "filmGrain", "Grano de película", retro, {amount(35), number("size", "Tamaño", 20)}},
        {T::Glitch, "glitch", "Interferencia digital", retro, {amount(50), number("speed", "Velocidad", 50)}},
        {T::RgbSplit, "rgbSplit", "Separación de color", retro, {amount(30), number("angle", "Ángulo", 0, -180, 180)}},
        {T::Vhs, "vhs", "Cinta VHS", retro, {amount(60)}},
        {T::Scanlines, "scanlines", "Líneas de pantalla", retro, {amount(50), number("count", "Cantidad", 40)}},
        {T::OldFilm, "oldFilm", "Película antigua", retro, {amount(70)}},
    };
#ifndef NDEBUG
    assert(int(c.size()) == kFxTypeCount);
    for (size_t i = 0; i < c.size(); ++i)
        assert(int(c[i].type) == int(i) && c[i].params.size() <= kMaxFxParams);
#endif
    return c;
}

} // namespace

const FxParam* FxDef::param(std::string_view key) const
{
    for (const FxParam& p : params)
        if (p.key == key)
            return &p;
    return nullptr;
}

const std::vector<FxDef>& effectCatalog()
{
    static const std::vector<FxDef> catalog = buildCatalog();
    return catalog;
}

const FxDef* findEffect(std::string_view id)
{
    for (const FxDef& d : effectCatalog())
        if (d.id == id)
            return &d;
    return nullptr;
}

std::vector<FxState> effectsAt(const std::vector<ClipEffect>& effects, std::int64_t rel)
{
    std::vector<FxState> out;
    for (const ClipEffect& e : effects) {
        const FxDef* def = e.enabled ? findEffect(e.type) : nullptr;
        if (!def)
            continue;
        FxState s;
        s.type = def->type;
        for (size_t i = 0; i < def->params.size(); ++i) {
            const FxParam& p = def->params[i];
            const auto it = e.params.find(p.key);
            s.values[i] = it == e.params.end() ? p.def : std::clamp(it->second.at(rel), p.min, p.max);
        }
        out.push_back(s);
    }
    return out;
}

} // namespace movix::core
