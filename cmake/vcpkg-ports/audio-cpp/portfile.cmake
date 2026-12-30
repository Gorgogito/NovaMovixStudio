# audio.cpp: solo su programa de línea de órdenes y solo con el modelo de efectos de sonido. Va con su
# propio ggml enlazado dentro, modificado por ellos, que no puede compartir el de whisper.cpp.
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_BUILD_TYPE release)
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO 0xShug0/audio.cpp
    REF 488cdc6f4b2e16ce01f000c5d93e717e70c0ff76 # v0.9.9
    SHA512 bcd1b472c61e2c67bc02b4ea607cb5f5e1860c829c63fe6f0872f7c06274c33e432e4f39aba71b57219e3bf0d104f5dcde40135e9a96002f58d2f20e5168cce0
)

# Avance: el original manda los 100 pasos de una vez y no cuenta nada hasta el final.
set(_denoiser "${SOURCE_PATH}/src/framework/sampling/device_denoiser_runtime.cpp")
vcpkg_replace_string("${_denoiser}"
    "                throw std::runtime_error(graph_.label() + \" sampling graph execution failed\");\n            }\n"
    "                throw std::runtime_error(graph_.label() + \" sampling graph execution failed\");\n            }\n            ggml_backend_synchronize(backend);\n            std::printf(\"[PASO] %zu/%zu\\n\", step + 1, size_t(sequence.steps));\n            std::fflush(stdout);\n")
file(READ "${_denoiser}" _text)
file(WRITE "${_denoiser}" "#include <cstdio>\n${_text}")

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DAUDIOCPP_DEPLOYMENT_BUILD=ON
        -DAUDIOCPP_MODEL_SET=custom
        -DAUDIOCPP_MODELS=moss_soundeffect
        -DENGINE_ENABLE_VULKAN=ON
        -DENGINE_ENABLE_CUDA=OFF
        -DENGINE_ENABLE_OPENMP=OFF
        # Sin instrucciones del procesador que compila: el trabajo lo hace la gráfica.
        -DENGINE_ENABLE_NATIVE_CPU=OFF
        "-DVulkan_GLSLC_EXECUTABLE=${CURRENT_HOST_INSTALLED_DIR}/tools/shaderc/glslc${VCPKG_HOST_EXECUTABLE_SUFFIX}"
)
vcpkg_cmake_build(TARGET audiocpp_cli)
file(INSTALL "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel/bin/audiocpp_cli${VCPKG_TARGET_EXECUTABLE_SUFFIX}"
     DESTINATION "${CURRENT_PACKAGES_DIR}/tools/${PORT}" USE_SOURCE_PERMISSIONS)
set(_external "${SOURCE_PATH}/external")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE" "${_external}/ggml/LICENSE" "${_external}/cJSON/LICENSE"
    "${_external}/libyaml/License" "${_external}/lz4/LICENSE" "${_external}/sentencepiece/LICENSE"
    "${_external}/sentencepiece/third_party/absl/LICENSE" "${_external}/sentencepiece/third_party/darts_clone/LICENSE"
    "${_external}/sentencepiece/third_party/esaxx/LICENSE" "${_external}/sentencepiece/third_party/protobuf-lite/LICENSE"
    "${_external}/utf8proc/LICENSE.md"
    COMMENT "audio.cpp y SentencePiece: Apache-2.0. ggml, cJSON, libyaml y utf8proc: MIT. LZ4: BSD-2-Clause.")
