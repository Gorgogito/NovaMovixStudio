# movix_ai: IA local. Catálogo y descarga de modelos, cliente del proceso de IA y los algoritmos
# que ese proceso ejecuta: whisper.cpp (transcripción, detección de voz), ONNX Runtime (texto a voz,
# traducción, separación de voces), eSpeak NG (fonemas), SentencePiece y DSP propio (ritmo, escenas,
# sincronización por audio).
find_package(whisper CONFIG REQUIRED)
find_package(tts-cpp CONFIG REQUIRED) # Chatterbox (voz imitada), sobre el mismo ggml
# SentencePiece (vcpkg) es estática y sin configuración CMake: depende de protobuf-lite y abseil.
find_package(protobuf CONFIG REQUIRED)
find_package(absl CONFIG REQUIRED)
find_library(SENTENCEPIECE_LIBRARY sentencepiece REQUIRED)
find_path(ESPEAKNG_INCLUDE_DIR espeak-ng/speak_lib.h REQUIRED)
find_library(ESPEAKNG_LIBRARY espeak-ng REQUIRED)
# Hunspell (vcpkg) no trae configuración CMake: ortografía de títulos y subtítulos.
find_path(HUNSPELL_INCLUDE_DIR hunspell/hunspell.hxx REQUIRED)
find_library(HUNSPELL_LIBRARY NAMES hunspell-1.7 hunspell REQUIRED)

add_library(movix_ai STATIC
    ModelCatalog.h ModelCatalog.cpp
    ModelDownloader.h ModelDownloader.cpp
    WorkerProtocol.h
    AiWorkerClient.h AiWorkerClient.cpp
    ImageServer.h ImageServer.cpp
    ChatServer.h ChatServer.cpp
    ToolEngine.h ToolEngine.cpp
    ChildProcess.h ChildProcess.cpp
    MusicEngine.h MusicEngine.cpp
    SoundEngine.h SoundEngine.cpp
    GpuMemory.h GpuMemory.cpp
    Speech.h Speech.cpp
    Scenes.h Scenes.cpp
    Beats.h Beats.cpp
    AudioSync.h AudioSync.cpp
    Onnx.h Onnx.cpp
    OnnxRewrite.h OnnxRewrite.cpp
    Tts.h Tts.cpp
    SpeechText.h SpeechText.cpp
    VoiceClone.h VoiceClone.cpp
    EnglishG2P.h EnglishG2P.cpp
    Translate.h Translate.cpp
    Separation.h Separation.cpp
    Vision.h Vision.cpp
    VideoAi.h VideoAi.cpp
    Tracking.h Tracking.cpp
    Faces.h Faces.cpp
    Highlights.h Highlights.cpp
    Inpaint.h Inpaint.cpp
    Depth.h Depth.cpp
    PlanarTrack.h PlanarTrack.cpp
    Spelling.h Spelling.cpp
    ImageTags.h ImageTags.cpp
    SkinParse.h SkinParse.cpp
)

# Etiquetas de contenido: nombres y vectores de CLIP (los genera tools/make_clip_labels.py).
qt_add_resources(movix_ai "movix_clip_labels"
    PREFIX "/movix/clip"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/clip"
    FILES clip/labels.json clip/vectors.bin
)

target_include_directories(movix_ai PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_include_directories(movix_ai PRIVATE ${ESPEAKNG_INCLUDE_DIR} ${HUNSPELL_INCLUDE_DIR}/hunspell)
target_link_libraries(movix_ai
    PUBLIC movix_core movix_media Qt6::Core Qt6::Network onnxruntime::onnxruntime
    PRIVATE whisper tts-cpp::tts-cpp ${ESPEAKNG_LIBRARY} ${HUNSPELL_LIBRARY})
target_link_libraries(movix_ai PRIVATE ${SENTENCEPIECE_LIBRARY} protobuf::libprotobuf-lite absl::flags absl::flags_marshalling absl::flags_reflection)
if(WIN32)
    target_link_libraries(movix_ai PRIVATE dxgi pdh)
endif()

# Datos de eSpeak NG (fonemas y diccionarios de todos los idiomas): van junto al ejecutable.
set(MOVIX_ESPEAK_DATA "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/espeak-ng/espeak-ng-data" CACHE INTERNAL "")
