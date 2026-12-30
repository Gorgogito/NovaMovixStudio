#pragma once

#include "Project.h"

#include <string>
#include <vector>

// Archivos externos de un proyecto (medios, LUT y los videos generados por la IA) y cómo volver a
// enlazarlos cuando cambian de lugar.
namespace movix::core {

// Rutas de los medios y de los archivos auxiliares del proyecto (LUT, recortes, mapas de piel y de
// profundidad), sin repetir.
std::vector<std::string> projectFiles(const Project& p);

// Si `found` puede ser el mismo archivo que `original`: mismas pistas, tamaño y duración (con una
// décima de segundo de tolerancia).
bool sameMedia(const MediaItem& original, const MediaItem& found);

namespace edit {

// Enlaza un medio con otro archivo conservando su id, sus etiquetas y los clips que lo usan. `found`
// es el archivo ya analizado. Falla (con el motivo en `why`) si no alcanza para los clips o no tiene
// la imagen o el sonido que usan.
bool relinkMedia(Project& p, Id mediaId, const MediaItem& found, std::string* why = nullptr);

// Cambia la ruta de un archivo auxiliar en todos los clips que lo usan.
bool relinkFile(Project& p, const std::string& from, const std::string& to);

} // namespace edit
} // namespace movix::core
