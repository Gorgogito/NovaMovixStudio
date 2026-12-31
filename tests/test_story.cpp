// Guion a video: repartir el texto, comprobar datos, elegir medios, ajustar a la voz, montar y el
// recorrido completo (con un Ollama fingido y, en [.guion-real], con todo de verdad).
#include "FakeOllama.h"
#include "StoryController.h"
#include "ai/ModelCatalog.h"
#include "core/Edits.h"
#include "core/MediaSearch.h"
#include "core/ProjectFile.h"
#include "export/Exporter.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>
#include <cstdio>

using namespace movix;
using namespace movix::core;
using test::FakeOllama;

namespace {

const std::string kText = "El café peruano nace en los Andes, a más de 1 500 metros de altura. Allí, el Sr. Quispe cuida sus plantas desde niño.\n"
                          "Cada grano se recoge a mano.\n\n¿Y el sabor? Suave, con notas de caramelo. Por eso gusta tanto…";

std::string joined(const std::vector<story::Scene>& scenes)
{
    std::string out;
    for (const auto& s : scenes)
        out += (out.empty() ? "" : " ") + s.narration;
    return out;
}

std::string simplified(const std::string& s)
{
    return QString::fromStdString(s).simplified().toStdString();
}

// Palabras de una voz que dice `text` a ritmo constante, con una pausa tras cada frase.
std::vector<TranscriptWord> spoken(const std::string& text, TimeUs* end = nullptr)
{
    std::vector<TranscriptWord> words;
    TimeUs t = 200'000;
    for (const QString& w : QString::fromStdString(text).simplified().split(' ')) {
        words.push_back({t, t + 300'000, w.toStdString()});
        t += w.endsWith('.') || w.endsWith('?') ? 900'000 : 350'000;
    }
    if (end)
        *end = t;
    return words;
}

MediaItem picture(const char* name, bool still, TimeUs duration = 0, int width = 1920, int height = 1080)
{
    MediaItem m;
    m.name = name;
    m.path = std::string("D:\\medios\\") + name;
    m.hasVideo = true;
    m.isStill = still;
    m.duration = duration;
    m.width = width;
    m.height = height;
    return m;
}

MediaItem sound(const char* name, TimeUs duration)
{
    MediaItem m;
    m.name = name;
    m.path = std::string("D:\\medios\\") + name;
    m.hasAudio = true;
    m.duration = duration;
    return m;
}

story::Build buildOf(const std::vector<story::Scene>& scenes)
{
    story::Build b;
    b.title = "Prueba";
    b.scenes = scenes;
    TimeUs end = 0;
    b.words = spoken(joined(scenes), &end);
    b.voice = sound("voz.wav", end);
    b.voiceTrack = "Voz", b.musicTrack = "Música", b.subtitleTrack = "Subtítulos";
    return b;
}

} // namespace

TEST_CASE("Guion: el texto se reparte sin cambiar ni una palabra", "[story]")
{
    const auto scenes = story::splitText(kText);
    REQUIRE(scenes.size() >= 3);
    CHECK(joined(scenes) == simplified(kText));
    for (const auto& s : scenes) {
        CHECK_FALSE(s.narration.empty());
        CHECK_FALSE(s.heading.empty());
        CHECK(s.narration.find("Sr.") != s.narration.size() - 3); // no corta en una abreviatura
    }
    // La línea en blanco empieza otra escena.
    CHECK(std::any_of(scenes.begin(), scenes.end(), [](const auto& s) { return s.narration.starts_with("¿Y el sabor?"); }));

    // Una frase larguísima se corta en las comas; sin comas, se queda entera.
    std::string longOne, plain;
    for (int i = 0; i < 60; ++i) {
        longOne += "palabra" + std::to_string(i) + (i % 9 == 8 ? ", " : " ");
        plain += "palabra ";
    }
    CHECK(story::splitText(longOne).size() >= 3);
    CHECK(joined(story::splitText(longOne)) == simplified(longOne));
    CHECK(story::splitText(plain).size() == 1);
    CHECK(joined(story::splitText("uno,\r\ndos\ttres;  «cuatro» — cinco 🙂")) == "uno, dos tres; «cuatro» — cinco 🙂");
    CHECK(story::splitText(" \n \n").empty());
}

TEST_CASE("Guion: marca cifras y nombres para comprobarlos", "[story]")
{
    CHECK(story::claims("Hasta 1911, cuando un arqueólogo llamado Hiram Bingham la descubrió.") == std::vector<std::string>{"1911", "Hiram Bingham"});
    CHECK(story::claims("Ajusta la temperatura a 18°C. Ayuda al 30% de la gente.") == std::vector<std::string>{"18°C", "30%"});
    CHECK(story::claims("Millones de personas visitan Machu Picchu (Cusco), en Perú.")
          == std::vector<std::string>{"Millones", "Machu Picchu", "Cusco", "Perú"});
    CHECK(story::claims("Evita las pantallas antes de dormir. Respira hondo.").empty());
    CHECK(story::claims("Lo hicieron los incas en el siglo XV, cerca del río Urubamba.") == std::vector<std::string>{"siglo XV", "Urubamba"});
    CHECK(story::claims("El Dr. Ramírez cobra S/ 80.50. Título: Cinco minutos.") == std::vector<std::string>{"Dr. Ramírez", "80.50"});
    CHECK(story::claims("").empty());
}

TEST_CASE("Guion: cuántas cosas pide el tema", "[story]")
{
    CHECK(story::itemsAsked("Cinco ideas para ahorrar") == 5);
    CHECK(story::itemsAsked("Mis 3 buenos hábitos de la mañana") == 3);
    CHECK(story::itemsAsked("Diez razones para leer") == 10);
    CHECK(story::itemsAsked("La historia de los 12 apóstoles") == 0);
    CHECK(story::itemsAsked("Qué pasó en 1911 y dos guerras después") == 0);
    CHECK(story::itemsAsked("20 consejos") == 0);
    CHECK(story::itemsAsked("ideas") == 0);
}

TEST_CASE("Guion: el texto en pantalla no queda cortado a medias", "[story]")
{
    CHECK(story::headingFor("Evita las pantallas antes de dormir.") == "Evita las pantallas antes de dormir");
    CHECK(story::headingFor("En los Andes, el café crece despacio y con sombra.") == "En los Andes");
    CHECK(story::headingFor("Imagina un lago —quieto, frío, azul— al amanecer.") == "Imagina un lago");
    CHECK(story::headingFor("Cada grano maduro se recoge a mano con mucho cuidado") == "Cada grano maduro se recoge a mano");
}

TEST_CASE("Guion: propone los medios que coinciden", "[story]")
{
    Project p = Project::createDefault();
    MediaItem beach = picture("IMG_001.jpg", true), dog = picture("perros en el parque.mp4", false, 5'000'000), other = picture("IMG_777.jpg", true);
    beach.contentTags = {"playa", "mar"};
    const Id b = edit::addMedia(p, beach), d = edit::addMedia(p, dog);
    edit::addMedia(p, other);
    edit::addMedia(p, sound("playa.mp3", 9'000'000)); // no se ve
    std::vector<story::Scene> scenes{{"Nada como el verano.", "Gente en la playa"}, {"Mi perro corre.", "Un perro jugando"}, {"Hablemos de impuestos.", "Una oficina"}};
    CHECK(story::suggestMedia(p, scenes) == 2);
    CHECK(scenes[0].mediaId == b);
    CHECK(scenes[1].mediaId == d);
    CHECK(scenes[2].mediaId == kNoId);
    // Lo que ya estaba elegido no cambia.
    scenes[0].mediaId = d;
    story::suggestMedia(p, scenes);
    CHECK(scenes[0].mediaId == d);
    // Una sola foto que coincide con todas no llena el video.
    std::vector<story::Scene> same(6, story::Scene{"Vamos a la playa.", "La playa"});
    CHECK(story::suggestMedia(p, same) == 2);
    for (size_t i = 1; i < same.size(); ++i)
        CHECK((same[i].mediaId == kNoId || same[i].mediaId != same[i - 1].mediaId));
}

TEST_CASE("Guion: las palabras del texto toman los tiempos de la voz", "[story]")
{
    const std::string text = "Hiram Bingham llegó en 1911 a Machu Picchu. Fue noticia.";
    auto heard = spoken("Hiran Binjam llegó en mil novecientos once a Machupicchu. Fue noticia.");
    const TimeUs duration = heard.back().end + 500'000;
    const auto words = story::alignWords(text, heard, duration);
    REQUIRE(words.size() == 10);
    std::string back;
    for (size_t i = 0; i < words.size(); ++i) {
        back += (i ? " " : "") + words[i].text;
        CHECK(words[i].end >= words[i].start);
        CHECK(words[i].end <= duration);
        if (i)
            CHECK(words[i].start >= words[i - 1].end);
    }
    CHECK(back == text);
    CHECK(words[0].start == heard[0].start);
    CHECK(words[2].start == heard[2].start);  // llegó
    CHECK(words[8].start == heard[9].start);  // Fue
    CHECK(words[9].end == heard[10].end);
    CHECK(words[4].start >= heard[3].end);    // 1911, en su hueco
    // Sin nada reconocido también salen todas, dentro del audio.
    const auto blind = story::alignWords(text, {}, 4'000'000);
    REQUIRE(blind.size() == 10);
    CHECK(blind.back().end <= 4'000'000);
    CHECK(blind.back().end > 2'000'000);
    CHECK(story::alignWords("", heard, duration).empty());
}

TEST_CASE("Guion: monta las escenas en una línea de tiempo vacía", "[story]")
{
    Project p = Project::createDefault();
    const Id photo = edit::addMedia(p, picture("foto.jpg", true, 0, 1200, 1200));
    const Id clip = edit::addMedia(p, picture("corto.mp4", false, 1'500'000));
    auto scenes = story::splitText("Uno dos tres cuatro cinco seis siete.\n\nOcho nueve diez once doce trece catorce.\n\nQuince dieciséis diecisiete dieciocho.\n\nFin de la historia.");
    REQUIRE(scenes.size() == 4);
    scenes[0].mediaId = photo;
    scenes[1].mediaId = clip; // más corto que su escena: se repite
    scenes[2].mediaId = 9999; // ya no existe: texto
    story::Build b = buildOf(scenes);
    b.music = sound("música.wav", 5'000'000);
    REQUIRE(story::build(p, b));
    std::string why;
    REQUIRE(p.validate(&why));
    INFO(why);
    CHECK(p.sequencePath.empty());

    const auto frame = [&](TimeUs t) { return p.settings.timeToFrame(t); };
    // La voz, cortada por escenas pero seguida.
    const auto& voice = p.audioTracks[0].clips;
    REQUIRE(voice.size() == 4);
    CHECK(p.audioTracks[0].name == "Voz");
    for (size_t i = 0; i < voice.size(); ++i) {
        CHECK(std::abs(voice[i].sourceIn - p.settings.frameToTime(voice[i].start)) <= 1);
        if (i)
            CHECK(voice[i].start == voice[i - 1].end());
    }
    // La imagen cambia en la pausa entre escenas y no deja huecos.
    CHECK(voice[1].start > frame(b.words[6].end));
    CHECK(voice[1].start < frame(b.words[7].start));
    const auto& shown = p.videoTracks[0].clips;
    CHECK(shown.front().start == 0);
    for (size_t i = 1; i < shown.size(); ++i)
        CHECK(shown[i].start == shown[i - 1].end());
    CHECK(shown.back().end() == p.duration());
    CHECK(p.duration() > frame(b.words.back().end));
    // La foto cuadrada llena el cuadro y se mueve; el video se repite, sin sonido.
    CHECK(shown[0].transform.scale.at(0) == Catch::Approx(16.0 / 9));
    CHECK(shown[0].transform.scale.at(shown[0].duration - 1) > 16.0 / 9);
    CHECK(std::count_if(shown.begin(), shown.end(), [&](const Clip& c) { return c.mediaId == clip; }) >= 2);
    for (const Clip& c : shown)
        CHECK((c.shape || c.volume.at(0) == 0.0));
    CHECK(p.videoTracks[1].clips.size() == 2); // los textos de las escenas 3 y 4
    // La música cubre todo, repetida, y baja con la voz.
    const auto& music = p.audioTracks[1].clips;
    CHECK(music.size() >= 2);
    CHECK(music.back().end() == p.duration());
    CHECK(music.front().ducking.at(frame(b.words[2].start)) < 0.5);
    // Los subtítulos dicen lo mismo que el guion.
    CHECK(p.videoTracks.back().name == "Subtítulos");
    std::string subtitles;
    for (const Clip& c : p.videoTracks.back().clips)
        subtitles += (subtitles.empty() ? "" : " ") + c.title->text;
    CHECK(simplified(subtitles) == joined(scenes));
    // Montar otra vez con la misma voz no la repite en la biblioteca.
    const size_t items = p.media.size();
    REQUIRE(story::build(p, b));
    CHECK(p.media.size() == items);
    CHECK(p.validate());
}

TEST_CASE("Guion: en vertical los textos caben a lo ancho", "[story]")
{
    Project p = Project::createDefault();
    edit::setResolution(p, 1080, 1920);
    auto scenes = story::splitText("En casa basta con molerlo justo antes de prepararlo.\n\nElectroencefalografistas trabajando.");
    story::Build b = buildOf(scenes);
    b.voiceGainDb = 5;
    REQUIRE(story::build(p, b));
    CHECK(p.audioTracks[0].clips[0].audioFx.gainDb == 5);
    REQUIRE(p.videoTracks[1].clips.size() == 2);
    for (const Clip& c : p.videoTracks[1].clips)
        for (const QString& line : QString::fromStdString(c.title->text).split('\n')) {
            INFO(line.toStdString());
            CHECK(double(line.size()) * 0.6 * c.title->size <= 0.87 * 1080 / 1920);
        }
}

TEST_CASE("Guion: con la línea de tiempo ocupada va en un compuesto al final", "[story]")
{
    Project p = Project::createDefault();
    const Id video = edit::addMedia(p, picture("viaje.mp4", false, 8'000'000));
    edit::placeClip(p, p.videoTracks[0].id, video, 0);
    const Project before = p;
    const auto scenes = story::splitText("Primera escena con varias palabras.\n\nSegunda escena con otras palabras.");
    REQUIRE(story::build(p, buildOf(scenes)));
    CHECK(p.validate());
    CHECK(p.activeSequence == before.activeSequence);
    CHECK(p.sequencePath.empty());
    REQUIRE(p.videoTracks[0].clips.size() == 2);
    CHECK(p.videoTracks[0].clips[0] == before.videoTracks[0].clips[0]);
    CHECK(p.audioTracks == before.audioTracks);
    const Clip& c = p.videoTracks[0].clips[1];
    CHECK(c.isCompound());
    CHECK(c.start == before.duration());
    CHECK(p.sequenceName(c.sequenceId) == "Prueba");
    CHECK(p.sequenceDuration(c.sequenceId) == c.duration);
    CHECK(c.duration > 90);
    // Sobrevive a guardar y abrir.
    const auto loaded = deserializeProject(serializeProject(p, "D:/p.mxproj"), "D:/p.mxproj");
    REQUIRE(loaded.project);
    CHECK(loaded.project->videoTracks == p.videoTracks);

    // Palabras que no son las del guion: no se monta.
    auto wrong = buildOf(scenes);
    wrong.words.pop_back();
    Project q = before;
    CHECK_FALSE(story::build(q, wrong));
}

namespace {

QString script(int scenes, int words)
{
    QJsonArray list;
    for (int i = 0; i < scenes; ++i)
        list.append(QJsonObject{{"narracion", QStringLiteral("Palabra ").repeated(words - 1) + QString("fin%1.").arg(i)}, {"imagen", "Una playa"}, {"titulo", QString("Escena %1").arg(i + 1)}});
    return QJsonDocument(QJsonObject{{"titulo", "Mi video"}, {"escenas", list}}).toJson();
}

} // namespace

TEST_CASE("Guion: lo escribe el modelo, se amplía si se queda corto y se revisa", "[app][story]")
{
    FakeOllama ollama;
    QTemporaryDir dir;
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    StoryController s;
    s.setProject(&project);
    s.setAi(&ai);
    s.setAddress(ollama.url());
    s.checkServer();
    REQUIRE(QTest::qWaitFor([&] { return s.serverState() == "ready"; }, 5000));
    s.setModel("modelo:8b");
    const auto idle = [&] { return QTest::qWaitFor([&] { return !s.busy(); }, 5000); };
    QSignalSpy ready(&s, &StoryController::scenesReady);

    // 28 s: 70 palabras en 4 escenas. Primero da 40; ampliado, 72.
    ollama.answers = {script(4, 10), script(4, 18)};
    s.write("la playa", 28);
    CHECK(ai.busy());
    REQUIRE(idle());
    CHECK_FALSE(ai.busy());
    INFO(s.error().toStdString());
    REQUIRE(ready.size() == 1);
    REQUIRE(ollama.requests.size() == 2);
    CHECK(ollama.requests[0]["format"].toObject()["properties"].toObject().contains("escenas"));
    CHECK(ollama.requests[1]["messages"].toArray().last()["content"].toString().contains("40"));
    CHECK(s.scenes().size() == 4);
    CHECK(s.title() == "Mi video");
    CHECK(s.written());
    CHECK(s.seconds() == Catch::Approx(28.8));
    CHECK(project.project().media.empty());

    // Una escena repetida tal cual sobra.
    QJsonObject twice = QJsonDocument::fromJson(script(4, 18).toUtf8()).object();
    QJsonArray list = twice["escenas"].toArray();
    list[3] = list[2];
    twice["escenas"] = list;
    ollama.answers = {QJsonDocument(twice).toJson(), script(4, 18)};
    s.write("la playa", 28);
    REQUIRE(idle());
    CHECK(s.scenes().size() == 4); // se quedó corto y lo amplió

    // Revisar.
    s.setNarration(0, "Hola.");
    s.moveScene(0, 3);
    CHECK(s.scenes()[3].toMap()["narration"] == "Hola.");
    s.addScene(4);
    CHECK_FALSE(s.ready());
    s.create({{"voice", "ef_dora"}});
    CHECK_FALSE(s.busy());
    CHECK_FALSE(s.error().isEmpty());
    s.removeScene(4);
    CHECK(s.ready());

    // El borrador acompaña al proyecto al guardarlo, y vuelve al abrirlo.
    const QUrl file = QUrl::fromLocalFile(dir.filePath("Año nuevo.mxproj"));
    REQUIRE(project.saveAs(file));
    const QString draft = StoryController::draftFile(ai.generatedFolder());
    CHECK(QFile::exists(draft));
    const QVariantList kept = s.scenes();
    project.newProject();
    CHECK(s.scenes().isEmpty());
    CHECK(QFile::exists(draft));
    project.openProject(file);
    CHECK(s.scenes() == kept);
    CHECK(s.written());
    s.clear();
    CHECK(QTest::qWaitFor([&] { return !QFile::exists(draft); }, 3000));

    SECTION("Una respuesta inservible se repite y al final se explica")
    {
        ollama.requests.clear();
        ollama.answers = {"no", "{}", "nada"};
        s.write("algo", 30);
        REQUIRE(idle());
        CHECK(ollama.requests.size() == 3);
        CHECK_FALSE(s.error().isEmpty());
        CHECK(s.scenes().isEmpty());
    }
    SECTION("Cancelar corta la conexión")
    {
        ollama.silent = true;
        ollama.requests.clear();
        s.write("algo", 30);
        REQUIRE(QTest::qWaitFor([&] { return ollama.requests.size() == 1; }, 5000));
        ai.cancel();
        CHECK_FALSE(s.busy());
        CHECK_FALSE(ai.busy());
        CHECK(QTest::qWaitFor([&] { return ollama.dropped == 1; }, 5000));
    }
    SECTION("El texto propio tiene un máximo")
    {
        s.useText(QStringLiteral("palabra ").repeated(601));
        CHECK_FALSE(s.error().isEmpty());
        CHECK(s.scenes().isEmpty());
        s.useText(QString::fromStdString(kText));
        CHECK(s.error().isEmpty());
        CHECK_FALSE(s.written());
        CHECK(s.scenes().size() >= 3);
    }
}

TEST_CASE("Aplicación: guion a video con voz de verdad, cancelar y deshacer", "[ai][app][story]")
{
    QTemporaryDir dir;
    ProjectController project;
    project.newProject();
    REQUIRE(project.saveAs(QUrl::fromLocalFile(dir.filePath("Guión ñ.mxproj"))));
    project.importFiles({QUrl::fromLocalFile(QStringLiteral(MOVIX_TEST_MEDIA_DIR "/sync_720p30.mp4"))});
    REQUIRE(QTest::qWaitFor([&] { return !project.project().media.empty(); }, 10000));
    AiController ai;
    ai.setProject(&project);
    StoryController s;
    s.setProject(&project);
    s.setAi(&ai);
    s.useText(QString::fromUtf8("El café peruano nace en los Andes. Cada grano se recoge a mano.\n\nSu aroma es suave y dulce.\n\nPor eso gusta en todo el mundo."));
    REQUIRE(s.scenes().size() == 3);
    s.setMedia(1, project.project().media[0].id);
    const Project before = project.project();
    const QVariantMap options{{"voice", ai::mexicanVoiceModel()}, {"subtitles", true}};

    s.create(options);
    REQUIRE(s.busy());
    CHECK(ai.busy());
    ai.cancel(); // enseguida
    CHECK_FALSE(s.busy());
    CHECK(project.project() == before);

    QSignalSpy created(&s, &StoryController::created);
    s.create(options);
    REQUIRE(QTest::qWaitFor([&] { return !s.busy(); }, 120000));
    INFO(s.error().toStdString());
    REQUIRE(created.size() == 1);
    CHECK_FALSE(ai.busy());
    const Project& p = project.project();
    CHECK(p.validate());
    REQUIRE(p.audioTracks[0].clips.size() == 3);
    const double seconds = toSeconds(p.durationTime());
    CHECK(seconds > 6);
    CHECK(seconds < 20);
    // Las escenas cambian en las pausas: la segunda empieza cerca de «Su».
    const MediaItem* voice = p.findMedia(p.audioTracks[0].clips[0].mediaId);
    REQUIRE(voice);
    REQUIRE(voice->transcript);
    const auto& words = voice->transcript->words;
    REQUIRE(words.size() == 26);
    CHECK(words[13].text == "Su");
    CHECK(std::abs(toSeconds(p.settings.frameToTime(p.audioTracks[0].clips[1].start) - words[13].start)) < 0.6);
    project.undo(); // todo, de una vez
    CHECK(project.project() == before);

    // Con el mismo guion no se vuelve a crear la voz.
    const QStringList files = QDir(ai.generatedFolder()).entryList({"*.wav"});
    s.create(options);
    REQUIRE(QTest::qWaitFor([&] { return !s.busy(); }, 5000));
    CHECK(created.size() == 2);
    CHECK(QDir(ai.generatedFolder()).entryList({"*.wav"}) == files);
}

// El recorrido entero con los modelos reales y Ollama abierto. No forma parte de ctest:
//   MOVIX_SALIDA=<carpeta> [MOVIX_TEMA=... | MOVIX_TEXTO=<archivo>] [MOVIX_VOZ=...] [MOVIX_SEGUNDOS=30]
//   [MOVIX_MUSICA=descripción o no] [MOVIX_MEDIOS=<carpeta>] [MOVIX_VERTICAL=1] movix_tests "[.guion-real]"
TEST_CASE("Guion: de principio a fin con los modelos reales", "[.guion-real]")
{
    const QString folder = qEnvironmentVariable("MOVIX_SALIDA");
    if (folder.isEmpty())
        SKIP("Falta MOVIX_SALIDA");
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    if (qEnvironmentVariableIsSet("MOVIX_VERTICAL"))
        project.applyEdit("vertical", [](Project& p) { return edit::setResolution(p, 1080, 1920); });
    StoryController s;
    s.setProject(&project);
    s.setAi(&ai);
    if (const QString shots = qEnvironmentVariable("MOVIX_MEDIOS"); !shots.isEmpty()) {
        QList<QUrl> urls;
        for (const QFileInfo& f : QDir(shots).entryInfoList(QDir::Files))
            urls << QUrl::fromLocalFile(f.absoluteFilePath());
        project.importFiles(urls);
        REQUIRE(QTest::qWaitFor([&] { return project.project().media.size() == size_t(urls.size()); }, 20000));
    }
    QElapsedTimer clock;
    clock.start();
    if (const QString file = qEnvironmentVariable("MOVIX_TEXTO"); !file.isEmpty()) {
        QFile f(file);
        REQUIRE(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        s.useText(text);
        QStringList back;
        for (const QVariant& v : s.scenes())
            back << v.toMap()["narration"].toString();
        CHECK(back.join(' ') == text.simplified());
    } else {
        s.checkServer();
        REQUIRE(QTest::qWaitFor([&] { return s.serverState() == "ready"; }, 5000));
        s.write(qEnvironmentVariable("MOVIX_TEMA", QString::fromUtf8("Tres consejos para dormir mejor")), qEnvironmentVariableIntValue("MOVIX_SEGUNDOS") > 0 ? qEnvironmentVariableIntValue("MOVIX_SEGUNDOS") : 30);
        REQUIRE(QTest::qWaitFor([&] { return !s.busy(); }, 300000));
    }
    INFO(s.error().toStdString());
    REQUIRE_FALSE(s.scenes().isEmpty());
    std::printf("\n## %s | guion %.0f s | estimado %.0f s | escenas %d\n", qPrintable(s.title()), clock.restart() / 1000.0, s.seconds(), int(s.scenes().size()));
    for (const QVariant& v : s.scenes()) {
        const QVariantMap m = v.toMap();
        std::printf("- %s || %s || %s || comprobar: %s\n", m["narration"].toString().toUtf8().constData(), m["heading"].toString().toUtf8().constData(),
                    m["visual"].toString().toUtf8().constData(), s.claims(m["narration"].toString()).join(" · ").toUtf8().constData());
    }
    const QString style = qEnvironmentVariable("MOVIX_MUSICA", "Calm soft background music for a voice-over, gentle piano, warm pads, minimal, no drums");
    s.create({{"voice", qEnvironmentVariable("MOVIX_VOZ", ai::mexicanVoiceModel())}, {"musicStyle", style == "no" ? QString() : style}, {"subtitles", true}});
    REQUIRE(QTest::qWaitFor([&] { return !s.busy(); }, 600000));
    INFO(s.error().toStdString());
    REQUIRE(s.error().isEmpty());
    const Project& p = project.project();
    CHECK(p.validate());
    int pictures = 0;
    for (const QVariant& v : s.scenes())
        pictures += v.toMap()["media"].toLongLong() != 0;
    std::printf("con medio: %d | ", pictures);
    // Cada escena empieza cerca de su primera palabra.
    const auto& voice = p.audioTracks[0].clips;
    const auto& words = p.findMedia(voice.at(0).mediaId)->transcript->words;
    double worst = 0;
    size_t word = 0;
    for (size_t i = 0; i < voice.size(); ++i) {
        worst = std::max(worst, std::abs(toSeconds(words[word].start - p.settings.frameToTime(voice[i].start))));
        word += size_t(story::countWords(s.scenes()[qsizetype(i)].toMap()["narration"].toString().toStdString()));
    }
    std::printf("mayor distancia al corte %.2f s | ", worst);
    std::printf("creado en %.0f s | dura %.1f s\n", clock.restart() / 1000.0, toSeconds(p.durationTime()));
    REQUIRE(project.saveAs(QUrl::fromLocalFile(folder + "/guion.mxproj")));
    exporting::ExportSettings settings;
    settings.path = folder + "/guion.mp4";
    settings.width = p.settings.width;
    settings.height = p.settings.height;
    std::atomic<bool> cancel{false};
    QString error;
    const bool exported = exporting::Exporter().run(p, settings, cancel, {}, &error);
    INFO(error.toStdString());
    CHECK(exported);
}
