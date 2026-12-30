#pragma once

#include "core/Edits.h"
#include "core/Project.h"

namespace movix::test {

// Proyecto de las pruebas del asistente, a 30 fps: en V1 playa (0-10 s), entrevista (10-30) y ciudad
// (30-38); un título en V2 (0-4); música en A1 (0-38); un marcador a los 12 s y dos medios sin usar.
inline core::Project assistantProject()
{
    using namespace core;
    Project p = Project::createDefault();
    p.settings.frameRate = {30, 1};
    const auto media = [&](const char* name, double seconds, bool video, bool still = false) {
        MediaItem m;
        m.path = std::string("D:\\privado\\") + name;
        m.name = name;
        m.duration = still ? 0 : TimeUs(seconds * kUsPerSecond);
        m.hasVideo = video;
        m.hasAudio = !still;
        m.isStill = still;
        if (video) {
            m.width = 1920;
            m.height = 1080;
        }
        return edit::addMedia(p, m);
    };
    const Id beach = media("playa.mp4", 60, true), talk = media("entrevista.mp4", 90, true), city = media("ciudad.mp4", 40, true);
    const Id music = media("musica.mp3", 120, false);
    media("logo.png", 0, true, true);
    media("atardecer.mp4", 12, true);
    while (p.videoTracks.size() < 2)
        edit::addTrack(p, TrackKind::Video);
    const Id v1 = p.videoTracks[0].id;
    edit::placeClip(p, v1, beach, 0, 0, 300);
    edit::placeClip(p, v1, talk, 300, 0, 600);
    edit::placeClip(p, v1, city, 900, 0, 240);
    TitleStyle style;
    style.text = "Vacaciones 2026";
    edit::placeTitle(p, p.videoTracks[1].id, 0, 120, style);
    edit::placeClip(p, p.audioTracks[0].id, music, 0, 0, 1140);
    edit::addMarkers(p, {360}, "ola");
    return p;
}
inline const std::vector<core::Clip>& video(const core::Project& p) { return p.videoTracks[0].clips; }

} // namespace movix::test
