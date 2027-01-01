#pragma once

#include "core/Project.h"

#include <QImage>
#include <QPointF>
#include <QSize>
#include <QString>

#include <atomic>
#include <cstdint>
#include <vector>

namespace movix::exporting {

// Miniatura de portada: una imagen del video (u otra) recortada a la medida pedida, con un título encima.

struct CoverDesign {
    QString id; // estable: se guarda en los ajustes
    QString name;
    std::uint32_t accent = 0; // color propuesto (ARGB)
};
const std::vector<CoverDesign>& coverDesigns();

struct CoverOptions {
    QString text;   // vacío = solo la imagen. Con saltos de línea se respetan; sin ellos, se reparte
    QString design; // uno de coverDesigns(); otro = el primero
    std::uint32_t accent = 0;   // 0 = el del diseño
    QSize size{1280, 720};
    QPointF focus{0.5, 0.5};    // qué parte queda al recortar: 0 izquierda/arriba, 1 derecha/abajo
};

// Parte de `image` que se ve en una miniatura de `target`, en píxeles de la imagen.
QRectF coverCrop(QSize image, QSize target, QPointF focus);
// Dibuja la miniatura en la CPU. Requiere una QGuiApplication (fuentes). Nula si no hay imagen.
QImage renderCover(const QImage& background, const CoverOptions& options);
// PNG o JPEG según la extensión. En JPEG baja la calidad hasta quedar por debajo de `maxBytes` (0 = sin tope).
bool saveCover(const QImage& cover, const QString& path, qint64 maxBytes, QString* error);

struct FramePick {
    core::FramePos frame = 0;
    double score = 0.0;
    QImage image; // pequeña, con la proporción del proyecto
};
// Lo apto que es un fotograma para portada: nítido, con contraste y color, ni oscuro ni quemado.
double frameScore(const QImage& image);
// Hasta `count` fotogramas buenos y distintos entre sí, en orden. Bloqueante; vacío si se cancela o falla.
std::vector<FramePick> pickFrames(const core::Project& project, int count, const std::atomic<bool>& cancel, QString* error);

// El proyecto sin sus títulos ni subtítulos, que estorbarían al de la portada.
core::Project withoutTitles(core::Project project);

} // namespace movix::exporting
