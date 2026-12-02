#include "AiController.h"
#include "ProjectController.h"
#include "ai/Spelling.h"
#include "core/Edits.h"

#include <QSettings>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>

using namespace movix;

namespace {

QString dictionary(const char* folder, const char* name)
{
    return QString::fromStdString((std::filesystem::path(MOVIX_TEST_MODELS_DIR) / folder / name).string());
}

bool haveDictionaries()
{
    return std::filesystem::exists(dictionary("dict-es-pe", "es_PE.dic").toStdString())
        && std::filesystem::exists(dictionary("dict-en-us", "en_US.dic").toStdString());
}

} // namespace

TEST_CASE("Ortografía: Hunspell marca y propone con los diccionarios de LibreOffice", "[ai][ortografia]")
{
    if (!haveDictionaries())
        SKIP("Faltan los diccionarios de prueba");
    ai::Speller es, en;
    QString error;
    REQUIRE(es.load(dictionary("dict-es-pe", "es_PE.aff"), dictionary("dict-es-pe", "es_PE.dic"), &error));
    REQUIRE(en.load(dictionary("dict-en-us", "en_US.aff"), dictionary("dict-en-us", "en_US.dic"), &error));
    CHECK_FALSE(es.load(dictionary("dict-es-pe", "no-existe.aff"), dictionary("dict-es-pe", "es_PE.dic"), &error));
    CHECK_FALSE(error.isEmpty());
    REQUIRE(es.load(dictionary("dict-es-pe", "es_PE.aff"), dictionary("dict-es-pe", "es_PE.dic")));

    CHECK(es.correct(QStringLiteral("ortografía")));
    CHECK(es.correct(QStringLiteral("Hola")));
    CHECK_FALSE(es.correct(QStringLiteral("ortografia")));
    CHECK_FALSE(es.correct(QStringLiteral("prueva")));
    CHECK(es.suggest(QStringLiteral("prueva")).contains(QStringLiteral("prueba")));
    CHECK(es.suggest(QStringLiteral("ortografia")).contains(QStringLiteral("ortografía")));
    CHECK(en.suggest(QStringLiteral("recieve")).contains(QStringLiteral("receive")));
    // Sin propuestas con espacios (no cabrían en el tiempo de una palabra).
    for (const QString& s : es.suggest(QStringLiteral("dela")))
        CHECK_FALSE(s.contains(QLatin1Char(' ')));

    // Texto: se saltan siglas, letras sueltas y lo pegado a números; las tildes y la ñ no cortan palabras.
    const QString text = QStringLiteral("Hola, ¿cómo estás? La NASA usa 3D y mp4 en el año kasa; X marca.");
    const auto issues = ai::findMisspellings(es, text);
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].word == QStringLiteral("kasa"));
    CHECK(text.mid(issues[0].start, issues[0].length) == QStringLiteral("kasa"));
    CHECK(ai::findMisspellings(en, QStringLiteral("I don't like it, it's fine")).empty());
    CHECK(ai::findMisspellings(en, QStringLiteral("I don’t recieve it")).size() == 1);

    // Palabras propias.
    CHECK_FALSE(es.correct(QStringLiteral("Movix")));
    es.addWord(QStringLiteral("Movix"));
    CHECK(es.correct(QStringLiteral("Movix")));
}

TEST_CASE("Ortografía: la aplicación revisa los títulos y cambia la palabra", "[ai][app][ortografia]")
{
    if (!haveDictionaries())
        SKIP("Faltan los diccionarios de prueba");
    qputenv("MOVIX_MODELS_DIR", MOVIX_TEST_MODELS_DIR);
    // El diccionario del catálogo está en la carpeta con el nombre del modelo.
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    QSettings().remove(QStringLiteral("ortografia/personal"));
    CHECK(ai.spellingAvailable(QStringLiteral("es")));
    CHECK_FALSE(ai.spellingAvailable(QStringLiteral("fr")));

    project.newProject();
    REQUIRE(project.addTitle(0));
    const core::Id clip = project.project().videoTracks.back().clips.back().id;
    project.setTitleStyle(qint64(clip), {{"text", QStringLiteral("Esta es una prueva de ortografia")}});
    auto issues = ai.checkSpelling(QStringLiteral("es"));
    REQUIRE(issues.size() == 2);
    const QVariantMap first = issues[0].toMap();
    CHECK(first["word"].toString() == QStringLiteral("prueva"));
    CHECK(first["suggestions"].toStringList().contains(QStringLiteral("prueba")));
    CHECK(ai.checkSpelling(QStringLiteral("fr")).isEmpty());

    // Cambiar la primera; la segunda se corrige con otra posición porque el texto ya cambió.
    CHECK_FALSE(ai.replaceMisspelling(qint64(clip), first["start"].toInt(), first["length"].toInt(), QStringLiteral("otra"), QStringLiteral("prueba")));
    REQUIRE(ai.replaceMisspelling(qint64(clip), first["start"].toInt(), first["length"].toInt(), QStringLiteral("prueva"), QStringLiteral("prueba")));
    CHECK(project.project().findClip(clip)->title->text == "Esta es una prueba de ortografia");
    issues = ai.checkSpelling(QStringLiteral("es"));
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].toMap()["word"].toString() == QStringLiteral("ortografia"));

    // Ignorar la palabra la quita de la lista; añadirla al diccionario personal también (y se guarda).
    ai.ignoreWord(QStringLiteral("Ortografia"));
    CHECK(ai.checkSpelling(QStringLiteral("es")).isEmpty());
    project.setTitleStyle(qint64(clip), {{"text", QStringLiteral("Esta es una prueva de otra cosa")}});
    ai.addToDictionary(QStringLiteral("prueva"));
    CHECK(ai.checkSpelling(QStringLiteral("es")).isEmpty());
    CHECK(QSettings().value(QStringLiteral("ortografia/personal")).toStringList().contains(QStringLiteral("prueva")));
    QSettings().remove(QStringLiteral("ortografia/personal"));
}
