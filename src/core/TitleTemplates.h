#pragma once

#include "core/Project.h"

#include <array>
#include <string>
#include <vector>

namespace movix::core {

// Animación que una plantilla pone en un hueco del clip (ver core/Animations.h).
struct TemplateAnimation {
    std::string type;     // "" = ninguna
    double seconds = 0.0; // 0 = la duración del catálogo
    bool operator==(const TemplateAnimation&) const = default;
};

// Plantilla de título incluida: estilo, colocación, duración y animaciones.
struct TitleTemplate {
    std::string id;   // estable: lo usan las favoritas
    std::string name; // en pantalla
    std::string category;
    TitleStyle style;
    double x = 0.0, y = 0.0, scale = 1.0, rotation = 0.0; // transformación fija
    double seconds = 5.0;
    std::array<TemplateAnimation, kAnimationSlots> animations; // entrada, salida y combinada
};

// Las incluidas. Las cuatro primeras son las de siempre y conservan su posición (las usan el atajo
// de teclado y las plantillas propias van detrás de todas).
const std::vector<TitleTemplate>& titleTemplates();

} // namespace movix::core
