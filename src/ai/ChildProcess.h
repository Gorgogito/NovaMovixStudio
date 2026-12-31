#pragma once

#include <QtGlobal>

namespace movix::ai {

// El programa auxiliar `pid` termina con este, también si este falla o lo cierran a la fuerza: los que crean
// música o sonidos ocupan varios GB. false si no se pudo (o en otro sistema): solo se pierde eso.
bool endWithApplication(qint64 pid);

} // namespace movix::ai
