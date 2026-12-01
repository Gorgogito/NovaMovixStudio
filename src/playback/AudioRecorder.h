#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace movix::playback {

// Captura de audio (miniaudio) a 48 kHz en float: un micrófono o lo que suena por una salida
// (bucle de WASAPI). Las muestras se acumulan hasta que se recogen con take(), desde cualquier
// hilo.
class AudioRecorder {
public:
    static constexpr int kSampleRate = 48000;

    struct Device {
        std::string name; // UTF-8
        bool isDefault = false;
    };
    // Micrófonos disponibles. `nullBackend`: dispositivo virtual que graba silencio (pruebas).
    static std::vector<Device> captureDevices(bool nullBackend = false);
    // Salidas de audio, para grabar lo que suena por ellas.
    static std::vector<Device> playbackDevices(bool nullBackend = false);

    struct Options {
        std::string device;       // nombre de captureDevices() o, con `loopback`, de playbackDevices();
                                  // vacío = el predeterminado
        bool nullBackend = false; // dispositivo virtual (con `loopback`, una captura virtual)
        bool loopback = false;    // lo que suena por una salida (solo Windows)
        int channels = 1;
    };

    AudioRecorder();
    ~AudioRecorder();
    AudioRecorder(const AudioRecorder&) = delete;
    AudioRecorder& operator=(const AudioRecorder&) = delete;

    // `device`: nombre de captureDevices(); vacío = el predeterminado.
    bool start(const std::string& device, bool nullBackend, std::string* error = nullptr);
    bool start(const Options& options, std::string* error = nullptr);
    void stop(); // deja disponibles las muestras pendientes
    bool isRecording() const;
    // Las muestras pendientes (intercaladas si hay varios canales). `arrived` recibe cuándo llegó
    // el último bloque (no cambia si no hay muestras).
    std::vector<float> take(std::chrono::steady_clock::time_point* arrived = nullptr);
    int64_t capturedFrames() const; // desde start()

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace movix::playback
