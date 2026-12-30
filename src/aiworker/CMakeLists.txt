# movix-ai-worker: proceso aparte que ejecuta los trabajos de IA (ver ai/WorkerProtocol.h).
add_executable(movix-ai-worker main.cpp ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest)
target_link_libraries(movix-ai-worker PRIVATE movix_ai movix_core movix_media)

# Las variantes del backend de CPU de ggml (ggml-cpu-haswell.dll...) se cargan en tiempo de
# ejecución: el toolchain de vcpkg no las copia porque nadie las enlaza.
set(MOVIX_VCPKG_BIN "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin")
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(MOVIX_VCPKG_BIN "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin")
endif()
file(GLOB MOVIX_GGML_BACKENDS "${MOVIX_VCPKG_BIN}/ggml-cpu-*.dll" "${MOVIX_VCPKG_BIN}/ggml-vulkan.dll")

# DLL de FFmpeg, de ONNX Runtime y backends de ggml junto al ejecutable (whisper, ggml, eSpeak y
# SentencePiece los copia el toolchain de vcpkg), y los datos de eSpeak NG.
add_custom_command(TARGET movix-ai-worker POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FFMPEG_RUNTIME_DLLS} ${MOVIX_GGML_BACKENDS} ${ONNXRUNTIME_RUNTIME_DLLS}
            "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/espeak-ng.dll" # solo hay versión Release
            # Cargador de Vulkan (Khronos, Apache-2.0): Dawn (WebGPU) lo busca junto a su DLL.
            "${MOVIX_VCPKG_BIN}/vulkan-1.dll"
            $<TARGET_FILE_DIR:movix-ai-worker>
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${MOVIX_ESPEAK_DATA} $<TARGET_FILE_DIR:movix-ai-worker>/espeak-ng-data)

# movix-music: crea música con ACE Music v1 Flash (programa independiente, ver el puerto acemusic-cpp).
set(MOVIX_MUSIC_TOOL "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/acemusic-cpp/am-synth${CMAKE_EXECUTABLE_SUFFIX}")
add_custom_command(TARGET movix-ai-worker POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MOVIX_MUSIC_TOOL}"
            "$<TARGET_FILE_DIR:movix-ai-worker>/movix-music${CMAKE_EXECUTABLE_SUFFIX}")
install(PROGRAMS "${MOVIX_MUSIC_TOOL}" RENAME "movix-music${CMAKE_EXECUTABLE_SUFFIX}" DESTINATION .)

# movix-sound: crea efectos de sonido con MOSS-SoundEffect v2 (programa independiente, ver el puerto audio-cpp).
set(MOVIX_SOUND_TOOL "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/audio-cpp/audiocpp_cli${CMAKE_EXECUTABLE_SUFFIX}")
add_custom_command(TARGET movix-ai-worker POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MOVIX_SOUND_TOOL}"
            "$<TARGET_FILE_DIR:movix-ai-worker>/movix-sound${CMAKE_EXECUTABLE_SUFFIX}")
install(PROGRAMS "${MOVIX_SOUND_TOOL}" RENAME "movix-sound${CMAKE_EXECUTABLE_SUFFIX}" DESTINATION .)

install(TARGETS movix-ai-worker RUNTIME DESTINATION .)
# Las DLL que enlaza y los complementos de ggml y ONNX Runtime los instala cmake/Packaging.cmake.
install(FILES "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/espeak-ng.dll" "${MOVIX_VCPKG_BIN}/vulkan-1.dll" DESTINATION .)
install(DIRECTORY ${MOVIX_ESPEAK_DATA} DESTINATION .)
