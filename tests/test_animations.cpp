// F8: animaciones de entrada, salida y combinadas de los clips.
#include "ProjectController.h"
#include "core/Animations.h"
#include "core/Edits.h"
#include "core/Otio.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QSignalSpy>

#include <cmath>
#include <set>

using namespace movix;
using namespace movix::core;
using Catch::Approx;

namespace {

bool changesNothing(const AnimationPose& a)
{
    return a.x == 0 && a.y == 0 && a.scale == 1 && a.rotation == 0 && a.opacity == 1 && a.left == 0 && a.top == 0 && a.right == 1
           && a.bottom == 1 && a.effects.empty();
}

// ¿La capa no se ve (transparente, fuera del lienzo, sin tamaño o tapada del todo)?
bool hides(const AnimationPose& a)
{
    return a.opacity <= 0.01 || std::abs(a.x) >= 0.99 || std::abs(a.y) >= 0.99 || a.right - a.left <= 0.01
           || a.bottom - a.top <= 0.01 || a.scale <= 0.01;
}

// Proyecto a 30 fps con dos títulos seguidos de 90 fotogramas en V1 (sin medios).
Project twoTitles()
{
    Project p = Project::createDefault();
    p.settings.frameRate = {30, 1};
    for (int i = 0; i < 2; ++i) {
        Clip c;
        c.id = p.newId();
        c.start = i * 90;
        c.duration = 90;
        c.title = TitleStyle{};
        p.videoTracks[0].clips.push_back(c);
    }
    REQUIRE(p.validate());
    return p;
}

VideoLayer layerAt(const Project& p, FramePos frame, size_t index = 0)
{
    const auto layers = videoLayersAt(p, frame);
    REQUIRE(layers.size() > index);
    return layers[index];
}

} // namespace

TEST_CASE("F8: el catálogo de animaciones", "[core][f8][animaciones]")
{
    std::set<std::string> ids;
    int moves = 0, combos = 0;
    for (const AnimationDef& d : animationCatalog()) {
        INFO(d.id);
        CHECK(ids.insert(d.id).second);
        CHECK_FALSE(d.name.empty());
        CHECK_FALSE(d.category.empty());
        CHECK(findAnimation(d.id) != nullptr);
        if (d.combo) {
            ++combos;
            CHECK(changesNothing(animationPose(d, 0.5, false)));
            bool acts = false;
            for (int i = 0; i <= 20; ++i)
                acts = acts || !changesNothing(comboPose(d, i / 20.0));
            CHECK(acts);
            continue;
        }
        ++moves;
        CHECK(d.timed());
        CHECK(changesNothing(comboPose(d, 0.5)));
        // La entrada empieza oculta y acaba en reposo; la salida, al revés.
        CHECK(hides(animationPose(d, 0.0, false)));
        CHECK(changesNothing(animationPose(d, 1.0, false)));
        CHECK(changesNothing(animationPose(d, 0.0, true)));
        CHECK(hides(animationPose(d, 1.0, true)));
        bool enters = false, leaves = false;
        for (int i = 4; i <= 16; ++i) {
            enters = enters || !changesNothing(animationPose(d, i / 20.0, false));
            leaves = leaves || !changesNothing(animationPose(d, i / 20.0, true));
        }
        CHECK(enters);
        CHECK(leaves);
    }
    CHECK(moves >= 30);
    CHECK(combos >= 15);
    CHECK(findAnimation("noExiste") == nullptr);

    // Lo que se mueve sigue el mismo sentido al entrar y al salir.
    const AnimationDef& left = *findAnimation("slideLeft");
    CHECK(animationPose(left, 0.5, false).x > 0);
    CHECK(animationPose(left, 0.5, true).x < 0);
}

TEST_CASE("F8: las animaciones en la línea de tiempo", "[core][f8][animaciones]")
{
    Project p = twoTitles();
    const Id first = p.videoTracks[0].clips[0].id;

    REQUIRE(edit::setAnimation(p, first, AnimationSlot::In, "fade", 30));
    CHECK(layerAt(p, 0).opacity == Approx(1.0 / 30));
    CHECK(layerAt(p, 14).opacity == Approx(0.5));
    CHECK(layerAt(p, 29).opacity == Approx(1.0));
    CHECK(layerAt(p, 60).opacity == Approx(1.0));

    REQUIRE(edit::setAnimation(p, first, AnimationSlot::Out, "slideLeft", 30));
    CHECK(layerAt(p, 60).transform.x == Approx(0.0));
    CHECK(layerAt(p, 75).transform.x == Approx(-0.125));
    CHECK(layerAt(p, 89).transform.x < -0.9);

    REQUIRE(edit::setAnimation(p, first, AnimationSlot::Combo, "spin", 30));
    CHECK(layerAt(p, 45).transform.rotation == Approx(180.0));
    // Se suman a los keyframes del usuario.
    p.videoTracks[0].clips[0].transform.rotation = Animated(10.0);
    CHECK(layerAt(p, 45).transform.rotation == Approx(190.0));

    // Las que recorren el clip van de principio a fin.
    REQUIRE(edit::setAnimation(p, first, AnimationSlot::Combo, "slowZoomIn"));
    CHECK(layerAt(p, 30).transform.scale == Approx(1.0 + 0.2 * 30 / 89));

    // Si la entrada y la salida no caben, se reparten el clip.
    REQUIRE(edit::setAnimation(p, first, AnimationSlot::Combo, ""));
    REQUIRE(edit::setAnimation(p, first, AnimationSlot::In, "fade", 80));
    REQUIRE(edit::setAnimation(p, first, AnimationSlot::Out, "fade", 80));
    CHECK(layerAt(p, 44).opacity == Approx(1.0));
    CHECK(layerAt(p, 22).opacity == Approx(23.0 / 45));
    CHECK(layerAt(p, 67).opacity == Approx(23.0 / 45).margin(0.001));

    // Con efectos: se añaden a la capa y llevan su tiempo.
    REQUIRE(edit::setAnimation(p, first, AnimationSlot::In, "blur", 30));
    const VideoLayer blurred = layerAt(p, 10);
    REQUIRE(blurred.effects.size() == 1);
    CHECK(blurred.effects[0].type == FxType::GaussianBlur);
    CHECK(blurred.effectTime == Approx(10.0 / 30));
    CHECK(layerAt(p, 40).effects.empty());

    // La cortina actúa dentro del recorte del clip.
    p.videoTracks[0].clips[0].transform.cropLeft = Animated(0.2);
    REQUIRE(edit::setAnimation(p, first, AnimationSlot::Out, ""));
    REQUIRE(edit::setAnimation(p, first, AnimationSlot::In, "wipeRight", 30));
    CHECK(layerAt(p, 14).crop.left == Approx(0.2));
    CHECK(layerAt(p, 14).crop.right == Approx(0.2 + 0.5 * 0.8));

    // Una animación desconocida (de una versión más nueva) no se dibuja.
    p.videoTracks[0].clips[0].animation(AnimationSlot::In) = {"delFuturo", 30};
    CHECK(layerAt(p, 0).opacity == Approx(1.0));
}

TEST_CASE("F8: en un corte con transición manda la transición", "[core][f8][animaciones]")
{
    Project p = twoTitles();
    const Id first = p.videoTracks[0].clips[0].id, second = p.videoTracks[0].clips[1].id;
    for (const Id id : {first, second}) {
        REQUIRE(edit::setAnimation(p, id, AnimationSlot::In, "slideUp", 20));
        REQUIRE(edit::setAnimation(p, id, AnimationSlot::Out, "slideUp", 20));
    }
    REQUIRE(edit::setTransition(p, second, TransitionType::Dissolve, 20));
    for (FramePos f = 80; f < 100; ++f) {
        INFO(f);
        for (const VideoLayer& l : videoLayersAt(p, f))
            CHECK(l.transform.y == Approx(0.0));
    }
    CHECK(layerAt(p, 0).transform.y > 0.5);   // la entrada del primero sigue
    CHECK(layerAt(p, 179).transform.y < -0.5); // y la salida del segundo
}

TEST_CASE("F8: editar las animaciones", "[core][f8][animaciones]")
{
    Project p = twoTitles();
    const Id id = p.videoTracks[0].clips[0].id;
    auto clip = [&](size_t i = 0) -> const Clip& { return p.videoTracks[0].clips[i]; };

    CHECK_FALSE(edit::setAnimation(p, id, AnimationSlot::In, "spin"));     // es combinada
    CHECK_FALSE(edit::setAnimation(p, id, AnimationSlot::Combo, "fade"));  // no lo es
    CHECK_FALSE(edit::setAnimation(p, id, AnimationSlot::In, "noExiste"));
    CHECK_FALSE(edit::setAnimation(p, id, AnimationSlot::In, ""));         // no había ninguna
    CHECK_FALSE(edit::setAnimation(p, 9999, AnimationSlot::In, "fade"));
    p.videoTracks[0].locked = true;
    CHECK_FALSE(edit::setAnimation(p, id, AnimationSlot::In, "fade"));
    p.videoTracks[0].locked = false;

    REQUIRE(edit::setAnimation(p, id, AnimationSlot::In, "fade"));
    CHECK(clip().animation(AnimationSlot::In).frames == 18); // 0,6 s
    REQUIRE(edit::setAnimation(p, id, AnimationSlot::In, "fade", 24));
    REQUIRE(edit::setAnimation(p, id, AnimationSlot::In, "zoomIn"));
    CHECK(clip().animation(AnimationSlot::In).frames == 24); // conserva la elegida
    REQUIRE(edit::setAnimation(p, id, AnimationSlot::Out, "fade", 500));
    CHECK(clip().animation(AnimationSlot::Out).frames == 90); // como mucho, el clip
    REQUIRE(edit::setAnimation(p, id, AnimationSlot::Combo, "spin"));
    CHECK(clip().animation(AnimationSlot::Combo).frames == 90); // 3 s por vuelta
    REQUIRE(edit::setAnimation(p, id, AnimationSlot::Combo, "flash"));
    CHECK(clip().animation(AnimationSlot::Combo).frames == 24); // la suya: 0,8 s

    SECTION("al dividir, cada parte se queda con su borde")
    {
        REQUIRE(edit::splitClip(p, id, 45) != kNoId);
        CHECK(clip(0).animation(AnimationSlot::In).type == "zoomIn");
        CHECK_FALSE(clip(0).animation(AnimationSlot::Out).active());
        CHECK_FALSE(clip(1).animation(AnimationSlot::In).active());
        CHECK(clip(1).animation(AnimationSlot::Out).type == "fade");
        CHECK(clip(0).animation(AnimationSlot::Combo).active());
        CHECK(clip(1).animation(AnimationSlot::Combo).active());
        CHECK(p.validate());
    }
    SECTION("el fotograma congelado no se anima")
    {
        MediaItem video; // solo los clips de un medio se congelan
        video.id = p.newId();
        video.path = "video.mp4";
        video.hasVideo = true;
        video.duration = 10 * kUsPerSecond;
        p.media.push_back(video);
        p.videoTracks[0].clips[0].title.reset();
        p.videoTracks[0].clips[0].mediaId = video.id;
        const Id frozen = edit::freezeFrame(p, id, 45, 30);
        REQUIRE(frozen != kNoId);
        for (const ClipAnimation& a : p.findClip(frozen)->animations)
            CHECK_FALSE(a.active());
    }
    SECTION("al cambiar los fotogramas por segundo conservan su duración")
    {
        REQUIRE(edit::setFrameRate(p, {60, 1}));
        CHECK(clip().animation(AnimationSlot::In).frames == 48);
        CHECK(clip().animation(AnimationSlot::Combo).frames == 48);
    }
    SECTION("se guardan en el proyecto y en OTIO")
    {
        const QByteArray json = serializeProject(p, "a.mxproj");
        const auto loaded = deserializeProject(json, "a.mxproj");
        REQUIRE(loaded.project);
        CHECK(*loaded.project == p);

        // Las desconocidas se conservan.
        p.videoTracks[0].clips[1].animation(AnimationSlot::Combo) = {"delFuturo", 12};
        const auto again = deserializeProject(serializeProject(p, "a.mxproj"), "a.mxproj");
        REQUIRE(again.project);
        CHECK(again.project->videoTracks[0].clips[1].animation(AnimationSlot::Combo) == ClipAnimation{"delFuturo", 12});

        const auto imported = otio::importTimeline(otio::exportTimeline(p, "a"), {}, {});
        REQUIRE(imported.project);
        CHECK(imported.project->videoTracks[0].clips[0].animations == p.videoTracks[0].clips[0].animations);
    }
}

TEST_CASE("F8: animar la selección desde el controlador", "[app][f8][animaciones]")
{
    ProjectController project;
    project.newProject();
    REQUIRE(project.addTitle(0));
    REQUIRE(project.addTitle(0));
    const auto clips = [&] {
        std::vector<Clip> all;
        for (const Track& t : project.project().videoTracks)
            all.insert(all.end(), t.clips.begin(), t.clips.end());
        return all;
    };
    REQUIRE(clips().size() == 2);
    CHECK(project.animationCatalog().size() == int(animationCatalog().size()));

    project.clearSelection();
    CHECK_FALSE(project.setSelectionAnimation(0, "fade"));
    project.selectAll();
    CHECK_FALSE(project.setSelectionAnimation(3, "fade"));
    CHECK_FALSE(project.setSelectionAnimation(-1, "fade"));
    REQUIRE(project.setSelectionAnimation(0, "fade"));
    for (const Clip& c : clips())
        CHECK(c.animation(AnimationSlot::In).type == "fade");
    // Arrastrar la duración es un solo paso de deshacer.
    project.setSelectionAnimationSeconds(0, 1.0);
    project.setSelectionAnimationSeconds(0, 1.5);
    project.endInteraction();
    const double fps = project.frameRate();
    CHECK(clips()[0].animation(AnimationSlot::In).frames == FramePos(std::llround(1.5 * fps)));
    CHECK_FALSE(clips()[0].animation(AnimationSlot::Out).active()); // solo ese hueco
    const QVariantList slots_ = project.clipAnimations(qint64(clips()[0].id));
    REQUIRE(slots_.size() == 3);
    CHECK(slots_[0].toMap().value("name").toString() == QStringLiteral("Fundido"));
    CHECK(slots_[0].toMap().value("seconds").toDouble() == Approx(1.5).margin(0.05));
    CHECK(slots_[1].toMap().value("type").toString().isEmpty());
    project.undo();
    CHECK(clips()[0].animation(AnimationSlot::In).frames == FramePos(std::llround(0.6 * fps)));
    project.undo();
    for (const Clip& c : clips())
        CHECK_FALSE(c.animation(AnimationSlot::In).active());
    project.redo();
    REQUIRE(project.setSelectionAnimation(0, ""));
    for (const Clip& c : clips())
        CHECK_FALSE(c.animation(AnimationSlot::In).active());
}
