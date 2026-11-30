#pragma once

#include <string>
#include <string_view>
#include <vector>

// Catálogo de transiciones calculadas en la GPU (sombreadores de la colección gl-transitions, en
// render/transitions). Cada una mezcla la imagen del clip saliente con la del entrante.
namespace movix::core {

struct TransitionDef {
    std::string id; // nombre estable: el del archivo .glsl y el que guarda el proyecto
    std::string name;
    std::string category;
};

const std::vector<TransitionDef>& transitionCatalog(); // agrupado por categoría
const TransitionDef* findTransition(std::string_view id); // nullptr si no existe

} // namespace movix::core
