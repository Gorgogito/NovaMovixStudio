#pragma once

#include "media/AudioEffectParams.h"

#include <optional>
#include <vector>

namespace movix::media {

// Filtro de segundo orden (forma directa II transpuesta) con su estado por canal.
struct Biquad {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    std::vector<double> z1, z2;

    void reset(int channels);
    double process(double x, int channel)
    {
        const double y = b0 * x + z1[size_t(channel)];
        z1[size_t(channel)] = b1 * x - a1 * y + z2[size_t(channel)];
        z2[size_t(channel)] = b2 * x - a2 * y;
        return y;
    }
};

// Ecualizador de cinco bandas y compresor sobre audio float intercalado, en el sitio y sin retardo.
class AudioEffects {
public:
    void configure(int sampleRate, int channels, const AudioEffectParams& params);
    void reset(); // olvida el estado (tras una búsqueda)
    void process(float* samples, int frames);
    const AudioEffectParams& params() const { return m_params; }

private:
    AudioEffectParams m_params;
    int m_channels = 2;
    std::vector<Biquad> m_bands; // solo las que cambian algo
    double m_attack = 0.0, m_release = 0.0;
    double m_envelope = 0.0;     // nivel seguido por el compresor (lineal), común a los canales
    double m_makeup = 1.0;       // compensación de volumen (lineal)
};

// Sonoridad integrada según ITU-R BS.1770 (la de EBU R128), con sus dos umbrales, y pico de
// muestra. Solo a 48 kHz, la frecuencia de trabajo de la mezcla.
class LoudnessMeter {
public:
    explicit LoudnessMeter(int channels = 2);
    void add(const float* samples, int frames);
    // LUFS; nullopt si todo lo recibido es silencio.
    std::optional<double> integrated() const;
    double samplePeak() const { return m_peak; } // lineal

private:
    int m_channels;
    Biquad m_shelf, m_highPass; // ponderación K
    double m_peak = 0.0;
    // Energía en tramos de 100 ms; cada bloque de medida son cuatro seguidos.
    std::vector<double> m_steps;
    double m_energy = 0.0;
    int m_count = 0;
};

} // namespace movix::media
