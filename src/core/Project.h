#pragma once

#include "core/Animated.h"
#include "core/ClipEffects.h"
#include "core/Effects.h"
#include "core/Faces.h"
#include "core/VideoFix.h"
#include "media/AudioEffectParams.h"
#include "media/Time.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace movix::core {

using Id = std::uint64_t;
inline constexpr Id kNoId = 0;

// Posición o duración en fotogramas a la velocidad del proyecto. Las ediciones de la línea de
// tiempo trabajan siempre en fotogramas enteros: así no se acumulan errores de redondeo.
using FramePos = std::int64_t;

struct Rational {
    std::int64_t num = 30;
    std::int64_t den = 1;
    double value() const { return den ? double(num) / double(den) : 0.0; }
    bool operator==(const Rational&) const = default;
};

// Espacio de color de trabajo y de salida del proyecto.
enum class ColorMode {
    SDR, // Rec.709, gamma BT.1886
    PQ,  // HDR10: Rec.2020 con PQ (SMPTE ST 2084)
    HLG, // Rec.2020 con HLG (ARIB STD-B67)
};

struct ProjectSettings {
    int width = 1920;
    int height = 1080;
    Rational frameRate{30, 1};
    int sampleRate = 48000;
    int channels = 2;
    ColorMode colorMode = ColorMode::SDR;
    bool linearLight = false; // componer (fusión, opacidad, fundidos) en luz lineal

    // Instante (µs) en que empieza el fotograma `f`.
    TimeUs frameToTime(FramePos f) const;
    // Fotograma que contiene el instante `t` (redondeo hacia abajo, tolerante a ±1 µs).
    FramePos timeToFrame(TimeUs t) const;
    // Número de fotogramas completos que caben en `duration`.
    FramePos framesIn(TimeUs duration) const;
    TimeUs frameDuration() const { return frameToTime(1); }
    bool operator==(const ProjectSettings&) const = default;
};

// Archivo importado en el proyecto (la "biblioteca de medios").
struct TranscriptWord {
    TimeUs start = 0;
    TimeUs end = 0;
    std::string text;         // sin espacios alrededor; incluye la puntuación pegada a la palabra
    float probability = 1.0f; // confianza del reconocedor (0..1)
    bool operator==(const TranscriptWord&) const = default;
};

// Transcripción del audio de un medio, en tiempos del medio (ver core/Transcript.h).
struct Transcript {
    std::string language; // código ISO 639-1 detectado o pedido ("es", "en"...)
    std::string model;    // modelo que la generó (informativo)
    std::vector<TranscriptWord> words; // ordenadas por `start`
    bool operator==(const Transcript&) const = default;
};

// Referencia compartida e inmutable que se compara por contenido.
struct TranscriptRef : std::shared_ptr<const Transcript> {
    using std::shared_ptr<const Transcript>::shared_ptr;
    TranscriptRef(std::shared_ptr<const Transcript> p) : std::shared_ptr<const Transcript>(std::move(p)) {}
    bool operator==(const TranscriptRef& o) const { return get() == o.get() || (get() && o.get() && *get() == *o.get()); }
};

struct MediaItem {
    Id id = kNoId;
    std::string path;      // ruta absoluta UTF-8
    std::string name;      // nombre visible (por defecto, el del archivo)
    TimeUs duration = 0;
    bool hasVideo = false;
    bool hasAudio = false;
    int width = 0;
    int height = 0;
    double frameRate = 0.0;
    bool isStill = false;  // imagen fija: sin duración propia, se puede alargar sin límite
    // Transcripción del audio (inmutable y compartida: las instantáneas del historial no la copian).
    TranscriptRef transcript;
    // Etiquetas puestas a mano (ver core/MediaSearch.h); las automáticas se calculan al vuelo.
    std::vector<std::string> tags;
    // Etiquetas por lo que se ve en la imagen (IA, ver ai/ImageTags.h); se tratan como las automáticas.
    std::vector<std::string> contentTags;
    bool operator==(const MediaItem&) const = default;
};

enum class TrackKind { Video, Audio };

// Transformación de una capa de video sobre el lienzo. La capa parte ajustada al lienzo
// (conservando su aspecto); x/y desplazan su centro en fracciones del ancho/alto del lienzo.
struct Transform {
    Animated x{0.0};
    Animated y{0.0};
    Animated scale{1.0};
    Animated rotation{0.0}; // grados, sentido horario
    Animated opacity{1.0};
    // Recorte de cada borde en fracción del ancho/alto de la capa (0 = sin recorte).
    Animated cropLeft{0.0};
    Animated cropTop{0.0};
    Animated cropRight{0.0};
    Animated cropBottom{0.0};
    // Punto de anclaje en fracciones de la capa (0,5 = centro): la escala y el giro se hacen
    // alrededor de él. Moverlo sin escala ni giro no desplaza la imagen.
    Animated anchorX{0.5};
    Animated anchorY{0.5};
    // Espejo horizontal y vertical de toda la capa (con su recorte y sus máscaras).
    bool flipX = false;
    bool flipY = false;
    bool operator==(const Transform&) const = default;
};

// Animación de entrada o de salida de un título.
enum class TextAnimation { None, Fade, SlideUp, SlideDown, SlideLeft, SlideRight, Zoom, Typewriter };

// Cómo se resalta la palabra que se está diciendo en un título (subtítulos dinámicos): con otro
// color, con un recuadro, coloreando lo ya dicho, mostrando las palabras según se dicen o
// agrandándola.
enum class WordEffect { None, Color, Box, Karaoke, Reveal, Pop };
inline constexpr int kWordEffectCount = 6;

// Estilo de un clip de título (texto generado).
struct TitleStyle {
    std::string text = "Título";
    std::string font = "Segoe UI";
    double size = 0.09;              // altura de letra en fracción del alto del lienzo
    std::uint32_t color = 0xFFFFFFFF; // ARGB
    bool bold = true;
    bool italic = false;
    int align = 1;                   // 0 izquierda, 1 centro, 2 derecha
    double outline = 0.0;            // grosor del contorno en fracción de `size`
    std::uint32_t outlineColor = 0xFF000000;
    bool shadow = true;
    std::uint32_t background = 0;    // ARGB del recuadro de fondo (0 = sin fondo)
    TextAnimation animIn = TextAnimation::None;
    TextAnimation animOut = TextAnimation::None;
    double animSeconds = 0.6;        // duración de cada animación (como mucho, medio clip)
    std::uint32_t color2 = 0;        // segundo color del degradado (0 = texto de un solo color)
    double gradientAngle = 90.0;     // hacia dónde va el degradado: 0 a la derecha, 90 hacia abajo
    double glow = 0.0;               // alcance del brillo en fracción de `size` (0 = sin brillo)
    std::uint32_t glowColor = 0xFF7C6CFF;
    double curve = 0.0;              // arco que sigue el texto en grados (−360..360; + hacia arriba)
    double spacing = 0.0;            // separación añadida entre letras en fracción de `size`
    WordEffect wordEffect = WordEffect::None;
    std::uint32_t highlightColor = 0xFFFFD23F;
    // Segundos desde el inicio del clip en que empieza cada palabra (de la transcripción). Si no hay
    // uno por palabra, se reparten en la duración del clip (ver core/Subtitles.h).
    std::vector<double> wordTimes;
    bool operator==(const TitleStyle&) const = default;
};

// Forma vectorial generada (ver core/Shapes.h).
enum class ShapeKind { Rectangle, Ellipse, Polygon, Star, Line, Arrow, Bubble, Heart, Path };
inline constexpr int kShapeKindCount = 9;
inline constexpr size_t kMaxShapePoints = 300; // de un trazado

// Estilo de un clip de forma. La forma se centra en el lienzo; se mueve, escala y gira con la
// transformación del clip. Las medidas van en fracciones del alto del lienzo.
struct ShapeStyle {
    ShapeKind kind = ShapeKind::Rectangle;
    double width = 0.5;  // de su caja
    double height = 0.3;
    std::uint32_t fill = 0xFF7C6CFF;  // ARGB (alfa 0 = sin relleno)
    std::uint32_t fill2 = 0;          // segundo color del degradado (0 = un solo color)
    double gradientAngle = 90.0;      // como en los títulos: 0 a la derecha, 90 hacia abajo
    std::uint32_t stroke = 0xFFFFFFFF; // color del contorno
    double strokeWidth = 0.0;          // grosor del contorno (0 = sin contorno)
    double dash = 0.0;                 // guiones: su largo en grosores del contorno (0 = continuo)
    double radius = 0.0;               // redondeo de las esquinas (0..1 del máximo)
    int sides = 5;                     // lados del polígono o puntas de la estrella
    double inner = 0.5;                // estrella: radio interior; flecha: punta; bocadillo: pico
    bool shadow = false;
    double glow = 0.0;                 // alcance del brillo (0 = sin brillo)
    std::uint32_t glowColor = 0xFF7C6CFF;
    double drawSeconds = 0.0;          // el trazo se dibuja al empezar el clip (0 = ya dibujado)
    // Forma libre (ShapeKind::Path): puntos de Bézier en el sistema de la caja (−0,5..0,5).
    std::vector<PathPoint> points;
    bool closed = true;
    bool operator==(const ShapeStyle&) const = default;
};

// Sticker animado (Lottie): uno incluido o un archivo del equipo.
struct StickerStyle {
    std::string source;  // «nova:<nombre>» (incluido) o ruta absoluta UTF-8 de un .json o .lot
    double size = 0.35;  // lado mayor en fracción del alto del lienzo
    double speed = 1.0;  // velocidad de su animación
    bool loop = true;    // al terminar vuelve a empezar (si no, se queda en el último dibujo)
    bool operator==(const StickerStyle&) const = default;
};

// Ofx: la hace un plugin OpenFX (TransitionIn::ofx). Shader: una del catálogo de la GPU
// (TransitionIn::shader, ver core/Transitions.h).
enum class TransitionType { None, Dissolve, DipToBlack, WipeLeft, WipeRight, PushLeft, PushRight, SlideLeft, Ofx, Shader };

// Transición desde el clip anterior de la misma pista. Solo tiene efecto si ambos clips son
// contiguos; se centra en el corte y usa material de más allá de los bordes (o lo congela).
struct TransitionIn {
    TransitionType type = TransitionType::None;
    FramePos duration = 0;
    OfxEffect ofx; // TransitionType::Ofx: el plugin y sus parámetros (fijos: el progreso lo pone el anfitrión)
    std::string shader; // TransitionType::Shader: su nombre en el catálogo
    bool active() const { return type != TransitionType::None && duration > 0; }
    bool operator==(const TransitionIn&) const = default;
};

// Mate de pista: el clip se recorta con lo que se ve en la pista de video de encima, que mientras
// tanto no se dibuja. Con el alfa (la forma) o con la luminancia, tal cual o invertidos.
enum class TrackMatte { None, Alpha, AlphaInverted, Luma, LumaInverted };
inline constexpr int kTrackMatteCount = 5;
// Desenfoque de movimiento: ángulo de obturador máximo (360° = abierto todo el fotograma).
inline constexpr double kMaxMotionBlur = 360.0;

// Huecos de animación de un clip: al entrar, al salir y durante todo el clip.
enum class AnimationSlot { In, Out, Combo };
inline constexpr size_t kAnimationSlots = 3;

// Animación predefinida de un clip (catálogo en core/Animations.h).
struct ClipAnimation {
    std::string type;    // nombre en el catálogo ("" = ninguna); una desconocida se conserva y no se dibuja
    FramePos frames = 0; // duración de la entrada o la salida, o de cada ciclo de una combinada
    bool active() const { return !type.empty() && frames > 0; }
    bool operator==(const ClipAnimation&) const = default;
};

struct Clip {
    Id id = kNoId;
    Id mediaId = kNoId;    // kNoId en los clips generados (títulos, generadores) y en los compuestos
    Id sequenceId = kNoId; // clip compuesto: la secuencia que contiene (sourceIn es su instante)
    // Clip multicámara (compuesto con angle ≥ 0): cada pista de video de su secuencia es un ángulo
    // y solo se ve `angle`. El audio es el del ángulo `audioAngle`: −1 = el del ángulo que se ve;
    // 0..V−1 = el de una pista de video; V.. = una pista de audio (V = pistas de video).
    int angle = -1;
    int audioAngle = -1;
    // Vínculo: los clips de una secuencia con el mismo número se mueven, recortan y dividen juntos
    // (un video y su audio separado). kNoId = suelto.
    Id link = kNoId;
    FramePos start = 0;    // posición en la línea de tiempo
    FramePos duration = 0;
    TimeUs sourceIn = 0;   // instante del medio que se ve/oye en `start`
    double speed = 1.0;    // velocidad de reproducción del medio (2 = el doble de rápido)
    // Velocidad variable: con keyframes manda sobre `speed` (su valor sin keyframes es `speed`).
    Animated speedRamp{1.0};
    bool reverse = false;  // el tramo del medio se recorre de atrás hacia delante
    bool freeze = false;   // fotograma congelado: todo el clip muestra el instante `sourceIn`
    bool enabled = true;

    Transform transform;
    Animated volume{1.0};  // ganancia lineal del audio del clip
    FramePos fadeIn = 0;   // fundido de opacidad al entrar/salir (fotogramas)
    FramePos fadeOut = 0;
    FramePos audioFadeIn = 0;
    FramePos audioFadeOut = 0;
    bool audioDetached = false; // el audio de este clip de video se separó a otra pista
    double denoise = 0.0;       // reducción de ruido del audio (0 = ninguna, 1 = máxima)
    AudioEffectParams audioFx; // ecualizador, compresor y normalización (clips de un medio)
    Animated ducking{1.0};      // atenuación automática bajo la voz: multiplica a `volume`
    VideoFix fix;               // ruido, lente, estabilización y parpadeo (clips de un medio)
    std::optional<TitleStyle> title;
    // Generador OpenFX: la imagen la crea el plugin (sin medio); sus parámetros, en fotogramas del clip.
    std::optional<OfxEffect> generator;
    // Capa de ajuste: sin imagen propia; su color, efectos, máscaras, opacidad y fusión se aplican a
    // todo lo que hay en las pistas de debajo.
    bool adjustment = false;
    std::optional<ShapeStyle> shape;
    std::optional<StickerStyle> sticker;
    TrackMatte trackMatte = TrackMatte::None;
    // Desenfoque del movimiento del clip (posición, escala y giro): ángulo de obturador en grados,
    // 0 = sin él.
    double motionBlur = 0.0;
    TransitionIn transitionIn;
    AnimatedGrade color;
    ChromaKey chromaKey;
    std::vector<Mask> masks; // se combinan en orden (ver MaskMode)
    AiMatte matte;           // recorte por IA (se multiplica con las máscaras)
    std::optional<FaceBlur> faces; // caras pixeladas o retocadas (clips de un video o una imagen)
    Relight relight;               // reiluminación con profundidad (clips de video)
    PlanarPin pin;                 // clavado a un plano seguido (clips con imagen)
    std::vector<OfxEffect> ofx; // efectos OpenFX, en orden
    std::vector<ClipEffect> effects; // efectos propios, en orden (después de la corrección de color)
    BlendMode blend = BlendMode::Normal;
    std::array<ClipAnimation, kAnimationSlots> animations; // por AnimationSlot (clips de video)

    const ClipAnimation& animation(AnimationSlot slot) const { return animations[size_t(slot)]; }
    ClipAnimation& animation(AnimationSlot slot) { return animations[size_t(slot)]; }

    FramePos end() const { return start + duration; }
    bool isCompound() const { return sequenceId != kNoId; }
    bool isMulticam() const { return isCompound() && angle >= 0; }
    bool hasRamp() const { return speedRamp.isAnimated(); }
    // Acotada: una curva Bézier puede pasarse de los valores de sus keyframes.
    double speedAt(FramePos rel) const { return hasRamp() ? std::clamp(speedRamp.at(rel), 0.01, 100.0) : speed; }
    // Cuántas imágenes propias tiene: título, generador, capa de ajuste, forma o sticker.
    int syntheticKinds() const
    {
        return int(title.has_value()) + int(generator.has_value()) + int(adjustment) + int(shape.has_value())
               + int(sticker.has_value());
    }
    // Título, generador, capa de ajuste, forma o sticker: sin medio ni secuencia.
    bool isSynthetic() const { return syntheticKinds() > 0; }
    bool isGenerated() const { return isSynthetic() || isCompound(); }
    bool operator==(const Clip&) const = default;
};

// Pista: clips ordenados por `start` y sin solaparse (invariante que mantienen las ediciones).
struct Track {
    Id id = kNoId;
    TrackKind kind = TrackKind::Video;
    std::string name;
    bool muted = false;    // silencia el audio de la pista
    bool hidden = false;   // oculta el video de la pista
    bool locked = false;   // impide editarla
    double volume = 1.0;   // ganancia de la pista (se multiplica por la de cada clip)
    double pan = 0.0;      // balance estéreo: −1 = solo izquierda, 0 = centro, 1 = solo derecha
    std::vector<Clip> clips;
    bool operator==(const Track&) const = default;
};

// Marcador de la línea de tiempo (p. ej. los pulsos detectados en la música).
struct Marker {
    FramePos frame = 0;
    std::string label;
    std::uint32_t color = 0xFFFFC266; // ARGB
    bool operator==(const Marker&) const = default;
};

// Tramo marcado de una secuencia, para exportar solo esa parte: [in, out) en fotogramas. −1 = sin
// marcar (el principio o el final de la secuencia).
struct WorkRange {
    FramePos in = -1;
    FramePos out = -1;
    bool active() const { return in >= 0 || out >= 0; }
    bool operator==(const WorkRange&) const = default;
};

// Secuencia guardada: el contenido de un clip compuesto o, mientras se edita uno, la principal.
struct Sequence {
    Id id = kNoId;
    std::string name;
    std::vector<Track> videoTracks;
    std::vector<Track> audioTracks;
    std::vector<Marker> markers; // ordenados por fotograma, sin repetir
    WorkRange range;
    bool operator==(const Sequence&) const = default;
};

struct Project {
    ProjectSettings settings;
    std::vector<MediaItem> media;
    // Pistas de video: índice 0 = V1, la capa inferior; las siguientes se componen encima.
    std::vector<Track> videoTracks;
    // Pistas de audio: A1, A2...
    std::vector<Track> audioTracks;
    std::vector<Marker> markers; // de la secuencia activa, ordenados por fotograma
    WorkRange range;             // tramo marcado de la secuencia activa
    double masterVolume = 1.0;   // ganancia de la mezcla completa
    // Las pistas de arriba son las de la secuencia que se está editando (`activeSequence`); las
    // demás se guardan en `sequences`. La principal (`mainSequence`) es la que se exporta.
    std::vector<Sequence> sequences;
    Id mainSequence = kNoId;
    Id activeSequence = kNoId;
    std::string activeName;       // nombre de la secuencia activa
    std::vector<Id> sequencePath; // secuencias abiertas antes de la activa (para volver)
    Id nextId = 1;
    // Solo para la vista previa (no se guarda): los clips multicámara muestran todos sus ángulos
    // en una cuadrícula en vez del elegido.
    bool multicamGrid = false;

    static Project createDefault();

    Id newId() { return nextId++; }

    const MediaItem* findMedia(Id id) const;
    MediaItem* findMedia(Id id);
    Track* findTrack(Id id);
    const Track* findTrack(Id id) const;
    std::vector<Track>& tracksOf(TrackKind kind) { return kind == TrackKind::Video ? videoTracks : audioTracks; }
    const std::vector<Track>& tracksOf(TrackKind kind) const { return kind == TrackKind::Video ? videoTracks : audioTracks; }

    struct ClipLocation {
        Track* track = nullptr;
        size_t index = 0;
        Clip* clip() const { return track ? &track->clips[index] : nullptr; }
    };
    ClipLocation locateClip(Id clipId);
    Clip* findClip(Id clipId) { return locateClip(clipId).clip(); }
    const Clip* findClip(Id clipId) const;
    const Track* trackOfClip(Id clipId) const;

    const Sequence* findSequence(Id id) const;
    // Pistas de una secuencia: las activas si es la que se edita; nullptr si no existe.
    const std::vector<Track>* videoTracksOf(Id sequence) const;
    const std::vector<Track>* audioTracksOf(Id sequence) const;
    FramePos sequenceDuration(Id sequence) const;
    std::string sequenceName(Id sequence) const;
    // Todas las pistas: las activas y las de las secuencias guardadas.
    template <typename F>
    void forEachTrack(F&& f)
    {
        for (auto* list : {&videoTracks, &audioTracks})
            for (Track& t : *list)
                f(t);
        for (Sequence& seq : sequences)
            for (auto* list : {&seq.videoTracks, &seq.audioTracks})
                for (Track& t : *list)
                    f(t);
    }

    FramePos duration() const; // final del último clip
    TimeUs durationTime() const { return settings.frameToTime(duration()); }

    // Comprueba los invariantes (orden, solapes, referencias, ids únicos). Para pruebas y carga.
    bool validate(std::string* why = nullptr) const;

    bool operator==(const Project&) const = default;
};

std::string trackKindName(TrackKind kind);

// Duración que se considera disponible en imágenes fijas y títulos (se pueden alargar "sin límite").
inline constexpr TimeUs kUnlimitedDuration = 24LL * 3600 * kUsPerSecond;

// Avance en el medio tras `offset` µs desde el inicio del clip, integrando su velocidad (lineal entre
// fotogramas si es variable). Antes del clip, a la velocidad de su primer fotograma.
TimeUs sourceAdvance(const ProjectSettings& s, const Clip& c, TimeUs offset);
// Tramo del medio que recorre el clip entero.
TimeUs clipSourceSpan(const ProjectSettings& s, const Clip& c);
// Fotogramas que caben en `available` µs de medio (desde el inicio del clip, con su velocidad).
FramePos framesForSource(const ProjectSettings& s, const Clip& c, TimeUs available);

// Instante del medio que muestra el clip en el fotograma `frame` de la línea de tiempo
// (puede quedar fuera del clip: lo usan las transiciones). Al revés, el del final de su tramo.
TimeUs sourceTimeAt(const ProjectSettings& s, const Clip& c, FramePos frame);
// Lo mismo para un instante de la línea de tiempo (audio, exacto al microsegundo).
TimeUs sourceTimeAtTime(const ProjectSettings& s, const Clip& c, TimeUs t);

} // namespace movix::core
