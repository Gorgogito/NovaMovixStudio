#include "MediaFiles.h"

#include "Timeline.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>

namespace movix::core {
namespace {

// Llama a `f` con cada ruta de archivo auxiliar (también las vacías) de un clip.
template <typename F>
void forEachPath(Clip& c, F&& f)
{
    f(c.color.value.lutPath);
    for (GradeKey& k : c.color.keys)
        f(k.grade.lutPath);
    f(c.matte.path);
    f(c.relight.path);
    if (c.faces)
        f(c.faces->skinPath);
}

std::string fileName(const std::string& path)
{
    const auto name = std::filesystem::path(std::u8string(path.begin(), path.end())).filename().u8string();
    return {name.begin(), name.end()};
}

} // namespace

std::vector<std::string> projectFiles(const Project& p)
{
    std::vector<std::string> files;
    auto add = [&](const std::string& path) {
        if (!path.empty() && std::find(files.begin(), files.end(), path) == files.end())
            files.push_back(path);
    };
    for (const MediaItem& m : p.media)
        add(m.path);
    Project copy = p; // forEachTrack recorre las pistas para editarlas
    copy.forEachTrack([&](Track& t) {
        for (Clip& c : t.clips)
            forEachPath(c, add);
    });
    return files;
}

bool sameMedia(const MediaItem& original, const MediaItem& found)
{
    return original.hasVideo == found.hasVideo && original.hasAudio == found.hasAudio && original.isStill == found.isStill
        && original.width == found.width && original.height == found.height
        && std::llabs(original.duration - found.duration) <= kUsPerSecond / 10;
}

namespace edit {

bool relinkMedia(Project& p, Id mediaId, const MediaItem& found, std::string* why)
{
    auto fail = [&](const char* message) {
        if (why)
            *why = message;
        return false;
    };
    MediaItem* m = p.findMedia(mediaId);
    if (!m)
        return fail("El medio ya no está en el proyecto.");

    const TimeUs tolerance = std::max(p.settings.frameDuration(), kUsPerSecond / 10);
    const char* problem = nullptr;
    p.forEachTrack([&](Track& t) {
        for (const Clip& c : t.clips) {
            if (c.isGenerated() || c.isCompound() || c.mediaId != mediaId)
                continue;
            if (t.kind == TrackKind::Video ? !found.hasVideo : !found.hasAudio)
                problem = t.kind == TrackKind::Video ? "Hay clips que usan su imagen y ese archivo no tiene video."
                                                     : "Hay clips que usan su sonido y ese archivo no tiene audio.";
            else if (!found.isStill && c.sourceIn + (c.freeze ? 0 : clipSourceSpan(p.settings, c)) > found.duration + tolerance)
                problem = "Ese archivo es más corto que los clips que lo usan.";
        }
    });
    if (problem)
        return fail(problem);

    const bool same = sameMedia(*m, found);
    MediaItem next = found;
    next.id = m->id;
    next.tags = m->tags;
    if (m->name != fileName(m->path)) // un nombre propio se conserva
        next.name = m->name;
    if (same) { // lo que se sabía de su contenido solo vale si es el mismo
        next.transcript = m->transcript;
        next.contentTags = m->contentTags;
    }
    if (next == *m)
        return fail("Es el mismo archivo.");
    *m = std::move(next);
    return true;
}

bool relinkFile(Project& p, const std::string& from, const std::string& to)
{
    if (from.empty() || to.empty() || from == to)
        return false;
    bool changed = false;
    p.forEachTrack([&](Track& t) {
        for (Clip& c : t.clips)
            forEachPath(c, [&](std::string& path) {
                if (path == from) {
                    path = to;
                    changed = true;
                }
            });
    });
    return changed;
}

} // namespace edit
} // namespace movix::core
