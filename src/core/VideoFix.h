#pragma once

#include "media/Time.h"

#include <memory>
#include <vector>

// Reparación del video de un clip: ruido, lente, estabilización y parpadeo. Las dos últimas usan
// un análisis del material (movimiento de la cámara y brillo), que se guarda en el clip; todas se
// aplican al componer, así que no se recodifica nada y se pueden quitar.
namespace movix::core {

// Medida de un fotograma del origen.
struct FrameMotion {
    TimeUs time = 0;
    float x = 0.0f;       // posición acumulada de la imagen, en fracciones del ancho...
    float y = 0.0f;       // ...y del alto
    float angle = 0.0f;   // giro acumulado en radianes (positivo = horario)
    float luma = 0.0f;    // brillo medio, 0..1
    bool operator==(const FrameMotion&) const = default;
};

struct MotionTrack {
    std::vector<FrameMotion> frames; // ordenados por `time`
    // ¿Cubre el análisis el tramo [from, to] del medio? (con medio segundo de tolerancia)
    bool covers(TimeUs from, TimeUs to) const;
    bool operator==(const MotionTrack&) const = default;
};

// Referencia compartida e inmutable que se compara por contenido (el historial no la copia).
struct MotionRef : std::shared_ptr<const MotionTrack> {
    using std::shared_ptr<const MotionTrack>::shared_ptr;
    MotionRef(std::shared_ptr<const MotionTrack> p) : std::shared_ptr<const MotionTrack>(std::move(p)) {}
    bool operator==(const MotionRef& o) const { return get() == o.get() || (get() && o.get() && *get() == *o.get()); }
};

struct VideoFix {
    double denoise = 0.0;   // reducción de ruido espacial, 0..1
    double lens = 0.0;      // distorsión de lente: > 0 corrige el barril (gran angular), < 0 el cojín
    double stabilize = 0.0; // segundos de suavizado del movimiento de la cámara (0 = sin estabilizar)
    double deflicker = 0.0; // reducción del parpadeo, 0..1
    double zoom = 1.0;      // acercamiento que tapa los bordes al estabilizar
    MotionRef motion;       // análisis del material

    bool operator==(const VideoFix&) const = default;
};

inline constexpr double kMaxStabilizeZoom = 1.35;

// Corrección que pide un instante del origen.
struct FixAt {
    double x = 0.0;     // desplazamiento en fracciones de la capa...
    double y = 0.0;
    double angle = 0.0; // ...giro en radianes...
    double zoom = 1.0;  // ...y acercamiento
    double gain = 1.0;  // ganancia contra el parpadeo
};
// `aspect`: ancho/alto de la imagen.
FixAt fixAt(const VideoFix& fix, TimeUs time, double aspect);
// Acercamiento necesario para que no se vean bordes con esa corrección (infinito si es imposible).
double coverZoom(double x, double y, double angle, double aspect);
// El que tapa los bordes en todo el análisis con ese suavizado, limitado a kMaxStabilizeZoom (las
// correcciones que pidan más se recortan).
double stabilizeZoom(const MotionTrack& motion, double smoothing, double aspect);

} // namespace movix::core
