# movix_record: grabación de pantalla, cámara, micrófono y audio del sistema con un reloj común.
add_library(movix_record STATIC
    AudioClock.h AudioClock.cpp
    VideoSource.h ScreenSource.cpp CameraSource.cpp
    Recorder.h Recorder.cpp
)

target_include_directories(movix_record PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(movix_record
    PUBLIC movix_media movix_playback
    PRIVATE FFmpeg::avdevice)
if(WIN32)
    # Windows.Graphics.Capture (C++/WinRT, del SDK de Windows).
    target_link_libraries(movix_record PRIVATE d3d11 dxgi dwmapi windowsapp)
endif()
