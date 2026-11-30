// F7: exportar GIF, secuencias de imágenes y solo audio.
#include "ExportController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "engine/MediaImport.h"
#include "export/Exporter.h"
#include "media/AudioDecoder.h"
#include "media/MediaInfo.h"
#include "media/VideoDecoder.h"

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <atomic>
#include <cmath>

using namespace movix;
using namespace movix::core;

namespace {

// Dos segundos del medio de prueba a 320×180 y 30 fps.
Project twoSeconds(const char* mediaName)
{
    Project p = Project::createDefault();
    p.settings.width = 320;
    p.settings.height = 180;
    p.settings.frameRate = {30, 1};
    auto item = engine::probeMediaItem(test::mediaPath(mediaName));
    REQUIRE(item);
    const Id media = edit::addMedia(p, *item);
    const TrackKind kind = item->hasVideo ? TrackKind::Video : TrackKind::Audio;
    REQUIRE(edit::placeClip(p, p.tracksOf(kind)[0].id, media, 0, 0, 60) != kNoId);
    return p;
}

exporting::ExportSettings settingsFor(exporting::ExportFormat format, const QString& path)
{
    exporting::ExportSettings s;
    s.format = format;
    s.path = path;
    s.width = 320;
    s.height = 180;
    s.frameRate = {30, 1};
    return s;
}

bool run(const Project& p, const exporting::ExportSettings& s, QString* error = nullptr, bool cancelled = false)
{
    exporting::Exporter exporter;
    std::atomic<bool> cancel{cancelled};
    QString message;
    const bool ok = exporter.run(p, s, cancel, {}, &message);
    if (error)
        *error = message;
    else
        INFO(message.toStdString());
    CHECK(exporter.wasCancelled() == (cancelled && !ok));
    return ok;
}

} // namespace

TEST_CASE("F7: exportar un GIF animado", "[export][f7]")
{
    const Project p = twoSeconds("scenes_720p30.mp4");
    QTemporaryDir dir;
    const QString path = dir.filePath("animación.gif");
    auto s = settingsFor(exporting::ExportFormat::Gif, path);
    s.frameRate = {15, 1};
    REQUIRE(run(p, s));

    const auto info = media::probe(path.toStdString());
    REQUIRE(info);
    REQUIRE(info->video);
    CHECK_FALSE(info->audio);
    CHECK(info->video->width == 320);
    CHECK(info->video->height == 180);
    CHECK(std::abs(double(info->duration) / kUsPerSecond - 2.0) < 0.05); // también el último fotograma

    // 30 fotogramas, con los colores de la fuente (barras de color: paleta suficiente).
    media::VideoDecoder decoder;
    REQUIRE(decoder.open(path.toStdString(), media::VideoDecoderOptions{false}));
    int frames = 0;
    while (decoder.decodeNext())
        ++frames;
    CHECK(frames == 30);

    // El primer fotograma se parece al que compone el editor.
    const QString still = dir.filePath("primero.png");
    QString error;
    REQUIRE(exporting::saveFrameImage(p, 0, still, &error));
    const QImage expected = QImage(still).convertToFormat(QImage::Format_RGB888);
    const QImage got = QImage(path).convertToFormat(QImage::Format_RGB888);
    REQUIRE(got.size() == expected.size());
    double difference = 0;
    for (int y = 0; y < got.height(); ++y)
        for (int x = 0; x < got.width(); ++x) {
            const QRgb a = got.pixel(x, y), b = expected.pixel(x, y);
            difference += std::abs(qRed(a) - qRed(b)) + std::abs(qGreen(a) - qGreen(b)) + std::abs(qBlue(a) - qBlue(b));
        }
    CHECK(difference / (3.0 * got.width() * got.height()) < 6.0);
}

TEST_CASE("F7: exportar una secuencia de imágenes sin pisar nada", "[export][f7]")
{
    const Project p = twoSeconds("scenes_720p30.mp4");
    QTemporaryDir dir;
    const QString path = dir.filePath("toma.png");
    CHECK(exporting::imageSequenceFile(path, 7) == dir.filePath("toma/toma_00007.png"));
    CHECK(exporting::imageSequenceFile(dir.filePath("a.b.JPEG"), 12) == dir.filePath("a.b/a.b_00012.jpg"));

    REQUIRE(run(p, settingsFor(exporting::ExportFormat::Images, path)));
    const QStringList files = QDir(dir.filePath("toma")).entryList(QDir::Files, QDir::Name);
    REQUIRE(files.size() == 60);
    CHECK(files.first() == "toma_00001.png");
    CHECK(files.last() == "toma_00060.png");
    // Cada imagen es el fotograma que compone el editor.
    const QString still = dir.filePath("fotograma.png");
    QString error;
    REQUIRE(exporting::saveFrameImage(p, 29, still, &error));
    CHECK(QImage(dir.filePath("toma/toma_00030.png")).convertToFormat(QImage::Format_RGB888)
          == QImage(still).convertToFormat(QImage::Format_RGB888));

    // Repetir con el mismo nombre falla y deja lo que había.
    CHECK_FALSE(run(p, settingsFor(exporting::ExportFormat::Images, path), &error));
    CHECK(error.contains("toma"));
    CHECK(QDir(dir.filePath("toma")).entryList(QDir::Files).size() == 60);

    // Cancelada: no queda ni la carpeta que creó.
    const QString cancelled = dir.filePath("otra.jpg");
    CHECK_FALSE(run(p, settingsFor(exporting::ExportFormat::Images, cancelled), &error, true));
    CHECK_FALSE(QFileInfo::exists(dir.filePath("otra")));

    // En una carpeta que ya existía con otras cosas, estas se conservan.
    QDir().mkpath(dir.filePath("mezcla"));
    QFile note(dir.filePath("mezcla/nota.txt"));
    REQUIRE(note.open(QIODevice::WriteOnly));
    note.close();
    REQUIRE(run(p, settingsFor(exporting::ExportFormat::Images, dir.filePath("mezcla.jpg"))));
    CHECK(QFileInfo::exists(dir.filePath("mezcla/nota.txt")));
    CHECK(QImage(dir.filePath("mezcla/mezcla_00060.jpg")).size() == QSize(320, 180));
}

TEST_CASE("F7: exportar solo el audio", "[export][f7]")
{
    const Project p = twoSeconds("tone_44k_mono.wav");
    QTemporaryDir dir;
    struct Case {
        const char* file;
        const char* codec;
        const char* decoded;
    };
    for (const Case c : {Case{"sonido.mp3", "libmp3lame", "mp3"}, Case{"sonido.m4a", "aac", "aac"},
                         Case{"sonido.wav", "pcm_s16le", "pcm_s16le"}, Case{"sonido.flac", "flac", "flac"}}) {
        INFO(c.file);
        const QString path = dir.filePath(c.file);
        auto s = settingsFor(exporting::ExportFormat::Audio, path);
        s.audioCodec = c.codec;
        REQUIRE(run(p, s));
        const auto info = media::probe(path.toStdString());
        REQUIRE(info);
        CHECK_FALSE(info->video);
        REQUIRE(info->audio);
        CHECK(info->audio->codec == c.decoded);
        CHECK(info->audio->sampleRate == 48000);
        CHECK(info->audio->channels == 2);
        CHECK(std::abs(double(info->duration) / kUsPerSecond - 2.0) < 0.1);

        // Suena: no es un archivo de silencio.
        media::AudioDecoder decoder;
        REQUIRE(decoder.open(path.toStdString(), 48000, 2));
        media::AudioChunk chunk;
        double energy = 0;
        size_t samples = 0;
        while (decoder.read(chunk)) {
            for (float v : chunk.samples)
                energy += double(v) * v;
            samples += chunk.samples.size();
        }
        REQUIRE(samples > 2 * 40000);
        CHECK(std::sqrt(energy / double(samples)) > 0.01);
    }

    // Sin audio en la línea de tiempo no hay nada que exportar.
    Project silent = Project::createDefault();
    TitleStyle style;
    REQUIRE(edit::placeTitle(silent, silent.videoTracks[0].id, 0, 30, style) != kNoId);
    auto s = settingsFor(exporting::ExportFormat::Audio, dir.filePath("nada.mp3"));
    s.audioCodec = "libmp3lame";
    QString error;
    CHECK_FALSE(run(silent, s, &error));
    CHECK_FALSE(error.isEmpty());
    CHECK_FALSE(QFileInfo::exists(dir.filePath("nada.mp3")));

    // Cancelada: sin archivo a medias.
    CHECK_FALSE(run(p, settingsFor(exporting::ExportFormat::Audio, dir.filePath("corte.wav")), &error, true));
    CHECK_FALSE(QFileInfo::exists(dir.filePath("corte.wav")));
}

TEST_CASE("F7: la cola exporta en orden, con el proyecto de cuando se añadió cada trabajo", "[export][f7]")
{
    // El «proyecto abierto» cambia entre un trabajo y otro.
    auto current = std::make_shared<const Project>(twoSeconds("tone_44k_mono.wav"));
    ExportController controller([&current] { return current; });
    QTemporaryDir dir;
    auto settings = [&](const QString& name, const char* codec) {
        return QVariantMap{{"path", QUrl::fromLocalFile(dir.filePath(name))}, {"codec", codec}, {"width", 320}, {"height", 180},
                           {"fpsNum", 30}, {"fpsDen", 1}, {"quality", "alta"}};
    };
    auto states = [&] {
        QStringList out;
        for (const QVariant& v : controller.queue())
            out.append(v.toMap().value("state").toString());
        return out;
    };

    REQUIRE(controller.enqueue(settings("largo.wav", "wav")));
    CHECK_FALSE(controller.enqueue(settings("LARGO.wav", "wav"))); // dos trabajos no escriben el mismo archivo
    Project shorter = *current;
    REQUIRE(edit::trimClip(shorter, shorter.audioTracks[0].clips[0].id, edit::Edge::End, 30));
    current = std::make_shared<const Project>(shorter);
    REQUIRE(controller.enqueue(settings("no existe/x.wav", "wav")));
    REQUIRE(controller.enqueue(settings("corto.wav", "wav")));
    CHECK(controller.pending() == 3);
    CHECK_FALSE(controller.isRunning()); // añadir no exporta

    QSignalSpy single(&controller, &ExportController::finished);
    QSignalSpy finished(&controller, &ExportController::queueFinished);
    controller.startQueue();
    CHECK(controller.isQueueRunning());
    controller.removeJob(0); // el que está en curso no se puede quitar
    CHECK(controller.queue().size() == 3);
    REQUIRE(finished.wait(30000));
    CHECK(finished.first().at(0).toInt() == 2);
    CHECK(finished.first().at(1).toInt() == 1);
    CHECK_FALSE(finished.first().at(2).toBool());
    CHECK(single.isEmpty());
    CHECK_FALSE(controller.isRunning());
    CHECK(states() == QStringList{"done", "failed", "done"});
    CHECK_FALSE(controller.queue()[1].toMap().value("message").toString().isEmpty());
    auto seconds = [&](const QString& name) {
        const auto info = media::probe(dir.filePath(name).toStdString());
        REQUIRE(info);
        return double(info->duration) / kUsPerSecond;
    };
    CHECK(std::abs(seconds("largo.wav") - 2.0) < 0.05);
    CHECK(std::abs(seconds("corto.wav") - 1.0) < 0.05);

    controller.clearFinishedJobs();
    CHECK(controller.queue().isEmpty());

    // Cancelar detiene la cola: lo que faltaba sigue pendiente.
    REQUIRE(controller.enqueue(settings("uno.wav", "wav")));
    REQUIRE(controller.enqueue(settings("dos.wav", "wav")));
    finished.clear();
    controller.startQueue();
    controller.cancel();
    REQUIRE(finished.wait(30000));
    CHECK(finished.first().at(2).toBool());
    CHECK(states().last() == "pending");
    CHECK_FALSE(QFileInfo::exists(dir.filePath("dos.wav")));
    controller.removeJob(int(controller.queue().size()) - 1);
    CHECK(controller.pending() == states().count("pending"));
}

TEST_CASE("F7: el diálogo ofrece los formatos nuevos y los exporta", "[export][f7]")
{
    auto project = std::make_shared<const Project>(twoSeconds("tone_44k_mono.wav"));
    ExportController controller([project] { return project; });
    QStringList names, kinds;
    for (const QVariant& v : controller.videoCodecs()) {
        names.append(v.toMap().value("name").toString());
        kinds.append(v.toMap().value("kind").toString());
    }
    CHECK(kinds.first() == "video"); // lo predeterminado sigue siendo un video
    for (const char* name : {"gif", "png-seq", "jpg-seq", "mp3", "m4a", "wav", "flac"})
        CHECK(names.contains(QLatin1String(name)));

    QTemporaryDir dir;
    const QString path = dir.filePath("desde el diálogo.mp3");
    QSignalSpy finished(&controller, &ExportController::finished);
    controller.start({{"path", QUrl::fromLocalFile(path)}, {"codec", "mp3"}, {"audioKbps", 128}, {"width", 320}, {"height", 180},
                      {"fpsNum", 30}, {"fpsDen", 1}, {"quality", "alta"}});
    REQUIRE(finished.wait(30000));
    CHECK(finished.first().at(0).toBool());
    const auto info = media::probe(path.toStdString());
    REQUIRE(info);
    REQUIRE(info->audio);
    CHECK(info->audio->codec == "mp3");
}
