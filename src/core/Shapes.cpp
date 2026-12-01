#include "core/Shapes.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace movix::core {

namespace {

constexpr double kCircle = 0.5522847498; // tiradores de un cuarto de círculo hecho con una Bézier

struct Vertex {
    double x = 0.0;
    double y = 0.0;
    double round = 0.0; // distancia a la esquina en la que empieza su redondeo (0 = en pico)
};

double distance(const Vertex& a, const Vertex& b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

// Polígono cerrado con las esquinas redondeadas que lo pidan.
std::vector<PathPoint> polygon(const std::vector<Vertex>& vertices)
{
    std::vector<PathPoint> out;
    const size_t n = vertices.size();
    for (size_t i = 0; i < n; ++i) {
        const Vertex& v = vertices[i];
        const Vertex &prev = vertices[(i + n - 1) % n], &next = vertices[(i + 1) % n];
        const double before = distance(v, prev), after = distance(v, next);
        const double d = std::min({v.round, before / 2.0, after / 2.0});
        if (!(d > 1e-9)) {
            out.push_back({v.x, v.y, 0, 0, 0, 0});
            continue;
        }
        const double ax = v.x + (prev.x - v.x) / before * d, ay = v.y + (prev.y - v.y) / before * d;
        const double bx = v.x + (next.x - v.x) / after * d, by = v.y + (next.y - v.y) / after * d;
        out.push_back({ax, ay, 0, 0, (v.x - ax) * kCircle, (v.y - ay) * kCircle});
        out.push_back({bx, by, (v.x - bx) * kCircle, (v.y - by) * kCircle, 0, 0});
    }
    return out;
}

// Polígono regular o estrella, estirado hasta llenar la caja de w × h.
std::vector<PathPoint> radial(int points, double inner, bool star, double w, double h, double radius)
{
    std::vector<Vertex> v;
    const int total = star ? points * 2 : points;
    for (int i = 0; i < total; ++i) {
        const double a = -std::numbers::pi / 2 + 2 * std::numbers::pi * i / total;
        const double r = star && i % 2 ? inner : 1.0;
        v.push_back({r * std::cos(a), r * std::sin(a), 0});
    }
    double left = 0, right = 0, top = 0, bottom = 0;
    for (const Vertex& p : v) {
        left = std::min(left, p.x), right = std::max(right, p.x);
        top = std::min(top, p.y), bottom = std::max(bottom, p.y);
    }
    for (Vertex& p : v) {
        p.x = ((p.x - left) / (right - left) - 0.5) * w;
        p.y = ((p.y - top) / (bottom - top) - 0.5) * h;
        p.round = radius * 0.5 * std::min(w, h);
    }
    return polygon(v);
}

// Pasa los puntos a fracciones de una caja de w × h.
std::vector<PathPoint> normalized(std::vector<PathPoint> points, double w, double h)
{
    for (PathPoint& p : points) {
        p.x /= w, p.inX /= w, p.outX /= w;
        p.y /= h, p.inY /= h, p.outY /= h;
    }
    return points;
}

std::vector<PathPoint> heart()
{
    // El contorno ocupa de −0,48 a 0,5 en vertical: se estira hasta llenar la caja.
    auto y = [](double v) { return (v - 0.01) / 0.98; };
    const double k = 1.0 / 0.98;
    return {
        {0.0, y(-0.25), 0.10, -0.31 * k, -0.10, -0.31 * k},
        {-0.5, y(-0.18), 0.0, -0.38 * k, 0.0, 0.32 * k},
        {0.0, y(0.5), -0.18, -0.20 * k, 0.18, -0.20 * k},
        {0.5, y(-0.18), 0.0, 0.32 * k, 0.0, -0.38 * k},
    };
}

bool finite(const PathPoint& p)
{
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.inX) && std::isfinite(p.inY) && std::isfinite(p.outX)
           && std::isfinite(p.outY);
}

double limited(double v, double lo, double hi, double fallback)
{
    return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
}

} // namespace

bool shapeIsClosed(const ShapeStyle& s)
{
    return s.kind == ShapeKind::Line ? false : s.kind != ShapeKind::Path || s.closed;
}

std::vector<PathPoint> shapeOutline(const ShapeStyle& s)
{
    const double w = std::max(s.width, 1e-4), h = std::max(s.height, 1e-4);
    const double x = w / 2, y = h / 2;
    const double radius = std::clamp(s.radius, 0.0, 1.0), inner = std::clamp(s.inner, 0.05, 0.95);
    const int sides = std::clamp(s.sides, 3, 24);
    switch (s.kind) {
    case ShapeKind::Rectangle: {
        const double d = radius * 0.5 * std::min(w, h);
        return normalized(polygon({{-x, -y, d}, {x, -y, d}, {x, y, d}, {-x, y, d}}), w, h);
    }
    case ShapeKind::Ellipse: {
        const double k = 0.5 * kCircle;
        return {{0.0, -0.5, -k, 0.0, k, 0.0}, {0.5, 0.0, 0.0, -k, 0.0, k}, {0.0, 0.5, k, 0.0, -k, 0.0}, {-0.5, 0.0, 0.0, k, 0.0, -k}};
    }
    case ShapeKind::Polygon: return normalized(radial(sides, 1.0, false, w, h, radius), w, h);
    case ShapeKind::Star: return normalized(radial(sides, inner, true, w, h, radius), w, h);
    case ShapeKind::Line: return {{-0.5, 0.0}, {0.5, 0.0}};
    case ShapeKind::Arrow: {
        const double head = inner * w, shaft = 0.2 * h, d = radius * 0.2 * std::min(w, h);
        return normalized(polygon({{-x, -shaft, d}, {x - head, -shaft, 0}, {x - head, -y, d}, {x, 0, d}, {x - head, y, d},
                                   {x - head, shaft, 0}, {-x, shaft, d}}),
                          w, h);
    }
    case ShapeKind::Bubble: {
        const double bottom = y - std::min(inner, 0.6) * h; // fin del cuerpo; debajo, el pico
        const double d = radius * 0.5 * std::min(w, bottom + y);
        return normalized(polygon({{-x, -y, d}, {x, -y, d}, {x, bottom, d}, {-0.08 * w, bottom, 0}, {-0.3 * w, y, 0},
                                   {-0.26 * w, bottom, 0}, {-x, bottom, d}}),
                          w, h);
    }
    case ShapeKind::Heart: return heart();
    case ShapeKind::Path: break;
    }
    return s.points;
}

ShapeStyle toPathShape(const ShapeStyle& style)
{
    if (style.kind == ShapeKind::Path)
        return style;
    ShapeStyle s = style;
    s.points = shapeOutline(style);
    s.closed = shapeIsClosed(style);
    s.kind = ShapeKind::Path;
    return s;
}

ShapeStyle sanitizedShape(ShapeStyle s)
{
    if (int(s.kind) < 0 || int(s.kind) >= kShapeKindCount)
        s.kind = ShapeKind::Rectangle;
    s.width = limited(s.width, 0.005, 8.0, 0.5);
    s.height = limited(s.height, 0.005, 8.0, 0.3);
    s.gradientAngle = limited(s.gradientAngle, 0.0, 360.0, 90.0);
    s.strokeWidth = limited(s.strokeWidth, 0.0, 0.25, 0.0);
    s.dash = limited(s.dash, 0.0, 12.0, 0.0);
    s.radius = limited(s.radius, 0.0, 1.0, 0.0);
    s.sides = std::clamp(s.sides, 3, 24);
    s.inner = limited(s.inner, 0.05, 0.95, 0.5);
    s.glow = limited(s.glow, 0.0, 0.5, 0.0);
    s.drawSeconds = limited(s.drawSeconds, 0.0, 30.0, 0.0);
    std::erase_if(s.points, [](const PathPoint& p) { return !finite(p); });
    if (s.points.size() > kMaxShapePoints)
        s.points.resize(kMaxShapePoints);
    if (s.kind != ShapeKind::Path)
        s.points.clear();
    else if (s.points.size() < 2)
        s.points = defaultMaskPath();
    return s;
}

StickerStyle sanitizedSticker(StickerStyle s)
{
    s.size = limited(s.size, 0.02, 2.0, 0.35);
    s.speed = limited(s.speed, 0.1, 8.0, 1.0);
    return s;
}

std::string shapeKindName(ShapeKind kind)
{
    static const char* const names[] = {"Rectángulo", "Elipse", "Polígono", "Estrella", "Línea",
                                        "Flecha",     "Bocadillo", "Corazón",  "Trazado"};
    static_assert(std::size(names) == kShapeKindCount);
    return names[std::clamp(int(kind), 0, kShapeKindCount - 1)];
}

std::string stickerName(const std::string& source)
{
    if (const BuiltinSticker* builtin = findBuiltinSticker(source))
        return builtin->name;
    // El nombre del archivo sin carpeta ni extensión (UTF-8: solo se buscan separadores ASCII).
    const size_t slash = source.find_last_of("/\\");
    std::string name = slash == std::string::npos ? source : source.substr(slash + 1);
    const size_t dot = name.find_last_of('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

std::vector<PathPoint> simplifyStroke(const std::vector<PathPoint>& points, double tolerance)
{
    if (points.size() < 3)
        return points;
    std::vector<bool> keep(points.size(), false);
    keep.front() = keep.back() = true;
    std::vector<std::pair<size_t, size_t>> pending{{0, points.size() - 1}};
    while (!pending.empty()) {
        const auto [from, to] = pending.back();
        pending.pop_back();
        const PathPoint &a = points[from], &b = points[to];
        const double dx = b.x - a.x, dy = b.y - a.y, length = dx * dx + dy * dy;
        double worst = 0;
        size_t at = from;
        for (size_t i = from + 1; i < to; ++i) {
            // Distancia al tramo (no a la recta): un trazo que vuelve sobre sí mismo se conserva.
            const double t = length > 0 ? std::clamp(((points[i].x - a.x) * dx + (points[i].y - a.y) * dy) / length, 0.0, 1.0) : 0.0;
            const double d = std::hypot(points[i].x - a.x - t * dx, points[i].y - a.y - t * dy);
            if (d > worst)
                worst = d, at = i;
        }
        if (worst > tolerance) {
            keep[at] = true;
            pending.push_back({from, at});
            pending.push_back({at, to});
        }
    }
    std::vector<PathPoint> out;
    for (size_t i = 0; i < points.size(); ++i)
        if (keep[i])
            out.push_back({points[i].x, points[i].y});
    return out;
}

std::vector<PathPoint> smoothPath(std::vector<PathPoint> points, bool closed)
{
    const size_t n = points.size();
    if (n < 3)
        return points;
    const std::vector<PathPoint> source = points;
    for (size_t i = 0; i < n; ++i) {
        const PathPoint& prev = source[closed || i > 0 ? (i + n - 1) % n : i];
        const PathPoint& next = source[closed || i + 1 < n ? (i + 1) % n : i];
        const double tx = (next.x - prev.x) / 6.0, ty = (next.y - prev.y) / 6.0;
        points[i].inX = -tx, points[i].inY = -ty;
        points[i].outX = tx, points[i].outY = ty;
    }
    return points;
}

DrawnShape shapeFromDrawing(const std::vector<PathPoint>& canvasPoints, bool closed, int canvasWidth, int canvasHeight,
                            ShapeStyle style)
{
    DrawnShape out;
    out.style = std::move(style);
    out.style.kind = ShapeKind::Path;
    out.style.closed = closed;
    out.style.points.clear();
    if (canvasPoints.empty() || canvasWidth <= 0 || canvasHeight <= 0)
        return out;
    double left = canvasPoints.front().x, right = left, top = canvasPoints.front().y, bottom = top;
    for (const PathPoint& p : canvasPoints) {
        left = std::min(left, p.x), right = std::max(right, p.x);
        top = std::min(top, p.y), bottom = std::max(bottom, p.y);
    }
    const double w = std::max(right - left, 0.02 * canvasHeight), h = std::max(bottom - top, 0.02 * canvasHeight);
    const double cx = (left + right) / 2, cy = (top + bottom) / 2;
    std::vector<PathPoint> points = canvasPoints;
    for (PathPoint& p : points)
        p.x -= cx, p.y -= cy;
    out.style.points = normalized(std::move(points), w, h);
    out.style.width = w / canvasHeight;
    out.style.height = h / canvasHeight;
    out.style = sanitizedShape(out.style);
    out.x = (cx - canvasWidth / 2.0) / canvasWidth;
    out.y = (cy - canvasHeight / 2.0) / canvasHeight;
    return out;
}

// ---- Catálogos ----

namespace {

constexpr std::uint32_t kViolet = 0xFF7C6CFF, kWhite = 0xFFFFFFFF, kYellow = 0xFFFFD23F, kRed = 0xFFFF3D57,
                        kGreen = 0xFF2BD97C, kBlue = 0xFF2E8BFF, kInk = 0xFF101420;

ShapeStyle filled(ShapeKind kind, double w, double h, std::uint32_t fill = kViolet)
{
    ShapeStyle s;
    s.kind = kind;
    s.width = w;
    s.height = h;
    s.fill = fill;
    return s;
}

// Solo contorno.
ShapeStyle outlined(ShapeKind kind, double w, double h, std::uint32_t color, double thickness)
{
    ShapeStyle s = filled(kind, w, h, 0);
    s.stroke = color;
    s.strokeWidth = thickness;
    return s;
}

// Trazado abierto suave (o de rectas) que se dibuja al empezar.
ShapeStyle drawn(std::vector<PathPoint> points, bool smooth, double w, double h, std::uint32_t color, double thickness,
                 double seconds)
{
    ShapeStyle s = outlined(ShapeKind::Path, w, h, color, thickness);
    s.points = smooth ? smoothPath(std::move(points), false) : std::move(points);
    s.closed = false;
    s.drawSeconds = seconds;
    return s;
}

std::vector<ShapePreset> buildShapes()
{
    std::vector<ShapePreset> list;
    auto add = [&](const char* id, const char* name, const char* category, ShapeStyle style) -> ShapePreset& {
        ShapePreset p;
        p.id = id;
        p.name = name;
        p.category = category;
        p.style = std::move(style);
        list.push_back(std::move(p));
        return list.back();
    };
    auto animate = [](ShapePreset& p, const char* in, const char* out = "", const char* combo = "", double comboSeconds = 0.0) {
        p.animations = {TemplateAnimation{in, 0.0}, TemplateAnimation{out, 0.0}, TemplateAnimation{combo, comboSeconds}};
    };
    const char *basic = "Básicas", *arrows = "Flechas y líneas", *speech = "Bocadillos", *mark = "Resaltar", *back = "Fondos";

    add("rectangulo", "Rectángulo", basic, filled(ShapeKind::Rectangle, 0.55, 0.32));
    ShapeStyle s = filled(ShapeKind::Rectangle, 0.55, 0.32);
    s.radius = 0.35;
    add("redondeado", "Rectángulo redondeado", basic, s);
    add("circulo", "Círculo", basic, filled(ShapeKind::Ellipse, 0.4, 0.4));
    s = filled(ShapeKind::Polygon, 0.44, 0.38);
    s.sides = 3;
    add("triangulo", "Triángulo", basic, s);
    s.sides = 4;
    s.width = 0.4, s.height = 0.4;
    add("rombo", "Rombo", basic, s);
    s.sides = 5;
    add("pentagono", "Pentágono", basic, s);
    s.sides = 6;
    s.width = 0.44;
    add("hexagono", "Hexágono", basic, s);
    s = filled(ShapeKind::Star, 0.42, 0.4, kYellow);
    s.inner = 0.45;
    add("estrella", "Estrella", basic, s);
    s.sides = 4;
    s.inner = 0.25;
    s.width = 0.4;
    s.glow = 0.12;
    s.glowColor = 0xB0FFD23F;
    add("destello", "Destello", basic, s);
    add("corazon", "Corazón", basic, filled(ShapeKind::Heart, 0.42, 0.38, kRed));
    add("anillo", "Anillo", basic, outlined(ShapeKind::Ellipse, 0.4, 0.4, kWhite, 0.035));

    add("linea", "Línea", arrows, outlined(ShapeKind::Line, 0.7, 0.02, kWhite, 0.008));
    s = outlined(ShapeKind::Line, 0.7, 0.02, kWhite, 0.008);
    s.dash = 3.0;
    add("discontinua", "Línea discontinua", arrows, s);
    animate(add("flecha", "Flecha", arrows, filled(ShapeKind::Arrow, 0.5, 0.24, kYellow)), "slideRight", "fade");
    add("flecha-trazo", "Flecha dibujada", arrows,
        drawn({{-0.5, 0.0}, {0.5, 0.0}, {0.22, -0.5}, {0.5, 0.0}, {0.22, 0.5}}, false, 0.45, 0.18, kWhite, 0.014, 0.8));
    add("flecha-curva", "Flecha curva", arrows,
        drawn({{-0.5, 0.45, 0, 0, 0.05, -0.55}, {0.42, -0.2, -0.35, -0.38, 0, 0}, {0.27, -0.2}, {0.42, -0.2}, {0.37, -0.42}}, false,
              0.5, 0.32, kYellow, 0.014, 0.9));

    s = filled(ShapeKind::Bubble, 0.58, 0.38, kWhite);
    s.radius = 0.4;
    s.inner = 0.24;
    s.shadow = true;
    animate(add("bocadillo", "Bocadillo", speech, s), "pop", "fade");
    s.fill = kBlue;
    s.fill2 = 0xFF7C6CFF;
    s.radius = 1.0;
    animate(add("bocadillo-color", "Bocadillo de color", speech, s), "elastic", "fade");
    s = outlined(ShapeKind::Bubble, 0.58, 0.38, kWhite, 0.012);
    s.radius = 0.2;
    s.inner = 0.24;
    s.drawSeconds = 0.8;
    add("bocadillo-trazo", "Bocadillo dibujado", speech, s);

    s = outlined(ShapeKind::Rectangle, 0.6, 0.34, kYellow, 0.012);
    s.drawSeconds = 0.8;
    add("marco", "Marco", mark, s);
    // Vuelta a mano alrededor de algo: empieza y acaba cruzándose.
    add("circulo-mano", "Círculo a mano", mark,
        drawn({{0.18, -0.46}, {-0.22, -0.48}, {-0.48, -0.18}, {-0.44, 0.24}, {-0.06, 0.48}, {0.34, 0.4}, {0.5, 0.06},
               {0.38, -0.32}, {0.0, -0.5}, {-0.2, -0.4}},
              true, 0.55, 0.34, kRed, 0.012, 0.8));
    // Dos pasadas rápidas bajo una palabra.
    add("subrayado", "Subrayado", mark,
        drawn({{-0.5, 0.1}, {0.0, -0.35}, {0.5, -0.2}, {0.1, 0.1}, {-0.25, 0.5}, {0.3, 0.3}}, true, 0.6, 0.09, kYellow, 0.012,
              0.7))
        .y = 0.15;
    add("visto", "Visto", mark, drawn({{-0.5, 0.05}, {-0.15, 0.5}, {0.5, -0.5}}, false, 0.3, 0.24, kGreen, 0.03, 0.5));
    animate(add("resaltador", "Resaltador", mark, filled(ShapeKind::Rectangle, 0.7, 0.11, 0x80FFE259)), "wipeRight", "wipeLeft");
    animate(add("punto", "Punto que late", mark, filled(ShapeKind::Ellipse, 0.08, 0.08, kRed)), "pop", "fade", "heartbeat");

    auto background = [&](const char* id, const char* name, ShapeStyle style) {
        add(id, name, back, std::move(style)).fullWidth = true;
    };
    background("fondo-color", "Color liso", filled(ShapeKind::Rectangle, 16.0 / 9.0, 1.0, kInk));
    s = filled(ShapeKind::Rectangle, 16.0 / 9.0, 1.0, 0xFF2459E0);
    s.fill2 = 0xFF8E2DE2;
    s.gradientAngle = 35.0;
    background("fondo-degradado", "Degradado frío", s);
    s.fill = 0xFFFFB347;
    s.fill2 = 0xFFE8345A;
    background("fondo-calido", "Degradado cálido", s);
    s = filled(ShapeKind::Rectangle, 16.0 / 9.0, 0.22, 0xC0101420);
    background("franja", "Franja inferior", s);
    list.back().y = 0.34;
    animate(list.back(), "fadeUp", "fadeDown");
    // De casi transparente (con alfa 0 no habría relleno) a oscuro.
    s = filled(ShapeKind::Rectangle, 16.0 / 9.0, 0.5, 0x01101420);
    s.fill2 = 0xE0101420;
    background("sombra-inferior", "Sombra inferior", s);
    list.back().y = 0.25;
    return list;
}

} // namespace

const std::vector<ShapePreset>& shapePresets()
{
    static const std::vector<ShapePreset> list = buildShapes();
    return list;
}

const ShapePreset* findShapePreset(const std::string& id)
{
    const auto& list = shapePresets();
    const auto it = std::find_if(list.begin(), list.end(), [&](const ShapePreset& p) { return p.id == id; });
    return it == list.end() ? nullptr : &*it;
}

const std::vector<BuiltinSticker>& builtinStickers()
{
    // Los dibujos están en render/stickers (los genera scripts/generar-stickers.py).
    const char *react = "Reacciones", *signs = "Señales", *social = "Redes", *party = "Celebración", *decor = "Decoración";
    static const std::vector<BuiltinSticker> list{
        {"corazon", "Corazón", react},
        {"me-gusta", "Me gusta", react},
        {"cara-feliz", "Cara feliz", react},
        {"estrella", "Estrella", react},
        {"visto", "Visto bueno", signs, 0.3},
        {"error", "Equis", signs, 0.3},
        {"atencion", "Atención", signs},
        {"flecha-abajo", "Flecha abajo", signs, 0.3},
        {"flecha-derecha", "Flecha derecha", signs, 0.3},
        {"circulo-rojo", "Círculo rojo", signs, 0.45},
        {"campana", "Campana", social, 0.3},
        {"reproducir", "Reproducir", social, 0.3},
        {"clic", "Clic", social, 0.3},
        {"grabando", "Grabando", social, 0.16},
        {"confeti", "Confeti", party, 1.0},
        {"fuegos", "Fuegos artificiales", party, 0.7},
        {"globos", "Globos", party, 0.6},
        {"destellos", "Destellos", decor, 0.5},
        {"ondas", "Ondas", decor, 0.4},
        {"cargando", "Cargando", decor, 0.2},
    };
    return list;
}

const BuiltinSticker* findBuiltinSticker(const std::string& source)
{
    const std::string prefix = kBuiltinStickerPrefix;
    if (source.rfind(prefix, 0) != 0)
        return nullptr;
    const std::string id = source.substr(prefix.size());
    const auto& list = builtinStickers();
    const auto it = std::find_if(list.begin(), list.end(), [&](const BuiltinSticker& b) { return b.id == id; });
    return it == list.end() ? nullptr : &*it;
}

} // namespace movix::core
