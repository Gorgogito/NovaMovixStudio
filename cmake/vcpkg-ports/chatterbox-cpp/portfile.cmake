# chatterbox.cpp: solo la biblioteca (tts-cpp), con el ggml de vcpkg que ya usa whisper.cpp. El proyecto
# no publica versiones estables, así que se fija la revisión exacta que se probó.
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO vricosti/chatterbox.cpp
    REF 23b94672fbae6f2b54d88a86e4fe09f9cb34db7a
    SHA512 d458daff2d55f8a90ac4b44e6e9469c587873bf09465b2cee884130d1c27943b3033b3be3b295ee0872636d18b5367e955687e19d0362c4a98b6836d6253e727
)

# El analizador del texto es otra biblioteca estática que el proyecto olvida instalar.
vcpkg_replace_string("${SOURCE_PATH}/CMakeLists.txt" "install(TARGETS tts-cpp
            EXPORT" "install(TARGETS tts-cpp mtl_tokenizer
            EXPORT")
vcpkg_replace_string("${SOURCE_PATH}/CMakeLists.txt"
    "target_include_directories(mtl_tokenizer PUBLIC \${CMAKE_CURRENT_SOURCE_DIR}/src)"
    "target_include_directories(mtl_tokenizer PUBLIC $<BUILD_INTERFACE:\${CMAKE_CURRENT_SOURCE_DIR}/src>)")
vcpkg_replace_string("${SOURCE_PATH}/cmake/tts-cppConfig.cmake.in" "find_dependency(ggml CONFIG)"
    "find_dependency(ggml CONFIG)\nfind_dependency(OpenMP)")

file(COPY "${CURRENT_PORT_DIR}/ggml-dl.h" DESTINATION "${SOURCE_PATH}/src")
vcpkg_replace_string("${SOURCE_PATH}/CMakeLists.txt" "    target_compile_features(tts-cpp PUBLIC cxx_std_17)"
    "    target_compile_features(tts-cpp PUBLIC cxx_std_17)
    target_compile_options(tts-cpp PRIVATE \"$<IF:$<CXX_COMPILER_ID:MSVC>,/FIggml-dl.h,SHELL:-include ggml-dl.h>\")")

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DTTS_CPP_USE_SYSTEM_GGML=ON
        -DTTS_CPP_BUILD_EXECUTABLES=OFF
        -DTTS_CPP_BUILD_TESTS=OFF
        -DGGML_VULKAN=ON
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(PACKAGE_NAME tts-cpp)
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
