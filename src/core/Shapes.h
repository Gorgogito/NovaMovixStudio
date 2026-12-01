#pragma once

#include "core/Project.h"
#include "core/TitleTemplates.h"

#include <string>
#include <vector>

// Geometría de las formas, dibujo a mano y catálogos de formas y stickers incluidos.
namespace movix::core {

// Contorno de la forma como puntos de Bézier en el sistema de su caja (−0,5..0,5 de ancho y alto).
// La línea es abierta; el resto, cerradas; el trazado, según `closed`.
std::vector<PathPoint> shapeOutline(const ShapeStyle& style);
bool shapeIsClosed(const ShapeStyle& style);

// La misma forma convertida en trazado, para editar sus puntos.
ShapeStyle toPathShape(const ShapeStyle& style);

// Llevan los valores a sus límites.
ShapeStyle sanitizedShape(ShapeStyle style);
StickerStyle sanitizedSticker(StickerStyle style);

// Nombres que se muestran: el del tipo de forma y el del sticker (el incluido o su archivo).
std::string shapeKindName(ShapeKind kind);
std::string stickerName(const std::string& source);

// --- Dibujo ---
// Quita los puntos de un trazo a mano que no se apartan más de `tolerance` de la línea que los une
// (Ramer–Douglas–Peucker). Solo usa las posiciones.
std::vector<PathPoint> simplifyStroke(const std::vector<PathPoint>& points, double tolerance);
// Tangentes que dan una curva suave por todos los puntos (Catmull-Rom).
std::vector<PathPoint> smoothPath(std::vector<PathPoint> points, bool closed);

// Trazado hecho de puntos en píxeles del lienzo (con sus tangentes): su caja es la que ocupan, y
// `x`, `y` el desplazamiento del clip que lo deja donde se dibujó. `style` da la apariencia.
struct DrawnShape {
    ShapeStyle style;
    double x = 0.0;
    double y = 0.0;
};
DrawnShape shapeFromDrawing(const std::vector<PathPoint>& canvasPoints, bool closed, int canvasWidth, int canvasHeight,
                            ShapeStyle style);

// --- Catálogos ---
struct ShapePreset {
    std::string id;
    std::string name;
    std::string category;
    ShapeStyle style;
    double x = 0.0;
    double y = 0.0;
    double rotation = 0.0;
    double seconds = 5.0;
    bool fullWidth = false; // su ancho es siempre el del cuadro
    std::vector<TemplateAnimation> animations;
};
const std::vector<ShapePreset>& shapePresets();
const ShapePreset* findShapePreset(const std::string& id);

// Sticker incluido en la aplicación: StickerStyle::source es «nova:<id>».
struct BuiltinSticker {
    std::string id;
    std::string name;
    std::string category;
    double size = 0.35;
};
const std::vector<BuiltinSticker>& builtinStickers();
const BuiltinSticker* findBuiltinSticker(const std::string& source); // «nova:<id>»
inline constexpr const char* kBuiltinStickerPrefix = "nova:";

} // namespace movix::core
