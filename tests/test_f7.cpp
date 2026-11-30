// F7: punto de anclaje, espejo, fotograma congelado y guardar un fotograma como imagen.
#include "TestMedia.h"
#include "core/Edits.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"
#include "engine/MediaImport.h"
#include "export/Exporter.h"
#include "render/OffscreenRenderer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QImage>
#include <QTemporaryDir>

#include <cmath>
#include <numbers>

using namespace movix;
using namespace movix::core;
using Catch::Approx;

namespace {

Project projectWithVideo(Id& media)
{
    Project p = Project::createDefault();
    p.settings.width = 640;
    p.settings.height = 360;
    p.settings.frameRate = {30, 1};
    MediaItem m;
    m.path = "C:/medios/video.mp4";
    m.name = "video.mp4";
    m.duration = 10 * kUsPerSecond;
    m.hasVideo = m.hasAudio = true;
    m.width = 640;
    m.height = 360;
    m.frameRate = 30;
    media = edit::addMedia(p, m);
    return p;
}

// Fotograma RGBA: mitad izquierda roja y mitad derecha azul.
std::shared_ptr<const media::VideoFrame> redBlue(int w, int h)
{
    auto f = std::make_shared<media::VideoFrame>();
    f->format = media::PixelFormat::RGBA;
    f->width = w;
    f->height = h;
    f->rgba.resize(size_t(w) * size_t(h) * 4);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint8_t* px = f->rgba.data() + (size_t(y) * size_t(w) + size_t(x)) * 4;
            px[0] = x < w / 2 ? 255 : 0;
            px[1] = 0;
            px[2] = x < w / 2 ? 0 : 255;
            px[3] = 255;
        }
    }
    return f;
}

} // namespace

TEST_CASE("F7: el punto de anclaje queda fijo al escalar y girar", "[core][f7]")
{
    constexpr double W = 1920, H = 1080, fitW = 1920, fitH = 1080;
    for (double ax : {0.0, 0.5, 0.8}) {
        for (double ay : {0.0, 0.5, 1.0}) {
            for (double scale : {0.5, 1.0, 2.0}) {
                for (double degrees : {0.0, 90.0, -33.0}) {
                    LayerTransform t{0.1, -0.2, scale, degrees, ax, ay};
                    const LayerPlacement p = placeLayer(t, W, H, fitW, fitH);
                    // Dónde cae el punto de anclaje una vez escalada y girada la capa.
                    const double r = degrees * std::numbers::pi / 180.0;
                    const double lx = (ax - 0.5) * 2 * p.halfWidth, ly = (ay - 0.5) * 2 * p.halfHeight;
                    const double x = p.centerX + std::cos(r) * lx - std::sin(r) * ly;
                    const double y = p.centerY + std::sin(r) * lx + std::cos(r) * ly;
                    CHECK(x == Approx(W * (0.5 + t.x) + (ax - 0.5) * fitW).margin(1e-6));
                    CHECK(y == Approx(H * (0.5 + t.y) + (ay - 0.5) * fitH).margin(1e-6));
                }
            }
        }
    }
    // Sin escala ni giro, mover el anclaje no desplaza la imagen.
    const LayerPlacement moved = placeLayer(LayerTransform{0, 0, 1, 0, 0.1, 0.9}, W, H, fitW, fitH);
    CHECK(moved.centerX == Approx(W / 2));
    CHECK(moved.centerY == Approx(H / 2));
}

TEST_CASE("F7: el espejo voltea la imagen, su recorte y no la desplaza", "[render][f7]")
{
    constexpr int W = 320, H = 180;
    render::OffscreenRenderer renderer;
    QString error;
    REQUIRE(renderer.init(W, H, &error));
    engine::FrameBundle bundle;
    bundle.canvasWidth = W;
    bundle.canvasHeight = H;
    engine::LayerFrame layer;
    layer.clipId = 1;
    layer.frame = redBlue(64, 36);
    std::vector<uint8_t> rgba;
    auto red = [&](int x, int y) { return int(rgba[(size_t(y) * W + size_t(x)) * 4]); };
    auto blue = [&](int x, int y) { return int(rgba[(size_t(y) * W + size_t(x)) * 4 + 2]); };

    layer.transform.flipX = true;
    bundle.layers = {layer};
    REQUIRE(renderer.render(bundle, rgba));
    CHECK(blue(40, H / 2) > 240);
    CHECK(red(40, H / 2) < 15);
    CHECK(red(W - 40, H / 2) > 240);

    // Recortada la mitad izquierda (la roja) y en espejo, queda la azul a la izquierda.
    bundle.layers[0].crop.left = 0.5;
    REQUIRE(renderer.render(bundle, rgba));
    CHECK(blue(40, H / 2) > 240);
    CHECK(blue(W - 40, H / 2) < 15);
    CHECK(red(W - 40, H / 2) < 15);

    // Reducida y desplazada: el espejo no cambia dónde está.
    bundle.layers[0].crop = {};
    bundle.layers[0].transform = {0.25, 0.0, 0.5, 0.0, 0.5, 0.5, true, false};
    REQUIRE(renderer.render(bundle, rgba));
    CHECK(blue(W / 2 + 20, H / 2) > 240);  // la capa va de x = 160 a 320
    CHECK(red(W - 20, H / 2) > 240);
    CHECK(red(40, H / 2) + blue(40, H / 2) < 15);
}

TEST_CASE("F7: congelar un fotograma inserta una imagen quieta y sin audio", "[core][f7]")
{
    Id media = kNoId;
    Project p = projectWithVideo(media);
    const Id v1 = p.videoTracks[0].id;
    const Id clip = edit::placeClip(p, v1, media, 0, kUsPerSecond, 150);
    REQUIRE(edit::toggleKeyframe(p, clip, edit::Property::PositionX, 0));
    REQUIRE(edit::toggleKeyframe(p, clip, edit::Property::PositionX, 120));
    REQUIRE(edit::setProperty(p, clip, edit::Property::PositionX, 120, 1.0));
    REQUIRE(edit::setClipFlip(p, clip, true, false));
    const Id next = edit::placeClip(p, v1, media, 150, 0, 30);

    const Id frozen = edit::freezeFrame(p, clip, 60, 45);
    REQUIRE(frozen != kNoId);
    REQUIRE(p.validate());
    const auto& clips = p.videoTracks[0].clips;
    REQUIRE(clips.size() == 4);
    CHECK(clips[0].start == 0);
    CHECK(clips[0].duration == 60);
    CHECK(clips[1].id == frozen);
    CHECK(clips[1].start == 60);
    CHECK(clips[1].duration == 45);
    CHECK(clips[2].start == 105);
    CHECK(clips[2].duration == 90);
    CHECK(clips[3].id == next);
    CHECK(clips[3].start == 195); // lo posterior se desplaza
    const Clip& f = clips[1];
    CHECK(f.freeze);
    CHECK(f.audioDetached);
    CHECK(f.sourceIn == 3 * kUsPerSecond);
    CHECK(clips[2].sourceIn == 3 * kUsPerSecond); // el video sigue donde se detuvo
    CHECK(f.transform.flipX);
    CHECK_FALSE(f.transform.x.isAnimated());
    CHECK(f.transform.x.value == Approx(0.5)); // la posición que tenía en ese fotograma

    // En todos sus fotogramas se ve el mismo instante y no suena.
    for (FramePos frame : {60, 80, 104}) {
        const auto layers = videoLayersAt(p, frame);
        REQUIRE(layers.size() == 1);
        CHECK(layers[0].sourceTime == 3 * kUsPerSecond);
    }
    CHECK(audioSegmentsIn(p, p.settings.frameToTime(62), p.settings.frameToTime(100)).empty());

    // Sin velocidad ni marcha atrás; se alarga sin límite y al dividirlo sigue congelado.
    CHECK_FALSE(edit::setClipSpeed(p, frozen, 2.0));
    CHECK_FALSE(edit::setReverse(p, frozen, true));
    CHECK_FALSE(edit::toggleKeyframe(p, frozen, edit::Property::Speed, 0));
    CHECK(edit::freezeFrame(p, frozen, 70, 10) == kNoId);
    REQUIRE(edit::deleteClips(p, {clips[2].id, next}));
    REQUIRE(edit::trimClip(p, frozen, edit::Edge::End, 2000) == FramePos(2000));
    REQUIRE(edit::trimClip(p, frozen, edit::Edge::Start, 70) == FramePos(70));
    CHECK(p.findClip(frozen)->sourceIn == 3 * kUsPerSecond);
    const Id half = edit::splitClip(p, frozen, 500);
    REQUIRE(half != kNoId);
    CHECK(p.findClip(half)->freeze);
    CHECK(p.findClip(half)->sourceIn == 3 * kUsPerSecond);
    REQUIRE(p.validate());
}

TEST_CASE("F7: congelar en los bordes, al revés y donde no se puede", "[core][f7]")
{
    Id media = kNoId;
    Project p = projectWithVideo(media);
    const Id v1 = p.videoTracks[0].id;
    const Id clip = edit::placeClip(p, v1, media, 30, 2 * kUsPerSecond, 60);

    CHECK(edit::freezeFrame(p, clip, 29, 10) == kNoId);
    CHECK(edit::freezeFrame(p, clip, 90, 10) == kNoId);
    CHECK(edit::freezeFrame(p, clip, 40, 0) == kNoId);
    TitleStyle style;
    const Id title = edit::placeTitle(p, p.videoTracks[1].id, 0, 30, style);
    CHECK(edit::freezeFrame(p, title, 10, 10) == kNoId);
    const Id audio = edit::placeClip(p, p.audioTracks[0].id, media, 0, 0, 30);
    CHECK(edit::freezeFrame(p, audio, 10, 10) == kNoId);

    SECTION("en el primer fotograma, va delante del clip")
    {
        const Id frozen = edit::freezeFrame(p, clip, 30, 10);
        REQUIRE(frozen != kNoId);
        const auto& clips = p.videoTracks[0].clips;
        REQUIRE(clips.size() == 2);
        CHECK(clips[0].id == frozen);
        CHECK(clips[0].start == 30);
        CHECK(clips[0].sourceIn == 2 * kUsPerSecond);
        CHECK(clips[1].id == clip);
        CHECK(clips[1].start == 40);
    }
    SECTION("al revés, congela lo que se ve en ese fotograma")
    {
        REQUIRE(edit::setReverse(p, clip, true));
        const TimeUs seen = sourceTimeAt(p.settings, *p.findClip(clip), 50);
        const Id frozen = edit::freezeFrame(p, clip, 50, 10);
        REQUIRE(frozen != kNoId);
        CHECK(p.findClip(frozen)->sourceIn == seen);
        CHECK_FALSE(p.findClip(frozen)->reverse);
        REQUIRE(p.validate());
    }
    SECTION("en una pista bloqueada no hace nada")
    {
        REQUIRE(edit::setTrackLocked(p, v1, true));
        CHECK(edit::freezeFrame(p, clip, 50, 10) == kNoId);
        CHECK_FALSE(edit::setClipFlip(p, clip, true, true));
    }
}

TEST_CASE("F7: el proyecto guarda el anclaje, el espejo y los fotogramas congelados", "[core][f7]")
{
    Id media = kNoId;
    Project p = projectWithVideo(media);
    const Id clip = edit::placeClip(p, p.videoTracks[0].id, media, 0, 0, 90);
    REQUIRE(edit::setProperty(p, clip, edit::Property::AnchorX, 0, 0.25));
    REQUIRE(edit::toggleKeyframe(p, clip, edit::Property::AnchorY, 10));
    REQUIRE(edit::setProperty(p, clip, edit::Property::AnchorY, 10, 0.75));
    REQUIRE(edit::setClipFlip(p, clip, true, true));
    const Id frozen = edit::freezeFrame(p, clip, 45, 30);
    REQUIRE(frozen != kNoId);

    const auto loaded = deserializeProject(serializeProject(p, "C:/p/montaje.mxproj"), "C:/p/montaje.mxproj");
    REQUIRE(loaded.project);
    CHECK(loaded.project->videoTracks == p.videoTracks);
    CHECK(loaded.project->findClip(frozen)->freeze);
}

TEST_CASE("F7: guardar un fotograma como imagen", "[export][f7]")
{
    Project p = Project::createDefault();
    p.settings.width = 640;
    p.settings.height = 360;
    p.settings.frameRate = {30, 1};
    auto item = engine::probeMediaItem(test::mediaPath("scenes_720p30.mp4"));
    REQUIRE(item);
    const Id media = edit::addMedia(p, *item);
    const Id clip = edit::placeClip(p, p.videoTracks[0].id, media, 0, 0, 60);
    REQUIRE(clip != kNoId);

    QTemporaryDir dir;
    QString error;
    const QString plain = dir.filePath("normal.png"), mirrored = dir.filePath("espejo.png"), jpeg = dir.filePath("foto.jpg");
    REQUIRE(exporting::saveFrameImage(p, 15, plain, &error));
    REQUIRE(edit::setClipFlip(p, clip, true, false));
    REQUIRE(exporting::saveFrameImage(p, 15, mirrored, &error));
    REQUIRE(exporting::saveFrameImage(p, 100000, jpeg, &error)); // pasado el final: el último
    const QImage a(plain), b(mirrored), c(jpeg);
    REQUIRE(a.size() == QSize(640, 360));
    REQUIRE(b.size() == a.size());
    CHECK(c.size() == a.size());

    // La imagen volteada es el reflejo de la normal, y no es simétrica de por sí.
    double reflected = 0, direct = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            reflected += std::abs(qGray(a.pixel(x, y)) - qGray(b.pixel(a.width() - 1 - x, y)));
            direct += std::abs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y)));
        }
    }
    const double pixels = double(a.width()) * a.height();
    CHECK(reflected / pixels < 1.0);
    CHECK(direct / pixels > 10.0);

    CHECK_FALSE(exporting::saveFrameImage(Project::createDefault(), 0, dir.filePath("vacio.png"), &error));
    CHECK_FALSE(error.isEmpty());
    CHECK_FALSE(exporting::saveFrameImage(p, 0, dir.filePath("no/existe/x.png"), &error));
}
