#pragma once

#include "core/Project.h"
#include "media/Encoder.h"

#include <QImage>
#include <QSize>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>

namespace movix::exporting {

enum class ExportFormat {
    Video,  // video (con o sin audio) en un contenedor
    Gif,    // GIF animado, sin audio
    Images, // un archivo PNG o JPEG por fotograma (ver imageSequenceFile)
    Audio,  // solo la mezcla de audio
};

struct ExportSettings {
    ExportFormat format = ExportFormat::Video;
    int imageQuality = 95;            // JPEG de las secuencias de imágenes (1–100)
    QString path;
    std::string container;            // vacío = según la extensión
    int width = 1920;
    int height = 1080;
    core::Rational frameRate{30, 1};
    std::string videoCodec = "libx264";
    int quality = 20;                 // CRF/CQ (menor = mejor)
    int64_t videoBitRate = 0;         // > 0: tasa de bits objetivo
    std::string preset;
    bool includeAudio = true;
    std::string audioCodec = "aac";
    int64_t audioBitRate = 192'000;
    int sampleRate = 48000;
    // Intervalo de la línea de tiempo (en fotogramas del proyecto); end < 0 = hasta el final.
    core::FramePos rangeStart = 0;
    core::FramePos rangeEnd = -1;
    bool hardwareDecoding = true;
    // 10 bits (con composición en coma flotante). En proyectos HDR es obligatorio y se activa solo.
    bool tenBit = false;
};

struct ExportProgress {
    int64_t framesDone = 0;
    int64_t framesTotal = 0;
    double elapsedSeconds = 0.0;
    double fps = 0.0;                 // velocidad de exportación
    // Tiempo medio por fotograma de cada etapa (ms), para localizar el cuello de botella.
    double decodeMs = 0.0;
    double renderMs = 0.0;
    double encodeMs = 0.0;
    double audioMs = 0.0;
};

// Exporta la línea de tiempo: compone cada fotograma con el mismo compositor GPU que la vista
// previa, mezcla el audio y codifica. Es bloqueante: se ejecuta en un hilo de trabajo.
class Exporter {
public:
    using ProgressCallback = std::function<void(const ExportProgress&)>;

    // Devuelve false si falla o se cancela (en ese caso se borra el archivo parcial).
    bool run(const core::Project& project, const ExportSettings& settings, const std::atomic<bool>& cancel,
             const ProgressCallback& progress, QString* error);

    bool wasCancelled() const { return m_cancelled; }

private:
    bool runAudio(const core::Project& project, const ExportSettings& settings, TimeUs from, TimeUs to,
                  const std::atomic<bool>& cancel, const ProgressCallback& progress, QString* error);

    bool m_cancelled = false;
};

// Archivo del fotograma `number` (desde 1) de una secuencia de imágenes pedida como `path`: con
// «C:/salida/toma.png», «C:/salida/toma/toma_00001.png».
QString imageSequenceFile(const QString& path, int64_t number);

// Compone fotogramas sueltos de la secuencia que se está editando (los proyectos HDR, convertidos a SDR).
// Se crea y se usa en un mismo hilo; `project` debe seguir existiendo.
class FrameGrabber {
public:
    // `size` vacío = la resolución del proyecto.
    explicit FrameGrabber(const core::Project& project, QSize size = {});
    ~FrameGrabber();
    bool ready(QString* error = nullptr) const;
    // Pasado el final, el último. Nula si falla.
    QImage grab(core::FramePos frame);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

// Guarda el fotograma `frame` de la secuencia que se está editando como imagen (PNG o JPEG según
// la extensión), a la resolución del proyecto; los proyectos HDR se guardan convertidos a SDR.
// Pasado el final, el último fotograma. Es bloqueante.
bool saveFrameImage(const core::Project& project, core::FramePos frame, const QString& path, QString* error);

} // namespace movix::exporting
