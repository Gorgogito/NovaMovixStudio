qt_add_executable(MovixStudio WIN32
    main.cpp
    PlayerForeign.h
    VideoView.h VideoView.cpp
    HdrMonitor.h HdrMonitor.cpp
    ScopeFeed.h
    ScopeView.h ScopeView.cpp
    EffectNames.h
    ColorWheelProvider.h
    ThumbnailProvider.h ThumbnailProvider.cpp
    LibraryPreviews.h LibraryPreviews.cpp
    Waveform.h Waveform.cpp
    TimelineModels.h TimelineModels.cpp
    ProjectController.h ProjectController.cpp ProjectControllerColor.cpp ProjectControllerOfx.cpp ProjectControllerEffects.cpp ProjectControllerElements.cpp ProjectControllerFiles.cpp
    AutosaveStore.h AutosaveStore.cpp
    AppLog.h AppLog.cpp
    OfxOverlayItem.h OfxOverlayItem.cpp
    ExportController.h ExportController.cpp
    VoiceoverController.h VoiceoverController.cpp
    RecordController.h RecordController.cpp
    AiController.h AiController.cpp
    AudioPreview.h AudioPreview.cpp
    UpdateController.h UpdateController.cpp
    TemplateStore.h TemplateStore.cpp
    ScriptHost.h ScriptHost.cpp
    AssistantController.h AssistantController.cpp
    StoryController.h StoryController.cpp
    CoverController.h CoverController.cpp
    ShortcutController.h ShortcutController.cpp
    Workspace.h Workspace.cpp
    ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest
)
# Nombre del ejecutable (el objetivo y el módulo QML conservan el nombre interno).
set_target_properties(MovixStudio PROPERTIES OUTPUT_NAME NovaMovixStudio)
if(WIN32)
    set(MOVIX_ICON_FILE "${CMAKE_CURRENT_SOURCE_DIR}/icons/movixstudio.ico")
    configure_file(movixstudio.rc.in movixstudio.rc @ONLY)
    target_sources(MovixStudio PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/movixstudio.rc)
endif()
# Versión publicada más reciente (API de GitHub); vacía = sin búsqueda de actualizaciones.
set(MOVIX_UPDATE_URL "https://api.github.com/repos/Gorgogito/NovaMovixStudio/releases/latest"
    CACHE STRING "Dirección de la versión más reciente (formato de la API de versiones de GitHub)")
target_compile_definitions(MovixStudio PRIVATE MOVIX_VERSION="${PROJECT_VERSION}" MOVIX_UPDATE_URL="${MOVIX_UPDATE_URL}")
if(MSVC)
    # C4702 (código inalcanzable) proviene de plantillas de Qt instanciadas en Debug.
    target_compile_options(MovixStudio PRIVATE /wd4702)
endif()

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

set(MOVIX_ICONS
    logo play pause step-back step-forward skip-start skip-end volume volume-mute folder-open
    scissors trash undo redo magnet plus eye eye-off lock lock-open zoom-in zoom-out fit film music
    export import settings save link bell tool-select tool-ripple tool-roll tool-slip)
list(TRANSFORM MOVIX_ICONS PREPEND "icons/")
list(TRANSFORM MOVIX_ICONS APPEND ".svg")

qt_add_qml_module(MovixStudio
    URI MovixStudio
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/Theme.qml
        qml/Format.js
        qml/IconButton.qml
        qml/MxSlider.qml
        qml/InfoRow.qml
        qml/Banner.qml
        qml/Section.qml
        qml/AiMenuItem.qml
        qml/NoticesPanel.qml
        qml/TransportBar.qml
        qml/ViewerPanel.qml
        qml/MediaBin.qml
        qml/Inspector.qml
        qml/Timeline.qml
        qml/TimeRuler.qml
        qml/TrackHeader.qml
        qml/TimelineClip.qml
        qml/ExportDialog.qml
        qml/ProjectSettingsDialog.qml
        qml/PropertyRow.qml
        qml/LibraryPanel.qml
        qml/TransformOverlay.qml
        qml/DrawOverlay.qml
        qml/GraphicPanel.qml
        qml/RecordDialog.qml
        qml/RecordBar.qml
        qml/RegionPicker.qml
        qml/Teleprompter.qml
        qml/MontageDialog.qml
        qml/ShortsDialog.qml
        qml/FacesPanel.qml
        qml/AnnotationOverlay.qml
        qml/AnnotationTools.qml
        qml/ScopesPanel.qml
        qml/ColorPanel.qml
        qml/ColorWheel.qml
        qml/CurveEditor.qml
        qml/EasingDialog.qml
        qml/EffectsPanel.qml
        qml/ClipEffects.qml
        qml/PreviewCard.qml
        qml/CatalogBrowser.qml
        qml/AnimationPanel.qml
        qml/SliderRow.qml
        qml/RelightPanel.qml
        qml/PinPanel.qml
        qml/SubtitlesDialog.qml
        qml/SpellingDialog.qml
        qml/ModelsDialog.qml
        qml/AiStatus.qml
        qml/TranscriptPanel.qml
        qml/SilenceDialog.qml
        qml/TtsDialog.qml
        qml/NewVoiceDialog.qml
        qml/ImagesDialog.qml
        qml/MusicDialog.qml
        qml/MusicStyles.qml
        qml/StoryDialog.qml
        qml/StoryScene.qml
        qml/CoverDialog.qml
        qml/SoundDialog.qml
        qml/AudioProposals.qml
        qml/AceMusicLink.qml
        qml/AssistantPanel.qml
        qml/TranslateDialog.qml
        qml/UpdateBanner.qml
        qml/MulticamOverlay.qml
        qml/NameDialog.qml
        qml/MissingFilesDialog.qml
        qml/OfxEffects.qml
        qml/KeyframeButton.qml
        qml/ShortcutsDialog.qml
        qml/MixerPanel.qml
        qml/DuckDialog.qml
        qml/VoiceoverDialog.qml
    RESOURCES
        ${MOVIX_ICONS}
)

# Scripts incluidos (":/scripts/*.js"); los del usuario van en su carpeta de datos.
file(GLOB MOVIX_SCRIPTS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS scripts/*.js)
qt_add_resources(MovixStudio movix_scripts PREFIX / FILES ${MOVIX_SCRIPTS})
# El asistente: lo que se le explica al modelo y las funciones que puede usar.
qt_add_resources(MovixStudio movix_asistente PREFIX / FILES asistente/guia.md asistente/ayudas.js)

target_link_libraries(MovixStudio PRIVATE
    movix_core movix_engine movix_render movix_export movix_playback movix_record movix_ai
    Qt6::Gui Qt6::GuiPrivate Qt6::Quick Qt6::QuickControls2 $<$<PLATFORM_ID:Windows>:dbghelp>)

# La interfaz está solo en español de Perú (las cadenas del código). Los textos propios de Qt
# (Aceptar, Cancelar, Cerrar...) vienen de su traducción, que va dentro del ejecutable.
get_target_property(MOVIX_QMAKE Qt6::qmake IMPORTED_LOCATION)
get_filename_component(MOVIX_QT_TRANSLATIONS "${MOVIX_QMAKE}/../../translations" ABSOLUTE)
set_source_files_properties("${MOVIX_QT_TRANSLATIONS}/qtbase_es.qm" PROPERTIES QT_RESOURCE_ALIAS qtbase_es.qm)
qt_add_resources(MovixStudio movix_qt_es PREFIX /i18n FILES "${MOVIX_QT_TRANSLATIONS}/qtbase_es.qm")

# Para ejecutar desde el directorio de compilación: DLL de FFmpeg junto al ejecutable.
add_custom_command(TARGET MovixStudio POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FFMPEG_RUNTIME_DLLS} $<TARGET_FILE_DIR:MovixStudio>)

# Instalación autocontenida (cmake --install): ejecutable, Qt y plugins QML en una sola carpeta
# plana, como es habitual en Windows; el resto de las DLL y las licencias, en cmake/Packaging.cmake.
install(TARGETS MovixStudio RUNTIME DESTINATION .)
# Sin la biblioteca de ejecución (va junto al programa), sin compiladores de sombreadores de
# Direct3D (D3D11 usa d3dcompiler_47.dll, que ya trae Windows; dxil.dll es propietaria y solo
# serviría para D3D12), sin OpenGL por software y sin los complementos de depuración de QML.
qt_generate_deploy_qml_app_script(TARGET MovixStudio OUTPUT_SCRIPT deploy_script NO_TRANSLATIONS
    DEPLOY_TOOL_OPTIONS --no-compiler-runtime --no-system-d3d-compiler --no-system-dxc-compiler --no-opengl-sw
                        --skip-plugin-types qmltooling)
install(SCRIPT ${deploy_script})
