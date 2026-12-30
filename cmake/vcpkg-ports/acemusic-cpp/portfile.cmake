# acemusic.cpp: solo su programa de línea de órdenes. Va con su propio ggml enlazado dentro porque lo
# compila con otros ajustes (GGML_MAX_NAME=128) y no puede compartir el de whisper.cpp. El proyecto no
# publica versiones, así que se fijan las revisiones exactas que se probaron.
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_BUILD_TYPE release)
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO ServeurpersoCom/acemusic.cpp
    REF 53bc029db12cd8568658e71c077afa3a62274df2
    SHA512 704fa13f42f0b8a6db38d4161a57e292d5d07c95e439529ad917d088a9ca0d057a150382dc226349d4365df7713a47a6b485e8a60cb69b0a6fedcf2d352b11d3
)
vcpkg_from_github(
    OUT_SOURCE_PATH GGML_PATH
    REPO ServeurpersoCom/ggml
    REF 9b044a1dabb929ba14444fab3fdff5ddebe067ee
    SHA512 fb662727a8836ec867b3e1540b91d67b9eaf0b74423e7ca000ece45d4604111d44999778f05a38eab76943f9078572b09b1c2471c802158ed93fce4a7282421e
)

# Rutas con acentos: en Windows el programa trabaja en UTF-8.
file(COPY "${CURRENT_PORT_DIR}/utf8.manifest" DESTINATION "${SOURCE_PATH}/tools")
vcpkg_replace_string("${SOURCE_PATH}/CMakeLists.txt"
    "add_executable(am-synth tools/am-synth.cpp"
    "add_executable(am-synth $<$<BOOL:\${WIN32}>:tools/utf8.manifest> tools/am-synth.cpp")

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        "-DGGML_SOURCE_DIR=${GGML_PATH}"
        -DGGML_VULKAN=ON
        "-DVulkan_GLSLC_EXECUTABLE=${CURRENT_HOST_INSTALLED_DIR}/tools/shaderc/glslc${VCPKG_HOST_EXECUTABLE_SUFFIX}"
        -DGGML_CCACHE=OFF
        -DGGML_NATIVE=OFF
        # Instrucciones mínimas, para que arranque en cualquier procesador: el trabajo lo hace la gráfica.
        -DGGML_AVX=OFF
        -DGGML_AVX2=OFF
        -DGGML_BMI2=OFF
        -DGGML_FMA=OFF
        -DGGML_F16C=OFF
)
vcpkg_cmake_build(TARGET am-synth)
file(INSTALL "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel/am-synth${VCPKG_TARGET_EXECUTABLE_SUFFIX}"
     DESTINATION "${CURRENT_PACKAGES_DIR}/tools/${PORT}" USE_SOURCE_PERMISSIONS)
# yyjson (MIT) lleva su licencia en el comentario inicial del archivo.
file(READ "${SOURCE_PATH}/vendor/yyjson/yyjson.h" _yyjson LIMIT 4000)
string(FIND "${_yyjson}" "*/" _end)
string(SUBSTRING "${_yyjson}" 0 ${_end} _yyjson)
file(WRITE "${CURRENT_BUILDTREES_DIR}/yyjson/LICENSE" "${_yyjson}*/\n")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE" "${GGML_PATH}/LICENSE" "${CURRENT_BUILDTREES_DIR}/yyjson/LICENSE"
    COMMENT "acemusic.cpp y ggml: MIT. Incluye yyjson (MIT) y minimp3 (CC0).")
