// Crear música con ACE Music v1 Flash. El caso completo usa el modelo real (6 GB, no se descarga solo).
#include "AiController.h"
#include "AudioPreview.h"
#include "ProjectController.h"
#include "ai/ModelCatalog.h"
#include "ai/MusicEngine.h"
#include "ai/Tts.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>
#include <filesystem>
#include <vector>

using namespace movix;
namespace fs = std::filesystem;

namespace {

// Carpeta de modelos para una prueba; al terminar vuelve la de siempre.
struct ModelsDir {
    explicit ModelsDir(const QString& path) { qputenv("MOVIX_MODELS_DIR", path.toUtf8()); }
    ~ModelsDir() { qputenv("MOVIX_MODELS_DIR", MOVIX_TEST_MODELS_DIR); }
};

} // namespace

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
    CHECK(QTest::qWaitFor([&] { return ai.progress() > 0.01; }, 60000));
    ai.cancel();
    CHECK_FALSE(ai.busy());

    ai.createMusic({{"style", "calm piano"}, {"details", QString::fromUtf8("más lenta y con flauta")}, {"seconds", 10}, {"count", 2}});
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 180000));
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
