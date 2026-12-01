// Buscar y etiquetar los medios de la biblioteca.
#include "ProjectController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "core/MediaSearch.h"
#include "core/ProjectFile.h"

#include <catch2/catch_test_macros.hpp>

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

using namespace movix;
using namespace movix::core;

namespace {

MediaItem video(const char* name, int w = 1920, int h = 1080)
{
    MediaItem m;
    m.id = 1;
    m.name = name;
    m.path = std::string("C:/v/") + name;
    m.hasVideo = true;
    m.hasAudio = true;
    m.width = w;
    m.height = h;
    m.duration = 30'000'000;
    return m;
}

void speak(MediaItem& m, std::initializer_list<const char*> words)
{
    Transcript t;
    TimeUs at = 1'000'000;
    for (const char* w : words) {
        t.words.push_back({at, at + 300'000, w, 1.0f});
        at += 400'000;
    }
    m.transcript = std::make_shared<const Transcript>(std::move(t));
}

} // namespace

TEST_CASE("Búsqueda: texto sin mayúsculas ni acentos", "[core][busqueda]")
{
    CHECK(foldForSearch("CANCIÓN de la Niña") == "cancion de la nina");
    CHECK(foldForSearch("Ünïcödé") == "unicode");
    CHECK(foldForSearch("e\xCC\x81") == "e"); // «é» descompuesta
    CHECK(foldForSearch("日本語") == "日本語");
    CHECK(foldForSearch("") == "");
}

TEST_CASE("Búsqueda: limpiar y separar etiquetas", "[core][busqueda]")
{
    CHECK(splitTags("playa,  Familia ; #verano\nplaya, ,") == std::vector<std::string>{"playa", "Familia", "verano"});
    CHECK(splitTags("Árbol, arbol") == std::vector<std::string>{"Árbol"}); // repetida sin acentos
    CHECK(cleanTags({"  dos   palabras ", "\"entre comillas\""}) == std::vector<std::string>{"dos palabras", "entre comillas"});
    CHECK(cleanTags({std::string(100, 'a')})[0].size() == 40);
    // No se corta un carácter por la mitad.
    std::string longAccented;
    for (int i = 0; i < 50; ++i)
        longAccented += "Ã¡";
    const auto accented = cleanTags({longAccented});
    REQUIRE(accented.size() == 1);
    CHECK(accented[0].size() == 80);
    std::vector<std::string> many;
    for (int i = 0; i < 60; ++i)
        many.push_back("t" + std::to_string(i));
    CHECK(cleanTags(many).size() == 30);
}

TEST_CASE("Búsqueda: etiquetas automáticas", "[core][busqueda]")
{
    auto has = [](const MediaItem& m, int usage, const char* tag) {
        const auto tags = automaticTags(m, usage);
        return std::find(tags.begin(), tags.end(), tag) != tags.end();
    };
    MediaItem v = video("a.mp4", 3840, 2160);
    CHECK(has(v, 0, "video"));
    CHECK(has(v, 0, "horizontal"));
    CHECK(has(v, 0, "4K"));
    CHECK(has(v, 0, "con audio"));
    CHECK(has(v, 0, "sin usar"));
    CHECK(has(v, 2, "en uso"));
    CHECK_FALSE(has(v, 2, "sin usar"));
    CHECK(has(video("b.mp4", 1080, 1920), 0, "vertical"));
    CHECK(has(video("b.mp4", 1080, 1920), 0, "Full HD"));
    CHECK(has(video("b.mp4", 1280, 720), 0, "HD"));
    MediaItem song;
    song.name = "tema.mp3";
    song.hasAudio = true;
    song.duration = 400'000'000;
    CHECK(has(song, 0, "audio"));
    CHECK(has(song, 0, "largo"));
    CHECK_FALSE(has(song, 0, "vertical"));
    MediaItem photo = video("f.jpg", 1000, 1000);
    photo.isStill = true;
    photo.hasAudio = false;
    CHECK(has(photo, 0, "imagen"));
    CHECK(has(photo, 0, "cuadrado"));
    CHECK_FALSE(has(photo, 0, "sin audio"));
    speak(v, {"hola"});
    CHECK(has(v, 0, "transcrito"));
}

TEST_CASE("Búsqueda: nombre, etiquetas y lo que se dice", "[core][busqueda]")
{
    MediaItem m = video("Vacaciones en la Playa.mp4");
    m.tags = {"Familia", "día de campo"};
    speak(m, {"Buenos", "días,", "vamos", "a", "la", "montaña"});

    CHECK(matchesSearch(m, 0, ""));
    CHECK(matchesSearch(m, 0, "   "));
    CHECK(matchesSearch(m, 0, "playa"));
    CHECK(matchesSearch(m, 0, "PLAYA"));
    CHECK(matchesSearch(m, 0, "familia"));
    CHECK(matchesSearch(m, 0, "montana")); // sin acento, en la transcripción
    CHECK(matchesSearch(m, 0, "dias"));
    CHECK(matchesSearch(m, 0, "vertical") == false);
    CHECK(matchesSearch(m, 0, "horizontal"));
    CHECK(matchesSearch(m, 0, "playa familia"));        // todos los términos
    CHECK_FALSE(matchesSearch(m, 0, "playa invierno"));
    CHECK(matchesSearch(m, 0, "\"dia de campo\""));     // varias palabras juntas, sin acentos
    CHECK_FALSE(matchesSearch(m, 0, "\"playa montana\""));
    // «#» solo mira las etiquetas: el nombre y lo que se dice no cuentan.
    CHECK(matchesSearch(m, 0, "#familia"));
    CHECK(matchesSearch(m, 0, "#horizontal"));
    CHECK(matchesSearch(m, 0, "#\"sin usar\""));
    CHECK_FALSE(matchesSearch(m, 3, "#\"sin usar\""));
    CHECK_FALSE(matchesSearch(m, 0, "#playa"));
    CHECK_FALSE(matchesSearch(m, 0, "#montana"));
}

TEST_CASE("Búsqueda: dónde se dice", "[core][busqueda]")
{
    MediaItem m = video("a.mp4");
    CHECK_FALSE(searchHit(m, "montaña"));
    speak(m, {"uno", "dos", "tres", "cuatro", "cinco", "seis", "siete", "ocho", "nueve", "diez", "once", "doce", "trece", "catorce", "quince", "dieciseis", "diecisiete"});
    const auto hit = searchHit(m, "SIETE");
    REQUIRE(hit);
    CHECK(hit->time == 1'000'000 + 6 * 400'000);
    CHECK(hit->snippet.find("siete") != std::string::npos);
    CHECK(hit->snippet.find("dos") == std::string::npos);
    CHECK(hit->snippet.starts_with("…"));
    CHECK(hit->snippet.ends_with("…"));
    CHECK_FALSE(searchHit(m, "#siete"));
    CHECK_FALSE(searchHit(m, "elefante"));
    const auto first = searchHit(m, "uno");
    REQUIRE(first);
    CHECK(first->time == 1'000'000);
    CHECK_FALSE(first->snippet.starts_with("…"));
}

TEST_CASE("Etiquetas: editar, deshacer y guardar", "[core][busqueda]")
{
    auto p = Project::createDefault();
    MediaItem item = video("a.mp4");
    item.id = 0;
    const Id id = edit::addMedia(p, item);
    CHECK_FALSE(edit::setMediaTags(p, id, {}));
    CHECK_FALSE(edit::setMediaTags(p, 999, {"x"}));
    CHECK(edit::setMediaTags(p, id, {" playa ", "Playa", "#sol"}));
    CHECK(p.findMedia(id)->tags == std::vector<std::string>{"playa", "sol"});
    CHECK_FALSE(edit::setMediaTags(p, id, {"playa", "sol"})); // sin cambios

    QTemporaryDir dir;
    const QString file = dir.filePath("p.mxproj");
    const QByteArray data = serializeProject(p, file);
    QFile out(file);
    REQUIRE(out.open(QIODevice::WriteOnly));
    out.write(data);
    out.close();
    const auto loaded = loadProjectFile(file);
    REQUIRE(loaded.project);
    REQUIRE(loaded.project->media.size() == 1);
    CHECK(loaded.project->media[0].tags == std::vector<std::string>{"playa", "sol"});
}

TEST_CASE("Etiquetas: desde la aplicación", "[app][busqueda]")
{
    ProjectController project;
    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("rot_base.mp4"))),
                         QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("scenes_720p30.mp4")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && project.project().media.size() == 2; }, 40000));
    QSignalSpy tagsChanged(&project, &ProjectController::mediaTagsChanged);
    const qint64 a = qint64(project.project().media[0].id), b = qint64(project.project().media[1].id);
    CHECK(project.media()->rowCount() == 2);

    CHECK(project.setMediaTags({a}, "playa, familia", false));
    CHECK(project.setMediaTags({a, b}, "verano", true));
    CHECK(project.project().findMedia(Id(a))->tags == std::vector<std::string>{"playa", "familia", "verano"});
    CHECK(project.project().findMedia(Id(b))->tags == std::vector<std::string>{"verano"});
    CHECK(project.mediaTags().first() == "verano"); // la más usada
    CHECK(project.mediaTags().size() == 3);
    CHECK(tagsChanged.size() >= 1);
    CHECK(project.mediaTagsText(a) == "playa, familia, verano");

    project.setMediaFilter("#playa");
    CHECK(project.media()->rowCount() == 1);
    CHECK(project.media()->data(project.media()->index(0), MediaListModel::IdRole).toLongLong() == a);
    project.setMediaFilter("#verano");
    CHECK(project.media()->rowCount() == 2);
    project.setMediaFilter("nada que ver");
    CHECK(project.media()->rowCount() == 0);
    project.setMediaFilter("");
    CHECK(project.media()->rowCount() == 2);

    // Cambiar las etiquetas con un filtro puesto actualiza la lista.
    project.setMediaFilter("#playa");
    CHECK(project.setMediaTags({b}, "playa", true));
    CHECK(project.media()->rowCount() == 2);
    project.undo();
    CHECK(project.media()->rowCount() == 1);
    project.setMediaFilter("");
}
