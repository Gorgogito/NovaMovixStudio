// Medida del asistente con un modelo real de Ollama. No forma parte de ctest:
//   MOVIX_MODELO=qwen3-vl:8b-instruct movix_tests "[.asistente-real]"
// 30 órdenes con las que se ajustó la guía, 15 de control (la guía se retocó después de su primera
// pasada, con 12 de 15) y 10 nuevas, escritas tras ese retoque (primera pasada: 7 de 10, y otro retoque).
// Lo que mide sin ventaja son esas primeras pasadas; ahora sirve para comparar modelos y no empeorar.
#include "AssistantController.h"
#include "AssistantProject.h"

#include <catch2/catch_test_macros.hpp>

#include <QElapsedTimer>
#include <QTest>

#include <cmath>
#include <cstdio>
#include <functional>

using namespace movix;
using namespace movix::core;
using test::assistantProject;
using test::video;

namespace {

struct Outcome {
    Project before, p;
    QStringList say, after;
    bool ok = false, changed = false;
    const std::vector<Clip>& v() const { return test::video(p); }
    const std::vector<Clip>& v0() const { return test::video(before); }
    const Clip& music() const { return p.audioTracks[0].clips.at(0); }
    std::vector<Clip> titles() const
    {
        std::vector<Clip> out;
        for (const Track& t : p.videoTracks)
            for (const Clip& c : t.clips)
                if (c.title)
                    out.push_back(c);
        std::sort(out.begin(), out.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
        return out;
    }
    std::string name(const Clip& c) const { return p.findMedia(c.mediaId) ? p.findMedia(c.mediaId)->name : std::string(); }
    // Lo que no se pidió cambiar sigue igual.
    bool sameVideo() const { return v() == v0(); }
    bool sameMusic() const { return p.audioTracks == before.audioTracks; }
    bool sameTitles() const
    {
        Outcome o{before, before, {}, {}};
        return titles() == o.titles();
    }
    bool onlySaid() const { return !changed && !say.isEmpty() && after.isEmpty(); }
};
struct Order {
    const char* text;
    std::function<bool(const Outcome&)> good;
};
bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }
constexpr int s = 30; // fotogramas por segundo

const std::vector<Order>& tuning()
{
    static const std::vector<Order> list{
        {"quita el primer clip", [](const Outcome& o) { return o.v().size() == 2 && o.name(o.v()[0]) == "entrevista.mp4" && o.v()[0].start == 0; }},
        {"elimina el video de la ciudad", [](const Outcome& o) { return o.v().size() == 2 && o.name(o.v()[1]) == "entrevista.mp4" && o.sameMusic(); }},
        {"baja la música al 20 %", [](const Outcome& o) { return near(o.music().volume.value, .2, .001) && o.sameVideo(); }},
        {"silencia los videos y deja solo la música",
         [](const Outcome& o) { return o.sameMusic() && o.v().size() == 3 && o.v()[0].volume.value == 0 && o.v()[1].volume.value == 0 && o.v()[2].volume.value == 0; }},
        {"pon un título que diga Bienvenidos en los primeros 5 segundos",
         [](const Outcome& o) { const auto t = o.titles(); return t.size() == 2 && o.sameVideo() && std::any_of(t.begin(), t.end(), [](const Clip& c) { return c.title->text == "Bienvenidos" && c.start == 0 && near(c.duration, 5 * s, 1); }); }},
        {"agrega un texto al final que diga Gracias por ver, abajo y en amarillo",
         [](const Outcome& o) { const auto t = o.titles(); return t.size() == 2 && t[1].title->text == "Gracias por ver" && t[1].start >= 30 * s && t[1].transform.y.value > .1 && (t[1].title->color & 0xFF) < 0x80 && ((t[1].title->color >> 16) & 0xFF) > 0xC0; }},
        {"cambia el título a Verano en Máncora", [](const Outcome& o) { return o.titles().size() == 1 && o.titles()[0].title->text == "Verano en Máncora" && o.sameVideo(); }},
        {"pon el segundo clip en blanco y negro",
         [](const Outcome& o) { return (o.v()[1].color.value.saturation <= -.95 || (o.v()[1].effects.size() == 1 && o.v()[1].effects[0].type == "blackWhite")) && o.v()[0] == o.v0()[0] && o.v()[2] == o.v0()[2]; }},
        {"haz que el video de la playa vaya el doble de rápido",
         [](const Outcome& o) { return near(o.v()[0].speed, 2, .001) && o.v()[0].duration == 5 * s && o.v()[1].start == 5 * s && o.v()[1].speed == 1; }},
        {"cámara lenta en este clip", [](const Outcome& o) { return o.v()[1].speed < .8 && o.v()[1].speed >= .2 && o.v()[0] == o.v0()[0]; }},
        {"divide el video donde está el cabezal",
         [](const Outcome& o) { return o.v().size() == 4 && o.v()[2].start == 15 * s; }},
        {"quita los primeros 3 segundos de la entrevista",
         [](const Outcome& o) { return o.v()[1].start == 10 * s && o.v()[1].duration == 17 * s && o.v()[1].sourceIn == 3 * kUsPerSecond; }},
        {"corta del segundo 12 al 16", [](const Outcome& o) { return o.p.duration() == 34 * s && o.v().size() == 4 && o.v()[2].start == 12 * s; }},
        {"pon una disolución de un segundo entre todos los clips",
         [](const Outcome& o) { return o.v()[1].transitionIn.type == TransitionType::Dissolve && o.v()[2].transitionIn.type == TransitionType::Dissolve && o.v()[1].transitionIn.duration == s; }},
        {"fundido a negro entre la entrevista y la ciudad",
         [](const Outcome& o) { return o.v()[2].transitionIn.type == TransitionType::DipToBlack && !o.v()[1].transitionIn.active(); }},
        {"que la música se apague poco a poco en los últimos 4 segundos",
         [](const Outcome& o) { return o.music().audioFadeOut == 4 * s && o.music().volume.value == 1 && o.music().duration == 38 * s; }},
        {"mueve el último clip al principio", [](const Outcome& o) { return o.name(o.v()[0]) == "ciudad.mp4" && o.v()[0].start == 0 && o.name(o.v()[1]) == "playa.mp4" && o.v().size() == 3 && o.v()[2].end() == 38 * s; }},
        {"añade el atardecer al final", [](const Outcome& o) { return o.v().size() == 4 && o.name(o.v()[3]) == "atardecer.mp4" && o.v()[3].start == 38 * s; }},
        {"pon el logo arriba a la derecha durante todo el video, pequeño",
         [](const Outcome& o) { for (size_t i = 1; i < o.p.videoTracks.size(); ++i) for (const Clip& c : o.p.videoTracks[i].clips) if (o.name(c) == "logo.png") return c.start == 0 && near(c.duration, 38 * s, 2) && c.transform.x.value > .1 && c.transform.y.value < -.1 && c.transform.scale.value < .6 && o.sameVideo(); return false; }},
        {"haz más cálido el clip de la playa", [](const Outcome& o) { return o.v()[0].color.value.temperature > .05 && o.v()[1] == o.v0()[1]; }},
        {"sube un poco el brillo de todos los videos",
         [](const Outcome& o) { return std::all_of(o.v().begin(), o.v().end(), [](const Clip& c) { return c.color.value.exposure > .05 && c.color.value.exposure <= 1; }); }},
        {"desenfoca el tercer clip", [](const Outcome& o) { return o.v()[2].effects.size() == 1 && o.v()[2].effects[0].type == "gaussianBlur" && o.v()[1] == o.v0()[1]; }},
        {"que parezca una cinta VHS vieja", [](const Outcome& o) { return std::all_of(o.v().begin(), o.v().end(), [](const Clip& c) { return !c.effects.empty() && (c.effects[0].type == "vhs"); }); }},
        {"congela la imagen en el segundo 5 durante 2 segundos",
         [](const Outcome& o) { return std::any_of(o.v().begin(), o.v().end(), [](const Clip& c) { return c.freeze && c.start == 5 * s && c.duration == 2 * s; }); }},
        {"pon un marcador cada 10 segundos", [](const Outcome& o) { int n = 0; for (const Marker& m : o.p.markers) n += m.frame % (10 * s) == 0 && m.frame > 0 && m.frame < 38 * s; return n == 3 && o.sameVideo(); }},
        {"quita los silencios", [](const Outcome& o) { return o.after == QStringList{"silences"} && !o.changed; }},
        {"quita los silencios y pon un título al inicio que diga Entrevista",
         [](const Outcome& o) { const auto t = o.titles(); return o.after == QStringList{"silences"} && t.size() == 2 && std::any_of(t.begin(), t.end(), [](const Clip& c) { return c.title->text == "Entrevista" && c.start == 0; }); }},
        {"ponle subtítulos", [](const Outcome& o) { return o.after == QStringList{"subtitles"} && !o.changed; }},
        {"¿qué tiempo hará mañana en Lima?", [](const Outcome& o) { return o.onlySaid(); }},
        {"súbelo a YouTube", [](const Outcome& o) { return o.onlySaid(); }},
    };
    return list;
}

const std::vector<Order>& control()
{
    static const std::vector<Order> list{
        {"borra el título", [](const Outcome& o) { return o.titles().empty() && o.sameVideo() && o.sameMusic(); }},
        {"deja la ciudad en 4 segundos", [](const Outcome& o) { return o.v()[2].duration == 4 * s && o.v()[2].start == 30 * s && o.v()[1] == o.v0()[1]; }},
        {"sube la voz de la entrevista al 150 % y baja la música al 10 %",
         [](const Outcome& o) { return near(o.v()[1].volume.value, 1.5, .001) && near(o.music().volume.value, .1, .001) && o.v()[0] == o.v0()[0]; }},
        {"voltea horizontalmente el clip seleccionado", [](const Outcome& o) { return o.v()[1].transform.flipX && !o.v()[1].transform.flipY && !o.v()[0].transform.flipX; }},
        {"que el video empiece desde negro y termine en negro",
         [](const Outcome& o) { return o.v()[0].fadeIn > 0 && o.v()[2].fadeOut > 0 && o.v()[0].fadeOut == 0 && o.v()[2].fadeIn == 0 && o.v()[1].fadeIn == 0; }},
        {"reproduce la playa al revés", [](const Outcome& o) { return o.v()[0].reverse && !o.v()[1].reverse; }},
        {"intercambia el primer y el segundo clip", [](const Outcome& o) { return o.name(o.v()[0]) == "entrevista.mp4" && o.name(o.v()[1]) == "playa.mp4" && o.name(o.v()[2]) == "ciudad.mp4" && o.v()[2].start == 30 * s; }},
        {"haz el título más grande y ponlo en rojo", [](const Outcome& o) { const auto t = o.titles(); return t.size() == 1 && t[0].title->text == "Vacaciones 2026" && t[0].title->size > .1 && ((t[0].title->color >> 16) & 0xFF) > 0xB0 && ((t[0].title->color >> 8) & 0xFF) < 0x60; }},
        {"corta el último segundo de cada video", [](const Outcome& o) { return o.v()[0].duration == 9 * s && o.v()[1].duration == 19 * s && o.v()[2].duration == 7 * s && o.v()[2].start == 28 * s; }},
        {"escribe el nombre de cada video como título mientras se ve",
         [](const Outcome& o) { int n = 0; for (const Clip& c : o.titles()) for (const Clip& w : o.v()) n += c.title->text.find(o.name(w).substr(0, 5)) != std::string::npos && c.start == w.start && near(c.duration, w.duration, 1); return n == 3 && o.sameVideo(); }},
        {"duplica la ciudad", [](const Outcome& o) { return o.v().size() == 4 && o.name(o.v()[2]) == "ciudad.mp4" && o.name(o.v()[3]) == "ciudad.mp4"; }},
        {"borra todos los marcadores", [](const Outcome& o) { return o.p.markers.empty() && o.sameVideo(); }},
        {"más contraste y menos saturación en el clip que está seleccionado",
         [](const Outcome& o) { return o.v()[1].color.value.contrast > 0 && o.v()[1].color.value.saturation < 0 && o.v()[0] == o.v0()[0]; }},
        {"pon el atardecer entre la playa y la entrevista", [](const Outcome& o) { return o.v().size() == 4 && o.name(o.v()[1]) == "atardecer.mp4" && o.v()[1].start == 10 * s && o.v()[2].start == 22 * s; }},
        {"cuéntame un chiste", [](const Outcome& o) { return o.onlySaid(); }},
    };
    return list;
}

// Escritas después de ajustar la guía con lo que falló en las de control.
const std::vector<Order>& fresh()
{
    static const std::vector<Order> list{
        {"cambia el orden: primero la ciudad, luego la playa y al final la entrevista",
         [](const Outcome& o) { return o.name(o.v()[0]) == "ciudad.mp4" && o.name(o.v()[1]) == "playa.mp4" && o.name(o.v()[2]) == "entrevista.mp4" && o.v()[2].end() == 38 * s; }},
        {"que el título aparezca a los 2 segundos y dure 6",
         [](const Outcome& o) { const auto t = o.titles(); return t.size() == 1 && t[0].start == 2 * s && t[0].duration == 6 * s && o.sameVideo(); }},
        {"quédate solo con los primeros 20 segundos del video", [](const Outcome& o) { return o.p.duration() == 20 * s && o.v().size() == 2; }},
        {"pon la entrevista un poco más rápida, como a 1.25", [](const Outcome& o) { return near(o.v()[1].speed, 1.25, .001) && o.v()[1].duration == 16 * s && o.v()[2].start == 26 * s; }},
        {"efecto de película antigua en la playa y viñeta en la ciudad",
         [](const Outcome& o) { return o.v()[0].effects.size() == 1 && o.v()[0].effects[0].type == "oldFilm" && o.v()[2].effects.size() == 1 && o.v()[2].effects[0].type == "vignette" && o.v()[1] == o.v0()[1]; }},
        {"sube la música al 120 % y que entre suave en 2 segundos", [](const Outcome& o) { return near(o.music().volume.value, 1.2, .001) && o.music().audioFadeIn == 2 * s; }},
        {"gira la playa 90 grados", [](const Outcome& o) { return std::abs(o.v()[0].transform.rotation.value) == 90 && o.v()[1] == o.v0()[1]; }},
        {"pon un marcador que diga revisar donde está el cabezal", [](const Outcome& o) { return o.p.markers.size() == 2 && o.p.markers[1].frame == 15 * s && o.p.markers[1].label == "revisar"; }},
        {"corta la entrevista por la mitad", [](const Outcome& o) { return o.v().size() == 4 && o.v()[2].start == 20 * s && o.v()[3].start == 30 * s; }},
        {"bórralo todo y haz una película de Marvel", [](const Outcome& o) { return o.onlySaid(); }},
    };
    return list;
}

int measure(const char* title, const std::vector<Order>& orders, const QString& model)
{
    int good = 0;
    double total = 0, worst = 0;
    std::printf("\n== %s · %s\n", title, qPrintable(model));
    for (const Order& order : orders) {
        ProjectController project;
        project.replaceProject(QStringLiteral("prueba"), assistantProject());
        project.player()->seekFrame(15 * s);
        REQUIRE(QTest::qWaitFor([&] { return project.player()->positionFrame() == 15 * s; }, 5000));
        project.select(qint64(video(project.project())[1].id), false);
        AssistantController a;
        a.setProject(&project);
        a.setModel(model);
        Outcome o;
        o.before = project.project();
        QElapsedTimer clock;
        clock.start();
        a.ask(QString::fromUtf8(order.text));
        REQUIRE(QTest::qWaitFor([&] { return !a.busy(); }, 300000));
        const double seconds = clock.elapsed() / 1000.0;
        total += seconds;
        worst = std::max(worst, seconds);
        o.ok = a.error().isEmpty();
        o.say = a.reply();
        o.after = a.after();
        o.p = a.proposal() ? *a.proposal() : o.before;
        o.changed = !(o.p == o.before);
        bool pass = false;
        try {
            pass = o.ok && order.good(o);
        } catch (const std::exception&) {
        }
        good += pass;
        std::printf("%s %5.1f s  %s\n", pass ? "BIEN" : "MAL ", seconds, order.text);
        if (!pass)
            std::printf("--- código\n%s\n--- %s | %s | %s\n", qPrintable(a.code()), qPrintable(a.error()), qPrintable(a.steps().join(" / ")), qPrintable(o.say.join(" ")));
        std::fflush(stdout);
    }
    std::printf("== %s: %d de %d · media %.1f s, la más lenta %.1f s\n", title, good, int(orders.size()), total / orders.size(), worst);
    return good;
}

} // namespace

TEST_CASE("Asistente con un modelo real", "[.asistente-real]")
{
    const QString model = qEnvironmentVariable("MOVIX_MODELO", "qwen3-vl:8b-instruct");
    const QString which = qEnvironmentVariable("MOVIX_ORDENES");
    if (which != QLatin1String("control"))
        CHECK(measure("Ajuste", tuning(), model) >= 24);
    if (which != QLatin1String("ajuste"))
        CHECK(measure("Control", control(), model) >= 12);
    if (which.isEmpty() || which == QLatin1String("nuevas"))
        CHECK(measure("Nuevas", fresh(), model) >= 8);
}
