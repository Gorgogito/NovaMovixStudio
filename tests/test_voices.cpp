// Voces: preparar el texto, Piper y voz imitada (Chatterbox) comprobada con Whisper.
#include "AiController.h"
#include "ProjectController.h"
#include "ai/ModelCatalog.h"
#include "ai/ModelDownloader.h"
#include "ai/Speech.h"
#include "ai/SpeechText.h"
#include "ai/Tts.h"
#include "ai/VoiceClone.h"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <filesystem>

using namespace movix;

namespace {

std::filesystem::path models()
{
    return std::filesystem::path(MOVIX_TEST_MODELS_DIR);
}

std::string espeakParent()
{
    return std::filesystem::path(MOVIX_AI_WORKER).parent_path().string();
}

bool haveClone()
{
    return std::filesystem::exists(models() / "chatterbox-latam/t3.gguf") && std::filesystem::exists(models() / "chatterbox-latam/s3gen.gguf")
        && std::filesystem::exists(models() / "ggml-base.bin") && std::filesystem::exists(models() / "kokoro-82m/ef_dora.bin");
}

QString hear(const std::string& wav)
{
    std::vector<float> pcm;
    core::Transcript t;
    std::string error;
    ai::TranscribeOptions o;
    o.language = "es";
    REQUIRE(ai::loadSpeechAudio(wav, pcm, &error));
    REQUIRE(ai::transcribe((models() / "ggml-base.bin").string(), pcm, o, t, &error));
    QString text;
    for (const auto& w : t.words)
        text += QString::fromStdString(w.text) + QLatin1Char(' ');
    return text;
}

// Una muestra de voz sintética (Kokoro): no hace falta la voz de nadie.
std::string sample(const QTemporaryDir& dir)
{
    std::vector<float> audio;
    std::string error;
    REQUIRE(ai::synthesize((models() / "kokoro-82m").string(), espeakParent(),
                           "Hola, esta es una muestra de mi voz. Hoy vamos a grabar un video en el valle, y luego lo editaremos con calma en casa.",
                           {}, audio, &error));
    const std::string path = dir.filePath("muestra.wav").toStdString();
    REQUIRE(ai::writeWav(path, audio, ai::kTtsSampleRate, 1, &error));
    return path;
}

} // namespace

TEST_CASE("Voces: los números se leen en palabras", "[voices]")
{
    CHECK(ai::spanishNumber(0) == "cero");
    CHECK(ai::spanishNumber(16) == QString::fromUtf8("dieciséis"));
    CHECK(ai::spanishNumber(31) == "treinta y uno");
    CHECK(ai::spanishNumber(100) == "cien");
    CHECK(ai::spanishNumber(101) == "ciento uno");
    CHECK(ai::spanishNumber(1000) == "mil");
    CHECK(ai::spanishNumber(2026) == QString::fromUtf8("dos mil veintiséis"));
    CHECK(ai::spanishNumber(21000) == QString::fromUtf8("veintiún mil"));
    CHECK(ai::spanishNumber(1000000) == QString::fromUtf8("un millón"));
    CHECK(ai::spanishNumber(31500001) == QString::fromUtf8("treinta y un millones quinientos mil uno"));

    CHECK(ai::spellNumbers("Subimos 3850 metros en 4 horas.") == "Subimos tres mil ochocientos cincuenta metros en cuatro horas.");
    CHECK(ai::spellNumbers("Son 3.850 metros.") == "Son tres mil ochocientos cincuenta metros.");
    CHECK(ai::spellNumbers("El 28 de julio de 2026.") == QString::fromUtf8("El veintiocho de julio de dos mil veintiséis."));
    CHECK(ai::spellNumbers("Mide 1,5 km") == "Mide uno coma cinco km");
    CHECK(ai::spellNumbers("Cuesta S/ 120.50") == "Cuesta ciento veinte punto cincuenta soles");
    CHECK(ai::spellNumbers("Un 20 % menos") == "Un veinte por ciento menos");
    CHECK(ai::spellNumbers("En 4K") == "En cuatro K");
    CHECK(ai::spellNumbers("Llama al 012") == "Llama al cero uno dos");
    CHECK(ai::spellNumbers(QString::fromUtf8("Sin números.")) == QString::fromUtf8("Sin números."));
}

TEST_CASE("Voces: el texto se reparte en trozos sin perder nada", "[voices]")
{
    const QString text = QString::fromUtf8("Antes de grabar, revisa tres cosas. Primero, que el micrófono esté cerca y no reciba viento. Segundo, que la luz venga de "
                                           "frente, porque a contraluz la cara queda oscura. Y tercero, que haya espacio en la tarjeta: no hay nada peor que "
                                           "perder la mejor toma del día por no haber borrado los videos viejos.\n\n¿Listo? ¡Vamos!");
    const QStringList parts = ai::splitForSpeech(text);
    CHECK(parts.size() >= 4);
    for (const QString& p : parts)
        CHECK(p.size() <= 120);
    CHECK(parts.join(' ').simplified() == text.simplified());
    CHECK(parts.last() == QString::fromUtf8("¿Listo? ¡Vamos!")); // las cortas van juntas
    CHECK(ai::splitForSpeech(" \n… ").isEmpty());
    CHECK(ai::splitForSpeech(QString(400, 'a')).size() == 1); // no hay por dónde cortar
}

TEST_CASE("Voces: se nota si faltan o sobran palabras", "[voices]")
{
    const QString text = QString::fromUtf8("Primero, que el micrófono esté cerca y no reciba viento.");
    CHECK(ai::speechDifference(text, QString::fromUtf8("primero que el microfono este cerca y no reciba viento")) == 0.0);
    CHECK(ai::speechDifference("El 28 de julio.", "El veintiocho de julio") == 0.0);
    CHECK(ai::speechDifference(text, QString::fromUtf8("Primero que el micrófono esté cerca y no recibe aviento.")) < 0.10);
    CHECK(ai::speechDifference(text, QString::fromUtf8("Primero, que el micrófono esté.")) > 0.25);
    CHECK(ai::speechDifference(text, text + QString::fromUtf8(" Decididos viejos como siempre")) > 0.25);
    CHECK(ai::speechDifference(text, "") == 1.0);
}

TEST_CASE("Voces: el modelo que no se descarga lo explica", "[voices]")
{
    const ai::ModelInfo* clone = ai::findModel(ai::cloneModel());
    REQUIRE(clone);
    CHECK_FALSE(clone->downloadable());
    QTemporaryDir dir;
    ai::ModelDownloader downloader;
    QSignalSpy finished(&downloader, &ai::ModelDownloader::finished);
    CHECK(downloader.start(*clone, dir.path()));
    REQUIRE(finished.size() == 1);
    CHECK_FALSE(finished[0][1].toBool());
    CHECK(finished[0][2].toString().contains("preparar-voz-imitada.ps1"));
    CHECK_FALSE(downloader.busy());
    CHECK(QDir(dir.path()).isEmpty());
}

TEST_CASE("Piper: la voz mexicana lee el texto", "[ai][tts][voices]")
{
    const auto piper = models() / "piper-es-mx-claude";
    if (!std::filesystem::exists(piper / "model.onnx") || !std::filesystem::exists(models() / "ggml-base.bin"))
        SKIP("Faltan los modelos de prueba");
    const std::string text = "Bienvenidos a este recorrido por el valle. Al amanecer, la niebla baja despacio entre las casas.";
    std::vector<float> audio, slow;
    std::string error;
    int rate = 0;
    REQUIRE(ai::synthesizePiper(piper.string(), espeakParent(), text, 1.0, audio, rate, &error));
    CHECK(rate == 22050);
    REQUIRE(ai::synthesizePiper(piper.string(), espeakParent(), text, 0.7, slow, rate, &error));
    CHECK(double(slow.size()) > 1.2 * double(audio.size()));
    QTemporaryDir dir;
    const std::string wav = dir.filePath("voz.wav").toStdString();
    REQUIRE(ai::writeWav(wav, audio, rate, 1, &error));
    const QString heard = hear(wav);
    INFO(heard.toStdString());
    CHECK(ai::speechDifference(QString::fromStdString(text), heard) < 0.15);
    CHECK_FALSE(ai::synthesizePiper(piper.string(), espeakParent(), text, 1.0, audio, rate, &error, {}, [] { return true; }));
}

TEST_CASE("Voz imitada: aprende una muestra y lee el texto entero", "[ai][tts][voices]")
{
    if (!haveClone())
        SKIP("Falta el modelo de voz imitada (scripts/preparar-voz-imitada.ps1)");
    QTemporaryDir dir;
    const std::string folder = (models() / "chatterbox-latam").string(), voice = dir.filePath("voz.voz").toStdString();
    std::string error;
    const std::string wav = sample(dir);
    const bool learned = ai::learnVoice(folder, wav, voice, &error);
    INFO(error);
    REQUIRE(learned);
    CHECK(QFile(QString::fromStdString(voice)).size() > 10'000);

    ai::CloneOptions options;
    options.whisperModel = (models() / "ggml-base.bin").string();
    ai::CloneResult result;
    const std::string text = "Antes de grabar, revisa tres cosas. Primero, que el micrófono esté cerca y no reciba viento. "
                             "Segundo, que la luz venga de frente, porque a contraluz la cara queda oscura.";
    REQUIRE(ai::synthesizeClone(folder, voice, text, options, result, &error));
    CHECK(result.doubtful.empty());
    const std::string out = dir.filePath("salida.wav").toStdString();
    REQUIRE(ai::writeWav(out, result.audio, ai::kCloneSampleRate, 1, &error));
    const QString heard = hear(out);
    INFO(heard.toStdString());
    CHECK(ai::speechDifference(QString::fromStdString(text), heard) < 0.15);

    // Cancelar y muestras que no sirven.
    CHECK_FALSE(ai::synthesizeClone(folder, voice, text, options, result, &error, {}, [] { return true; }));
    CHECK(error == "cancelado");
    const std::string shortWav = dir.filePath("corta.wav").toStdString();
    REQUIRE(ai::writeWav(shortWav, std::vector<float>(48000, 0.1f), 24000, 1, &error));
    CHECK_FALSE(ai::learnVoice(folder, shortWav, dir.filePath("no.voz").toStdString(), &error));
    REQUIRE(ai::writeWav(shortWav, std::vector<float>(24000 * 8, 0.0f), 24000, 1, &error));
    CHECK_FALSE(ai::learnVoice(folder, shortWav, dir.filePath("no.voz").toStdString(), &error));
    CHECK_FALSE(QFile::exists(dir.filePath("no.voz")));
}

TEST_CASE("Aplicación: crear una voz propia y usarla", "[ai][app][voices]")
{
    if (!haveClone())
        SKIP("Falta el modelo de voz imitada (scripts/preparar-voz-imitada.ps1)");
    qputenv("MOVIX_MODELS_DIR", MOVIX_TEST_MODELS_DIR);
    QTemporaryDir voices, dir;
    qputenv("MOVIX_VOICES_DIR", voices.path().toUtf8());
    ProjectController project;
    project.newProject();
    AiController ai;
    ai.setProject(&project);
    QSignalSpy errors(&ai, &AiController::errorOccurred), learned(&ai, &AiController::voiceLearned);
    const qsizetype before = ai.voices().size();
    const QUrl file = QUrl::fromLocalFile(QString::fromStdString(sample(dir)));

    ai.learnVoice("Mi voz", file, false); // sin confirmar el permiso, nada
    CHECK(errors.size() == 1);
    ai.learnVoice(" / ", file, true); // nombre vacío al quitar lo que no admite un archivo
    CHECK(errors.size() == 2);
    CHECK_FALSE(ai.busy());

    ai.learnVoice(QString::fromUtf8("Mi: voz ñandú"), file, true);
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 120000));
    INFO(errors.last().at(0).toString().toStdString());
    REQUIRE(learned.size() == 1);
    // Solo queda el perfil.
    CHECK(QDir(voices.path()).entryList(QDir::Files) == QStringList{QString::fromUtf8("Mi voz ñandú.voz")});
    REQUIRE(ai.voices().size() == before + 1);
    const QVariantMap voice = ai.voices().first().toMap();
    CHECK(voice["own"].toBool());
    CHECK(voice["id"] == learned[0][0]);

    ai.speak("Hola, esta es mi voz imitada.", voice["id"].toString(), 1.0);
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 120000));
    CHECK(errors.size() == 2);
    REQUIRE(project.project().media.size() == 1);
    CHECK(project.project().media[0].hasAudio);
    ai.removeVoice("propia:../otra"); // fuera de la carpeta: no hace nada
    CHECK(ai.voices().size() == before + 1);
    qunsetenv("MOVIX_VOICES_DIR");
}
