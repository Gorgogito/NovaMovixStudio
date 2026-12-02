// Corrección de color automática e igualar el color de dos clips.
#include "ProjectController.h"
#include "TestMedia.h"
#include "color/AutoColor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QSignalSpy>
#include <QTest>
#include <QUrl>

#include <algorithm>
#include <cmath>

using namespace movix;
using color::Rgb;

namespace {

// Una escena de prueba: tonos de gris repartidos entre `lo` y `hi`, con un poco de color.
std::vector<Rgb> scene(float lo, float hi, float redGain = 1.0f, float blueGain = 1.0f)
{
    std::vector<Rgb> out;
    unsigned seed = 7;
    auto rnd = [&] {
        seed = seed * 1664525u + 1013904223u;
        return float(seed >> 8) / float(1u << 24);
    };
    for (int i = 0; i < 2000; ++i) {
        const float l = lo + (hi - lo) * rnd();
        const float tintR = 0.9f + 0.2f * rnd(), tintB = 0.9f + 0.2f * rnd();
        out.push_back({std::clamp(l * tintR * redGain, 0.0f, 1.0f), l, std::clamp(l * tintB * blueGain, 0.0f, 1.0f)});
    }
    return out;
}

std::vector<Rgb> graded(const std::vector<Rgb>& in, const core::ColorGrade& g)
{
    const color::GradeEvaluator ev(g, nullptr);
    std::vector<Rgb> out;
    for (const Rgb& p : in)
        out.push_back(ev.apply(p));
    return out;
}

struct Summary {
    double r = 0, g = 0, b = 0, luma = 0;
};

Summary summary(const std::vector<Rgb>& px)
{
    Summary s;
    for (const Rgb& p : px) {
        const Rgb c{std::clamp(p.r, 0.0f, 1.0f), std::clamp(p.g, 0.0f, 1.0f), std::clamp(p.b, 0.0f, 1.0f)};
        s.r += c.r;
        s.g += c.g;
        s.b += c.b;
        s.luma += 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b;
    }
    const double n = double(px.size());
    s.r /= n;
    s.g /= n;
    s.b /= n;
    s.luma /= n;
    return s;
}

} // namespace

TEST_CASE("Color automático: aclara una imagen oscura", "[color][autocolor]")
{
    const auto dark = scene(0.02f, 0.40f);
    const auto fixed = graded(dark, color::autoGrade(dark));
    const double before = summary(dark).luma, after = summary(fixed).luma;
    CHECK(after > before + 0.1);
    CHECK(after == Catch::Approx(0.45).margin(0.12));
}

TEST_CASE("Visión nocturna: aclara una toma muy oscura más que el automático", "[color][autocolor]")
{
    const auto dark = scene(0.0f, 0.12f);
    const auto night = graded(dark, color::nightGrade(dark));
    const auto automatic = graded(dark, color::autoGrade(dark));
    CHECK(summary(night).luma > summary(dark).luma + 0.15);
    CHECK(summary(night).luma >= summary(automatic).luma - 0.02);
    const auto grade = color::nightGrade(dark);
    CHECK(grade.shadows > 0.0);
    CHECK(grade.highlights < 0.0);
    CHECK(color::nightDenoise(grade) > 0.2);
    CHECK(color::nightDenoise(grade) <= 0.85);
    CHECK(color::nightDenoise({}) == Catch::Approx(0.2)); // sin cambios de exposición ni sombras
    CHECK(color::nightGrade({}).isIdentity());
}

TEST_CASE("Color automático: oscurece una imagen quemada", "[color][autocolor]")
{
    const auto bright = scene(0.55f, 1.0f);
    const auto grade = color::autoGrade(bright);
    CHECK(grade.exposure < 0.0);
    CHECK(summary(graded(bright, grade)).luma < summary(bright).luma - 0.1);
}

TEST_CASE("Color automático: quita un tinte de color", "[color][autocolor]")
{
    const auto warm = scene(0.1f, 0.9f, 1.0f, 0.75f); // sobra rojo, falta azul
    const Summary before = summary(warm);
    const Summary after = summary(graded(warm, color::autoGrade(warm)));
    CHECK(std::abs(std::log(after.r / after.b)) < std::abs(std::log(before.r / before.b)) * 0.6);
}

TEST_CASE("Color automático: una imagen bien expuesta casi no cambia", "[color][autocolor]")
{
    const auto fine = scene(0.0f, 1.0f);
    const auto grade = color::autoGrade(fine);
    CHECK(std::abs(grade.exposure) < 0.2);
    CHECK(grade.blacks == 0.0);
    CHECK(grade.whites == 0.0);
}

TEST_CASE("Color automático: estira un velo gris", "[color][autocolor]")
{
    const auto hazy = scene(0.25f, 0.75f);
    const auto grade = color::autoGrade(hazy);
    CHECK(grade.blacks < 0.0);
    CHECK(grade.whites > 0.0);
}

TEST_CASE("Color automático: conserva lo que no es la corrección básica y entra en rango", "[color][autocolor]")
{
    core::ColorGrade base;
    base.lutPath = "C:/luts/a.cube";
    base.lift.r = 0.1;
    base.exposure = 3.0; // lo que hubiera se sustituye
    const auto grade = color::autoGrade(scene(0.0f, 0.3f), base);
    CHECK(grade.lutPath == "C:/luts/a.cube");
    CHECK(grade.lift.r == Catch::Approx(0.1));
    for (double v : {grade.exposure, grade.temperature, grade.tint, grade.blacks, grade.whites, grade.vibrance})
        CHECK(std::abs(v) <= 1.5);
    CHECK(color::autoGrade({}).isIdentity());
}

TEST_CASE("Igualar color: el clip se acerca al modelo", "[color][autocolor]")
{
    const auto source = scene(0.05f, 0.45f, 0.85f, 1.1f); // oscuro y frío
    const auto reference = scene(0.3f, 0.95f, 1.15f, 0.85f); // claro y cálido
    const Summary want = summary(reference);
    const Summary before = summary(source);
    const Summary after = summary(graded(source, color::matchGrade(source, reference)));
    CHECK(std::abs(after.luma - want.luma) < std::abs(before.luma - want.luma) * 0.25);
    auto warmth = [](const Summary& v) { return std::log(v.r / v.b); };
    CHECK(std::abs(warmth(after) - warmth(want)) < std::abs(warmth(before) - warmth(want)) * 0.4);
}

TEST_CASE("Igualar color: con el mismo clip no cambia nada", "[color][autocolor]")
{
    const auto s = scene(0.1f, 0.9f);
    const auto grade = color::matchGrade(s, s);
    CHECK(std::abs(grade.exposure) < 0.05);
    CHECK(std::abs(grade.temperature) < 0.02);
    CHECK(std::abs(grade.contrast) < 0.05);
    CHECK(std::abs(grade.saturation) < 0.05);
}

TEST_CASE("Color automático: muestras de un fotograma RGBA", "[color][autocolor]")
{
    std::vector<std::uint8_t> rgba(4 * 10000, 255);
    CHECK(color::samplesFromRgba(rgba, 500).size() <= 500);
    CHECK(color::samplesFromRgba(rgba, 500).size() >= 400);
    CHECK(color::samplesFromRgba({}, 10).empty());
}

TEST_CASE("Color automático: desde la aplicación", "[app][autocolor]")
{
    ProjectController project;
    QSignalSpy errors(&project, &ProjectController::errorOccurred);
    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("rot_base.mp4"))),
                         QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("scenes_720p30.mp4")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && project.project().media.size() == 2; }, 40000));
    for (const auto& m : project.project().media)
        REQUIRE(project.appendToTimeline(qint64(m.id)));
    const core::Id a = project.project().videoTracks[0].clips[0].id;
    const core::Id b = project.project().videoTracks[0].clips[1].id;

    CHECK(project.autoColor(qint64(a)));
    CHECK(errors.isEmpty());
    CHECK_FALSE(project.project().findClip(a)->color.isIdentity());
    project.undo();
    CHECK(project.project().findClip(a)->color.isIdentity());

    CHECK(project.nightVision(qint64(a)));
    CHECK(errors.isEmpty());
    CHECK_FALSE(project.project().findClip(a)->color.isIdentity());
    CHECK(project.project().findClip(a)->fix.denoise > 0.0);
    project.undo(); // un solo paso: color y ruido
    CHECK(project.project().findClip(a)->color.isIdentity());
    CHECK(project.project().findClip(a)->fix.denoise == 0.0);

    CHECK(project.matchColor(qint64(a), qint64(b)));
    CHECK(errors.isEmpty());
    CHECK_FALSE(project.matchColor(qint64(a), qint64(a)));
    CHECK(errors.size() == 1);
}

TEST_CASE("Color local: una copia recortada sobre el clip", "[core][autocolor]")
{
    auto p = core::Project::createDefault();
    core::MediaItem media;
    media.name = "a.mp4";
    media.path = "C:/v/a.mp4";
    media.hasVideo = true;
    media.hasAudio = true;
    media.width = 1920;
    media.height = 1080;
    media.frameRate = 30.0;
    media.duration = 20'000'000;
    const core::Id m = core::edit::addMedia(p, media);
    const core::Id clip = core::edit::placeClip(p, p.videoTracks[0].id, m, 10, 0, 60);
    REQUIRE(clip != core::kNoId);
    const core::AiMatte matte{"C:/m/recorte.mp4", 0, true};

    CHECK(core::edit::addMattedCopy(p, clip, core::AiMatte{}) == core::kNoId); // sin mate
    CHECK(core::edit::addMattedCopy(p, 9999, matte) == core::kNoId);
    const core::Id copy = core::edit::addMattedCopy(p, clip, matte);
    REQUIRE(copy != core::kNoId);
    REQUIRE(p.videoTracks.size() == 2);
    const core::Clip* c = p.findClip(copy);
    REQUIRE(c);
    CHECK(p.trackOfClip(copy) == &p.videoTracks[1]);
    CHECK(c->start == 10);
    CHECK(c->duration == 60);
    CHECK(c->matte == matte);
    CHECK(c->volume.at(0) == 0.0);
    CHECK(c->color.isIdentity());
    CHECK_FALSE(p.findClip(clip)->matte.active());
    std::string why;
    CHECK(p.validate(&why));
    // Otra copia: va a la pista de encima si está libre en ese tramo... y esa ya está ocupada: nueva.
    const core::Id second = core::edit::addMattedCopy(p, clip, matte);
    REQUIRE(second != core::kNoId);
    CHECK(p.videoTracks.size() == 3);
    // Un título no se recorta.
    const core::Id title = core::edit::placeTitle(p, p.videoTracks[0].id, 100, 30, core::TitleStyle{});
    if (title != core::kNoId)
        CHECK(core::edit::addMattedCopy(p, title, matte) == core::kNoId);
}
