# movix_render: composición en la GPU con Qt RHI (visor y exportación comparten el compositor).
add_library(movix_render STATIC
    Compositor.h Compositor.cpp
    OffscreenRenderer.h OffscreenRenderer.cpp
    GraphicsRenderer.h TitleRenderer.cpp ShapeRenderer.cpp StickerRenderer.cpp
    PaintUtils.h PaintUtils.cpp
    MaskRenderer.h MaskRenderer.cpp
    EffectPlan.h EffectPlan.cpp
)

target_include_directories(movix_render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
# QRhi (rhi/qrhi.h) se distribuye con los headers privados de QtGui en Qt 6.8.
target_link_libraries(movix_render PUBLIC movix_engine Qt6::Gui Qt6::GuiPrivate)

# ThorVG (MIT) dibuja los stickers animados (Lottie). No trae paquete de CMake.
find_path(THORVG_INCLUDE_DIR thorvg.h PATH_SUFFIXES thorvg-1 REQUIRED)
find_library(THORVG_LIBRARY thorvg-1 REQUIRED)
target_include_directories(movix_render PRIVATE ${THORVG_INCLUDE_DIR})
target_link_libraries(movix_render PRIVATE ${THORVG_LIBRARY})

# Stickers incluidos (los genera scripts/generar-stickers.py).
file(GLOB _stickers CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/stickers/*.json")
qt_add_resources(movix_render "movix_stickers"
    PREFIX "/movix"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${_stickers}
)

# PRECOMPILE: en Windows el HLSL se compila aquí (fxc) y no al usar cada sombreador por primera vez.
qt_add_shaders(movix_render "movix_shaders"
    PREFIX "/movix"
    PRECOMPILE
    FILES
        shaders/layer.vert
        shaders/layer.frag
        shaders/solid.frag
        shaders/canvas.frag
        shaders/fullscreen.vert
        shaders/nv12.frag
        shaders/effect.vert
        shaders/effect_filter.frag
        shaders/effect_color.frag
        shaders/effect_style.frag
        shaders/effect_distort.frag
        shaders/track_matte.frag
)

# Transiciones de gl-transitions (transitions/*.glsl, ver scripts/importar-transiciones.ps1): cada
# una se compila envuelta en el mismo preámbulo y epílogo.
set(_transitions "${CMAKE_CURRENT_SOURCE_DIR}/transitions")
file(GLOB _transition_sources CONFIGURE_DEPENDS "${_transitions}/*.glsl")
list(REMOVE_ITEM _transition_sources "${_transitions}/preambulo.glsl" "${_transitions}/epilogo.glsl")
file(READ "${_transitions}/preambulo.glsl" _preamble)
file(READ "${_transitions}/epilogo.glsl" _epilogue)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_transitions}/preambulo.glsl" "${_transitions}/epilogo.glsl")
set(_generated "")
foreach(_source IN LISTS _transition_sources)
    cmake_path(GET _source STEM _name)
    file(READ "${_source}" _body)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_source}")
    set(_out "${CMAKE_CURRENT_BINARY_DIR}/shaders/transitions/${_name}.frag")
    file(WRITE "${_out}.in" "${_preamble}\n${_body}${_epilogue}")
    configure_file("${_out}.in" "${_out}" COPYONLY) # solo cambia si cambia el contenido
    list(APPEND _generated "${_out}")
endforeach()
# Sin GLSL ES 1.00: varias usan construcciones que no admite.
qt_add_shaders(movix_render "movix_transitions"
    PREFIX "/movix"
    BASE "${CMAKE_CURRENT_BINARY_DIR}"
    PRECOMPILE
    GLSL "120,150"
    HLSL 50
    MSL 12
    FILES ${_generated}
)
