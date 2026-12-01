// F7: mezclador (balance, volumen general y medidores), ecualizador, compresor, sonoridad y
// atenuación de la música bajo la voz.
#include "AiController.h"
#include "ProjectController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"
#include "engine/MediaImport.h"
#include "engine/Sources.h"
#include "media/AudioEffects.h"
#include "playback/TimelinePlayer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QSignalSpy>
#include <QTest>
#include <QUrl>

#include <cmath>
#include <filesystem>
#include <numbers>

using namespace movix;
using namespace movix::core;
using Catch::Approx;

namespace {

constexpr int kRate = 48000;

std::vector<float> sine(double frequency, double amplitude, double seconds)
{
    std::vector<float> out(size_t(seconds * kRate) * 2);
    for (size_t i = 0; i < out.size() / 2; ++i)
        out[2 * i] = out[2 * i + 1] = float(amplitude * std::sin(2 * std::numbers::pi * frequency * double(i) / kRate));
    return out;
}

// Pico de la segunda mitad (ya estabilizada).
double settledPeak(const std::vector<float>& samples)
{
    double peak = 0;
    for (size_t i = samples.size() / 2; i < samples.size(); ++i)
        peak = std::max(peak, std::abs(double(samples[i])));
    return peak;
}

double processedPeak(const AudioEffectParams& params, double frequency, double amplitude)
{
    media::AudioEffects effects;
    effects.configure(kRate, 2, params);
    auto samples = sine(frequency, amplitude, 1.0);
    effects.process(samples.data(), int(samples.size() / 2));
    return settledPeak(samples);
}

std::optional<double> loudness(const std::vector<float>& samples)
{
    media::LoudnessMeter meter;
    meter.add(samples.data(), int(samples.size() / 2));
    return meter.integrated();
}

// Tres segundos de tono en la primera pista de audio.
Project toneProject(Id* clip = nullptr)
{
    Project p = Project::createDefault();
    auto item = engine::probeMediaItem(test::mediaPath("tone_44k_mono.wav"));
    REQUIRE(item);
    const Id media = edit::addMedia(p, *item);
    const Id id = edit::placeClip(p, p.audioTracks[0].id, media, 0);
    REQUIRE(id != kNoId);
    if (clip)
        *clip = id;
    return p;
}

// Mezcla [from, from + seconds) en bloques, como la reproducción.
std::vector<float> mixed(engine::AudioMixer& mixer, const Project& p, double from, double seconds, engine::MixLevels* levels = nullptr)
{
    std::vector<float> out(size_t(seconds * kRate) * 2);
    const int64_t start = int64_t(from * kRate);
    for (size_t done = 0; done < out.size() / 2;) {
        const int n = int(std::min<size_t>(1024, out.size() / 2 - done));
        mixer.mix(p, start + int64_t(done), n, out.data() + done * 2, levels);
        done += size_t(n);
    }
    return out;
}

double channelPeak(const std::vector<float>& samples, int channel)
{
    double peak = 0;
    for (size_t i = size_t(channel); i < samples.size(); i += 2)
        peak = std::max(peak, std::abs(double(samples[i])));
    return peak;
}

} // namespace

TEST_CASE("F7: la sonoridad sigue ITU-R BS.1770 e ignora los silencios", "[audio][f7]")
{
    // Un seno de 997 Hz con pico de −23 dBFS en los dos canales mide −23 LUFS.
    const auto tone = sine(997, std::pow(10.0, -23.0 / 20), 5.0);
    REQUIRE(loudness(tone));
    CHECK(*loudness(tone) == Approx(-23.0).margin(0.1));
    // Con 5 s de silencio detrás sigue midiendo lo mismo (sin umbrales saldría −26).
    auto padded = tone;
    padded.resize(tone.size() * 2, 0.0f);
    CHECK(*loudness(padded) == Approx(-23.0).margin(0.2));
    CHECK_FALSE(loudness(std::vector<float>(kRate * 2, 0.0f)));
    // Menos de un bloque: se mide lo que hay.
    CHECK(*loudness(sine(997, 0.1, 0.2)) == Approx(-20.0).margin(0.5));
    media::LoudnessMeter meter;
    meter.add(tone.data(), kRate);
    CHECK(meter.samplePeak() == Approx(std::pow(10.0, -23.0 / 20)).epsilon(0.001));
}

TEST_CASE("F7: el ecualizador actúa en su banda y el compresor sobre lo que supera el umbral", "[audio][f7]")
{
    AudioEffectParams flat;
    CHECK(processedPeak(flat, 1000, 0.25) == Approx(0.25).epsilon(0.001));

    AudioEffectParams mid;
    mid.eq[2] = 12.0; // 1 kHz
    CHECK(processedPeak(mid, 1000, 0.1) == Approx(0.1 * std::pow(10.0, 12.0 / 20)).epsilon(0.02));
    CHECK(processedPeak(mid, 60, 0.1) == Approx(0.1).epsilon(0.05));

    AudioEffectParams low;
    low.eq[0] = 12.0; // estante grave
    CHECK(processedPeak(low, 30, 0.1) > 0.1 * std::pow(10.0, 10.0 / 20));
    CHECK(processedPeak(low, 5000, 0.1) == Approx(0.1).epsilon(0.02));

    AudioEffectParams high;
    high.eq[4] = -12.0; // estante agudo
    CHECK(processedPeak(high, 18000, 0.1) < 0.1 * std::pow(10.0, -10.0 / 20));
    CHECK(processedPeak(high, 200, 0.1) == Approx(0.1).epsilon(0.02));

    AudioEffectParams compressor;
    compressor.threshold = -20.0;
    compressor.ratio = 4.0;
    const double makeup = std::pow(10.0, 20.0 * 0.75 / 40.0);
    // Plena escala: 20 dB sobre el umbral quedan en 5; más la compensación.
    CHECK(processedPeak(compressor, 1000, 1.0) == Approx(std::pow(10.0, -15.0 / 20) * makeup).epsilon(0.1));
    // Por debajo del umbral solo se aplica la compensación.
    CHECK(processedPeak(compressor, 1000, 0.05) == Approx(0.05 * makeup).epsilon(0.01));
}

TEST_CASE("F7: balance, volumen general, normalización y medidores en la mezcla", "[audio][engine][f7]")
{
    Id clip = kNoId;
    Project p = toneProject(&clip);
    const Id track = p.audioTracks[0].id;
    engine::AudioMixer mixer;
    const auto plain = mixed(mixer, p, 0.5, 0.5);
    const double level = channelPeak(plain, 0);
    REQUIRE(level > 0.05);
    CHECK(channelPeak(plain, 1) == Approx(level));

    REQUIRE(edit::setTrackPan(p, track, -1.0));
    auto out = mixed(mixer, p, 0.5, 0.5);
    CHECK(channelPeak(out, 0) == Approx(level));
    CHECK(channelPeak(out, 1) == 0.0);
    REQUIRE(edit::setTrackPan(p, track, 0.5));
    out = mixed(mixer, p, 0.5, 0.5);
    CHECK(channelPeak(out, 0) == Approx(level * 0.5));
    CHECK(channelPeak(out, 1) == Approx(level));

    REQUIRE(edit::setTrackPan(p, track, 0.0));
    REQUIRE(edit::setMasterVolume(p, 0.5));
    engine::MixLevels levels;
    out = mixed(mixer, p, 0.5, 0.5, &levels);
    CHECK(channelPeak(out, 0) == Approx(level * 0.5));
    // Los medidores: la pista antes del volumen general; la mezcla, después.
    REQUIRE(levels.tracks.size() == 1);
    CHECK(levels.tracks[0].first == track);
    CHECK(levels.tracks[0].second[0] == Approx(level).epsilon(0.02));
    CHECK(levels.master[1] == Approx(level * 0.5).epsilon(0.02));
    mixed(mixer, p, 10.0, 0.1, &levels); // más allá del final
    CHECK(levels.tracks.empty());
    CHECK(levels.master[0] == 0.0f);

    REQUIRE(edit::setMasterVolume(p, 1.0));
    AudioEffectParams fx;
    fx.gainDb = 6.0206;
    REQUIRE(edit::setAudioEffects(p, clip, fx));
    out = mixed(mixer, p, 0.5, 0.5);
    CHECK(channelPeak(out, 0) == Approx(level * 2).epsilon(0.001));
}

TEST_CASE("F7: con filtros, buscar da lo mismo que reproducir seguido", "[audio][engine][f7]")
{
    Id clip = kNoId;
    Project p = toneProject(&clip);
    AudioEffectParams fx;
    fx.eq[1] = 9.0; // 250 Hz: el tono de 440 Hz cae en su falda
    fx.threshold = -30;
    fx.ratio = 3;
    REQUIRE(edit::setAudioEffects(p, clip, fx));
    engine::AudioMixer sequential, jumping;
    const auto all = mixed(sequential, p, 0.0, 2.0);
    const auto later = mixed(jumping, p, 1.5, 0.25);
    double worst = 0;
    for (size_t i = 0; i < later.size(); ++i)
        worst = std::max(worst, std::abs(double(later[i] - all[size_t(1.5 * kRate) * 2 + i])));
    CHECK(worst < 0.01);
    CHECK(std::abs(settledPeak(all) - settledPeak(mixed(sequential, toneProject(), 0.0, 2.0))) > 0.02); // se nota

    // Cambiar los ajustes con el mismo lector se aplica enseguida; quitarlos devuelve el original.
    REQUIRE(edit::setAudioEffects(p, clip, {}));
    const auto restored = mixed(jumping, p, 1.5, 0.25);
    engine::AudioMixer fresh;
    const auto original = mixed(fresh, toneProject(), 1.5, 0.25);
    CHECK(channelPeak(restored, 0) == Approx(channelPeak(original, 0)).epsilon(0.001));
}

TEST_CASE("F7: ajustes de audio en el modelo y en el proyecto guardado", "[core][f7]")
{
    Id clip = kNoId;
    Project p = toneProject(&clip);
    const Id track = p.audioTracks[0].id;
    AudioEffectParams fx;
    fx.eq = {20, -20, 3, 0, 1};
    fx.ratio = 50;
    fx.threshold = -100;
    REQUIRE(edit::setAudioEffects(p, clip, fx));
    CHECK(p.findClip(clip)->audioFx.eq[0] == 12.0); // limitados
    CHECK(p.findClip(clip)->audioFx.eq[1] == -12.0);
    CHECK(p.findClip(clip)->audioFx.ratio == 20.0);
    CHECK(p.findClip(clip)->audioFx.threshold == -60.0);
    CHECK_FALSE(edit::setAudioEffects(p, clip, p.findClip(clip)->audioFx)); // sin cambio
    TitleStyle style;
    const Id title = edit::placeTitle(p, p.videoTracks[0].id, 0, 30, style);
    CHECK_FALSE(edit::acceptsAudioEffects(p, title));
    CHECK_FALSE(edit::setAudioEffects(p, title, fx));
    REQUIRE(edit::setTrackPan(p, track, 3.0));
    CHECK(p.findTrack(track)->pan == 1.0);
    REQUIRE(edit::setMasterVolume(p, 1.5));
    REQUIRE(edit::setDucking(p, {clip}, {{30, 60}}, 0.25, 10) == 1);

    const auto loaded = deserializeProject(serializeProject(p, "C:/p/audio.mxproj"), "C:/p/audio.mxproj");
    REQUIRE(loaded.project);
    CHECK(loaded.project->audioTracks == p.audioTracks);
    CHECK(loaded.project->masterVolume == 1.5);

    // Separar el audio de un video se lleva sus ajustes.
    Project v = Project::createDefault();
    auto item = engine::probeMediaItem(test::mediaPath("sync_720p30.mp4"));
    REQUIRE(item);
    const Id media = edit::addMedia(v, *item);
    const Id video = edit::placeClip(v, v.videoTracks[0].id, media, 0, 0, 90);
    fx = {};
    fx.eq[2] = 3;
    REQUIRE(edit::setAudioEffects(v, video, fx));
    const Id audio = edit::detachAudio(v, video);
    REQUIRE(audio != kNoId);
    CHECK(v.findClip(audio)->audioFx == fx);
    CHECK_FALSE(edit::acceptsAudioEffects(v, video)); // su audio ya no está en él
}

TEST_CASE("F7: la atenuación baja la música donde hay voz, con rampas", "[core][f7]")
{
    Id clip = kNoId;
    Project p = toneProject(&clip); // 90 fotogramas
    // Dos tramos separados por una pausa corta (se unen) y otro al final.
    REQUIRE(edit::setDucking(p, {clip}, {{30, 36}, {40, 45}, {80, 200}}, 0.2, 5) == 1);
    const Animated& d = p.findClip(clip)->ducking;
    CHECK(d.at(0) == 1.0);
    CHECK(d.at(24) == 1.0);
    CHECK(d.at(25) == 1.0);
    CHECK(d.at(30) == Approx(0.2));
    CHECK(d.at(38) == Approx(0.2)); // en la pausa corta no sube
    CHECK(d.at(45) == Approx(0.2));
    CHECK(d.at(50) == Approx(1.0));
    CHECK(d.at(70) == 1.0);
    CHECK(d.at(89) == Approx(0.2));
    CHECK(d.at(77) == Approx(1.0 - 0.8 * 0.4));
    CHECK(p.findClip(clip)->volume == Animated(1.0)); // el volumen no se toca

    // La ganancia que suena lo refleja.
    const auto segments = audioSegmentsIn(p, p.settings.frameToTime(40), p.settings.frameToTime(41));
    REQUIRE(segments.size() == 1);
    CHECK(segments[0].gainStart == Approx(0.2f));

    // Al dividir, cada parte conserva su atenuación.
    const Id right = edit::splitClip(p, clip, 42);
    REQUIRE(right != kNoId);
    CHECK(p.findClip(right)->ducking.at(0) == Approx(0.2));
    CHECK(p.findClip(right)->ducking.at(28) == 1.0);

    // Voz que empieza antes del clip: ya arranca atenuado. Sin voz encima, no queda nada.
    REQUIRE(edit::setDucking(p, {right}, {{0, 44}}, 0.5, 5) == 1);
    CHECK(p.findClip(right)->ducking.at(0) == Approx(0.5));
    CHECK(edit::setDucking(p, {right}, {{500, 600}}, 0.5, 5) == 0);
    CHECK(p.findClip(right)->ducking == Animated(1.0));
    CHECK(edit::clearDucking(p, {clip}));
    CHECK_FALSE(edit::clearDucking(p, {clip}));
}

TEST_CASE("F7: normalizar la sonoridad desde la aplicación y medidores al reproducir", "[audio][app][f7]")
{
    ProjectController project;
    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("tone_44k_mono.wav")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && !project.project().media.empty(); }, 10000));
    REQUIRE(project.appendToTimeline(qint64(project.project().media[0].id)));
    const Id clip = project.project().audioTracks[0].clips[0].id;
    QSignalSpy errors(&project, &ProjectController::errorOccurred);

    for (double target : {-23.0, -14.0}) {
        INFO(target);
        project.normalizeLoudness(qint64(clip), target);
        CHECK(project.isNormalizing());
        REQUIRE(QTest::qWaitFor([&] { return !project.isNormalizing(); }, 30000));
        REQUIRE(errors.isEmpty());
        engine::AudioMixer mixer;
        const auto out = mixed(mixer, project.project(), 0.0, 3.0);
        REQUIRE(loudness(out));
        CHECK(*loudness(out) == Approx(target).margin(0.3));
    }
    // Un objetivo imposible se limita para que el pico no pase de −1 dBFS.
    project.normalizeLoudness(qint64(clip), 20.0);
    REQUIRE(QTest::qWaitFor([&] { return !project.isNormalizing(); }, 30000));
    engine::AudioMixer mixer;
    CHECK(channelPeak(mixed(mixer, project.project(), 0.0, 3.0), 0) == Approx(std::pow(10.0, -1.0 / 20)).epsilon(0.01));

    // El mezclador ofrece las pistas que suenan; los picos se ven mientras reproduce.
    REQUIRE(project.mixerTracks().size() >= 1);
    playback::TimelinePlayer::Options options;
    options.nullAudio = true;
    playback::TimelinePlayer player(options);
    player.setProject(std::make_shared<const Project>(project.project()));
    CHECK(player.audioLevels().master[0] == 0.0f);
    player.play();
    CHECK(QTest::qWaitFor([&] { return player.audioLevels().master[0] > 0.1f; }, 3000));
    player.pause();
    CHECK(player.audioLevels().master[0] == 0.0f);
}

TEST_CASE("F7: atenuar la música bajo la voz con la detección real", "[ai][app][f7]")
{
    const std::filesystem::path models(MOVIX_TEST_MODELS_DIR);
    if (!std::filesystem::exists(models / "ggml-silero-v6.2.0.bin"))
        SKIP("Falta el modelo de detección de voz");
    qputenv("MOVIX_MODELS_DIR", MOVIX_TEST_MODELS_DIR);
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    QSignalSpy errors(&ai, &AiController::errorOccurred);
    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("speech_noisy.wav"))),
                         QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("mc_long_ref.flac")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && project.project().media.size() == 2; }, 20000));
    const Id voice = project.project().media[0].id, music = project.project().media[1].id;
    REQUIRE(project.appendToTimeline(qint64(voice)));
    const FramePos length = project.project().duration();
    // La «música» (ruido), en otra pista y a lo largo de toda la voz.
    REQUIRE(project.applyEdit(QStringLiteral("música"), [&](Project& p) {
        const Id track = edit::addTrack(p, TrackKind::Audio);
        return edit::placeClip(p, track, music, 0, 0, length) != kNoId;
    }));
    const Id musicClip = project.project().audioTracks.back().clips[0].id;

    project.clearSelection();
    ai.duckMusic(12, 0.4);
    CHECK_FALSE(errors.isEmpty()); // sin selección se avisa
    CHECK_FALSE(ai.busy());
    errors.clear();
    project.select(qint64(musicClip), false);
    ai.duckMusic(12, 0.4);
    REQUIRE(ai.busy());
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 120000));
    INFO((errors.isEmpty() ? QString() : errors.last().at(0).toString()).toStdString());
    REQUIRE(errors.isEmpty());

    const Clip* c = project.project().findClip(musicClip);
    REQUIRE(c->ducking.isAnimated());
    int ducked = 0, full = 0;
    for (FramePos f = 0; f < length; ++f) {
        ducked += c->ducking.at(f) < 0.26 ? 1 : 0;
        full += c->ducking.at(f) > 0.999 ? 1 : 0;
        CHECK(c->ducking.at(f) >= std::pow(10.0, -12.0 / 20) - 1e-9);
    }
    INFO(ducked << " atenuados y " << full << " intactos de " << length);
    CHECK(ducked > length / 5); // hay voz
    CHECK(full > length / 10);  // y pausas largas en las que la música vuelve
    CHECK(project.project().findClip(project.project().audioTracks[0].clips[0].id)->ducking == Animated(1.0));
    CHECK(project.clipInfo(qint64(musicClip)).value("ducked").toBool());
    project.undo();
    CHECK_FALSE(project.project().findClip(musicClip)->ducking.isAnimated());
}

TEST_CASE("Mejorar la voz: un gesto con ruido, ecualizador, compresor y sonoridad", "[audio][app][voz]")
{
    ProjectController project;
    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("speech_noisy.wav")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && !project.project().media.empty(); }, 40000));
    REQUIRE(project.appendToTimeline(qint64(project.project().media[0].id)));
    const Id clip = project.project().audioTracks[0].clips[0].id;
    QSignalSpy errors(&project, &ProjectController::errorOccurred);

    project.enhanceVoice(qint64(clip));
    REQUIRE(QTest::qWaitFor([&] { return !project.isNormalizing(); }, 60000));
    REQUIRE(errors.isEmpty());
    const Clip* c = project.project().findClip(clip);
    CHECK(c->denoise >= 0.5);
    CHECK(c->audioFx.ratio == Approx(3.0));
    CHECK(c->audioFx.eq[0] < 0.0);
    CHECK(c->audioFx.eq[3] > 0.0);
    engine::AudioMixer mixer;
    const double seconds = double(project.project().media[0].duration) / 1e6;
    const auto out = mixed(mixer, project.project(), 0.0, seconds);
    REQUIRE(loudness(out));
    // Si los picos no dejan subir más, la ganancia se limita (y se avisa): queda entre −21 y −15.
    CHECK(*loudness(out) > -21.0);
    CHECK(*loudness(out) < -15.0);
    CHECK(c->audioFx.gainDb != 0.0);

    // Dos pasos de deshacer: la sonoridad y el resto.
    project.undo();
    CHECK(project.project().findClip(clip)->audioFx.gainDb == 0.0);
    CHECK(project.project().findClip(clip)->audioFx.ratio == Approx(3.0));
    project.undo();
    CHECK(project.project().findClip(clip)->audioFx == AudioEffectParams{});
    CHECK(project.project().findClip(clip)->denoise == 0.0);
}
