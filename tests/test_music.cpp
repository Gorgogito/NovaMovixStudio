// Crear música con ACE Music v1 Flash y efectos de sonido con MOSS-SoundEffect v2. Los casos completos usan
// los modelos reales (6 y 4 GB, no se descargan solos).
#include "AiController.h"
#include "AudioPreview.h"
#include "ProjectController.h"
#include "ai/ChildProcess.h"
#include "ai/ModelCatalog.h"
#include "ai/MusicEngine.h"
#include "ai/SoundEngine.h"
#include "ai/Speech.h"
#include "ai/Tts.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace movix;
namespace fs = std::filesystem;

namespace {

// Carpeta de modelos para una prueba; al terminar vuelve la de siempre.
struct ModelsDir {
    explicit ModelsDir(const QString& path) { qputenv("MOVIX_MODELS_DIR", path.toUtf8()); }
    ~ModelsDir() { qputenv("MOVIX_MODELS_DIR", MOVIX_TEST_MODELS_DIR); }
};

} // namespace

// Crear empieza por leer modelos de 4 a 6 GB: con un disco mecánico ocupado ha pasado de 3 minutos.
constexpr int kLoadWait = 600000;

TEST_CASE("Música: el avance sale de lo que cuenta el programa y nunca retrocede", "[music]")
{
    ai::MusicProgress p(60, 2);
    double last = 0;
    for (const char* line : {"[Store] Created (policy=STRICT)", "[LM] Plan step 0", "[LM] Music step 0", "[LM] Music step 700", "[LM] Music step 1400",
                             "[LM] Music step 9000", "[Render] Conditions: prompt 165 tokens", "[Render] Song: 1479 frames whole",
                             "[Render] Song: 1480 frames whole", "[Render] Audio: frames 0 to 1479", "otra cosa", "[Render] Audio: frames 0 to 1480"}) {
        INFO(line);
        const double v = p.read(line);
        CHECK(v >= last);
        CHECK(v < 1.0);
        last = v;
    }
    CHECK(last == Catch::Approx(0.99));
    CHECK(ai::MusicProgress(60, 1).read("[LM] Music step 750") == Catch::Approx(0.1 + 0.45 * 0.5));
}

TEST_CASE("Música: catálogo y fallos del programa", "[music]")
{
    const ai::ModelInfo* model = ai::findModel(ai::musicModel());
    REQUIRE(model);
    CHECK(model->files.size() == 3);
    CHECK(model->downloadable());

    QTemporaryDir empty, out;
    const ModelsDir guard(empty.path()); // sin modelos: el programa termina con error
    ai::MusicEngine engine;
    QSignalSpy failed(&engine, &ai::MusicEngine::failed), finished(&engine, &ai::MusicEngine::finished);
    engine.generate({.description = "piano", .seconds = 10}, out.path());
    CHECK(engine.busy());
    REQUIRE(QTest::qWaitFor([&] { return !engine.busy(); }, 30000));
    CHECK(failed.size() == 1);
    CHECK(finished.isEmpty());
    CHECK(QDir(out.path()).isEmpty());

    // Cancelar no avisa y deja el motor libre.
    engine.generate({.description = "piano", .seconds = 10}, out.path());
    engine.cancel();
    CHECK_FALSE(engine.busy());
    QTest::qWait(100);
    CHECK(failed.size() == 1);
}

TEST_CASE("Música: escuchar una propuesta", "[app][music]")
{
    QTemporaryDir dir;
    std::vector<float> tone(48000 * 2);
    for (size_t i = 0; i < tone.size(); ++i)
        tone[i] = 0.2f * float(std::sin(double(i) * 0.05));
    const QString path = dir.filePath(QString::fromUtf8("canción.wav"));
    std::string error;
    REQUIRE(ai::writeWav(path.toStdString(), tone, 48000, 1, &error));

    AudioPreview preview;
    preview.setProperty("silent", true);
    QSignalSpy errors(&preview, &AudioPreview::errorOccurred);
    preview.play(QUrl::fromLocalFile(dir.filePath("no-existe.wav")));
    CHECK(errors.size() == 1);
    CHECK(preview.source().isEmpty());

    preview.play(QUrl::fromLocalFile(path));
    CHECK_FALSE(preview.source().isEmpty());
    CHECK(QTest::qWaitFor([&] { return preview.position() > 0.05; }, 3000));
    preview.seek(0.8);
    CHECK(preview.position() == Catch::Approx(0.8).margin(0.05));
    CHECK(QTest::qWaitFor([&] { return preview.source().isEmpty(); }, 5000)); // al acabar se para sola
    CHECK(preview.position() == 0.0);
    CHECK(QFile::remove(path)); // y suelta el archivo
}

TEST_CASE("Aplicación: crear música, elegirla y añadirla", "[ai][app][music]")
{
    const fs::path real = fs::path(MOVIX_TEST_MODELS_DIR) / "ace-music-v1-flash";
    if (!fs::exists(real / "dit.gguf"))
        SKIP("Falta el modelo de música en " << MOVIX_TEST_MODELS_DIR);
    // Los modelos, por una ruta con acentos (enlaces, sin copiarlos).
    QTemporaryDir models(QString::fromUtf8(MOVIX_TEST_MODELS_DIR "/música ñ XXXXXX"));
    REQUIRE(models.isValid());
    for (const char* name : {"ace-music-v1-flash", "opus-mt-es-en"}) {
        const fs::path to = fs::path(models.path().toStdU16String()) / name;
        fs::create_directories(to);
        for (const auto& f : fs::directory_iterator(fs::path(MOVIX_TEST_MODELS_DIR) / name))
            fs::create_hard_link(f.path(), to / f.path().filename());
    }
    const ModelsDir guard(models.path());

    QTemporaryDir dir;
    ProjectController project;
    project.newProject();
    REQUIRE(project.saveAs(QUrl::fromLocalFile(dir.filePath("viaje.mxproj"))));
    AiController ai;
    ai.setProject(&project);
    QSignalSpy errors(&ai, &AiController::errorOccurred), created(&ai, &AiController::musicCreated);

    ai.createMusic({{"details", "  "}});
    CHECK(errors.size() == 1);
    CHECK_FALSE(ai.busy());

    // Cancelar a medias.
    ai.createMusic({{"style", "calm piano"}, {"seconds", 10}});
    CHECK(QTest::qWaitFor([&] { return ai.progress() > 0.01; }, kLoadWait));
    ai.cancel();
    CHECK_FALSE(ai.busy());

    ai.createMusic({{"style", "calm piano"}, {"details", QString::fromUtf8("más lenta y con flauta")}, {"seconds", 10}, {"count", 2}});
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, kLoadWait));
    INFO(errors.last().at(0).toString().toStdString());
    REQUIRE(created.size() == 1);
    REQUIRE(ai.generatedMusic().size() == 2);
    for (const QVariant& t : ai.generatedMusic())
        CHECK(t.toMap()["seconds"].toDouble() == Catch::Approx(10).margin(1.5));
    CHECK(project.project().media.empty()); // nada pasa al proyecto sin elegirlo

    CHECK(ai.addGeneratedMusic(1));
    CHECK_FALSE(ai.addGeneratedMusic(1)); // ya está
    CHECK_FALSE(ai.addGeneratedMusic(7));
    REQUIRE(project.project().media.size() == 1);
    CHECK(project.project().media[0].hasAudio);
    CHECK(QDir(dir.filePath("viaje - IA")).entryList({"musica-*.wav"}).size() == 1);
    CHECK(ai.generatedMusic()[1].toMap()["added"].toBool());
    CHECK(errors.size() == 1);
}

TEST_CASE("Sonidos: retoque de lo que crea el modelo", "[music]")
{
    const auto energy = [](const std::vector<float>& v) {
        double sum = 0;
        for (size_t i = v.size() / 4; i < v.size() * 3 / 4; ++i)
            sum += double(v[i]) * v[i];
        return std::sqrt(sum / double(v.size() / 2));
    };
    const auto wave = [](double hz, float level) {
        std::vector<float> v(48000);
        for (size_t i = 0; i < v.size(); ++i)
            v[i] = level * float(std::sin(2 * 3.14159265358979 * hz * double(i) / 48000));
        return v;
    };
    // Un tono pasado de volumen baja a -3 dB, con los bordes suaves.
    std::vector<float> loud = wave(440, 3.0f);
    REQUIRE(ai::polishSound(loud, 48000));
    CHECK(*std::max_element(loud.begin(), loud.end()) == Catch::Approx(0.708).margin(0.002));
    CHECK(std::abs(loud.front()) < 1e-3f);
    CHECK(std::abs(loud.back()) < 1e-3f);
    // Los graves que no se oyen desaparecen y ya no deciden el volumen.
    std::vector<float> rumble = wave(8, 0.9f);
    const std::vector<float> tone = wave(1000, 0.1f);
    for (size_t i = 0; i < rumble.size(); ++i)
        rumble[i] += tone[i];
    REQUIRE(ai::polishSound(rumble, 48000));
    CHECK(energy(rumble) > 0.2); // con los graves se quedaría en 0,05
    // Lo muy flojo no se sube más de 18 dB, y lo que no es sonido se rechaza.
    std::vector<float> faint = wave(1000, 0.01f);
    REQUIRE(ai::polishSound(faint, 48000));
    CHECK(*std::max_element(faint.begin(), faint.end()) == Catch::Approx(0.08).margin(0.002));
    std::vector<float> silence(48000, 0.0f), broken(48000, std::numeric_limits<float>::quiet_NaN()), none;
    CHECK_FALSE(ai::polishSound(silence, 48000));
    CHECK_FALSE(ai::polishSound(broken, 48000));
    CHECK_FALSE(ai::polishSound(none, 48000));
}

TEST_CASE("Sonidos: catálogo y fallos del programa", "[music]")
{
    const ai::ModelInfo* model = ai::findModel(ai::soundModel());
    REQUIRE(model);
    CHECK(model->downloadable());
    QTemporaryDir empty, out;
    const ModelsDir guard(empty.path());
    ai::SoundEngine engine;
    QSignalSpy failed(&engine, &ai::SoundEngine::failed), finished(&engine, &ai::SoundEngine::finished);
    engine.generate({.description = "door", .seconds = 2}, out.path());
    CHECK(engine.busy());
    REQUIRE(QTest::qWaitFor([&] { return !engine.busy(); }, 30000));
    REQUIRE(failed.size() == 1);
    CHECK(failed[0][0].toString().contains("otra descripción")); // el programa arrancó
    CHECK(finished.isEmpty());
    CHECK(QDir(out.path()).isEmpty());
}

TEST_CASE("Aplicación: crear efectos de sonido y añadirlos", "[ai][app][music]")
{
    const fs::path real = fs::path(MOVIX_TEST_MODELS_DIR) / "moss-soundeffect-v2" / "sound.gguf";
    if (!fs::exists(real))
        SKIP("Falta el modelo de efectos de sonido en " << MOVIX_TEST_MODELS_DIR);
    QTemporaryDir models(QString::fromUtf8(MOVIX_TEST_MODELS_DIR "/sonido ñ XXXXXX")); // ruta con acentos
    for (const char* name : {"moss-soundeffect-v2", "opus-mt-es-en"}) {
        const fs::path to = fs::path(models.path().toStdU16String()) / name;
        fs::create_directories(to);
        for (const auto& f : fs::directory_iterator(fs::path(MOVIX_TEST_MODELS_DIR) / name))
            fs::create_hard_link(f.path(), to / f.path().filename());
    }
    const ModelsDir guard(models.path());
    QTemporaryDir dir;
    ProjectController project;
    project.newProject();
    REQUIRE(project.saveAs(QUrl::fromLocalFile(dir.filePath("corto.mxproj"))));
    AiController ai;
    ai.setProject(&project);
    QSignalSpy errors(&ai, &AiController::errorOccurred), created(&ai, &AiController::soundsCreated);

    ai.createSounds({{"text", "  "}});
    CHECK(errors.size() == 1);
    CHECK_FALSE(ai.busy());

    // Pocos pasos: aquí importa el recorrido, no la calidad.
    ai.createSounds({{"text", QString::fromUtf8("Un perro grande ladra tres veces")}, {"seconds", 2}, {"count", 2}, {"steps", 10}});
    CHECK(QTest::qWaitFor([&] { return ai.progress() > 0.1; }, kLoadWait));
    CHECK(ai.progress() < 0.6); // cuenta los pasos de las dos propuestas
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 240000));
    INFO(errors.last().at(0).toString().toStdString());
    REQUIRE(created.size() == 1);
    CHECK(ai.soundPrompt().contains("dog"));
    REQUIRE(ai.generatedSounds().size() == 2);
    for (const QVariant& s : ai.generatedSounds())
        CHECK(s.toMap()["seconds"].toDouble() == Catch::Approx(2).margin(0.05));

    // Ni ruido (lo que da el modelo con la extensión de NVIDIA que se desactiva) ni silencio.
    std::vector<float> pcm;
    std::string error;
    REQUIRE(ai::loadSpeechAudio(ai.generatedSounds()[0].toMap()["url"].toUrl().toLocalFile().toStdString(), pcm, &error));
    double sum = 0;
    for (const float v : pcm)
        sum += double(v) * v;
    const double rms = std::sqrt(sum / double(pcm.size()));
    CHECK(rms > 0.005);
    CHECK(rms < 0.35);

    CHECK(ai.addGeneratedSound(0));
    CHECK_FALSE(ai.addGeneratedSound(0));
    REQUIRE(project.project().media.size() == 1);
    CHECK(QDir(dir.filePath("corto - IA")).entryList({"sonido-*.wav"}).size() == 1);
    CHECK(errors.size() == 1);

    // Cancelar deja las propuestas anteriores.
    ai.createSounds({{"text", "thunder"}, {"english", true}, {"seconds", 2}});
    CHECK(QTest::qWaitFor([&] { return ai.progress() > 0.05; }, kLoadWait));
    ai.cancel();
    CHECK_FALSE(ai.busy());
    CHECK(ai.generatedSounds().size() == 2);
}

#ifdef _WIN32
// La lanza la prueba siguiente: abre un programa que dura, dice cuál es y espera a que la maten.
TEST_CASE("Programas auxiliares: ayudante de la prueba de cierre", "[.hijo]")
{
    QProcess child;
    child.start("ping", {"-n", "60", "127.0.0.1"});
    REQUIRE(child.waitForStarted());
    REQUIRE(ai::endWithApplication(child.processId()));
    std::printf("hijo=%lld\n", child.processId());
    std::fflush(stdout);
    QThread::sleep(60);
}

TEST_CASE("Programas auxiliares: no sobreviven a la aplicación aunque la maten", "[music]")
{
    QProcess parent;
    parent.start(QCoreApplication::applicationFilePath(), {"[.hijo]"});
    REQUIRE(parent.waitForStarted());
    QByteArray out;
    QRegularExpressionMatch match;
    REQUIRE(QTest::qWaitFor([&] {
        out += parent.readAllStandardOutput();
        match = QRegularExpression("hijo=(\\d+)").match(QString::fromUtf8(out));
        return match.hasMatch();
    }, 30000));
    const HANDLE child = OpenProcess(SYNCHRONIZE, FALSE, DWORD(match.captured(1).toULong()));
    REQUIRE(child);
    CHECK(WaitForSingleObject(child, 0) == WAIT_TIMEOUT); // está en marcha
    parent.kill();                                        // sin avisar, como un fallo
    CHECK(parent.waitForFinished(10000));
    CHECK(WaitForSingleObject(child, 10000) == WAIT_OBJECT_0);
    CloseHandle(child);
}
#endif
