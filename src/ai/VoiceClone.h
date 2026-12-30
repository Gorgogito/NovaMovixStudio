#pragma once

#include "ai/Speech.h"

#include <string>
#include <vector>

// Voz imitada a partir de una muestra, con Chatterbox Multilingual (español latinoamericano) sobre
// ggml. De la muestra se calcula un perfil (.voz) y solo se guarda ese perfil.
//
// El modelo se salta o añade palabras de vez en cuando. Por eso el texto se genera por trozos y cada
// uno se transcribe con Whisper: si lo oído no se parece al texto, se repite con otra semilla.
namespace movix::ai {

inline constexpr int kCloneSampleRate = 24000;
inline constexpr double kMinVoiceSample = 5.0; // segundos

// Archivos del modelo dentro de su carpeta (ver ModelCatalog).
inline constexpr const char* kCloneTextModel = "t3.gguf";
inline constexpr const char* kCloneSoundModel = "s3gen.gguf";

// Calcula el perfil de la voz que se oye en `samplePath` (audio o video) y lo escribe en `voiceFile`.
bool learnVoice(const std::string& modelFolder, const std::string& samplePath, const std::string& voiceFile,
                std::string* error = nullptr, const ProgressFn& progress = {}, const CancelFn& cancel = {});

struct CloneOptions {
    std::string whisperModel; // para comprobar lo que se generó; vacío = sin comprobar
    int seed = 42;
    int attempts = 4;         // por trozo
};

struct CloneResult {
    std::vector<float> audio;          // mono, kCloneSampleRate
    std::vector<std::string> doubtful; // trozos que ni repitiendo sonaron como el texto
    int retries = 0;
};

bool synthesizeClone(const std::string& modelFolder, const std::string& voiceFile, const std::string& text,
                     const CloneOptions& options, CloneResult& out, std::string* error = nullptr, const ProgressFn& progress = {},
                     const CancelFn& cancel = {});

} // namespace movix::ai
