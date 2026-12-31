# movix_core: modelo del proyecto, ediciones, deshacer/rehacer, archivo de proyecto y evaluación
# de la línea de tiempo. Sin interfaz ni dependencias multimedia (solo Qt Core para JSON).
add_library(movix_core STATIC
    Animated.h Animated.cpp
    Effects.h Effects.cpp
    ClipEffects.h ClipEffects.cpp
    Transitions.h Transitions.cpp
    Animations.h Animations.cpp
    TitleTemplates.h TitleTemplates.cpp
    VideoFix.h VideoFix.cpp
    Layouts.h Layouts.cpp
    Subtitles.h Subtitles.cpp
    Faces.h Faces.cpp
    Shapes.h Shapes.cpp
    Project.h Project.cpp
    Edits.h Edits.cpp
    MediaSearch.h MediaSearch.cpp
    MediaFiles.h MediaFiles.cpp
    History.h History.cpp
    ProjectFile.h ProjectFile.cpp
    Timeline.h Timeline.cpp
    Transcript.h Transcript.cpp
    Story.h Story.cpp
    Otio.h Otio.cpp
)

target_include_directories(movix_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(movix_core PUBLIC Qt6::Core)
