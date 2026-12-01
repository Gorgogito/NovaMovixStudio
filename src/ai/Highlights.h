#pragma once

#include "ai/Speech.h"
#include "core/Project.h"
#include "media/Time.h"

#include <string>
#include <vector>

// Clips cortos automáticos: los mejores tramos de un video largo, de una duración parecida a la
// pedida. Sin modelos: se mira el audio (cuánto se habla o suena, con qué fuerza y cuánto varía) y,
// si el medio está transcrito, cuántas palabras se dicen. Los tramos empiezan y acaban en pausas o
// finales de frase, para no cortar a mitad de lo que se dice.
namespace movix::ai {

struct HighlightOptions {
    TimeUs target = 30'000'000; // duración buscada; salen tramos de entre 0,6 y 1,4 veces esa duración
    int count = 5;              // cuántos como mucho
    TimeUs minSeparation = 1'000'000; // entre un tramo y el siguiente
};

struct Highlight {
    TimeUs from = 0; // tiempos del medio
    TimeUs to = 0;
    double score = 0.0; // 0..1
    std::string text;   // el comienzo de lo que se dice, si hay transcripción
};

// `pcm`: mono a `sampleRate`, que empieza en el instante `offset` del medio. `words`: transcripción
// (tiempos del medio), vacía si no la hay. Devueltos de mejor a peor.
std::vector<Highlight> findHighlights(const std::vector<float>& pcm, int sampleRate, TimeUs offset,
                                      const std::vector<core::TranscriptWord>& words, const HighlightOptions& options);

// Decodifica el audio del archivo en [from, to) y busca. false (y `error`) si no se pudo leer.
bool findHighlights(const std::string& path, TimeUs from, TimeUs to, const std::vector<core::TranscriptWord>& words,
                    const HighlightOptions& options, std::vector<Highlight>& out, std::string* error = nullptr,
                    const ProgressFn& progress = {}, const CancelFn& cancel = {});

} // namespace movix::ai
