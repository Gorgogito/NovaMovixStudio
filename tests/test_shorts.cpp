// Clips cortos automáticos: elegir los mejores tramos y sacarlos a la línea de tiempo.
#include "AiController.h"
#include "ProjectController.h"
#include "TestMedia.h"
#include "ai/Highlights.h"
#include "core/Edits.h"

#include <catch2/catch_test_macros.hpp>

#include <QSignalSpy>
#include <QTest>
#include <QUrl>

#include <cmath>
#include <numbers>

using namespace movix;
using namespace movix::core;

namespace {

constexpr int kRate = 16000;

// Un audio de `seconds` casi en silencio con «habla» (un tono cortado a 3 Hz, como sílabas) en
// los tramos dados, cada uno con su volumen.
std::vector<float> speechLike(double seconds, std::initializer_list<std::tuple<double, double, float>> bursts)
{
    std::vector<float> pcm(size_t(seconds * kRate));
    unsigned seed = 3;
    for (size_t i = 0; i < pcm.size(); ++i) {
        seed = seed * 1664525u + 1013904223u;
        pcm[i] = (float(seed >> 8) / float(1u << 24) - 0.5f) * 0.001f; // −60 dB de ruido
    }
    for (const auto& [from, to, volume] : bursts)
        for (size_t i = size_t(from * kRate); i < size_t(to * kRate) && i < pcm.size(); ++i) {
            const double t = double(i) / kRate;
            const double syllable = std::fmod(t * 3.0, 1.0) < 0.6 ? 1.0 : 0.0;
            pcm[i] += float(volume * syllable * std::sin(2 * std::numbers::pi * 220.0 * t));
        }
    return pcm;
}

} // namespace

TEST_CASE("Clips cortos: elige lo que más suena y corta en las pausas", "[ai][cortos]")
{
    // Tres tramos de habla separados por pausas: el segundo es el más largo y fuerte.
    const auto pcm = speechLike(150.0, {{10, 22, 0.15f}, {40, 70, 0.5f}, {100, 112, 0.15f}});
    ai::HighlightOptions options;
    options.target = 20'000'000;
    options.count = 3;
    const auto found = ai::findHighlights(pcm, kRate, 0, {}, options);
    REQUIRE(!found.empty());
    CHECK(found.size() <= 3);
    const auto& best = found[0];
    CHECK(best.from >= 38'000'000);
    CHECK(best.to <= 72'000'000);
    CHECK(best.to - best.from >= 12'000'000);
    CHECK(best.to - best.from <= 28'000'000);
    for (size_t i = 1; i < found.size(); ++i) {
        CHECK(found[i].score <= found[i - 1].score);
        // No se pisan.
        for (size_t j = 0; j < i; ++j)
            CHECK((found[i].from >= found[j].to || found[j].from >= found[i].to));
    }
    // Los tramos que acaban en una pausa lo hacen en silencio, no a mitad de una sílaba larga: el
    // primero y el tercer tramo de habla caben enteros en un corto.
    bool wholeFirst = false;
    for (const auto& h : found)
        wholeFirst = wholeFirst || (h.from >= 0 && h.to <= 40'000'000 && h.to - h.from >= 12'000'000);
    CHECK(wholeFirst);
}

TEST_CASE("Clips cortos: tiempos del medio, transcripción y límites", "[ai][cortos]")
{
    const auto pcm = speechLike(60.0, {{5, 40, 0.4f}});
    ai::HighlightOptions options;
    options.target = 15'000'000;
    options.count = 2;
    // El audio empieza en el instante 100 s del medio.
    std::vector<TranscriptWord> words;
    for (int i = 0; i < 40; ++i)
        words.push_back({100'000'000 + 5'000'000 + i * 800'000, 100'000'000 + 5'000'000 + i * 800'000 + 600'000,
                         (i % 8 == 7) ? "palabra." : "palabra", 1.0f});
    const auto found = ai::findHighlights(pcm, kRate, 100'000'000, words, options);
    REQUIRE(!found.empty());
    CHECK(found[0].from >= 100'000'000);
    CHECK(found[0].to <= 160'000'000);
    CHECK(found[0].text.starts_with("palabra"));
    CHECK(found.size() <= 2);

    // Demasiado corto o sin nada que elegir.
    CHECK(ai::findHighlights(std::vector<float>(kRate / 2), kRate, 0, {}, options).empty());
    options.count = 0;
    CHECK(ai::findHighlights(pcm, kRate, 0, {}, options).empty());
}

TEST_CASE("Clips cortos: sin pausas se corta cada pocos segundos", "[ai][cortos]")
{
    const auto pcm = speechLike(90.0, {{0, 90, 0.4f}}); // habla seguida
    ai::HighlightOptions options;
    options.target = 20'000'000;
    options.count = 2;
    const auto found = ai::findHighlights(pcm, kRate, 0, {}, options);
    REQUIRE(found.size() == 2);
    for (const auto& h : found) {
        CHECK(h.to - h.from >= 12'000'000);
        CHECK(h.to - h.from <= 28'000'000);
    }
}

TEST_CASE("Clips cortos: copias recortadas después del final", "[core][cortos]")
{
    auto p = Project::createDefault();
    MediaItem media;
    media.name = "largo.mp4";
    media.path = "C:/v/largo.mp4";
    media.hasVideo = media.hasAudio = true;
    media.width = 1920;
    media.height = 1080;
    media.frameRate = 30.0;
    media.duration = 300'000'000; // 5 min a 30 fps
    const Id mediaId = edit::addMedia(p, media);
    const FramePos length = 900; // 30 s
    const Id video = edit::placeClip(p, p.videoTracks[0].id, mediaId, 0, 1'000'000, length);
    const Id audio = edit::placeClip(p, p.audioTracks[0].id, mediaId, 0, 1'000'000, length);
    REQUIRE(video != kNoId);
    REQUIRE(audio != kNoId);
    const Project before = p;

    const int made = edit::extractShorts(p, video, {{100, 400}, {500, 650}, {-50, 5}, {880, 2000}, {300, 300}}, 30);
    CHECK(made == 4); // el vacío no cuenta; el que sale por la izquierda se recorta a [0, 5)
    std::string why;
    CHECK(p.validate(&why));
    // El original sigue igual.
    CHECK(p.videoTracks[0].clips[0] == before.videoTracks[0].clips[0]);
    CHECK(p.audioTracks[0].clips[0] == before.audioTracks[0].clips[0]);
    // Las copias, una tras otra, en video y en audio, con sus marcadores.
    REQUIRE(p.videoTracks[0].clips.size() == 5);
    REQUIRE(p.audioTracks[0].clips.size() == 5);
    CHECK(p.markers.size() == 4);
    FramePos cursor = length + 30;
    const FramePos lengths[] = {300, 150, 5, 20};
    const FramePos sourceStarts[] = {100, 500, 0, 880}; // fotogramas dentro del clip
    for (size_t i = 0; i < 4; ++i) {
        const Clip& v = p.videoTracks[0].clips[i + 1];
        const Clip& a = p.audioTracks[0].clips[i + 1];
        INFO(i);
        CHECK(v.start == cursor);
        CHECK(a.start == cursor);
        CHECK(v.duration == lengths[i]);
        CHECK(a.duration == lengths[i]);
        // Muestra el mismo tramo del medio que el original en ese punto.
        CHECK(v.sourceIn == 1'000'000 + p.settings.frameToTime(sourceStarts[i]));
        CHECK(a.sourceIn == v.sourceIn);
        CHECK(p.markers[i].frame == cursor);
        CHECK(p.markers[i].label == "Corto " + std::to_string(i + 1));
        cursor += lengths[i] + 30;
    }
    CHECK(edit::extractShorts(p, 9999, {{0, 10}}, 0) == 0);
    CHECK(edit::extractShorts(p, video, {}, 0) == 0);
}

TEST_CASE("Clips cortos: desde la aplicación", "[app][cortos]")
{
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    QSignalSpy errors(&ai, &AiController::errorOccurred);
    QSignalSpy notices(&ai, &AiController::notice);
    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("speech_noisy.wav")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && !project.project().media.empty(); }, 40000));
    REQUIRE(project.appendToTimeline(qint64(project.project().media[0].id)));
    const Id clip = project.project().audioTracks[0].clips[0].id;
    const FramePos end = project.project().duration();

    // Sin selección, avisa.
    project.select(0, false);
    ai.findShorts(5, 2);
    CHECK(errors.size() == 1);
    errors.clear();

    project.select(qint64(clip), false);
    ai.findShorts(5, 2);
    CHECK(ai.findingShorts());
    REQUIRE(QTest::qWaitFor([&] { return !ai.findingShorts(); }, 60000));
    REQUIRE(errors.isEmpty());
    const auto shorts = ai.shorts();
    REQUIRE(!shorts.isEmpty());
    CHECK(shorts.size() <= 2);
    const auto first = shorts[0].toMap();
    CHECK(first["startFrame"].toLongLong() >= 0);
    CHECK(first["endFrame"].toLongLong() <= end);
    CHECK(first["seconds"].toDouble() >= 3.0);

    CHECK(ai.createShorts({}) == 0);
    CHECK(ai.createShorts({0}) == 1);
    CHECK(project.project().audioTracks[0].clips.size() == 2);
    CHECK(project.project().audioTracks[0].clips[1].start > end);
    CHECK(project.project().markers.size() == 1);
    // Un solo paso de deshacer.
    project.undo();
    CHECK(project.project().audioTracks[0].clips.size() == 1);
    CHECK(project.project().markers.empty());
}
