#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct AVFrame;

// Fuentes de imagen que se pueden grabar: la pantalla o una ventana, y una cámara.
namespace movix::record {

// Pantalla completa, una región de ella o una ventana.
struct ScreenOptions {
    std::uintptr_t window = 0; // HWND de la ventana; 0 = una pantalla
    int monitor = 0;           // índice en monitors()
    // Parte que se graba, en fracciones de la pantalla o la ventana.
    double x = 0.0, y = 0.0, width = 1.0, height = 1.0;
    bool cursor = true;
};

struct CameraOptions {
    std::string device;          // identificador de cameras(), o la descripción de la fuente de prueba
    std::string format = "dshow"; // "lavfi": una fuente sintética de FFmpeg (pruebas)
    int width = 0, height = 0;    // 0 = el que dé la cámara
};

class VideoSource {
public:
    virtual ~VideoSource() = default;
    // El último fotograma disponible (nullptr hasta el primero). Se llama desde un solo hilo.
    virtual std::shared_ptr<AVFrame> latest() = 0;
    // Lo que dejó de funcionar ("" si todo va bien).
    virtual std::string error() const { return {}; }
};

// Se crean y se usan en el hilo que graba. nullptr y `error` si no se puede.
std::unique_ptr<VideoSource> openScreen(const ScreenOptions& options, std::string* error);
std::unique_ptr<VideoSource> openCamera(const CameraOptions& options, std::string* error);

struct Monitor {
    std::string name;
    int x = 0, y = 0, width = 0, height = 0; // píxeles físicos
    bool primary = false;
};
struct Window {
    std::uintptr_t handle = 0;
    std::string title;
};
struct Camera {
    std::string id;
    std::string name;
};
std::vector<Monitor> monitors();
std::vector<Window> windows(); // las visibles con título, sin las de esta aplicación
std::vector<Camera> cameras(); // solo las enumera: no las enciende

} // namespace movix::record
