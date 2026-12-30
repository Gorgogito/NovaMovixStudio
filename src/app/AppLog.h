#pragma once

#include <QString>

// Registro de la aplicación: los mensajes de Qt, QML y FFmpeg van a un archivo por ejecución y, si
// el programa se cierra por un error, queda a su lado un volcado (.dmp) para poder investigarlo.
// Todo se queda en el equipo: nada se envía. Los registros contienen rutas de archivos.
namespace movix::app::log {

inline constexpr int kKeptLogs = 10;
inline constexpr int kKeptDumps = 5;

// Empieza a registrar en `folder` y quita los registros antiguos. false si no se pudo crear.
bool start(const QString& folder, const QString& version);
void stop();
// Carpeta de los registros; vacía si no se ha empezado.
QString folder();

} // namespace movix::app::log
