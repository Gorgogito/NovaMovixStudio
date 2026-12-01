#pragma once

#include "core/Project.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <string>

namespace movix::core::otio {

// Intercambio de la línea de tiempo con OpenTimelineIO (.otio, JSON). Se exporta la secuencia
// principal con sus pistas, clips, huecos, transiciones, títulos, compuestos (como pilas anidadas),
// multicámaras (pilas con todos los ángulos en las que solo están activos el que se ve y el audio
// que suena), velocidad (LinearTimeWarp) y marcadores. Los efectos propios de Nova MovixStudio (color, máscaras,
// transformaciones...) no tienen equivalente en OTIO y no viajan.
// El audio de los clips de video se exporta en pistas de audio aparte, como lo esperan los demás
// editores; al importar, los clips de audio que coinciden con uno de video se vuelven a unir a él.
inline constexpr const char* kOtioExtension = "otio";
inline constexpr const char* kTitleGeneratorKind = "MovixStudioTitle";
inline constexpr const char* kAdjustmentGeneratorKind = "MovixStudioAdjustment"; // capa de ajuste
inline constexpr const char* kOfxGeneratorKind = "MovixStudioOpenFX"; // generador OpenFX (plugin y parámetros)
inline constexpr const char* kShapeGeneratorKind = "MovixStudioShape";
inline constexpr const char* kStickerGeneratorKind = "MovixStudioSticker";

// Los demás editores no entienden los títulos de Nova MovixStudio. Con `write`, cada título distinto se
// guarda como imagen PNG en `folder` y su clip la referencia como a cualquier imagen; los metadatos
// del clip conservan el título, que al importar vuelve a ser editable. Sin ella, el título va como
// GeneratorReference. La imagen muestra el título completo y quieto (sin sus animaciones).
struct TitleImages {
    QString folder; // ruta absoluta
    // Dibuja el título en un lienzo transparente de width × height y lo guarda en `path` (creando su
    // carpeta); false si no se pudo.
    std::function<bool(const TitleStyle& style, int width, int height, const QString& path)> write;
};

// `name` es el nombre de la línea de tiempo (p. ej. el del archivo). Si no se puede escribir una
// imagen de título devuelve un documento vacío y lo explica en `error`.
QByteArray exportTimeline(const Project& project, const QString& name, const TitleImages& titles = {}, QString* error = nullptr);

// Sondea un archivo de medio (duración, flujos...). nullopt si no existe o no se puede leer.
using MediaProbe = std::function<std::optional<MediaItem>(const std::string& path)>;

struct ImportResult {
    std::optional<Project> project;
    QString error;
    QStringList warnings;     // elementos que no se pudieron importar
    QStringList missingMedia; // medios que no se encontraron (sus clips se conservan)
};

// Crea un proyecto con la primera línea de tiempo del archivo. Las rutas relativas se resuelven
// respecto a la carpeta de `otioPath`.
ImportResult importTimeline(const QByteArray& json, const QString& otioPath, const MediaProbe& probe);

ImportResult importFile(const QString& path, const MediaProbe& probe);
// Las imágenes de los títulos van en la carpeta titleImagesFolder(path), junto al archivo.
bool exportFile(const Project& project, const QString& path, QString* error = nullptr,
                const decltype(TitleImages::write)& writeTitle = {});
QString titleImagesFolder(const QString& otioPath);

} // namespace movix::core::otio
