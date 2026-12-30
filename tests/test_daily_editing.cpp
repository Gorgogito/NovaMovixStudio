// Edición diaria (0.10): recortes avanzados, clips vinculados, pistas, tramo marcado y J/K/L.
#include "ProjectController.h"
#include "ShortcutController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "core/ProjectFile.h"
#include "engine/MediaImport.h"
#include "export/Exporter.h"
#include "media/MediaInfo.h"
#include "playback/TimelinePlayer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>

using namespace movix;
using namespace movix::core;
using Catch::Approx;
using edit::Edge;
using edit::TrimMode;

namespace {

struct Line {
    Project p = Project::createDefault(); // 30 fps, V1, V2, A1...
    Id m = kNoId;
    Id v1 = p.videoTracks[0].id, v2 = p.videoTracks[1].id, a1 = p.audioTracks[0].id;
    Line()
    {
        MediaItem item;
        item.path = "C:\\media\\m.mp4";
        item.name = "m.mp4";
        item.duration = 10 * kUsPerSecond; // 300 fotogramas
        item.hasVideo = item.hasAudio = true;
        item.frameRate = 30;
        m = edit::addMedia(p, item);
    }
    // Clip de `length` fotogramas que empieza en el segundo 2 del medio.
    Id clip(Id track, FramePos start, FramePos length = 100) { return edit::placeClip(p, track, m, start, 2 * kUsPerSecond, length); }
    const Clip& at(Id id) const { return *p.findClip(id); }
    void valid() const
    {
        std::string why;
        const bool ok = p.validate(&why);
        INFO(why);
        CHECK(ok);
    }
};

} // namespace

TEST_CASE("Recortar sin dejar hueco desplaza lo posterior", "[core][trim]")
{
    Line l;
    const Id a = l.clip(l.v1, 0), b = l.clip(l.v1, 100), c = l.clip(l.v1, 230);

    REQUIRE(edit::trimClips(l.p, a, Edge::End, 70, TrimMode::Ripple, true) == 70);
    CHECK(l.at(a).duration == 70);
    CHECK(l.at(b).start == 70);
    CHECK(l.at(c).start == 200); // los huecos se conservan

    // El comienzo: el clip no se mueve, cambia por dónde empieza.
    REQUIRE(edit::trimClips(l.p, b, Edge::Start, 80, TrimMode::Ripple, true) == 80);
    CHECK(l.at(b).start == 70);
    CHECK(l.at(b).duration == 90);
    CHECK(l.at(b).sourceIn == Approx(2 * kUsPerSecond + 333'333).margin(1));
    CHECK(l.at(c).start == 190);

    // Alargar empuja lo posterior, hasta donde hay material: 300 − 60 = 240 fotogramas.
    REQUIRE(edit::trimClips(l.p, a, Edge::End, 5000, TrimMode::Ripple, true) == 240);
    CHECK(l.at(b).start == 240);
    // Y hacia atrás, hasta el principio del medio.
    REQUIRE(edit::trimClips(l.p, a, Edge::Start, -5000, TrimMode::Ripple, true) == -60);
    CHECK(l.at(a).start == 0);
    CHECK(l.at(a).sourceIn == 0);
    CHECK(l.at(a).duration == 300);
    CHECK(l.at(b).start == 300);
    l.valid();
}

TEST_CASE("Mover el corte alarga un clip y acorta el otro", "[core][trim]")
{
    Line l;
    const Id a = l.clip(l.v1, 0), b = l.clip(l.v1, 100), c = l.clip(l.v1, 250);
    REQUIRE(edit::setTransition(l.p, b, TransitionType::Dissolve, 20));

    REQUIRE(edit::trimClips(l.p, a, Edge::End, 130, TrimMode::Roll, true) == 130);
    CHECK(l.at(a).end() == 130);
    CHECK(l.at(b).start == 130);
    CHECK(l.at(b).end() == 200);
    CHECK(l.at(b).transitionIn.active()); // siguen contiguos
    // Desde el otro lado del corte, y con el límite del material de `b` (60 fotogramas antes de 100).
    REQUIRE(edit::trimClips(l.p, b, Edge::Start, 0, TrimMode::Roll, true) == 40);
    CHECK(l.at(a).end() == 40);
    CHECK(l.at(b).sourceIn == 0);
    CHECK(l.at(c).start == 250);
    // Sin clip contiguo no hay corte que mover.
    const Project before = l.p;
    CHECK_FALSE(edit::trimClips(l.p, c, Edge::Start, 260, TrimMode::Roll, true));
    CHECK_FALSE(edit::trimClips(l.p, a, Edge::Start, 5, TrimMode::Roll, true));
    CHECK(l.p == before);
    l.valid();
}

TEST_CASE("Deslizar el contenido no mueve el clip", "[core][trim]")
{
    Line l;
    const Id a = l.clip(l.v1, 50);
    REQUIRE(edit::slipClip(l.p, a, 30, true) == 30); // a la derecha: material anterior
    CHECK(l.at(a).sourceIn == kUsPerSecond);
    CHECK(l.at(a).start == 50);
    CHECK(l.at(a).duration == 100);
    CHECK(edit::slipClip(l.p, a, 500, true) == 30); // hasta el principio
    CHECK(l.at(a).sourceIn == 0);
    CHECK(edit::slipClip(l.p, a, -5000, true) == -200); // hasta el final: 300 − 100
    CHECK(l.at(a).sourceIn == Approx(200 * 1'000'000.0 / 30).margin(2));

    REQUIRE(edit::setReverse(l.p, a, true)); // al revés, la dirección cambia
    CHECK(edit::slipClip(l.p, a, -30, true) == -30 + 0);
    CHECK(l.at(a).sourceIn < 200 * 1'000'000 / 30);

    const Id title = edit::placeTitle(l.p, l.v2, 0, 60, TitleStyle{});
    CHECK_FALSE(edit::slipClip(l.p, title, 10, true)); // no tiene material
    l.valid();
}

TEST_CASE("El video y su audio separado se editan juntos", "[core][link]")
{
    Line l;
    const Id v = l.clip(l.v1, 0), next = l.clip(l.v1, 100);
    const Id a = edit::detachAudio(l.p, v), nextAudio = edit::detachAudio(l.p, next);
    REQUIRE(a != kNoId);
    CHECK(l.at(v).link != kNoId);
    CHECK(l.at(v).link == l.at(a).link);
    CHECK(l.at(next).link != l.at(v).link);
    CHECK(edit::withLinked(l.p, {v}) == std::vector<Id>{v, a});

    SECTION("Recorte normal: los dos, hasta donde admitan ambos")
    {
        CHECK(edit::trimClips(l.p, v, Edge::End, 80, TrimMode::Normal, true) == 80);
        CHECK(l.at(a).end() == 80);
        CHECK(edit::trimClips(l.p, v, Edge::End, 60, TrimMode::Normal, false) == 60); // solo el video
        CHECK(l.at(a).end() == 80);
        // Los bordes ya no coinciden (corte en L): el recorte normal es de cada uno.
        CHECK(edit::trimClips(l.p, v, Edge::End, 50, TrimMode::Normal, true) == 50);
        CHECK(l.at(a).end() == 80);
        // Sin dejar hueco, el audio se recorta lo mismo y todo lo posterior sigue en sincronía.
        CHECK(edit::trimClips(l.p, v, Edge::End, 40, TrimMode::Ripple, true) == 40);
        CHECK(l.at(a).end() == 70);
        CHECK(l.at(next).start == 90);
        CHECK(l.at(nextAudio).start == 90);
    }
    SECTION("Ripple y roll")
    {
        CHECK(edit::trimClips(l.p, v, Edge::Start, 25, TrimMode::Ripple, true) == 25);
        CHECK(l.at(a).sourceIn == l.at(v).sourceIn);
        CHECK(l.at(next).start == 75);
        CHECK(l.at(nextAudio).start == 75);
        CHECK(edit::trimClips(l.p, next, Edge::Start, 65, TrimMode::Roll, true) == 65);
        CHECK(l.at(a).end() == 65);
        CHECK(l.at(nextAudio).start == 65);
        CHECK(l.at(nextAudio).sourceIn == l.at(next).sourceIn);
    }
    SECTION("Dividir vincula las partes de cada lado")
    {
        const auto right = edit::splitAt(l.p, 40, edit::withLinked(l.p, {v}));
        REQUIRE(right.size() == 2);
        CHECK(l.at(right[0]).link != kNoId);
        CHECK(l.at(right[0]).link == l.at(right[1]).link);
        CHECK(l.at(right[0]).link != l.at(v).link);
        CHECK(l.at(v).link == l.at(a).link);
    }
    SECTION("Eliminar cerrando el hueco e insertar llevan al audio de lo que se mueve")
    {
        REQUIRE(edit::unlinkClips(l.p, {v}));
        REQUIRE(edit::deleteClips(l.p, {a}));
        REQUIRE(edit::deleteClips(l.p, {v}, true));
        CHECK(l.at(next).start == 0);
        CHECK(l.at(nextAudio).start == 0);
        REQUIRE(edit::placeClip(l.p, l.v1, l.m, 0, 0, 30, edit::PlaceMode::Insert) != kNoId);
        CHECK(l.at(next).start == 30);
        CHECK(l.at(nextAudio).start == 30);
        // Si no cabe, se queda en su sitio en lugar de pisar otro clip.
        REQUIRE(l.clip(l.a1, 130, 20) != kNoId);
        REQUIRE(edit::placeClip(l.p, l.v1, l.m, 0, 0, 30, edit::PlaceMode::Insert) != kNoId);
        CHECK(l.at(next).start == 60);
        CHECK(l.at(nextAudio).start == 30);
    }
    SECTION("Las copias se vinculan entre sí y un clip suelto pierde el vínculo")
    {
        const auto copies = edit::pasteClips(l.p, edit::copyClips(l.p, {v, a}), 400);
        REQUIRE(copies.size() == 2);
        CHECK(l.at(copies[0]).link == l.at(copies[1]).link);
        CHECK(l.at(copies[0]).link != l.at(v).link);
        const auto single = edit::pasteClips(l.p, edit::copyClips(l.p, {v}), 600);
        CHECK(l.at(single[0]).link == kNoId);
        REQUIRE(edit::deleteClips(l.p, {a}));
        CHECK(l.at(v).link == kNoId);
    }
    SECTION("Un compuesto conserva los vínculos de su contenido al deshacerlo")
    {
        const Id compound = edit::createCompound(l.p, {v, a, next, nextAudio}, "C");
        const auto created = edit::breakCompound(l.p, compound);
        REQUIRE(created.size() == 4);
        for (Id id : created)
            CHECK(edit::withLinked(l.p, {id}).size() == 2);
    }
    SECTION("Una pista bloqueada no se toca")
    {
        REQUIRE(edit::setTrackLocked(l.p, l.a1, true));
        CHECK(edit::withLinked(l.p, {v}) == std::vector<Id>{v});
        CHECK(edit::trimClips(l.p, v, Edge::End, 80, TrimMode::Normal, true) == 80);
        CHECK(l.at(a).end() == 100);
    }
    SECTION("Mover a otra pista solo el video")
    {
        REQUIRE(edit::moveClips(l.p, {v, a}, 300, 1, TrackKind::Video));
        CHECK(l.p.trackOfClip(v)->id == l.v2);
        CHECK(l.p.trackOfClip(a)->id == l.a1);
        CHECK(l.at(a).start == 300);
    }
    l.valid();
}

TEST_CASE("Renombrar y ordenar pistas", "[core][tracks]")
{
    Line l;
    CHECK(edit::renameTrack(l.p, l.v1, "  Entrevista "));
    CHECK(l.p.findTrack(l.v1)->name == "Entrevista");
    CHECK_FALSE(edit::renameTrack(l.p, l.v1, "   "));
    REQUIRE(edit::moveTrack(l.p, l.v1, 1));
    CHECK(l.p.videoTracks[1].id == l.v1);
    CHECK(l.p.videoTracks[0].id == l.v2);
    CHECK_FALSE(edit::moveTrack(l.p, l.v1, 99)); // ya es la última

    // Los clips multicámara siguen viendo el mismo ángulo y oyendo la misma pista.
    const Id mc = edit::createMulticam(l.p, {{l.m, 0, 1.0}, {l.m, 0, 1.0}, {l.m, 0, 1.0}}, "MC", l.v2, 0);
    REQUIRE(edit::setMulticamAudio(l.p, mc, 1));
    const Id seq = l.at(mc).sequenceId;
    REQUIRE(edit::openSequence(l.p, seq));
    const Id shown = l.p.videoTracks[0].id, heard = l.p.videoTracks[1].id;
    REQUIRE(edit::moveTrack(l.p, shown, 2));
    CHECK(l.p.videoTracks[2].id == shown);
    CHECK(l.p.videoTracks[0].id == heard);
    REQUIRE(edit::closeSequence(l.p));
    CHECK(l.at(mc).angle == 2);
    CHECK(l.at(mc).audioAngle == 0);
    l.valid();
}

TEST_CASE("Tramo marcado: límites, conversión y guardado", "[core][range]")
{
    Line l;
    l.clip(l.v1, 0, 200);
    CHECK(edit::markedRange(l.p, l.p.mainSequence) == FrameRange{0, 0});
    CHECK_FALSE(edit::setWorkRange(l.p, {50, 50}));
    REQUIRE(edit::setWorkRange(l.p, {60, -1}));
    CHECK(edit::markedRange(l.p, l.p.mainSequence) == FrameRange{60, 200});
    REQUIRE(edit::setWorkRange(l.p, {60, 900}));
    CHECK(edit::markedRange(l.p, l.p.mainSequence) == FrameRange{60, 200});
    REQUIRE(edit::setWorkRange(l.p, {60, 120}));

    Project half = l.p;
    REQUIRE(edit::setFrameRate(half, {60, 1}));
    CHECK(half.range == WorkRange{120, 240});

    Project cut = l.p; // quitar 20 fotogramas de antes lo adelanta; quitarlo entero lo borra
    edit::removeRanges(cut, {{10, 30}});
    CHECK(cut.range == WorkRange{40, 100});
    edit::removeRanges(cut, {{30, 110}});
    CHECK_FALSE(cut.range.active());

    // El tramo es de cada secuencia, y se guarda como los vínculos.
    const Id v = l.p.videoTracks[0].clips[0].id;
    REQUIRE(edit::detachAudio(l.p, v) != kNoId);
    const Id other = l.clip(l.v2, 300, 50);
    const Id compound = edit::createCompound(l.p, {other}, "C");
    REQUIRE(edit::openSequence(l.p, l.at(compound).sequenceId));
    CHECK_FALSE(l.p.range.active());
    CHECK(edit::markedRange(l.p, l.p.mainSequence) == FrameRange{60, 120});
    const LoadResult loaded = deserializeProject(serializeProject(l.p, "C:/x/p.mxproj"), "C:/x/p.mxproj");
    REQUIRE(loaded.project);
    CHECK(*loaded.project == l.p);
}

TEST_CASE("Exportar solo el tramo marcado", "[export][range]")
{
    Project p = Project::createDefault();
    const auto info = media::probe(test::mediaPath("sync_720p30.mp4"));
    REQUIRE(info);
    auto item = engine::probeMediaItem(test::mediaPath("sync_720p30.mp4"));
    REQUIRE(item);
    const Id m = edit::addMedia(p, *item);
    edit::matchSettingsToMedia(p, *p.findMedia(m));
    REQUIRE(edit::placeClip(p, p.videoTracks[0].id, m, 0) != kNoId);
    REQUIRE(edit::setWorkRange(p, {30, 75}));

    QTemporaryDir dir;
    const FrameRange r = edit::markedRange(p, p.mainSequence);
    ExportController exporter([&] { return std::make_shared<const Project>(p); });
    const QString file = dir.filePath("tramo.mp4");
    bool done = false, ok = false;
    QObject::connect(&exporter, &ExportController::finished, [&](bool result, const QString&, const QUrl&) { done = true; ok = result; });
    exporter.start({{"path", QUrl::fromLocalFile(file)}, {"width", 320}, {"height", 180}, {"fpsNum", 30}, {"fpsDen", 1},
                    {"codec", "libx264"}, {"quality", "media"}, {"rangeStart", qint64(r.start)}, {"rangeEnd", qint64(r.end)}});
    QElapsedTimer timer;
    timer.start();
    while (!done && timer.elapsed() < 60'000) {
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    REQUIRE(ok);
    const auto out = media::probe(file.toStdString());
    REQUIRE(out);
    CHECK(toSeconds(out->duration) == Approx(1.5).margin(0.06)); // 45 fotogramas, no los 150
    CHECK(out->audio);
}

TEST_CASE("Edición diaria desde la aplicación", "[app][link][range]")
{
    ProjectController project;
    project.newProject();
    REQUIRE(project.addTitle(0, -1, 0));
    const qint64 a = project.selection()[0].toLongLong();
    REQUIRE(project.addTitle(0, -1, 150));
    const qint64 b = project.selection()[0].toLongLong();
    project.select(a, true);
    CHECK_FALSE(project.selectionLinked());
    project.toggleLink();
    CHECK(project.selectionLinked());
    project.select(a, false);
    CHECK(project.selection().size() == 1); // el inspector sigue mostrando un clip
    CHECK(project.linkedSelection().size() == 2);
    project.setLinkedEditing(false);
    CHECK(project.linkedSelection().size() == 1);
    project.setLinkedEditing(true);

    // La vista previa dice lo que hará el recorte y no edita nada.
    const auto before = project.snapshot();
    const QVariantMap preview = project.trimPreview(a, false, 90, "ripple", false);
    CHECK(project.snapshot() == before);
    CHECK(preview[QString::number(a)].toMap()["duration"].toLongLong() == 90);
    CHECK(preview[QString::number(b)].toMap()["start"].toLongLong() == 90);
    CHECK(project.trimClip(a, false, 90, "ripple") == 90);
    CHECK(project.project().findClip(Id(b))->start == 90);
    project.undo();
    CHECK(project.project().findClip(Id(b))->start == 150);
    project.toggleLink();
    CHECK_FALSE(project.selectionLinked());

    // Tramo: el fotograma que se ve al marcar el final entra en él.
    project.player()->seekFrame(30);
    project.markRange(true);
    project.player()->seekFrame(59);
    project.markRange(false);
    QVariantMap ranges = project.exportRanges();
    CHECK(ranges["markedStart"].toLongLong() == 30);
    CHECK(ranges["markedEnd"].toLongLong() == 60);
    CHECK(ranges["selectionEnd"].toLongLong() == 150);
    CHECK(ranges["duration"].toLongLong() == 300);
    project.jumpToRange(true);
    CHECK(project.player()->positionFrame() == 30);
    project.player()->seekFrame(100); // un principio posterior al final lo quita
    project.markRange(true);
    CHECK(project.markedRange()["out"].toLongLong() == -1);
    project.clearRange();
    CHECK_FALSE(project.exportRanges().contains("markedStart"));

    // Pistas: subir una de video la pone encima.
    const Id v1 = project.project().videoTracks[0].id;
    project.moveTrack(qint64(v1), true);
    CHECK(project.project().videoTracks[1].id == v1);
    project.renameTrack(qint64(v1), "Títulos");
    CHECK(project.project().videoTracks[1].name == "Títulos");
}

TEST_CASE("Un atajo nuevo no le quita la tecla a uno elegido antes", "[app][shortcuts]")
{
    QSettings().setValue("atajos/marker", QStringList{"J"});
    {
        ShortcutController keys;
        CHECK(keys.keys()["marker"].toStringList() == QStringList{"J"});
        CHECK(keys.keys()["reverse"].toStringList().isEmpty());
    }
    QSettings().remove("atajos/marker");
    ShortcutController keys;
    CHECK(keys.keys()["reverse"].toStringList() == QStringList{"J"});
}

TEST_CASE("Los atajos llegan a la interfaz con su tecla", "[app][shortcuts]")
{
    // Shortcut.sequences recibía una lista dentro de otra: el atajo existía, pero sin tecla.
    ShortcutController keys;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty("atajos", &keys);
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nShortcut { sequences: atajos.keys.redo }", {});
    const std::unique_ptr<QObject> shortcut(component.create());
    INFO(component.errorString().toStdString());
    REQUIRE(shortcut);
    const QVariantList sequences = shortcut->property("sequences").toList();
    REQUIRE(sequences.size() == 2);
    CHECK(sequences[0].toString() == "Ctrl+Y");
    CHECK(sequences[1].toString() == "Ctrl+Shift+Z");
}

TEST_CASE("J, K y L: velocidad, dirección y extremos", "[timeline-player][shuttle]")
{
    using playback::TimelinePlayer;
    Project p = Project::createDefault();
    auto item = engine::probeMediaItem(test::mediaPath("sync_720p30.mp4"));
    REQUIRE(item);
    const Id m = edit::addMedia(p, *item);
    edit::matchSettingsToMedia(p, *p.findMedia(m));
    edit::placeClip(p, p.videoTracks[0].id, m, 0); // 5 s
    TimelinePlayer player(TimelinePlayer::Options{false, true});
    player.setProject(std::make_shared<const Project>(p));
    auto run = [&](int ms) {
        std::vector<FramePos> frames;
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms) {
            QCoreApplication::processEvents();
            const auto b = player.frameForPresentation();
            if (b && !b->layers.empty() && (frames.empty() || frames.back() != b->frame))
                frames.push_back(b->frame);
            QThread::msleep(5);
        }
        return frames;
    };
    run(300);
    player.shuttle(-1);
    CHECK_FALSE(player.isPlaying()); // al principio no hay nada detrás

    player.shuttle(1);
    CHECK(player.rate() == 1.0);
    player.shuttle(1);
    CHECK(player.rate() == 2.0);
    QElapsedTimer wall;
    wall.start();
    const double from = player.position();
    const auto forward = run(700);
    CHECK(player.position() - from == Approx(2 * wall.elapsed() / 1000.0).margin(0.1));
    REQUIRE(forward.size() > 3);
    CHECK(std::is_sorted(forward.begin(), forward.end()));

    player.shuttle(-1); // cambiar de dirección empieza a 1×
    CHECK(player.rate() == -1.0);
    const auto backward = run(600);
    REQUIRE(backward.size() > 3);
    CHECK(std::is_sorted(backward.rbegin(), backward.rend() - 1)); // el primero puede ser aún de antes

    player.pause();
    CHECK(player.rate() == 1.0);
    const FramePos stopped = player.positionFrame();
    const auto still = run(700);
    REQUIRE_FALSE(still.empty());
    CHECK(still.back() == stopped);

    // Después se reproduce normal, desde ahí.
    player.play();
    run(500);
    CHECK(player.rate() == 1.0);
    CHECK(player.positionFrame() > stopped + 5);
    CHECK(player.positionFrame() < stopped + 25);

    for (int i = 0; i < 5; ++i)
        player.shuttle(-1);
    CHECK(player.rate() == -8.0);
    run(900);
    CHECK_FALSE(player.isPlaying());
    CHECK(player.positionFrame() == 0);

    for (int i = 0; i < 5; ++i)
        player.shuttle(1);
    CHECK(player.rate() == 8.0);
    const auto end = run(1300);
    CHECK_FALSE(player.isPlaying());
    CHECK(end.back() == 149); // termina en el último fotograma
}
