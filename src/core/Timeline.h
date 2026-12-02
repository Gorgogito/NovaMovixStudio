#pragma once

#include "core/Project.h"

#include <algorithm>
#include <vector>

// Evaluación de la línea de tiempo: qué se ve y qué se oye en cada instante. La usan por igual
// la vista previa y la exportación, de modo que ambas producen exactamente lo mismo.
namespace movix::core {

// Transformación final de una capa: desplazamiento del centro (fracciones del lienzo), escala
// sobre el ajuste al lienzo y rotación en grados.
struct LayerTransform {
    double x = 0.0;
    double y = 0.0;
    double scale = 1.0;
    double rotation = 0.0;
    // Punto de la capa (0..1) alrededor del cual se escala y se gira (ver core::Transform).
    double anchorX = 0.5;
    double anchorY = 0.5;
    bool flipX = false; // espejo horizontal y vertical
    bool flipY = false;
    // Estabilización, en el sistema de la propia capa: desplazamiento en fracciones de su tamaño,
    // giro en grados y acercamiento alrededor de su centro.
    double stabX = 0.0;
    double stabY = 0.0;
    double stabRotation = 0.0;
    double stabZoom = 1.0;
    bool operator==(const LayerTransform&) const = default;
};

// Transformación de la capa de un clip en el fotograma `rel`, que muestra el instante `sourceTime`
// de un medio de relación de aspecto `aspect`.
LayerTransform layerTransformAt(const Clip& c, FramePos rel, TimeUs sourceTime, double aspect);

// Colocación de una capa en un lienzo, en píxeles con la y hacia abajo.
struct LayerPlacement {
    double centerX = 0.0;
    double centerY = 0.0;
    double halfWidth = 0.0;
    double halfHeight = 0.0;
    double rotation = 0.0; // grados, sentido horario
};
// `fitWidth` × `fitHeight`: tamaño de la capa ajustada al lienzo, sin escala.
LayerPlacement placeLayer(const LayerTransform& t, double canvasWidth, double canvasHeight, double fitWidth, double fitHeight);

// Parte visible de la capa en coordenadas de la propia capa (0..1); la usan los barridos.
struct CropRect {
    double left = 0.0;
    double top = 0.0;
    double right = 1.0;
    double bottom = 1.0;
};

// Máscara evaluada en un fotograma (ver core::Mask).
struct LayerMask {
    MaskShape shape = MaskShape::None;
    bool invert = false;
    double x = 0.5, y = 0.5, width = 0.6, height = 0.6, rotation = 0.0, feather = 0.02;
    MaskMode mode = MaskMode::Add;
    std::vector<PathPoint> points; // solo en las de forma libre
    bool operator==(const LayerMask&) const = default;
};

struct VideoLayer {
    Id clipId = kNoId;
    // Identifica la aparición concreta del clip (dentro de un compuesto, la del compuesto y la
    // del clip): un lector de medios por aparición.
    std::uint64_t instance = 0;
    Id mediaId = kNoId;
    const MediaItem* media = nullptr;  // nullptr en títulos y generadores
    const TitleStyle* title = nullptr; // solo en títulos
    const OfxEffect* generator = nullptr; // solo en generadores OpenFX
    const ShapeStyle* shape = nullptr;     // solo en formas
    double shapeProgress = 1.0;            // parte de su trazo ya dibujada (0..1)
    const StickerStyle* sticker = nullptr; // solo en stickers
    double stickerSeconds = 0.0;           // instante de su animación
    int titleChars = -1;               // máquina de escribir: caracteres visibles (−1 = todos)
    int titleWord = -1;                // subtítulos dinámicos: la palabra que se dice (−1 = ninguna)
    int trackIndex = 0;                // 0 = V1 (capa inferior)
    TimeUs sourceTime = 0;             // instante del medio que corresponde al fotograma
    LayerTransform transform;
    // Desenfoque de movimiento: la transformación del clip mientras el obturador está abierto, en
    // instantes repartidos desde este fotograma (vacío si no se mueve). El primero es el del
    // fotograma; lo que cada uno se aparta de él se suma a `transform`.
    std::vector<LayerTransform> motion;
    double opacity = 1.0;
    CropRect crop;
    // Corrección de color: `grade` (nullptr si no hay) mezclada con `gradeTo` en la proporción
    // `gradeMix` entre dos keyframes de color.
    const ColorGrade* grade = nullptr;
    const ColorGrade* gradeTo = nullptr;
    double gradeMix = 0.0;
    ChromaKey chromaKey;
    std::vector<LayerMask> masks;
    const AiMatte* matte = nullptr; // mate de IA (el instante es el de `sourceTime`)
    // Caras pixeladas: `faceBlur` si el clip las oculta (su imagen se necesita en memoria) y las
    // zonas de este fotograma.
    bool faceBlur = false;
    std::vector<FaceRegion> faces;
    int faceBlocks = 7;
    FaceMode faceMode = FaceMode::Pixelate;
    double faceSmooth = 0.6, faceShine = 0.5;
    std::string faceSkin; // mapa de piel del retoque (video en grises) y su instante inicial
    TimeUs faceSkinStart = 0;
    // Reiluminación con profundidad (la imagen se necesita en memoria); el instante del mapa es el de `sourceTime`.
    const Relight* relight = nullptr;
    // Clavado a un plano: esquinas de la capa en el lienzo (fracciones) si `pinned`; sustituye a la transformación.
    bool pinned = false;
    std::array<double, 8> pin{};
    // Efectos OpenFX del clip (nullptr si no tiene) y el fotograma dentro del clip que se evalúa.
    const std::vector<OfxEffect>* ofx = nullptr;
    FramePos clipFrame = 0;
    std::vector<FxState> effects; // efectos propios en este fotograma
    double effectTime = 0.0;      // segundos desde el inicio del clip (efectos con movimiento)
    BlendMode blend = BlendMode::Normal;
    double denoise = 0.0; // reducción de ruido de la imagen (0..1)
    double lens = 0.0;    // corrección de lente (ver VideoFix)
    double gain = 1.0;    // ganancia contra el parpadeo en este fotograma
    // Clip compuesto: capas de su secuencia en el fotograma que corresponde (de abajo arriba).
    bool compound = false;
    std::vector<VideoLayer> nested;
    // Transición OpenFX: en `nested`, la capa saliente y la entrante tal cual (sin transición). El
    // plugin las mezcla con el progreso `transitionProgress` (0..1) en el fotograma
    // `transitionFrame` de la transición.
    const OfxEffect* transition = nullptr;
    // Transición de la GPU: las mismas dos capas en `nested`, que el compositor mezcla.
    const std::string* shaderTransition = nullptr;
    double transitionProgress = 0.0;
    FramePos transitionFrame = 0;
    // Capa de ajuste: no tiene imagen propia; recibe la composición de lo que hay debajo.
    bool adjustment = false;
    // Mate de pista: en `nested`, las capas del clip; en `matteSource`, las de la pista de encima,
    // que las recortan (ver TrackMatte).
    TrackMatte trackMatte = TrackMatte::None;
    std::vector<VideoLayer> matteSource;
};

inline constexpr int kMaxNesting = 8; // profundidad máxima de clips compuestos que se evalúa

struct AnimationPose;
// Suma a la capa lo que añade una animación (ver core/Animations.h).
void applyPose(const AnimationPose& pose, VideoLayer& layer);

// Capas visibles en el fotograma `frame`, de abajo arriba (dentro de una transición, la entrante
// va encima de la saliente). Omite pistas ocultas y clips desactivados.
std::vector<VideoLayer> videoLayersAt(const Project& p, FramePos frame);

struct AudioSegment {
    Id clipId = kNoId;
    std::uint64_t instance = 0; // ver VideoLayer::instance
    const MediaItem* media = nullptr;
    TimeUs timelineStart = 0; // intersección del clip con el intervalo pedido
    TimeUs timelineEnd = 0;
    TimeUs sourceStart = 0;   // instante del medio en `timelineStart` (negativo = antes del medio)
    // Velocidad variable o al revés: instante del medio en `timelineEnd`; el tramo se recorre
    // linealmente de sourceStart a sourceEnd (puede ir hacia atrás) sin conservar el tono.
    TimeUs sourceEnd = kNoTime;
    double speed = 1.0;
    float gainStart = 1.0f;   // ganancia total al principio y al final del tramo (rampa lineal)
    float gainEnd = 1.0f;
    double denoise = 0.0;     // reducción de ruido del clip (0..1)
    AudioEffectParams effects; // ecualizador y compresor del clip
    // Pista de la secuencia evaluada por la que suena (en un compuesto, la del compuesto) y balance
    // estéreo acumulado de las pistas: ganancia de cada canal.
    Id trackId = kNoId;
    float left = 1.0f;
    float right = 1.0f;

    bool varispeed() const { return sourceEnd != kNoTime; }
    // Instante de la línea de tiempo en que suena el instante `source` del medio.
    TimeUs timelineFor(TimeUs source) const;
};

// Tramos de audio que suenan en [t0, t1): clips de pistas de audio y el audio de los clips de
// video (salvo pistas silenciadas o audio separado). Incluye volumen de pista y de clip,
// fundidos y el fundido cruzado de las transiciones.
std::vector<AudioSegment> audioSegmentsIn(const Project& p, TimeUs t0, TimeUs t1);

// Cuadrícula de la vista multicámara (Project::multicamGrid): ángulo a ángulo de izquierda a derecha
// y de arriba abajo. Las medidas son fracciones del lienzo.
struct MulticamGrid {
    int cols = 1;
    int rows = 1;
    struct Rect {
        double x = 0, y = 0, width = 1, height = 1;
    };
    double scale() const { return 1.0 / double(std::max(cols, rows)); } // escala de cada ángulo
    Rect cell(int angle) const;  // celda del ángulo
    Rect image(int angle) const; // parte de la celda que ocupa su imagen (centrada)
    int angleAt(double x, double y, int angles) const; // −1 fuera de las imágenes
};
MulticamGrid multicamGridFor(int angles);

// Partes de una transición en un corte: [corte - before, corte + after).
struct TransitionSpan {
    FramePos before = 0;
    FramePos after = 0;
};
TransitionSpan transitionSpan(const TransitionIn& t);
// Primer fotograma de la transición de entrada del clip (el 0 de los keyframes de una OpenFX).
FramePos transitionStart(const Clip& c);
// Tramo [primero, último] del medio que llega a verse de un clip de la pista, contando lo que
// asoma en sus transiciones.
std::pair<TimeUs, TimeUs> shownSourceRange(const ProjectSettings& s, const Track& t, const Clip& c, TimeUs mediaDuration);
// ¿El clip pixela caras pero usa un tramo del medio sin analizar (ahí se verían)?
bool facesNeedAnalysis(const Project& p, const Track& t, const Clip& c);
// Efecto de una transición propia con avance `t` (0..1) sobre la capa saliente y la entrante, y
// cuáles hay que dibujar. Las OpenFX y las de la GPU no cambian las capas.
void applyTransition(TransitionType type, double t, VideoLayer& outgoing, VideoLayer& incoming, bool& drawOutgoing,
                     bool& drawIncoming);

} // namespace movix::core
