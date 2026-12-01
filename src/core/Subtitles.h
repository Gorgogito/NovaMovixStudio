#pragma once

#include "core/Project.h"

#include <string>
#include <vector>

// Subtítulos dinámicos: qué palabra se está diciendo y los estilos preparados.
namespace movix::core {

// Palabras de un texto: tramos separados por espacios, tabuladores o saltos de línea.
int countWords(const std::string& text);

// Instante (s desde el inicio del clip) en que empieza cada palabra: los de `wordTimes` si hay uno
// por palabra; si no (texto escrito a mano o cambiado), repartidos por su longitud en `duration`.
std::vector<double> wordStarts(const TitleStyle& style, double duration);

// Índice de la palabra que se está diciendo `time` segundos después del inicio (−1: todavía ninguna).
int activeWord(const TitleStyle& style, double time, double duration);

// Estilo preparado de subtítulos, con cómo se reparte el texto.
struct SubtitleStylePreset {
    std::string id;
    std::string name;
    TitleStyle style;
    double y = 0.38;          // centro, en fracción del alto desde el centro del lienzo
    int maxCharsPerLine = 42;
    int maxLines = 2;
    bool uppercase = false;
};
const std::vector<SubtitleStylePreset>& subtitleStyles();
const SubtitleStylePreset* findSubtitleStyle(const std::string& id);

} // namespace movix::core
