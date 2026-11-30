#pragma once

#include <array>

// En el espacio general (como Time.h): así el modelo del proyecto la usa sin ver el de `media`.
namespace movix {

// Frecuencias (Hz) de las cinco bandas del ecualizador: la primera es un estante grave, la última
// un estante agudo y las de en medio, campanas.
inline constexpr int kEqBands = 5;
inline constexpr std::array<double, kEqBands> kEqFrequencies{80.0, 250.0, 1000.0, 4000.0, 12000.0};

// Ajustes de audio de un clip. Solo datos: el modelo del proyecto los guarda y media::AudioEffects
// los aplica.
struct AudioEffectParams {
    std::array<double, kEqBands> eq{}; // ganancia de cada banda en dB (0 = sin cambio)
    double threshold = -18.0;          // compresor: umbral en dBFS...
    double ratio = 1.0;                // ...y razón (1 = sin compresor)
    double gainDb = 0.0;               // ganancia de la normalización de sonoridad

    bool hasEq() const
    {
        for (double g : eq)
            if (g != 0.0)
                return true;
        return false;
    }
    bool hasCompressor() const { return ratio > 1.0; }
    // Hace falta procesar las muestras (la ganancia va aparte, con el volumen).
    bool processes() const { return hasEq() || hasCompressor(); }
    bool operator==(const AudioEffectParams&) const = default;
};

} // namespace movix
