#pragma once

#include "core/VideoFix.h"

#include <functional>
#include <memory>
#include <string>

namespace movix::engine {

// Recorre el video de `path` entre `from` y `to` (µs del medio) y mide, en cada fotograma, cuánto
// se movió la imagen respecto del anterior (desplazamiento y giro, por emparejamiento de bloques con
// descarte de los que se mueven por su cuenta) y su brillo medio. Los cortes de plano no cuentan
// como movimiento. `progress` recibe 0..1. nullptr si no se pudo leer o se canceló.
std::shared_ptr<const core::MotionTrack> analyzeMotion(const std::string& path, TimeUs from, TimeUs to,
                                                       const std::function<void(double)>& progress = {},
                                                       const std::function<bool()>& cancelled = {});

} // namespace movix::engine
