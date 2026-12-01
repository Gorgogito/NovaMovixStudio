// F8: curvas Bézier en los keyframes y desenfoque de movimiento.
#include "EasingNames.h"
#include "ProjectController.h"
#include "core/Edits.h"
#include "core/Otio.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"
#include "engine/MediaImport.h"
#include "engine/Sources.h"
#include "render/OffscreenRenderer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QImage>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace movix;
using namespace movix::core;
using Catch::Approx;

namespace {

constexpr int W = 320, H = 180;
const BezierEase kEaseInOut{0.42, 0.0, 0.58, 1.0};
const BezierEase kOvershoot{0.34, 1.56, 0.64, 1.0};

Animated ramp(Interpolation interp, const BezierEase& bezier = {})
{
    Animated a;
    a.setKey(0, 10.0, interp);
    a.keys[0].bezier = bezier;
    a.setKey(100, 110.0);
    return a;
}

// Una imagen de W×H transparente salvo un cuadrado blanco centrado, en una pista de video.
struct Stage {
    QTemporaryDir dir;
    Project p = Project::createDefault();
    render::OffscreenRenderer renderer;
    engine::VideoSources sources{false};
    Id clip = kNoId;

    Stage()
    {
        p.settings.width = W;
        p.settings.height = H;
        p.settings.frameRate = {30, 1};
        QString error;
        REQUIRE(dir.isValid());
        REQUIRE(renderer.init(W, H, &error));
        QImage image(W, H, QImage::Format_RGBA8888);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.fillRect(W / 2 - 10, H / 2 - 10, 20, 20, Qt::white);
        painter.end();
        const QString path = dir.filePath("cuadrado.png");
        REQUIRE(image.save(path));
        auto item = engine::probeMediaItem(path.toStdString());
        REQUIRE(item);
        const Id media = edit::addMedia(p, *item);
        clip = edit::placeClip(p, p.videoTracks[0].id, media, 0, 0, 60);
        REQUIRE(clip != kNoId);
    }
    // Se desplaza `pixels` por fotograma hacia la derecha; en el fotograma 10 está en el centro.
    void move(double pixels)
    {
        Animated& x = p.findClip(clip)->transform.x;
        x = Animated();
        x.setKey(0, -10 * pixels / W);
        x.setKey(40, 30 * pixels / W);
    }
    std::vector<uint8_t> draw(FramePos frame = 10)
    {
        std::vector<uint8_t> rgba;
        REQUIRE(renderer.render(sources.build(p, frame), rgba));
        return rgba;
    }
};

// Brillo (canal rojo) de la fila central.
std::vector<int> middleRow(const std::vector<uint8_t>& rgba)
{
    std::vector<int> row;
    for (int x = 0; x < W; ++x)
        row.push_back(rgba[size_t((H / 2) * W + x) * 4]);
    return row;
}

int lit(const std::vector<int>& row, int from, int to)
{
    return int(std::count_if(row.begin(), row.end(), [&](int v) { return v >= from && v <= to; }));
}

int total(const std::vector<int>& row)
{
    int sum = 0;
    for (int v : row)
        sum += v;
    return sum;
}

} // namespace

TEST_CASE("F8: forma de las curvas Bézier", "[core][f8][curvas]")
{
    SECTION("los extremos y la simetría")
    {
        CHECK(easeValue(Interpolation::Bezier, kEaseInOut, 0.0) == 0.0);
        CHECK(easeValue(Interpolation::Bezier, kEaseInOut, 1.0) == 1.0);
        CHECK(easeValue(Interpolation::Bezier, kEaseInOut, 0.5) == Approx(0.5).margin(1e-6));
        CHECK(easeValue(Interpolation::Bezier, kEaseInOut, 0.2) < 0.2); // arranca despacio
        CHECK(easeValue(Interpolation::Bezier, kEaseInOut, 0.8) > 0.8); // y frena al llegar
    }
    SECTION("con los tiradores en los tercios, la curva suave es la misma")
    {
        const BezierEase smooth{1.0 / 3, 0.0, 2.0 / 3, 1.0};
        for (double t : {0.05, 0.3, 0.5, 0.77, 0.95})
            CHECK(easeValue(Interpolation::Bezier, smooth, t)
                  == Approx(easeValue(Interpolation::Smooth, {}, t)).margin(1e-6));
    }
    SECTION("puede pasarse de los valores de los keyframes")
    {
        const Animated a = ramp(Interpolation::Bezier, kOvershoot);
        double top = 0;
        for (int f = 0; f <= 100; ++f)
            top = std::max(top, a.at(f));
        CHECK(top > 112.0);
        CHECK(a.at(100) == 110.0);
        CHECK(a.at(0) == 10.0);
        CHECK(a.atTime(50.5) > a.at(50));
    }
    SECTION("los tiradores se acotan")
    {
        const BezierEase b = clamped({-1.0, -9.0, 4.0, 9.0});
        CHECK(b == BezierEase{0.0, kBezierMinY, 1.0, kBezierMaxY});
    }
    SECTION("un keyframe nuevo dentro de la curva no la deforma")
    {
        for (const BezierEase& curve : {kEaseInOut, BezierEase{0.7, 0.0, 0.84, 0.0}, BezierEase{0.16, 1.0, 0.3, 1.0}}) {
            const Animated before = ramp(Interpolation::Bezier, curve);
            for (int at : {25, 50, 70}) {
                Animated after = before;
                after.insertKey(at, after.at(at));
                REQUIRE(after.keys.size() == 3);
                CHECK(after.keys[1].interp == Interpolation::Bezier);
                for (int f = 0; f <= 100; ++f)
                    CHECK(after.at(f) == Approx(before.at(f)).margin(0.02));
            }
        }
        Animated linear = ramp(Interpolation::Linear);
        linear.set(50, 80.0);
        CHECK(linear.keys[1].interp == Interpolation::Linear);
        Animated hold = ramp(Interpolation::Hold);
        hold.set(50, 80.0);
        CHECK(hold.keys[0].interp == Interpolation::Hold);
    }
    SECTION("al revés, la curva se refleja")
    {
        const BezierEase b{0.7, 0.1, 0.84, 0.3};
        const BezierEase m = mirrored(b);
        for (double t : {0.1, 0.4, 0.9})
            CHECK(easeValue(Interpolation::Bezier, m, t)
                  == Approx(1.0 - easeValue(Interpolation::Bezier, b, 1.0 - t)).margin(1e-6));
    }
    SECTION("los nombres que usa la interfaz")
    {
        const QString name = app::easingName(Interpolation::Bezier, kOvershoot);
        CHECK(name == QStringLiteral("bezier(0.34,1.56,0.64,1)"));
        CHECK(app::easingFromName(name).bezier == kOvershoot);
        CHECK(app::easingFromName("bezier").interp == Interpolation::Bezier);
        CHECK_FALSE(app::easingFromName("bezier").bezier);
        CHECK_FALSE(app::easingFromName("bezier(1,x,0,0)").bezier);
        CHECK(app::easingFromName("smooth").interp == Interpolation::Smooth);
        CHECK(app::easingFromName("otra").interp == Interpolation::Linear);
    }
}

TEST_CASE("F8: curvas y desenfoque en las ediciones y al guardar", "[core][f8][curvas][desenfoque]")
{
    Project p = Project::createDefault();
    p.settings.frameRate = {30, 1};
    const Id v1 = p.videoTracks[0].id;
    const Id clip = edit::placeTitle(p, v1, 0, 90, TitleStyle{}, edit::PlaceMode::Overwrite);
    REQUIRE(clip != kNoId);
    using P = edit::Property;

    REQUIRE(edit::toggleKeyframe(p, clip, P::Scale, 0));
    REQUIRE(edit::toggleKeyframe(p, clip, P::Scale, 60));
    REQUIRE(edit::setProperty(p, clip, P::Scale, 60, 2.0));
    REQUIRE(edit::setKeyframeInterpolation(p, clip, P::Scale, 0, Interpolation::Bezier, 0, kOvershoot));
    CHECK_FALSE(edit::setKeyframeInterpolation(p, clip, P::Scale, 0, Interpolation::Bezier, 0, kOvershoot));
    CHECK(edit::setKeyframeInterpolation(p, clip, P::Scale, 0, Interpolation::Bezier, 0, kEaseInOut));
    CHECK_FALSE(edit::setKeyframeInterpolation(p, clip, P::Scale, 10, Interpolation::Bezier, 0, kEaseInOut));

    REQUIRE(edit::toggleColorKeyframe(p, clip, 0));
    REQUIRE(edit::toggleColorKeyframe(p, clip, 40));
    ColorGrade dark;
    dark.exposure = -1.0;
    REQUIRE(edit::setColorGrade(p, clip, dark, 40));
    REQUIRE(edit::setColorKeyInterpolation(p, clip, 0, Interpolation::Bezier, kOvershoot));
    // Dos correcciones solo se mezclan entre ellas.
    for (int f = 0; f <= 40; ++f)
        CHECK(p.findClip(clip)->color.at(f).t <= 1.0);

    REQUIRE(edit::addMask(p, clip, MaskShape::Path) == 0);
    REQUIRE(edit::toggleMaskPathKey(p, clip, 0, 0));
    REQUIRE(edit::toggleMaskPathKey(p, clip, 0, 30));
    REQUIRE(edit::setMaskPathKeyInterpolation(p, clip, 0, 0, Interpolation::Bezier, kOvershoot));
    REQUIRE(edit::toggleMaskPathKey(p, clip, 0, 15)); // parte la curva en dos
    CHECK(p.findClip(clip)->masks[0].pathKeys[1].interp == Interpolation::Bezier);

    REQUIRE(edit::addEffect(p, clip, "gaussianBlur") == 0);

    CHECK_FALSE(edit::setMotionBlur(p, clip, 0.0));
    REQUIRE(edit::setMotionBlur(p, clip, 999.0));
    CHECK(p.findClip(clip)->motionBlur == kMaxMotionBlur);
    REQUIRE(edit::setMotionBlur(p, clip, 180.0));
    const Id adj = edit::placeAdjustment(p, v1, 90, 30, edit::PlaceMode::Overwrite);
    CHECK_FALSE(edit::setMotionBlur(p, adj, 180.0));
    CHECK(p.validate());

    const auto loaded = deserializeProject(serializeProject(p, "C:/p/a.mxproj"), "C:/p/a.mxproj");
    REQUIRE(loaded.project);
    CHECK(*loaded.project == p);

    const auto imported = otio::importTimeline(otio::exportTimeline(p, "a"), {}, {});
    REQUIRE(imported.project);
    CHECK(imported.project->videoTracks[0].clips[0].motionBlur == 180.0);

    // Acotado donde el valor tiene límites.
    Clip* c = p.findClip(clip);
    c->transform.opacity = ramp(Interpolation::Bezier, kOvershoot);
    c->transform.opacity.keys[0].value = 0.0;
    c->transform.opacity.keys[1].value = 1.0;
    c->transform.scale = Animated();
    c->transform.scale.setKey(0, 0.1, Interpolation::Bezier);
    c->transform.scale.keys[0].bezier = {0.3, -1.0, 0.7, -1.0}; // baja mucho antes de subir
    c->transform.scale.setKey(60, 3.0);
    CHECK(c->transform.scale.at(30) < 0.0);
    for (int f = 0; f <= 89; ++f) {
        const auto layers = videoLayersAt(p, f);
        REQUIRE(layers.size() == 1);
        CHECK(layers[0].opacity <= 1.0);
        CHECK(layers[0].transform.scale >= 0.0);
    }
}

TEST_CASE("F8: qué clips llevan desenfoque de movimiento", "[core][f8][desenfoque]")
{
    Project p = Project::createDefault();
    p.settings.frameRate = {30, 1};
    const Id clip = edit::placeTitle(p, p.videoTracks[0].id, 0, 90, TitleStyle{}, edit::PlaceMode::Overwrite);
    REQUIRE(clip != kNoId);
    auto motionAt = [&](FramePos f) {
        const auto layers = videoLayersAt(p, f);
        REQUIRE(layers.size() == 1);
        return layers[0].motion;
    };
    Animated& x = p.findClip(clip)->transform.x;
    x.setKey(0, 0.0);
    x.setKey(60, 0.6);
    CHECK(motionAt(10).empty()); // sin activarlo
    REQUIRE(edit::setMotionBlur(p, clip, 180.0));
    auto motion = motionAt(10);
    REQUIRE(motion.size() > 2);
    CHECK(motion.front().x == Approx(0.10));
    CHECK(motion.back().x == Approx(0.105)); // medio fotograma más adelante
    CHECK(motionAt(70).empty());             // quieto después del último keyframe

    // Un salto no deja estela.
    p.findClip(clip)->transform.x.keys[0].interp = Interpolation::Hold;
    REQUIRE(edit::setMotionBlur(p, clip, 360.0));
    CHECK(motionAt(59).empty());
    CHECK(motionAt(60).empty());

    // También las animaciones.
    p.findClip(clip)->transform.x = Animated();
    CHECK(motionAt(2).empty());
    REQUIRE(edit::setAnimation(p, clip, AnimationSlot::In, "slideLeft", 15));
    CHECK_FALSE(motionAt(2).empty());
    CHECK(motionAt(40).empty());
}

TEST_CASE("F8: desenfoque de movimiento en la GPU", "[render][f8][desenfoque]")
{
    Stage s;
    const double speed = 80; // píxeles por fotograma
    s.move(speed);
    const auto sharp = middleRow(s.draw());
    CHECK(lit(sharp, 200, 255) >= 18);
    CHECK(lit(sharp, 30, 200) <= 2);

    for (bool linear : {false, true}) {
        INFO("luz lineal: " << linear);
        s.p.settings.linearLight = linear;
        REQUIRE(edit::setMotionBlur(s.p, s.clip, 360.0));
        const auto blurred = middleRow(s.draw());
        // El cuadrado de 20 px recorre 80: la estela va de 150 a 250 y es tenue.
        CHECK(lit(blurred, 200, 255) == 0);
        CHECK(lit(blurred, 15, 200) >= 80);
        CHECK(lit(blurred, 15, 255) <= 106);
        CHECK(blurred[145] < 8);
        CHECK(blurred[200] > 20);
        CHECK(blurred[255] < 8);
        // Sin escalones: en el centro de la estela el brillo es uniforme.
        const auto [low, high] = std::minmax_element(blurred.begin() + 175, blurred.begin() + 225);
        CHECK(*high - *low <= 6);
        // La luz se reparte, no se pierde ni se gana (en señal solo sin luz lineal).
        if (!linear)
            CHECK(double(total(blurred)) == Approx(double(total(sharp))).epsilon(0.06));

        // Con menos ángulo, menos estela.
        REQUIRE(edit::setMotionBlur(s.p, s.clip, 90.0));
        const auto shortTrail = middleRow(s.draw());
        CHECK(lit(shortTrail, 15, 255) < lit(blurred, 15, 255) - 40);
        REQUIRE(edit::setMotionBlur(s.p, s.clip, 0.0));
    }
    s.p.settings.linearLight = false;

    SECTION("un clip quieto se ve igual")
    {
        s.p.findClip(s.clip)->transform.x = Animated();
        const auto still = s.draw();
        REQUIRE(edit::setMotionBlur(s.p, s.clip, 360.0));
        CHECK(s.draw() == still);
    }
    SECTION("con efectos, opacidad y modo de fusión")
    {
        REQUIRE(edit::setMotionBlur(s.p, s.clip, 360.0));
        const auto plain = middleRow(s.draw());
        REQUIRE(edit::addEffect(s.p, s.clip, "negative") == 0);
        const auto negative = middleRow(s.draw());
        CHECK(negative[200] < 5); // el blanco pasa a negro
        REQUIRE(edit::removeEffect(s.p, s.clip, 0));
        REQUIRE(edit::setProperty(s.p, s.clip, edit::Property::Opacity, 0, 0.5));
        const auto half = middleRow(s.draw());
        CHECK(double(half[200]) == Approx(plain[200] / 2.0).margin(3));
        REQUIRE(edit::setProperty(s.p, s.clip, edit::Property::Opacity, 0, 1.0));
        REQUIRE(edit::setBlendMode(s.p, s.clip, BlendMode::Screen));
        const auto screen = middleRow(s.draw());
        CHECK(double(screen[200]) == Approx(plain[200]).margin(3)); // sobre negro es la propia capa
    }
    SECTION("dentro de un compuesto y con una capa de ajuste encima")
    {
        REQUIRE(edit::setMotionBlur(s.p, s.clip, 360.0));
        const auto plain = middleRow(s.draw());
        const Id v2 = edit::addTrack(s.p, TrackKind::Video);
        const Id adj = edit::placeAdjustment(s.p, v2, 0, 60, edit::PlaceMode::Overwrite);
        REQUIRE(adj != kNoId);
        const auto adjusted = middleRow(s.draw());
        CHECK(double(adjusted[200]) == Approx(plain[200]).margin(3));
        REQUIRE(edit::deleteClips(s.p, {adj}));
        REQUIRE(edit::createCompound(s.p, {s.clip}, "Compuesto") != kNoId);
        const auto nested = middleRow(s.draw());
        CHECK(double(nested[200]) == Approx(plain[200]).margin(3));
        CHECK(lit(nested, 200, 255) == 0);
    }
}

TEST_CASE("F8: curvas y desenfoque desde la aplicación", "[app][f8][curvas][desenfoque]")
{
    ProjectController project;
    project.newProject();
    REQUIRE(project.addTitle(0, -1, 0));
    const qint64 clip = project.selection().first().toLongLong();
    auto* player = project.player();

    player->seekFrame(0);
    project.toggleKeyframe(clip, "scale");
    player->seekFrame(60);
    project.setClipProperty(clip, "scale", 2.0);
    project.endInteraction();
    player->seekFrame(0);

    // Arrastrar un tirador es un solo paso de deshacer.
    project.setKeyInterpolation(clip, "scale", "bezier(0.42,0,0.58,1)");
    project.setKeyInterpolation(clip, "scale", "bezier(0.7,0,0.84,0)");
    project.endInteraction();
    CHECK(project.propertyState(clip, "scale")["interp"].toString() == "bezier(0.7,0,0.84,0)");
    player->seekFrame(30);
    CHECK(project.propertyState(clip, "scale")["value"].toDouble() < 1.2);
    player->seekFrame(0);
    project.undo();
    CHECK(project.propertyState(clip, "scale")["interp"].toString() == "linear");
    project.redo();

    project.toggleColorKeyframe(clip);
    project.setKeyInterpolation(clip, "color", "bezier(0.1,0.2,0.3,0.4)");
    CHECK(project.colorGrade(clip)["interp"].toString() == "bezier(0.1,0.2,0.3,0.4)");

    REQUIRE(project.addClipEffect(clip, "gaussianBlur"));
    const QString key = project.clipEffects(clip)[0].toMap()["params"].toList()[0].toMap()["key"].toString();
    project.toggleClipEffectKeyframe(clip, 0, key);
    project.setClipEffectKeyInterpolation(clip, 0, key, "bezier(0.1,0.2,0.3,0.4)");
    CHECK(project.clipEffects(clip)[0].toMap()["params"].toList()[0].toMap()["interp"].toString()
          == "bezier(0.1,0.2,0.3,0.4)");

    QSignalSpy requested(&project, &ProjectController::keyCurveRequested);
    project.requestKeyCurve({{"kind", "prop"}, {"clipId", clip}, {"prop", "scale"}});
    REQUIRE(requested.size() == 1);
    CHECK(requested[0][0].toMap()["prop"].toString() == "scale");

    project.setMotionBlur(clip, 90);
    project.setMotionBlur(clip, 180);
    project.endInteraction();
    CHECK(project.clipInfo(clip)["motionBlur"].toDouble() == 180.0);
    project.undo();
    CHECK(project.clipInfo(clip)["motionBlur"].toDouble() == 0.0);
}
