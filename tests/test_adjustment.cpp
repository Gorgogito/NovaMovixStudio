// F8: capas de ajuste, mate de pista y animaciones sobre varios clips.
#include "ProjectController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "core/Otio.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"
#include "engine/MediaImport.h"
#include "engine/Sources.h"
#include "render/OffscreenRenderer.h"

#include <catch2/catch_test_macros.hpp>

#include <QImage>
#include <QPainter>
#include <QTemporaryDir>

#include <array>
#include <cmath>

using namespace movix;
using namespace movix::core;

namespace {

constexpr int W = 320, H = 180;
const QColor kRed(200, 40, 40), kGreen(30, 160, 60), kBlue(40, 60, 210);

using Pixel = std::array<int, 3>;

// Proyecto de W×H con imágenes fijas propias, compuesto en la GPU como al exportar.
struct Stage {
    QTemporaryDir dir;
    Project p = Project::createDefault();
    render::OffscreenRenderer renderer;
    engine::VideoSources sources{false};

    Stage()
    {
        p.settings.width = W;
        p.settings.height = H;
        p.settings.frameRate = {30, 1};
        QString error;
        REQUIRE(dir.isValid());
        REQUIRE(renderer.init(W, H, &error));
    }
    Id addImage(const QString& name, const QImage& image)
    {
        const QString path = dir.filePath(name + ".png");
        REQUIRE(image.save(path));
        auto item = engine::probeMediaItem(path.toStdString());
        REQUIRE(item);
        return edit::addMedia(p, *item);
    }
    Id solid(const QString& name, const QColor& color)
    {
        QImage image(W, H, QImage::Format_RGBA8888);
        image.fill(color);
        return addImage(name, image);
    }
    // Mitad izquierda de un color y mitad derecha de otro (puede ser transparente).
    Id halves(const QString& name, const QColor& left, const QColor& right)
    {
        QImage image(W, H, QImage::Format_RGBA8888);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(0, 0, W / 2, H, left);
        painter.fillRect(W / 2, 0, W / 2, H, right);
        painter.end();
        return addImage(name, image);
    }
    Id track(size_t index)
    {
        while (p.videoTracks.size() <= index)
            edit::addTrack(p, TrackKind::Video);
        return p.videoTracks[index].id;
    }
    Id place(size_t index, Id media, FramePos start = 0, FramePos duration = 60)
    {
        const Id t = track(index); // puede reubicar las pistas
        const Id clip = edit::placeClip(p, t, media, start, 0, duration);
        REQUIRE(clip != kNoId);
        return clip;
    }
    Id adjustment(size_t index, FramePos start = 0, FramePos duration = 60)
    {
        const Id t = track(index);
        const Id clip = edit::placeAdjustment(p, t, start, duration, edit::PlaceMode::Overwrite);
        REQUIRE(clip != kNoId);
        return clip;
    }
    std::vector<uint8_t> draw(FramePos frame = 10)
    {
        std::string why;
        INFO(why);
        REQUIRE(p.validate(&why));
        std::vector<uint8_t> rgba;
        REQUIRE(renderer.render(sources.build(p, frame), rgba));
        return rgba;
    }
};

Pixel at(const std::vector<uint8_t>& rgba, double x, double y = 0.5)
{
    const size_t i = (size_t(y * H) * size_t(W) + size_t(x * W)) * 4;
    return {rgba[i], rgba[i + 1], rgba[i + 2]};
}

bool nearly(const Pixel& a, const Pixel& b, int tolerance = 4)
{
    for (int i = 0; i < 3; ++i)
        if (std::abs(a[size_t(i)] - b[size_t(i)]) > tolerance)
            return false;
    return true;
}

Pixel pixel(const QColor& c) { return {c.red(), c.green(), c.blue()}; }

QString text(const Pixel& a) { return QStringLiteral("(%1, %2, %3)").arg(a[0]).arg(a[1]).arg(a[2]); }

#define CHECK_PIXEL(actual, expected)                                                                                       \
    do {                                                                                                                    \
        const Pixel got_ = (actual), want_ = (expected);                                                                    \
        INFO(text(got_).toStdString() << " en vez de " << text(want_).toStdString());                                       \
        CHECK(nearly(got_, want_));                                                                                         \
    } while (false)

ColorGrade blackAndWhite()
{
    ColorGrade g;
    g.saturation = -1.0;
    return g;
}

bool isGray(const Pixel& a) { return std::abs(a[0] - a[1]) <= 3 && std::abs(a[1] - a[2]) <= 3; }

} // namespace

TEST_CASE("F8: la capa de ajuste actúa sobre todo lo de debajo", "[render][f8][ajuste]")
{
    Stage s;
    s.place(0, s.solid("rojo", kRed));
    const Pixel plain = at(s.draw(), 0.5);
    CHECK_PIXEL(plain, pixel(kRed));
    const Id adj = s.adjustment(1);

    SECTION("sin cambios no se nota")
    {
        CHECK_PIXEL(at(s.draw(), 0.5), plain);
        s.p.settings.linearLight = true;
        CHECK_PIXEL(at(s.draw(), 0.5), plain);
    }
    SECTION("color, con su opacidad, sus máscaras y sus fundidos")
    {
        REQUIRE(edit::setColorGrade(s.p, adj, blackAndWhite(), 0));
        const Pixel gray = at(s.draw(), 0.5);
        INFO(text(gray).toStdString());
        CHECK(isGray(gray));
        CHECK(gray[0] < plain[0]);

        REQUIRE(edit::setProperty(s.p, adj, edit::Property::Opacity, 0, 0.5));
        const Pixel half = {(plain[0] + gray[0]) / 2, (plain[1] + gray[1]) / 2, (plain[2] + gray[2]) / 2};
        CHECK_PIXEL(at(s.draw(), 0.5), half);
        REQUIRE(edit::setProperty(s.p, adj, edit::Property::Opacity, 0, 1.0));

        Mask mask;
        mask.shape = MaskShape::Rectangle;
        mask.x = Animated(0.25);
        mask.width = Animated(0.5);
        mask.height = Animated(1.0);
        mask.feather = Animated(0.0);
        s.p.findClip(adj)->masks = {mask};
        const auto masked = s.draw();
        CHECK_PIXEL(at(masked, 0.25), gray);
        CHECK_PIXEL(at(masked, 0.75), plain);
        s.p.findClip(adj)->masks.clear();

        REQUIRE(edit::setFades(s.p, adj, 20, 0));
        CHECK_PIXEL(at(s.draw(0), 0.5), plain);
        CHECK_PIXEL(at(s.draw(10), 0.5), half);
        CHECK_PIXEL(at(s.draw(30), 0.5), gray);
    }
    SECTION("efectos, también en luz lineal y encadenando capas")
    {
        REQUIRE(edit::addEffect(s.p, adj, "negative") == 0);
        const Pixel inverted = {255 - plain[0], 255 - plain[1], 255 - plain[2]};
        CHECK_PIXEL(at(s.draw(), 0.5), inverted);
        s.p.settings.linearLight = true;
        CHECK_PIXEL(at(s.draw(), 0.5), inverted);
        s.p.settings.linearLight = false;

        const Id second = s.adjustment(2);
        REQUIRE(edit::addEffect(s.p, second, "negative") == 0);
        CHECK_PIXEL(at(s.draw(), 0.5), plain); // dos negativos se anulan
        s.p.videoTracks[1].hidden = true;
        CHECK_PIXEL(at(s.draw(), 0.5), inverted);
    }
    SECTION("modo de fusión")
    {
        REQUIRE(edit::setBlendMode(s.p, adj, BlendMode::Multiply));
        const Pixel squared = {plain[0] * plain[0] / 255, plain[1] * plain[1] / 255, plain[2] * plain[2] / 255};
        CHECK_PIXEL(at(s.draw(), 0.5), squared);
    }
    SECTION("no toca lo de encima ni sigue fuera de su tramo")
    {
        REQUIRE(edit::addEffect(s.p, adj, "negative") == 0);
        const Id top = s.place(2, s.halves("azul", kBlue, Qt::transparent));
        const auto mixed = s.draw();
        CHECK_PIXEL(at(mixed, 0.25), pixel(kBlue));
        CHECK_PIXEL(at(mixed, 0.75), (Pixel{255 - plain[0], 255 - plain[1], 255 - plain[2]}));
        REQUIRE(edit::deleteClips(s.p, {top}));
        REQUIRE(edit::trimClip(s.p, adj, edit::Edge::End, 20));
        CHECK_PIXEL(at(s.draw(40), 0.5), plain);
    }
    SECTION("dentro de un clip compuesto")
    {
        REQUIRE(edit::addEffect(s.p, adj, "negative") == 0);
        const Pixel inverted = at(s.draw(), 0.5);
        const Id lower = s.p.videoTracks[0].clips[0].id;
        REQUIRE(edit::createCompound(s.p, {lower, adj}, "Compuesto") != kNoId);
        CHECK_PIXEL(at(s.draw(), 0.5), inverted);
    }
}

TEST_CASE("F8: el mate de pista recorta con la pista de encima", "[render][f8][mate]")
{
    Stage s;
    s.place(0, s.solid("verde", kGreen));
    const Id content = s.place(1, s.solid("rojo", kRed));
    const Id shape = s.halves("forma", Qt::white, Qt::transparent);
    const Id matte = s.place(2, shape);
    const Pixel red = pixel(kRed), green = pixel(kGreen);
    CHECK_PIXEL(at(s.draw(), 0.25), pixel(Qt::white)); // sin mate, cada pista se dibuja

    REQUIRE(edit::setTrackMatte(s.p, content, TrackMatte::Alpha));
    auto expect = [&](const Pixel& left, const Pixel& right, FramePos frame = 10) {
        const auto image = s.draw(frame);
        CHECK_PIXEL(at(image, 0.25), left);
        CHECK_PIXEL(at(image, 0.75), right);
    };

    SECTION("por su forma o por su luminancia, tal cual o invertidas")
    {
        expect(red, green);
        REQUIRE(edit::setTrackMatte(s.p, content, TrackMatte::AlphaInverted));
        expect(green, red);

        s.p.findClip(matte)->mediaId = s.halves("tono", Qt::white, Qt::black);
        REQUIRE(edit::setTrackMatte(s.p, content, TrackMatte::Luma));
        expect(red, green);
        REQUIRE(edit::setTrackMatte(s.p, content, TrackMatte::LumaInverted));
        expect(green, red);
        s.p.findClip(matte)->mediaId = s.solid("gris", QColor(128, 128, 128));
        const Pixel mixed = {(red[0] + green[0]) / 2, (red[1] + green[1]) / 2, (red[2] + green[2]) / 2};
        expect(mixed, mixed);
    }
    SECTION("donde la pista del mate está vacía u oculta, cuenta como transparente")
    {
        REQUIRE(edit::trimClip(s.p, matte, edit::Edge::End, 20));
        expect(red, green, 10);
        expect(green, green, 40);
        REQUIRE(edit::setTrackMatte(s.p, content, TrackMatte::AlphaInverted));
        expect(red, red, 40);
        s.p.videoTracks[2].hidden = true;
        expect(red, red, 10);
    }
    SECTION("con el clip oculto o desactivado")
    {
        s.p.videoTracks[1].hidden = true;
        expect(green, green); // su mate tampoco se dibuja
        s.p.videoTracks[1].hidden = false;
        REQUIRE(edit::setClipEnabled(s.p, content, false));
        expect(pixel(Qt::white), green);
    }
    SECTION("sin pista encima no recorta nada")
    {
        REQUIRE(edit::deleteClips(s.p, {matte}));
        s.p.videoTracks.pop_back();
        expect(red, red);
    }
    SECTION("conserva el modo de fusión y admite ajustes y compuestos")
    {
        REQUIRE(edit::setBlendMode(s.p, content, BlendMode::Multiply));
        expect({red[0] * green[0] / 255, red[1] * green[1] / 255, red[2] * green[2] / 255}, green);
        REQUIRE(edit::setBlendMode(s.p, content, BlendMode::Normal));

        const Id adj = s.adjustment(3);
        REQUIRE(edit::addEffect(s.p, adj, "negative") == 0);
        expect({255 - red[0], 255 - red[1], 255 - red[2]}, {255 - green[0], 255 - green[1], 255 - green[2]});
        REQUIRE(edit::deleteClips(s.p, {adj}));

        const Id lower = s.p.videoTracks[0].clips[0].id;
        REQUIRE(edit::createCompound(s.p, {lower, content, matte}, "Compuesto") != kNoId);
        expect(red, green);
    }
    SECTION("en cadena: el mate usa a su vez el de la pista siguiente")
    {
        REQUIRE(edit::setTrackMatte(s.p, matte, TrackMatte::AlphaInverted));
        s.place(3, shape); // quita la mitad izquierda del mate, la única opaca
        expect(green, green);
    }
}

TEST_CASE("F8: capas de ajuste y mates en las ediciones y al guardar", "[core][f8][ajuste][mate]")
{
    Project p = Project::createDefault();
    p.settings.frameRate = {30, 1};
    edit::addTrack(p, TrackKind::Video);
    const Id v1 = p.videoTracks[0].id, v2 = p.videoTracks[1].id;
    const Id title = edit::placeTitle(p, v1, 0, 60, TitleStyle{}, edit::PlaceMode::Overwrite);
    const Id adj = edit::placeAdjustment(p, v1, 60, 60, edit::PlaceMode::Overwrite);
    REQUIRE(title != kNoId);
    REQUIRE(adj != kNoId);
    CHECK(edit::placeAdjustment(p, p.audioTracks[0].id, 0, 30, edit::PlaceMode::Overwrite) == kNoId);

    // Lo que no admite.
    CHECK_FALSE(edit::setTransition(p, adj, TransitionType::Dissolve, 20));
    CHECK(edit::addOfxEffect(p, adj, "un.plugin") == -1);
    CHECK_FALSE(edit::setAnimation(p, adj, AnimationSlot::In, "fade"));
    CHECK_FALSE(edit::setTrackMatte(p, adj, TrackMatte::Alpha));
    ChromaKey key;
    key.enabled = true;
    CHECK_FALSE(edit::setChromaKey(p, adj, key));

    REQUIRE(edit::setTrackMatte(p, title, TrackMatte::Luma));
    CHECK_FALSE(edit::setTrackMatte(p, title, TrackMatte::Luma));
    CHECK_FALSE(edit::setTrackMatte(p, title, TrackMatte(7)));
    REQUIRE(edit::addEffect(p, adj, "sepia") == 0);
    CHECK(p.validate());

    // Dividir, copiar y pegar la conservan.
    Project edited = p;
    const Id right = edit::splitClip(edited, adj, 90);
    REQUIRE(right != kNoId);
    CHECK(edited.findClip(right)->adjustment);
    CHECK(edited.findClip(right)->effects.size() == 1);
    const auto pasted = edit::pasteClips(edited, edit::copyClips(edited, {adj}), 200);
    REQUIRE(pasted.size() == 1);
    CHECK(edited.findClip(pasted[0])->adjustment);
    CHECK(edited.validate());

    // Una transición que quede junto a una capa de ajuste desaparece.
    Project moved = p;
    const Id other = edit::placeTitle(moved, v2, 0, 60, TitleStyle{}, edit::PlaceMode::Overwrite);
    const Id next = edit::placeTitle(moved, v2, 60, 60, TitleStyle{}, edit::PlaceMode::Overwrite);
    REQUIRE(edit::setTransition(moved, next, TransitionType::Dissolve, 20));
    moved.findClip(other)->title.reset();
    moved.findClip(other)->adjustment = true;
    edit::normalize(moved);
    CHECK_FALSE(moved.findClip(next)->transitionIn.active());

    const auto loaded = deserializeProject(serializeProject(p, "C:/p/a.mxproj"), "C:/p/a.mxproj");
    REQUIRE(loaded.project);
    CHECK(*loaded.project == p);

    const auto imported = otio::importTimeline(otio::exportTimeline(p, "a"), {}, {});
    REQUIRE(imported.project);
    const Track& track = imported.project->videoTracks[0];
    REQUIRE(track.clips.size() == 2);
    CHECK(track.clips[0].trackMatte == TrackMatte::Luma);
    CHECK(track.clips[1].adjustment);
}

TEST_CASE("F8: ajustes, mates y animaciones de varios clips desde la aplicación", "[app][f8][ajuste][animaciones]")
{
    ProjectController project;
    project.newProject();
    REQUIRE(project.addTitle(0, -1, 0));
    const qint64 first = project.selection().first().toLongLong();
    REQUIRE(project.addTitle(0, -1, 300));
    const qint64 second = project.selection().first().toLongLong();
    REQUIRE(project.addAdjustmentLayer(-1, 0));
    const qint64 adj = project.selection().first().toLongLong();

    // La capa de ajuste va encima: en una pista nueva si la superior está ocupada.
    CHECK(project.project().videoTracks.back().clips.back().id == Id(adj));
    const QVariantMap info = project.clipInfo(adj);
    CHECK(info.value("isAdjustment").toBool());
    CHECK(info.value("name").toString() == QStringLiteral("Capa de ajuste"));
    CHECK(info.value("matteTrack").toString().isEmpty());

    CHECK_FALSE(project.clipInfo(first).value("matteTrack").toString().isEmpty());
    project.setTrackMatte(first, int(TrackMatte::Alpha));
    CHECK(project.clipInfo(first).value("trackMatte").toInt() == int(TrackMatte::Alpha));
    project.undo();
    CHECK(project.clipInfo(first).value("trackMatte").toInt() == 0);

    // Un clip con animación y otro sin ella: distintas; al elegir una se igualan.
    project.select(first, false);
    REQUIRE(project.setSelectionAnimation(0, "fade"));
    project.selectAll();
    CHECK(project.selectionSummary().value("animatable").toInt() == 2);
    QVariantList slots_ = project.selectionAnimations();
    REQUIRE(slots_.size() == 3);
    CHECK(slots_[0].toMap().value("mixed").toBool());
    CHECK(slots_[0].toMap().value("any").toBool());
    CHECK(slots_[0].toMap().value("type").toString().isEmpty());
    CHECK_FALSE(slots_[1].toMap().value("mixed").toBool());
    CHECK_FALSE(slots_[1].toMap().value("any").toBool());

    REQUIRE(project.setSelectionAnimation(0, "zoomIn"));
    slots_ = project.selectionAnimations();
    CHECK_FALSE(slots_[0].toMap().value("mixed").toBool());
    CHECK(slots_[0].toMap().value("type").toString() == QStringLiteral("zoomIn"));
    for (const qint64 id : {first, second})
        CHECK(project.project().findClip(Id(id))->animation(AnimationSlot::In).type == "zoomIn");
    CHECK_FALSE(project.project().findClip(Id(adj))->animation(AnimationSlot::In).active());
    project.undo(); // un solo paso para todos
    CHECK(project.project().findClip(Id(first))->animation(AnimationSlot::In).type == "fade");
    CHECK_FALSE(project.project().findClip(Id(second))->animation(AnimationSlot::In).active());

    // Solo la capa de ajuste seleccionada: no hay nada que animar.
    project.select(adj, false);
    CHECK_FALSE(project.setSelectionAnimation(0, "fade"));
}
