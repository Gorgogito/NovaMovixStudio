#pragma once

#include <cstdint>
#include <optional>

namespace movix::ai {

// Memoria dedicada de la tarjeta gráfica principal (la de más memoria), con lo que ocupan todos los
// programas, no solo este.
struct GpuMemory {
    int64_t total = 0; // bytes
    int64_t used = 0;
    int64_t available() const { return total > used ? total - used : 0; }
};

// nullopt si no se puede saber (sin tarjeta dedicada u otro sistema).
std::optional<GpuMemory> gpuMemory();

} // namespace movix::ai
