#pragma once

#include "media/AudioDecoder.h"
#include "media/AudioEffects.h"
#include "media/AudioFilter.h"
#include "media/TempoFilter.h"

#include <string>
#include <vector>

namespace movix::engine {

// Lector de audio de un clip: suma al buffer de salida las muestras de un intervalo del medio.
// Mantiene la continuidad entre peticiones consecutivas (sin buscar), busca exacto a la muestra
// cuando se pide otro punto y, si el clip va a otra velocidad, la aplica conservando el tono.
class AudioReader {
public:
    bool open(const std::string& path, int sampleRate, int channels, std::string* error = nullptr);

    // Suma `frames` muestras de salida que empiezan en el instante `t` del medio, reproducido a
    // `speed`, con una ganancia que va de `gainStart` a `gainEnd`. Fuera del medio hay silencio.
    // `denoise` (0..1) aplica la reducción de ruido (RNNoise) si hay modelo (media::denoiseModel()).
    // `effects`: ecualizador y compresor (su ganancia de normalización ya viene en gainStart/End).
    void mixInto(TimeUs t, int frames, double speed, float gainStart, float gainEnd, float* out, double denoise = 0.0,
                 const AudioEffectParams& effects = {});

    // Velocidad variable o al revés: suma `frames` muestras que recorren linealmente el medio de `from`
    // a `to` (antes que `from` si va hacia atrás), sin conservar el tono.
    void mixVarispeed(TimeUs from, TimeUs to, int frames, float gainStart, float gainEnd, float* out, double denoise = 0.0,
                      const AudioEffectParams& effects = {});

    int seekCount() const { return m_seeks; }

private:
    // Etapa de fuente: escribe (no suma) `frames` muestras del medio desde `t`.
    void readSource(TimeUs t, int frames, float* dst);
    // Etapa de tempo: escribe `frames` muestras de salida a otra velocidad desde `t`.
    void readTempo(TimeUs t, int frames, double speed, float* dst);
    TimeUs nextPts() const { return m_basePts + m_consumed * kUsPerSecond / m_rate; }
    void seekTo(TimeUs t);
    bool fill(int frames);
    int available() const { return int(m_fifo.size() / size_t(m_channels) - m_fifoRead); }

    media::AudioDecoder m_decoder;
    int m_rate = 48000;
    int m_channels = 2;
    std::vector<float> m_fifo;     // muestras pendientes del medio (intercaladas)
    size_t m_fifoRead = 0;         // primer frame no consumido del FIFO
    TimeUs m_basePts = kNoTime;    // pts de la primera muestra tras la última búsqueda
    int64_t m_consumed = 0;        // frames consumidos desde m_basePts
    bool m_eof = false;
    int m_seeks = 0;
    media::AudioChunk m_chunk;
    std::vector<float> m_scratch;

    // Reducción de ruido, ecualizador y compresor entre el decodificador y el FIFO (se reinician
    // con cada búsqueda y arrancan un poco antes del instante pedido).
    void configureProcessing(double denoise, const AudioEffectParams& effects);
    bool processing() const { return m_denoiseOn || m_effects.params().processes(); }
    // Pasa un bloque decodificado por lo anterior y deja el resultado en m_processed.
    void process(const media::AudioChunk& chunk);
    media::Denoiser m_denoiser;
    bool m_denoiseOn = false;
    media::AudioEffects m_effects;
    std::vector<float> m_processed;

    // Ventana de muestras del medio para la lectura a velocidad variable (al revés se lee por
    // bloques que acaban donde empezó el anterior, así que se busca una vez por bloque).
    void ensureWindow(TimeUs lo, TimeUs hi, bool forward);
    std::vector<float> m_win;
    TimeUs m_winStart = kNoTime;
    int64_t m_winFrames = 0;

    media::TempoFilter m_tempo;
    double m_tempoSpeed = 0.0;     // 0 = sin inicializar
    std::vector<float> m_tempoOut; // salida del filtro pendiente
    size_t m_tempoRead = 0;
    TimeUs m_tempoBase = kNoTime;  // instante del medio de la primera salida tras reiniciar
    int64_t m_tempoProduced = 0;   // frames de salida entregados desde m_tempoBase
    TimeUs m_tempoFeed = 0;        // instante del medio de la próxima muestra que entra al filtro
    std::vector<float> m_feed;
};

} // namespace movix::engine
