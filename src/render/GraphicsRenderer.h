#pragma once

#include "engine/Sources.h"

#include <QString>

#include <memory>
#include <optional>
#include <string>

namespace movix::render {

// Genera las imágenes que no vienen de un medio: títulos y formas (con QPainter) y stickers
// animados (Lottie, con ThorVG). Requiere una QGuiApplication (fuentes). Cada instancia se usa
// desde un solo hilo.
class QtGraphicsRenderer : public engine::GraphicsRenderer {
public:
    QtGraphicsRenderer();
    ~QtGraphicsRenderer() override;

    // Texto (varias líneas) centrado en el lienzo, con contorno, sombra, brillo y recuadro de fondo.
    std::shared_ptr<const media::VideoFrame> render(const core::TitleStyle& style, int canvasWidth, int canvasHeight,
                                                    int visibleChars = -1, int activeWord = -1) override;
    // Forma centrada en el lienzo, con `progress` (0..1) de su trazo dibujado.
    std::shared_ptr<const media::VideoFrame> shape(const core::ShapeStyle& style, int canvasWidth, int canvasHeight,
                                                   double progress = 1.0) override;
    // Sticker centrado en el lienzo en el instante `seconds` de su animación (nullptr si no se puede leer).
    std::shared_ptr<const media::VideoFrame> sticker(const core::StickerStyle& style, int canvasWidth, int canvasHeight,
                                                     double seconds) override;

private:
    struct Stickers;
    std::unique_ptr<Stickers> m_stickers; // animaciones ya leídas
};

// Tamaño y duración de la animación de un sticker (nullopt si no es una animación Lottie legible).
struct StickerInfo {
    double width = 0.0;
    double height = 0.0;
    double seconds = 0.0;
};
std::optional<StickerInfo> stickerInfo(const std::string& source);

// Guarda el título completo (sin animaciones) como PNG con transparencia, creando la carpeta.
bool writeTitlePng(const core::TitleStyle& style, int width, int height, const QString& path);

} // namespace movix::render
