#pragma once

#include "media/VideoFrame.h"

#include <QBrush>
#include <QColor>
#include <QImage>
#include <QPainter>
#include <QPainterPath>

#include <cstdint>
#include <memory>

// Dibujo común a los títulos y las formas.
namespace movix::render {

inline QColor fromArgb(std::uint32_t c)
{
    return QColor::fromRgba(QRgb(c));
}

// Color liso o, si `color2` no es transparente, degradado que cruza `area` en la dirección `angle`
// (grados: 0 a la derecha, 90 hacia abajo).
QBrush gradientBrush(std::uint32_t color, std::uint32_t color2, double angle, const QRectF& area);

// Brillo alrededor de un contorno: su silueta, ensanchada `spread` píxeles, desenfocada `reach`
// píxeles y teñida.
void drawGlow(QPainter& painter, const QPainterPath& path, double reach, double spread, QColor color, QSize canvas);

// La imagen como fotograma RGBA sin premultiplicar, como esperan el compositor y la mezcla «sobre».
std::shared_ptr<const media::VideoFrame> toFrame(const QImage& image);

} // namespace movix::render
