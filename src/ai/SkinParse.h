#pragma once

#include "ai/Speech.h"
#include "ai/Vision.h"
#include "core/Faces.h"
#include "media/Time.h"

#include <cstdint>
#include <string>
#include <vector>

// Piel de la cara píxel a píxel con BiSeNet (segmentación de partes de la cara, MIT): deja fuera ojos,
// cejas, labios, pelo y fondo. Guía al retoque para que solo toque la piel.
namespace movix::ai {

// Mapa de piel (0..255, `width` × `height`) de un fotograma RGBA: solo dentro de las zonas dadas.
bool skinMask(const std::string& modelPath, const uint8_t* rgba, int width, int height, const std::vector<core::FaceRegion>& regions,
              std::vector<uint8_t>& mask, std::string* error = nullptr);

// Suaviza en el tiempo: mezcla `mask` con el mapa del fotograma anterior (`keep` = cuánto pesa el anterior, 0..1).
// Los dos deben ser del mismo tamaño; si no, no hace nada.
void blendSkin(std::vector<uint8_t>& mask, const std::vector<uint8_t>& previous, float keep);

// Mapa de piel de todo el tramo [from, to) del medio (to <= from: hasta el final) en las caras de `faces`
// (todas, sin excluir ninguna), como video en escala de grises al ritmo de la fuente.
bool analyzeSkin(const std::string& modelPath, const std::string& mediaPath, const core::FaceBlur& faces, TimeUs from, TimeUs to,
                 const std::string& output, MatteResult& result, std::string* error = nullptr, const ProgressFn& progress = {},
                 const CancelFn& cancel = {}, bool still = false);

} // namespace movix::ai
