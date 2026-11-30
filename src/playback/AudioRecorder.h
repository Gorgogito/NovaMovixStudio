#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace movix::playback {

// Captura del micrófono (miniaudio) a 48 kHz mono en float. Las muestras se acumulan hasta que se
// recogen con take(), desde cualquier hilo.
class AudioRecorder {
public:
    static constexpr int kSampleRate = 48000;

    struct Device {
        std::string name; // UTF-8
        bool isDefault = false;
    };
    // Micrófonos disponibles. `nullBackend`: dispositivo virtual que graba silencio (pruebas).
    static std::vector<Device> captureDevices(bool nullBackend = false);

    AudioRecorder();
    ~AudioRecorder();
    AudioRecorder(const AudioRecorder&) = delete;
    AudioRecorder& operator=(const AudioRecorder&) = delete;

    // `device`: nombre de captureDevices(); vacío = el predeterminado.
    bool start(const std::string& device, bool nullBackend, std::string* error = nullptr);
    void stop(); // deja disponibles las muestras pendientes
    bool isRecording() const;
    std::vector<float> take();
    int64_t capturedFrames() const; // desde start()

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace movix::playback
