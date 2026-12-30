// Asistente: las funciones que usa el modelo (ayudas.js) y cómo se lee su respuesta.
#include "AssistantController.h"
#include "AssistantProject.h"
#include "ScriptHost.h"
#include "ai/ChatServer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

using namespace movix;
using namespace movix::core;
using test::assistantProject;
using test::video;

namespace {

app::AssistantResult run(Project& p, const char* code)
{
    const Id chosen = video(p)[1].id;
    auto r = app::runAssistant(QString::fromUtf8(code), p, 15 * 30, {chosen});
    INFO(r.script.error.toStdString());
    CHECK(p.validate());
    return r;
}

} // namespace

TEST_CASE("Asistente: el estado que se le da al modelo", "[scripts][assistant]")
{
    const Project p = assistantProject();
    const std::string text = app::describeForAssistant(p, 450, {video(p)[1].id}).toStdString();
    INFO(text);
    CHECK(text.find("duration 38 s. Playhead at 15 s") != std::string::npos);
    CHECK(text.find("[1] \"entrevista.mp4\" 10-30 s, track V1, SELECTED") != std::string::npos);
    CHECK(text.find("\"logo.png\" (image)") != std::string::npos);
    CHECK(text.find("12 s \"ola\"") != std::string::npos);
    CHECK(text.find("D:\\") == std::string::npos); // nombres, no rutas
}

TEST_CASE("Asistente: cada función edita y lo cuenta", "[scripts][assistant]")
{
    Project p = assistantProject();
    SECTION("Quitar cierra el hueco")
    {
        const auto r = run(p, "remove(clips(\"video\")[0])");
        REQUIRE(r.script.ok);
        CHECK(video(p).size() == 2);
        CHECK(video(p)[0].start == 0);
        CHECK(r.steps == QStringList{"Eliminar «playa.mp4» (0:00)"});
    }
    SECTION("Recortar el principio y el final")
    {
        REQUIRE(run(p, "trimStart(clips('video')[0], 2); trimEnd(clips('video')[1], 5)").script.ok);
        CHECK(video(p)[0].duration == 8 * 30);
        CHECK(video(p)[0].sourceIn == 2 * kUsPerSecond);
        CHECK(video(p)[1].start == 8 * 30);
        CHECK(video(p)[1].duration == 15 * 30);
        CHECK(video(p)[2].start == 23 * 30);
    }
    SECTION("Ralentizar y acelerar mueven lo que sigue")
    {
        REQUIRE(run(p, "setSpeed(clips('video')[0], 0.5)").script.ok);
        CHECK(video(p)[0].duration == 20 * 30);
        CHECK(video(p)[1].start == 20 * 30);
        REQUIRE(run(p, "setSpeed(clips('video')[1], 2)").script.ok);
        CHECK(video(p)[1].duration == 10 * 30);
        CHECK(video(p)[2].start == 30 * 30);
    }
    SECTION("Cambiar el orden y duplicar")
    {
        REQUIRE(run(p, "reorder(clips('video')[2], 0)").script.ok);
        CHECK(p.findMedia(video(p)[0].mediaId)->name == "ciudad.mp4");
        CHECK(video(p)[0].start == 0);
        CHECK(video(p)[1].start == 8 * 30);
        CHECK(video(p)[2].end() == 38 * 30);
        REQUIRE(run(p, "duplicate(clips('video')[0])").script.ok);
        REQUIRE(video(p).size() == 4);
        CHECK(video(p)[1].start == 8 * 30);
        CHECK(video(p)[3].end() == 46 * 30);
    }
    SECTION("Orden completo, quedarse con un tramo y mover un título")
    {
        const auto r = run(p, "const v = clips('video'); setOrder([v[2], v[0], v[1]]); editTitle(clips('title')[0], {start: 2, duration: 6}); keepOnly(4, 20)");
        INFO(r.script.error.toStdString());
        REQUIRE(r.script.ok);
        REQUIRE(video(p).size() == 3);
        CHECK(p.findMedia(video(p)[0].mediaId)->name == "ciudad.mp4");
        CHECK(p.findMedia(video(p)[1].mediaId)->name == "playa.mp4");
        CHECK(video(p)[1].start == 4 * 30);
        CHECK(p.duration() == 16 * 30);
        CHECK(p.videoTracks[1].clips[0].duration == 4 * 30); // de 2-8 a 0-4 s
        CHECK(r.steps == QStringList{"Ordenar: «ciudad.mp4», «playa.mp4», «entrevista.mp4»", "Cambiar el título «Vacaciones 2026» (0:00): de 0:02 a 0:08",
                                     "Dejar solo de 0:04 a 0:20 en todas las pistas"});
    }
    SECTION("Intercambiar")
    {
        const auto r = run(p, "swap(clips('video')[2], clips('video')[0]); transition(clips('video')[1], clips('video')[0], 'black', 1)");
        REQUIRE(r.script.ok);
        CHECK(p.findMedia(video(p)[0].mediaId)->name == "ciudad.mp4");
        CHECK(p.findMedia(video(p)[1].mediaId)->name == "entrevista.mp4");
        CHECK(p.findMedia(video(p)[2].mediaId)->name == "playa.mp4");
        CHECK(video(p)[2].end() == 38 * 30);
        CHECK(video(p)[1].transitionIn.type == TransitionType::DipToBlack);
        CHECK(r.steps.size() == 2);
    }
    SECTION("Sonido, imagen y color")
    {
        const auto r = run(p, R"(
            setVolume(clips("audio"), 30)
            audioFade(clips("audio"), 0, 3)
            fade(clips("video")[0], 1, 0)
            color(selected(), { brightness: 25, saturation: -100 })
            effect(clips("video")[2], "gaussianBlur", 60)
            allTransitions("dissolve", 1)
            setScale(clips("video")[0], 50)
            setPosition(clips("video")[0], "top-right")
            flip(clips("video")[0], "horizontal")
        )");
        REQUIRE(r.script.ok);
        CHECK(p.audioTracks[0].clips[0].volume.value == Catch::Approx(0.3));
        CHECK(p.audioTracks[0].clips[0].audioFadeOut == 90);
        CHECK(video(p)[0].fadeIn == 30);
        CHECK(video(p)[1].color.value.exposure == Catch::Approx(0.5));
        CHECK(video(p)[1].color.value.saturation == Catch::Approx(-1));
        REQUIRE(video(p)[2].effects.size() == 1);
        CHECK(video(p)[2].effects[0].params.at("radius").value == Catch::Approx(60));
        CHECK(video(p)[1].transitionIn.type == TransitionType::Dissolve);
        CHECK(video(p)[2].transitionIn.duration == 30);
        CHECK(video(p)[0].transform.x.value > 0.2);
        CHECK(video(p)[0].transform.y.value < -0.2);
        CHECK(video(p)[0].transform.flipX);
        CHECK(r.steps.size() == 10);
    }
    SECTION("Títulos, biblioteca, marcadores y congelar")
    {
        const auto r = run(p, R"(
            const color = "#FFD23F" // se llama como una función: no debe chocar
            addTitle("Fin", { start: info().duration - 3, duration: 3, size: "big", color, position: "bottom" })
            editTitle(clips("title")[0], { text: "Verano" })
            addMedia("Atardecer")
            addMedia("logo", { at: 0, duration: 5, overlay: true })
            addMarker(20, "aquí")
            freeze(5, 2)
            say("Listo")
            removeSilences()
        )");
        INFO(r.script.error.toStdString());
        REQUIRE(r.script.ok);
        CHECK(p.videoTracks[1].clips[0].title->text == "Verano");
        CHECK(p.markers.size() == 2);
        CHECK(p.findMedia(video(p).back().mediaId)->name == "atardecer.mp4");
        CHECK(p.videoTracks.size() == 3); // el logo, encima del título
        CHECK(p.duration() == (38 + 12 + 2) * 30);
        CHECK(r.say == QStringList{"Listo"});
        CHECK(r.after == QStringList{"silences"});
    }
}

TEST_CASE("Asistente: los errores se explican y movix no está al alcance", "[scripts][assistant]")
{
    Project p = assistantProject();
    CHECK(run(p, "remove(clips(\"video\")[9])").script.error.contains("Expected a clip"));
    CHECK(run(p, "effect(clips(\"video\"), \"magia\")").script.error.contains("gaussianBlur"));
    CHECK(run(p, "transition(clips(\"video\")[0], clips(\"title\")[0], \"dissolve\", 1)").script.error.contains("right before"));
    CHECK(run(p, "movix.tracks()").script.error.contains("movix"));
    CHECK(run(p, "setVolume(clips(\"audio\"), 9000)").script.error.contains("400"));
    CHECK(run(p, "color(clips(\"video\")[0], { saturation: 0 })").script.error.contains("blackWhite"));
    p.videoTracks[0].locked = true;
    CHECK(run(p, "remove(clips(\"video\")[0])").script.error.contains("locked"));
    CHECK_FALSE(run(p, "while (true) {}").script.ok);
}

namespace {

// Hace de Ollama: contesta por orden lo que se le prepara.
struct FakeOllama {
    QTcpServer server;
    QStringList answers;
    QList<QJsonObject> requests;
    bool silent = false; // no contesta
    int dropped = 0;     // conexiones que cerró el cliente

    FakeOllama()
    {
        REQUIRE(server.listen(QHostAddress::LocalHost));
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket* s = server.nextPendingConnection();
            auto data = std::make_shared<QByteArray>();
            QObject::connect(s, &QTcpSocket::readyRead, &server, [this, s, data] {
                *data += s->readAll();
                const qsizetype end = data->indexOf("\r\n\r\n");
                const qsizetype at = data->left(std::max<qsizetype>(0, end)).toLower().indexOf("content-length:");
                const qsizetype length = at < 0 ? 0 : data->mid(at + 15, data->indexOf('\r', at) - at - 15).trimmed().toLongLong();
                if (end < 0 || data->size() < end + 4 + length)
                    return;
                QByteArray body = R"({"models": [{"name": "modelo:8b", "size": 5}]})";
                if (data->startsWith("POST")) {
                    requests.append(QJsonDocument::fromJson(data->mid(end + 4)).object());
                    if (silent)
                        return;
                    body = QJsonDocument(QJsonObject{{"message", QJsonObject{{"content", answers.isEmpty() ? QString("say('nada')") : answers.takeFirst()}}}}).toJson();
                }
                s->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
            QObject::connect(s, &QTcpSocket::disconnected, &server, [this] { dropped += silent; });
        });
    }
    ~FakeOllama() { server.disconnect(); }
    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort())); }
};

} // namespace

TEST_CASE("Asistente: propone, corrige sus errores y aplica en un paso", "[app][assistant]")
{
    FakeOllama ollama;
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    project.replaceProject("prueba", assistantProject());
    AssistantController a;
    a.setProject(&project);
    a.setAi(&ai);
    a.setAddress(ollama.url());
    a.checkServer();
    REQUIRE(QTest::qWaitFor([&] { return a.serverState() == "ready"; }, 5000));
    CHECK(a.models() == QStringList{"modelo:8b"});
    const Project before = project.project();
    const auto idle = [&] { return QTest::qWaitFor([&] { return !a.busy(); }, 5000); };

    SECTION("El error vuelve al modelo, y nada cambia hasta aceptar")
    {
        ollama.answers = {"```js\nremove(clips('video')[0]); noExiste()\n```", "```js\nremove(clips('video')[0])\nsetVolume(clips('audio'), 50)\n```"};
        a.ask("quita el primero y baja la música");
        CHECK(a.busy());
        CHECK(ai.busy()); // una sola tarea de IA a la vez
        REQUIRE(idle());
        CHECK_FALSE(ai.busy());
        REQUIRE(ollama.requests.size() == 2);
        CHECK(ollama.requests[1]["messages"].toArray().last()["content"].toString().contains("noExiste"));
        CHECK(a.steps() == QStringList{"Eliminar «playa.mp4» (0:00)", "Volumen de «musica.mp3» (0:00) al 50 %"});
        CHECK(project.project() == before);
        REQUIRE(a.apply());
        CHECK(video(project.project()).size() == 2);
        CHECK_FALSE(a.canApply());
        project.undo(); // los dos cambios, de una vez
        CHECK(project.project().videoTracks == before.videoTracks);
        CHECK(project.project().audioTracks == before.audioTracks);

        // La orden siguiente recuerda la anterior.
        ollama.answers = {"say('bien')"};
        a.ask("ahora más");
        REQUIRE(idle());
        CHECK(ollama.requests[2]["messages"].toArray().size() == 4);
        CHECK(a.reply() == QStringList{"bien"});
        CHECK_FALSE(a.canApply());
    }
    SECTION("Si el proyecto cambia entretanto, no se aplica")
    {
        ollama.answers = {"remove(clips('video')[0])"};
        a.ask("quita el primero");
        REQUIRE(idle());
        REQUIRE(a.canApply());
        Project other = before;
        edit::addMarkers(other, {30}, "x");
        project.replaceProject("otro", other);
        CHECK_FALSE(a.apply());
        CHECK(project.project() == other);
        CHECK_FALSE(a.error().isEmpty());
    }
    SECTION("Se rinde tras dos correcciones")
    {
        ollama.answers = {"a()", "b()", "c()", "d()"};
        a.ask("algo");
        REQUIRE(idle());
        CHECK(ollama.requests.size() == 3);
        CHECK_FALSE(a.error().isEmpty());
        CHECK_FALSE(a.canApply());
    }
    SECTION("Cancelar desde el progreso general corta la conexión")
    {
        ollama.silent = true;
        a.ask("algo");
        REQUIRE(QTest::qWaitFor([&] { return ollama.requests.size() == 1; }, 5000));
        ai.cancel();
        CHECK_FALSE(a.busy());
        CHECK_FALSE(ai.busy());
        CHECK(QTest::qWaitFor([&] { return ollama.dropped == 1; }, 5000));
    }
}

TEST_CASE("Asistente: modelos locales y código de la respuesta", "[assistant]")
{
    const auto tags = QJsonDocument::fromJson(R"({"models": [
        {"name": "chico:1b", "size": 10, "capabilities": ["completion"]},
        {"name": "vectores", "size": 5, "capabilities": ["embedding"]},
        {"name": "enorme:cloud", "size": 1, "capabilities": ["completion"]},
        {"name": "lejano", "size": 1, "remote_host": "https://ollama.com"},
        {"name": "grande:8b", "size": 90}]})").object();
    CHECK(ai::parseChatModels(tags) == QStringList{"grande:8b", "chico:1b"});
    CHECK(ai::extractCode("Claro:\n```js\nremove(selected())\n```\nListo") == "remove(selected())");
    CHECK(ai::extractCode("<think>```js\nno()\n```</think>say(\"hola\")") == "say(\"hola\")");
    CHECK(ai::extractCode("```javascript\nsplitAll(3)") == "splitAll(3)");
}
