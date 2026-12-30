#pragma once

#include <QString>

#include <cstdint>
#include <vector>

// Modelos de IA que la aplicación sabe descargar y usar. Se guardan en la carpeta de datos local
// del usuario (o en MOVIX_MODELS_DIR, si está definida) y se verifican con SHA-256 al descargarlos.
// Un modelo puede tener varios archivos (p. ej. codificador, decodificador y tokenizador), que se
// guardan juntos en su subcarpeta.
namespace movix::ai {

enum class ModelTask {
    Transcription, // whisper.cpp (ggml)
    VoiceActivity, // Silero VAD (ggml)
    Denoise,       // RNNoise (.rnnn, filtro arnndn de FFmpeg)
    Speech,        // texto a voz: Kokoro (ONNX) + voces
    Translation,   // traducción: Opus-MT (Marian, ONNX) + SentencePiece
    Separation,    // separación de fuentes: HTDemucs (ONNX)
    Matting,       // recorte de fondo: MODNet, BiRefNet (ONNX)
    Upscaling,     // escalado: Real-ESRGAN (ONNX)
    Interpolation, // fotogramas intermedios: RIFE (ONNX)
    Segmentation,  // objetos con un clic: SAM 2.1 (ONNX)
    Faces,         // detección de caras: YuNet (ONNX)
    Inpainting,    // relleno de huecos para borrar objetos: LaMa (ONNX)
    Depth,         // profundidad para reiluminar: Depth Anything V2 Small (ONNX)
    Dictionary,    // corrección ortográfica: diccionarios Hunspell de LibreOffice
    SkinParsing,   // piel de la cara píxel a píxel para el retoque: BiSeNet (ONNX)
    Music,         // crear música: ACE Music v1 Flash (acemusic.cpp)
    Sound,         // crear efectos de sonido: MOSS-SoundEffect v2 (audio.cpp)
    Tagging,       // etiquetas por el contenido de la imagen: CLIP ViT-B/32 (ONNX)
};

struct ModelFile {
    QString name;   // nombre del archivo dentro de la carpeta del modelo
    QString url;
    QString sha256; // hexadecimal en minúsculas
    std::int64_t size = 0;
};

struct ModelInfo {
    QString id;          // identificador estable ("whisper-base")
    ModelTask task = ModelTask::Transcription;
    QString name;        // nombre visible
    QString description; // traducible (ver ModelCatalog.cpp)
    QString license;
    QString folder;      // subcarpeta ("" = la raíz de los modelos)
    std::vector<ModelFile> files; // el primero es el principal
    std::int64_t totalSize() const;
    // Los modelos que hay que convertir no están publicados: se preparan con un script o se copian.
    bool downloadable() const { return !files.empty() && !files.front().url.isEmpty(); }
};

const std::vector<ModelInfo>& modelCatalog();
const ModelInfo* findModel(const QString& id);
// Modelos que se proponen por defecto.
QString defaultTranscriptionModel();
QString defaultVadModel();
QString defaultDenoiseModel();
QString speechModel();
QString mexicanVoiceModel(); // voz de Piper
QString cloneModel();        // voz imitada; no se descarga (ver ModelInfo::downloadable)
QString musicModel();
QString soundModel();
QString separationModel();
QString portraitMatteModel();
QString generalMatteModel();
QString upscaleModel();
QString interpolationModel();
QString segmentationModel();
QString faceModel();
QString inpaintModel();
QString depthModel();
QString tagModel();
QString skinModel();
// Modelo de traducción de `from` a `to` ("es", "en"); vacío si no hay.
QString translationModel(const QString& from, const QString& to);
// Diccionario ortográfico de un idioma ("es", "en"); vacío si no hay.
QString dictionaryModel(const QString& language);

QString modelsDirectory(); // la crea si no existe
QString modelFolder(const ModelInfo& model);
QString modelPath(const ModelInfo& model); // el archivo principal
QString modelFilePath(const ModelInfo& model, const QString& fileName);
// Instalado = todos sus archivos existen con el tamaño esperado (el hash se comprobó al descargarlos).
bool isModelInstalled(const ModelInfo& model);

} // namespace movix::ai
