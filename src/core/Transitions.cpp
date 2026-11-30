#include "core/Transitions.h"

namespace movix::core {

const std::vector<TransitionDef>& transitionCatalog()
{
    static const char* kFade = "Disolvencias";
    static const char* kWipe = "Barridos";
    static const char* kShape = "Formas";
    static const char* kMove = "Movimiento";
    static const char* kSpace = "3D";
    static const char* kWarp = "Distorsión";
    static const char* kLight = "Luz";
    static const char* kDigital = "Digital y retro";
    static const std::vector<TransitionDef> catalog{
        {"FadeColor", "Fundido por color", kFade},
        {"FadeGrayscale", "Fundido en gris", kFade},
        {"Dreamy", "Ensoñación", kFade},
        {"DreamyZoom", "Zoom de ensueño", kFade},
        {"ColorDistance", "Disolvencia por color", kFade},
        {"ColorPhase", "Fases de color", kFade},
        {"MultiplyBlend", "Multiplicar", kFade},
        {"PerlinDissolve", "Disolvencia con ruido", kFade},
        {"NoiseDissolve", "Granulado", kFade},
        {"Crosshatch", "Trama cruzada", kFade},
        {"LuminanceMelt", "Derretido por luz", kFade},
        {"InkBleed", "Tinta", kFade},

        {"DirectionalWipe", "Barrido suave", kWipe},
        {"RadialWipe", "Barrido radial", kWipe},
        {"ClockWipe", "Reloj", kWipe},
        {"Pinwheel", "Molinete", kWipe},
        {"WindowBlinds", "Persianas", kWipe},
        {"WindowSlices", "Franjas", kWipe},
        {"Wind", "Viento", kWipe},
        {"SquaresWipe", "Barrido en cuadros", kWipe},
        {"RandomSquares", "Cuadros al azar", kWipe},
        {"HorizontalOpen", "Abrir en horizontal", kWipe},
        {"HorizontalClose", "Cerrar en horizontal", kWipe},
        {"VerticalOpen", "Abrir en vertical", kWipe},
        {"VerticalClose", "Cerrar en vertical", kWipe},
        {"CurtainRise", "Telón", kWipe},
        {"PaperTear", "Papel rasgado", kWipe},

        {"CircleOpen", "Círculo", kShape},
        {"CircleIris", "Iris circular", kShape},
        {"DiamondWipe", "Rombo", kShape},
        {"StarWipe", "Estrella", kShape},
        {"HeartWipe", "Corazón", kShape},
        {"BowTieHorizontal", "Pajarita", kShape},
        {"PolkaDotsCurtain", "Cortina de puntos", kShape},
        {"RectangleCover", "Rectángulo", kShape},
        {"Hexagonalize", "Hexágonos", kShape},
        {"Puzzle", "Rompecabezas", kShape},

        {"Directional", "Desplazamiento", kMove},
        {"DirectionalEased", "Desplazamiento suave", kMove},
        {"DirectionalScaled", "Desplazamiento con escala", kMove},
        {"SlideAwayRight", "Salida a la derecha", kMove},
        {"Slides", "Encoger hacia arriba", kMove},
        {"LeftRight", "Entrar por el costado", kMove},
        {"TopBottom", "Entrar desde abajo", kMove},
        {"SplitSlideInOutHorizontal", "División horizontal", kMove},
        {"SplitSlideInOutVertical", "División vertical", kMove},
        {"WhipPan", "Paneo rápido", kMove},
        {"SimpleZoom", "Acercamiento", kMove},
        {"SimpleZoomOut", "Alejamiento", kMove},
        {"CrossZoom", "Zoom cruzado", kMove},
        {"RotateScaleFade", "Girar y encoger", kMove},
        {"Rolls", "Girar desde la esquina", kMove},
        {"Squeeze", "Aplastar", kMove},
        {"Bounce", "Rebote", kMove},

        {"Cube", "Cubo", kSpace},
        {"Doorway", "Portal", kSpace},
        {"Swap", "Intercambio", kSpace},
        {"GridFlip", "Giro en cuadrícula", kSpace},
        {"BookFlip", "Libro", kSpace},
        {"InvertedPageCurl", "Pasar página", kSpace},
        {"StereoViewer", "Visor estereoscópico", kSpace},
        {"Tunnel", "Túnel", kSpace},

        {"Swirl", "Remolino", kWarp},
        {"Vortex", "Vórtice de partículas", kWarp},
        {"WaterDrop", "Gota de agua", kWarp},
        {"Ripple", "Ondas", kWarp},
        {"CrossWarp", "Deformación cruzada", kWarp},
        {"DirectionalWarp", "Deformación dirigida", kWarp},
        {"Morph", "Fusión líquida", kWarp},
        {"CrazyParametricFun", "Ondas paramétricas", kWarp},
        {"ButterflyWaveScrawler", "Aleteo", kWarp},
        {"FlyEye", "Ojo de mosca", kWarp},
        {"Fisheye", "Ojo de pez", kWarp},
        {"Kaleidoscope", "Caleidoscopio", kWarp},
        {"DoomMelt", "Derretido en columnas", kWarp},
        {"Shatter", "Cristal roto", kWarp},

        {"Overexposure", "Sobreexposición", kLight},
        {"FlashFade", "Destello", kLight},
        {"LightRays", "Rayos de luz", kLight},
        {"LensFlare", "Destello de lente", kLight},
        {"FilmBurn", "Película quemada", kLight},
        {"UndulatingBurnOut", "Quemado ondulante", kLight},

        {"Pixelize", "Pixelado", kDigital},
        {"Mosaic", "Mosaico giratorio", kDigital},
        {"GlitchMemories", "Recuerdos con fallas", kDigital},
        {"GlitchDisplace", "Desplazamiento digital", kDigital},
        {"TvStatic", "Estática de televisor", kDigital},
        {"TvTurnOff", "Apagar el televisor", kDigital},
        {"VhsTracking", "Rebobinado VHS", kDigital},
        {"ColorWrap", "Colores desfasados", kDigital},
    };
    return catalog;
}

const TransitionDef* findTransition(std::string_view id)
{
    for (const TransitionDef& d : transitionCatalog())
        if (d.id == id)
            return &d;
    return nullptr;
}

} // namespace movix::core
