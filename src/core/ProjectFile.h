#pragma once

#include "core/Project.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

namespace movix::core {

// Formato de archivo de proyecto (.mxproj): JSON legible y versionado.
// Las rutas de los medios se guardan absolutas y relativas al proyecto; al abrir se usa la
// absoluta si existe y, si no, la relativa (permite mover la carpeta del proyecto completa).
// Versión 2 (F2): velocidad, transformación y volumen animables, fundidos, títulos, transiciones.
// Versión 3 (F3): recorte, corrección de color (con LUT .cube), croma, máscara y modo de fusión.
// Versión 4: corrección de color con keyframes, varias máscaras (y de forma libre), clips compuestos.
// Versión 5 (F4): transcripción de los medios, reducción de ruido por clip, marcadores.
// Versión 6 (F5): mates de IA por clip.
// Versión 7 (F6): clips multicámara (ángulo y audio).
// Versión 8 (F6): efectos OpenFX por clip, velocidad variable, clips al revés, forma animada de las
// máscaras de forma libre y composición en luz lineal.
// Versión 9 (F6): parámetros de los efectos OpenFX con keyframes.
// Versión 10 (F6): generadores y transiciones OpenFX.
// Versión 11 (F7): punto de anclaje, espejo y fotogramas congelados.
// Versión 12 (F7): balance de pistas, volumen general, ecualizador, compresor, normalización y
// atenuación automática.
// Versión 13 (F7): reparación de video (ruido, lente, estabilización y parpadeo).
// Versión 14 (F8): efectos propios apilables por clip.
// Versión 15 (F8): transiciones de la GPU.
// Versión 16 (F8): animaciones de entrada, salida y combinadas de los clips.
// Versión 17 (F8): capas de ajuste y mates de pista.
// Versión 18 (F8): curvas Bézier en los keyframes y desenfoque de movimiento.
// Versión 19 (F8): degradado, brillo, curva y separación de letras en los títulos.
// Versión 20 (F8): formas vectoriales y stickers animados.
// Versión 21 (F10): subtítulos dinámicos (resaltado y tiempos de las palabras).
// Versión 22 (F10): caras pixeladas.
// Versión 23: los videos se ven con su orientación (las medidas de los medios son las ya giradas).
// Versión 24: etiquetas de los medios.
// Versión 25 (F10): retoque de caras, reiluminación con un mapa de profundidad y clavado a un plano seguido.
// Versión 26: clips vinculados y tramo marcado de cada secuencia.
inline constexpr int kProjectFormatVersion = 26;
inline constexpr int kOrientationFormatVersion = 23;
inline constexpr const char* kProjectExtension = "mxproj";

struct LoadResult {
    std::optional<Project> project;
    QString error;
    int version = 0; // versión del formato con que se guardó
    QStringList missingMedia; // medios o LUT cuyo archivo no se encontró (el proyecto se abre igualmente)
};

QByteArray serializeProject(const Project& project, const QString& projectFilePath);
LoadResult deserializeProject(const QByteArray& json, const QString& projectFilePath);

// Transcripción en JSON (la usan el archivo de proyecto y el proceso de IA).
QJsonObject transcriptToJson(const Transcript& t);
Transcript transcriptFromJson(const QJsonObject& o);

// Estilo de un título en JSON (lo usan el archivo de proyecto y el intercambio OTIO).
QJsonObject titleToJson(const TitleStyle& s);
TitleStyle titleFromJson(const QJsonObject& o);

// Caras pixeladas de un clip en JSON (archivo de proyecto e intercambio OTIO).
QJsonObject facesToJson(const FaceBlur& faces);
FaceBlur facesFromJson(const QJsonObject& o);

// Forma y sticker en JSON (archivo de proyecto e intercambio OTIO).
QJsonObject shapeToJson(const ShapeStyle& s);
ShapeStyle shapeFromJson(const QJsonObject& o);
QJsonObject stickerToJson(const StickerStyle& s);
StickerStyle stickerFromJson(const QJsonObject& o);

// Efecto OpenFX (plugin, activo y parámetros) en JSON (archivo de proyecto e intercambio OTIO).
QJsonObject ofxEffectToJson(const OfxEffect& e);
OfxEffect ofxEffectFromJson(const QJsonObject& o);

// Animaciones de un clip en JSON, por hueco (archivo de proyecto e intercambio OTIO).
QJsonObject animationsToJson(const std::array<ClipAnimation, kAnimationSlots>& animations);
std::array<ClipAnimation, kAnimationSlots> animationsFromJson(const QJsonObject& o);

// Escritura atómica: o se guarda completo o el archivo anterior queda intacto.
bool saveProjectFile(const Project& project, const QString& path, QString* error = nullptr);
LoadResult loadProjectFile(const QString& path);

} // namespace movix::core
