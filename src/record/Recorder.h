#pragma once

#include "record/VideoSource.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Graba a la vez la pantalla, la cámara, el micrófono y el audio del sistema, cada uno en su
// archivo. Todos empiezan en el mismo instante y duran lo mismo, así que en la línea de tiempo
// quedan sincronizados colocándolos juntos.
namespace movix::record {

enum class Track { Screen, Camera, Microphone, System };
inline constexpr int kTrackCount = 4;

struct Settings {
    std::string folder; // UTF-8; se crea si no existe
    std::string name;   // comienzo del nombre de los archivos
    int fps = 30;
    std::optional<ScreenOptions> screen;
    std::optional<CameraOptions> camera;
    std::optional<std::string> microphone; // nombre del micrófono ("" = el predeterminado)
    std::optional<std::string> system;     // nombre de la salida ("" = la predeterminada)
    std::string videoCodec;                // vacío = el de la tarjeta gráfica si hay, o libx264
    bool nullAudio = false;                // dispositivos de audio virtuales (pruebas)
};

struct RecordedFile {
    Track track;
    std::string path;
};

struct Recording {
    std::vector<RecordedFile> files;
    double seconds = 0.0;
    std::vector<double> markers;       // segundos desde el inicio
    std::vector<std::string> warnings; // lo que falló durante la grabación
};

class Recorder {
public:
    Recorder();
    ~Recorder(); // si estaba grabando, termina y conserva los archivos
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    // Abre todas las fuentes (espera su primera imagen) y empieza. Si una no se puede abrir, no
    // graba nada.
    bool start(const Settings& settings, std::string* error = nullptr);
    bool isRecording() const;
    double seconds() const;
    float level(Track track) const; // pico reciente del audio (0..1)
    void addMarker();
    // El primer fallo desde la última consulta ("" = ninguno): conviene detener.
    std::string takeError();
    Recording stop();
    void cancel(); // termina y borra los archivos

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace movix::record
