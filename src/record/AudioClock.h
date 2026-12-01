#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace movix::record {

// Ajusta el audio de un dispositivo al reloj de la grabación. Cada tarjeta de sonido va a su
// propio ritmo (unas centésimas por ciento más rápida o más lenta que el reloj del equipo): sin
// corregirlo, media hora de grabación acaba desfasada respecto del video. La salida empieza en el
// instante 0 y avanza al ritmo del reloj: una diferencia pequeña se corrige estirando o encogiendo
// muy poco cada bloque (sin que se oiga) y un hueco (el audio del sistema no entrega nada mientras
// no suena nada) se rellena con silencio.
class AudioClock {
public:
    explicit AudioClock(int sampleRate = 48000, int channels = 1);

    // `frames` muestras (intercaladas) cuya última llegó `time` segundos después del inicio. Añade a
    // `out` lo que corresponde escribir.
    void push(const float* samples, std::size_t frames, double time, std::vector<float>& out);
    // Silencio hasta `time` (menos un margen para lo que aún puede llegar): para cuando el
    // dispositivo no entrega nada.
    void idle(double time, std::vector<float>& out);
    // Completa con silencio hasta `time` exactos (al terminar).
    void finish(double time, std::vector<float>& out);

    std::int64_t written() const { return m_written; } // muestras entregadas
    std::int64_t silence() const { return m_silence; } // de ellas, silencio de relleno

    static constexpr double kGap = 0.25;       // diferencia que se trata como un hueco (s)
    static constexpr double kMaxStretch = 0.003; // corrección máxima de un bloque (±0,3 %)

private:
    void pad(std::int64_t frames, std::vector<float>& out);

    int m_rate;
    int m_channels;
    std::int64_t m_written = 0;
    std::int64_t m_silence = 0;
    bool m_started = false;
    double m_error = 0.0;     // muestras que faltan (suavizado: la hora de llegada tiembla)
    double m_fraction = 0.0;  // parte de muestra de corrección aún sin aplicar
};

} // namespace movix::record
