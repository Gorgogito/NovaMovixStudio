// F7: voz en off. Usa el dispositivo de captura virtual: las pruebas nunca graban el micrófono.
#include "ProjectController.h"
#include "TestMedia.h"
#include "media/MediaInfo.h"
#include "playback/AudioRecorder.h"

#include <catch2/catch_test_macros.hpp>

#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

using namespace movix;
using namespace movix::core;

TEST_CASE("F7: la grabadora entrega las muestras capturadas", "[audio][f7]")
{
    const auto devices = playback::AudioRecorder::captureDevices(true);
    REQUIRE_FALSE(devices.empty());
    playback::AudioRecorder recorder;
    std::string error;
    CHECK_FALSE(recorder.start("micrófono que no existe", true, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(recorder.isRecording());
    REQUIRE(recorder.start({}, true, &error));
    CHECK(recorder.isRecording());
    QTest::qWait(300);
    recorder.stop();
    CHECK_FALSE(recorder.isRecording());
    const auto samples = recorder.take();
    CHECK(int64_t(samples.size()) == recorder.capturedFrames());
    CHECK(samples.size() > 48000 / 10);
    CHECK(recorder.take().empty());
    REQUIRE(recorder.start(devices.front().name, true, &error)); // por su nombre
    CHECK(recorder.capturedFrames() < 48000);                    // cuenta desde cero
}

TEST_CASE("F7: la voz en off se coloca desde el cabezal en una pista propia", "[audio][app][f7]")
{
    QTemporaryDir dir;
    qputenv("MOVIX_RECORDINGS_DIR", dir.path().toUtf8());
    ProjectController project;
    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("tone_44k_mono.wav")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && !project.project().media.empty(); }, 10000));
    REQUIRE(project.appendToTimeline(qint64(project.project().media[0].id)));
    VoiceoverController& voice = *project.voiceover();
    voice.setNullDevice(true);
    CHECK_FALSE(voice.devices().isEmpty());
    QSignalSpy errors(&project, &ProjectController::errorOccurred);

    SECTION("mientras suena la línea de tiempo")
    {
        project.player()->seekFrame(30);
        project.player()->setMuted(false);
        REQUIRE(voice.start({}, true));
        CHECK(voice.isRecording());
        CHECK_FALSE(voice.start({}, true)); // ya está grabando
        CHECK(project.player()->isMuted());
        CHECK(QTest::qWaitFor([&] { return project.player()->isPlaying(); }, 2000));
        QTest::qWait(1200);
        CHECK(voice.seconds() > 0.8);
        voice.stop();
        REQUIRE(errors.isEmpty());
        CHECK_FALSE(voice.isRecording());
        CHECK_FALSE(project.player()->isPlaying());
        CHECK_FALSE(project.player()->isMuted()); // vuelve como estaba

        const auto info = media::probe(voice.file().toStdString());
        REQUIRE(info);
        REQUIRE(info->audio);
        CHECK(info->audio->channels == 1);
        CHECK(info->audio->sampleRate == 48000);
        CHECK(QFileInfo(voice.file()).absolutePath() == QFileInfo(dir.path()).absoluteFilePath());

        const Track track = project.project().audioTracks.back(); // copia: el proyecto cambia abajo
        CHECK(track.name == "Voz en off");
        REQUIRE(track.clips.size() == 1);
        const Clip& clip = track.clips[0];
        CHECK(clip.start == 30);
        CHECK(clip.sourceIn >= 0);
        CHECK(clip.sourceIn < kUsPerSecond / 2); // solo se recorta el arranque
        const double length = toSeconds(project.project().settings.frameToTime(clip.duration));
        CHECK(length > 0.8);
        CHECK(length < 2.5);

        // Una segunda toma en el mismo sitio va a otra pista: no pisa la primera.
        const size_t tracks = project.project().audioTracks.size();
        project.player()->seekFrame(30);
        REQUIRE(voice.start({}, false));
        QTest::qWait(600);
        voice.stop();
        REQUIRE(project.project().audioTracks.size() == tracks + 1);
        CHECK(project.project().audioTracks.back().clips.size() == 1);
        CHECK(project.project().audioTracks[tracks - 1].clips == track.clips);
        // Más adelante, donde la primera pista de voz está libre, la reutiliza.
        project.player()->seekFrame(project.player()->durationFrames());
        REQUIRE(voice.start({}, false));
        QTest::qWait(600);
        voice.stop();
        CHECK(project.project().audioTracks.size() == tracks + 1);
        CHECK(project.project().audioTracks[tracks - 1].clips.size() == 2);
    }
    SECTION("después del final, sin reproducir; descartar borra el archivo")
    {
        const qint64 end = project.project().duration();
        project.player()->seekFrame(end);
        REQUIRE(voice.start({}, false));
        QTest::qWait(500);
        const QString discarded = voice.file();
        CHECK(QFileInfo::exists(discarded));
        voice.cancel();
        CHECK_FALSE(QFileInfo::exists(discarded));
        CHECK(project.project().duration() == end);

        // Una grabación demasiado corta no se coloca.
        REQUIRE(voice.start({}, false));
        voice.stop();
        CHECK(project.project().duration() == end);
        CHECK_FALSE(QFileInfo::exists(voice.file()));
    }
    SECTION("cambiar de proyecto conserva el audio sin colocarlo")
    {
        REQUIRE(voice.start({}, false));
        QTest::qWait(400);
        const QString kept = voice.file();
        project.newProject();
        CHECK_FALSE(voice.isRecording());
        CHECK(QFileInfo::exists(kept));
        CHECK(project.project().media.empty());
    }
    qunsetenv("MOVIX_RECORDINGS_DIR");
}
