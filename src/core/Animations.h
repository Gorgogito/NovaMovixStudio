#pragma once

#include "core/ClipEffects.h"

#include <string>
#include <string_view>
#include <vector>

// Animaciones predefinidas de un clip: de entrada, de salida y combinadas (actúan durante todo el
// clip). No crean keyframes: añaden a la capa un desplazamiento, escala, giro, opacidad, recorte o
// efectos propios, por encima de lo que el clip ya tenga.
namespace movix::core {

struct AnimationDef {
    std::string id; // nombre estable (archivo de proyecto)
    std::string name;
    std::string category;
    bool combo = false;   // combinada; si no, sirve de entrada y de salida
    double seconds = 0.6; // duración por defecto (combinadas: la de cada ciclo; 0 = recorre el clip)
    bool timed() const { return seconds > 0; }
};

const std::vector<AnimationDef>& animationCatalog();
const AnimationDef* findAnimation(std::string_view id); // nullptr si no existe

// Lo que una animación añade a la capa en un instante.
struct AnimationPose {
    double x = 0.0; // desplazamiento, en fracciones del lienzo
    double y = 0.0;
    double scale = 1.0;
    double rotation = 0.0; // grados, sentido horario
    double opacity = 1.0;
    // Parte visible de lo que ya se veía de la capa (0..1).
    double left = 0.0, top = 0.0, right = 1.0, bottom = 1.0;
    std::vector<FxState> effects;
};

// Postura de una entrada o una salida. `t` va de 0 a 1: en la entrada, de oculto a su sitio; en la
// salida (`leaving`), de su sitio a oculto. En reposo no cambia nada. Vacía si `def` es combinada.
AnimationPose animationPose(const AnimationDef& def, double t, bool leaving);

// Postura de una combinada. En las de ciclo, `phase` son los ciclos transcurridos; en las que
// recorren el clip, su avance de 0 a 1. Vacía si `def` no es combinada.
AnimationPose comboPose(const AnimationDef& def, double phase);

} // namespace movix::core
