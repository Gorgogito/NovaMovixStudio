#pragma once

#include "core/Project.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Búsqueda y etiquetas de la biblioteca de medios. Cada medio tiene las etiquetas que se le pongan
// a mano y otras automáticas que salen de sus datos (video o audio, vertical u horizontal, 4K,
// con o sin audio, transcrito, en uso...). Se busca por el nombre, las etiquetas y lo que se dice
// en el audio (si está transcrito), sin distinguir mayúsculas ni acentos.
namespace movix::core {

// Minúsculas y sin acentos (también ñ → n), para comparar textos.
std::string foldForSearch(std::string_view utf8);

// Parte un texto escrito por el usuario en etiquetas (separadas por comas, puntos y comas o líneas).
std::vector<std::string> splitTags(std::string_view text);

// Limpia etiquetas: sin espacios de más, sin «#», sin vacías ni repetidas (sin distinguir
// mayúsculas ni acentos), de 40 caracteres como mucho y 30 como mucho.
std::vector<std::string> cleanTags(const std::vector<std::string>& tags);

// Etiquetas que salen de los datos del medio. `usage`: clips que lo usan.
std::vector<std::string> automaticTags(const MediaItem& media, int usage);

// Una búsqueda: términos separados por espacios, todos deben aparecer. Con comillas, un término
// puede llevar espacios («"sin usar"»); con «#» delante solo se mira en las etiquetas.
// Vacía = todo coincide.
bool matchesSearch(const MediaItem& media, int usage, std::string_view query);

// Dónde se dice lo que se busca: un trozo de la transcripción y su instante en el medio.
struct SearchHit {
    std::string snippet;
    TimeUs time = -1;
};
// Solo si el primer término (sin «#») aparece en la transcripción.
std::optional<SearchHit> searchHit(const MediaItem& media, std::string_view query);

} // namespace movix::core
