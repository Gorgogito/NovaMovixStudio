#include "AiController.h"
#include "ProjectController.h"
#include "TestMedia.h"
#include "ai/PlanarTrack.h"
#include "core/Edits.h"
#include "core/Homography.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"
#include "engine/MediaImport.h"
#include "export/Exporter.h"

#include <QImage>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>
#include <QTemporaryDir>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace movix;

namespace {

constexpr int kW = 480, kH = 270;

// Esquinas (píxeles) del plano en el fotograma `k`: se desplaza, crece, gira y se inclina.
ai::PlaneQuad truthAt(int k)
{
    const double cx = 240 + 1.5 * k, cy = 135 + 0.6 * k;
    const double hw = 110 * (1 + 0.004 * k), hh = 70 * (1 + 0.004 * k);
    const double a = 0.01 * k, ca = std::cos(a), sa = std::sin(a);
    const double lx[4] = {-hw, hw, hw, -hw}, ly[4] = {-hh, -hh, hh, hh};
    ai::PlaneQuad q;
    for (size_t i = 0; i < 4; ++i) {
        // La perspectiva: el borde de arriba se estrecha 0,3 px por fotograma a cada lado.
        double x = lx[i] * (ly[i] < 0 ? 1.0 - 0.0025 * k : 1.0), y = ly[i];
        q.x[i] = cx + x * ca - y * sa;
        q.y[i] = cy + x * sa + y * ca;
    }
    return q;
}

double texture(double u, double v)
{
    const double blobs = 45 * std::sin(17 * u + 3 * std::sin(11 * v)) + 40 * std::sin(23 * v + 5 * u) + 25 * std::sin(41 * u * v + 2);
    return std::clamp(128 + blobs, 0.0, 255.0);
}

ai::GrayImage render(const ai::PlaneQuad& q)
{
    ai::GrayImage g;
    g.w = kW;
    g.h = kH;
    g.v.resize(size_t(kW) * size_t(kH));
    const core::Mat3 h = core::squareToQuad(q.x, q.y);
    core::Mat3 inv{};
    REQUIRE(core::invert(h, inv));
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x) {
            double u, v, w;
            core::project(inv, x, y, u, v, w);
            u /= w;
            v /= w;
            const bool inside = u >= 0 && u <= 1 && v >= 0 && v <= 1;
            g.v[size_t(y) * kW + size_t(x)] = float(inside ? texture(u, v) : 100 + 25 * std::sin(x / 9.0) + 25 * std::sin(y / 7.0));
        }
    return g;
}

ai::PlaneQuad fractions(const ai::PlaneQuad& px)
{
    ai::PlaneQuad q;
    for (size_t i = 0; i < 4; ++i) {
        q.x[i] = px.x[i] / kW;
        q.y[i] = px.y[i] / kH;
    }
    return q;
}

double cornerError(const ai::PlaneQuad& got, const ai::PlaneQuad& truthPx)
{
    double worst = 0;
    for (size_t i = 0; i < 4; ++i)
        worst = std::max(worst, std::hypot(got.x[i] * kW - truthPx.x[i], got.y[i] * kH - truthPx.y[i]));
    return worst;
}

core::Id placeBall(core::Project& p)
{
    std::string error;
    auto item = engine::probeMediaItem(test::mediaPath("subject_ball.mp4"), &error);
    INFO(error);
    REQUIRE(item);
    p.settings.width = 640;
    p.settings.height = 360;
    p.settings.frameRate = {30, 1};
    const core::Id media = core::edit::addMedia(p, *item);
    const core::Id clip = core::edit::placeClip(p, p.videoTracks[0].id, media, 0);
    REQUIRE(clip != core::kNoId);
    return clip;
}

} // namespace

TEST_CASE("Seguimiento planar: sigue un plano que se mueve, gira y se inclina", "[ai][planar]")
{
    ai::PlaneTracker tracker(render(truthAt(0)), fractions(truthAt(0)));
    double worst = 0, sum = 0;
    float lowest = 1;
    constexpr int kFrames = 40;
    for (int k = 1; k <= kFrames; ++k) {
        float confidence = 0;
        const ai::PlaneQuad got = tracker.update(render(truthAt(k)), &confidence);
        const double e = cornerError(got, truthAt(k));
        worst = std::max(worst, e);
        sum += e;
        lowest = std::min(lowest, confidence);
    }
    INFO("error máximo " << worst << " px, medio " << sum / kFrames << " px, confianza mínima " << lowest);
    CHECK(worst < 2.0);
    CHECK(sum / kFrames < 1.0);
    CHECK(lowest > 0.9f);

    // Si el plano desaparece (otra imagen), la confianza baja y las esquinas se quedan donde estaban.
    ai::PlaneTracker lost(render(truthAt(0)), fractions(truthAt(0)));
    ai::GrayImage noise = render(truthAt(0));
    for (size_t i = 0; i < noise.v.size(); ++i)
        noise.v[i] = float((i * 2654435761u >> 7) & 255);
    float confidence = 1;
    const ai::PlaneQuad kept = lost.update(noise, &confidence);
    CHECK(confidence < 0.3f);
    CHECK(cornerError(kept, truthAt(0)) < 1e-6);
}

TEST_CASE("Clavado a un plano: se guarda, se interpola y acompaña a las divisiones", "[core][planar]")
{
    auto p = core::Project::createDefault();
    const core::Id clip = placeBall(p);

    core::PlanarPin pin;
    core::PinKey a, b;
    a.frame = 0;
    a.corners = {0.2, 0.2, 0.6, 0.2, 0.6, 0.6, 0.2, 0.6};
    b.frame = 10;
    b.corners = {0.4, 0.2, 0.8, 0.2, 0.8, 0.6, 0.4, 0.6};
    pin.keys = {b, a}; // desordenadas
    REQUIRE(core::edit::setPlanarPin(p, clip, pin));
    CHECK(p.findClip(clip)->pin.keys.front().frame == 0);
    CHECK_FALSE(core::edit::setPlanarPin(p, clip, p.findClip(clip)->pin));
    CHECK(p.findClip(clip)->pin.at(5)[0] == Catch::Approx(0.3));
    CHECK(p.findClip(clip)->pin.at(-4)[0] == Catch::Approx(0.2));
    CHECK(p.findClip(clip)->pin.at(99)[0] == Catch::Approx(0.4));

    auto layers = core::videoLayersAt(p, 5);
    REQUIRE(layers.size() == 1);
    CHECK(layers[0].pinned);
    CHECK(layers[0].pin[0] == Catch::Approx(0.3));

    core::PlanarPin off = p.findClip(clip)->pin;
    off.enabled = false;
    REQUIRE(core::edit::setPlanarPin(p, clip, off));
    CHECK_FALSE(core::videoLayersAt(p, 5)[0].pinned);

    const auto loaded = core::deserializeProject(core::serializeProject(p, "C:/no/existe.mxproj"), "C:/no/existe.mxproj");
    REQUIRE(loaded.project);
    CHECK(loaded.project->findClip(clip)->pin == p.findClip(clip)->pin);

    // Al dividir, la parte derecha conserva el mismo movimiento en su propio tiempo.
    core::PlanarPin on = off;
    on.enabled = true;
    REQUIRE(core::edit::setPlanarPin(p, clip, on));
    const core::Id right = core::edit::splitClip(p, clip, 4);
    REQUIRE(right != core::kNoId);
    CHECK(p.findClip(right)->pin.at(1)[0] == Catch::Approx(p.findClip(clip)->pin.at(5)[0]));

    // Con claves no válidas no se guarda nada.
    core::PlanarPin bad;
    core::PinKey k;
    k.corners = {std::nan(""), 0, 0, 0, 0, 0, 0, 0};
    bad.keys = {k};
    REQUIRE(core::edit::setPlanarPin(p, clip, bad)); // quita las claves
    CHECK(p.findClip(clip)->pin.keys.empty());
}

TEST_CASE("Clavado a un plano: el compositor deforma la imagen con perspectiva", "[render][planar]")
{
    auto p = core::Project::createDefault();
    const core::Id clip = placeBall(p);
    core::PlanarPin pin;
    core::PinKey key;
    // Trapecio: el borde de arriba es la mitad de ancho que el de abajo.
    key.corners = {0.35, 0.2, 0.65, 0.2, 0.9, 0.8, 0.1, 0.8};
    pin.keys = {key};
    REQUIRE(core::edit::setPlanarPin(p, clip, pin));

    QTemporaryDir dir;
    const QString path = dir.filePath("clavado.png");
    QString message;
    REQUIRE(exporting::saveFrameImage(p, 3, path, &message));
    INFO(message.toStdString());
    QImage image(path);
    REQUIRE_FALSE(image.isNull());
    REQUIRE(image.width() == 640);
    auto lit = [&](double fx, double fy) {
        const QRgb c = image.pixel(int(fx * image.width()), int(fy * image.height()));
        return qRed(c) + qGreen(c) + qBlue(c) > 60;
    };
    CHECK(lit(0.5, 0.5));    // dentro
    CHECK(lit(0.15, 0.75));  // cerca de la esquina de abajo, dentro
    CHECK_FALSE(lit(0.15, 0.3)); // la izquierda de arriba queda fuera del trapecio
    CHECK_FALSE(lit(0.85, 0.3));
    CHECK_FALSE(lit(0.5, 0.1));  // por encima
    CHECK_FALSE(lit(0.5, 0.9));  // por debajo
    CHECK(lit(0.4, 0.25));   // justo dentro del borde de arriba
    CHECK_FALSE(lit(0.3, 0.25)); // justo fuera
}

TEST_CASE("Aplicación: pegar un clip a una tarjeta que avanza, crece y gira", "[ai][app][planar]")
{
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    QSignalSpy errors(&ai, &AiController::errorOccurred);
    QSignalSpy notices(&ai, &AiController::notice);

    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("subject_card.mp4"))),
                         QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("subject_ball.mp4")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && project.project().media.size() == 2; }, 15000));
    core::Id cardMedia = core::kNoId, ballMedia = core::kNoId;
    for (const auto& m : project.project().media)
        (m.name.find("card") != std::string::npos ? cardMedia : ballMedia) = m.id;
    REQUIRE(cardMedia != core::kNoId);
    REQUIRE(ballMedia != core::kNoId);
    REQUIRE(project.appendToTimeline(qint64(cardMedia)));

    core::Id overlay = core::kNoId;
    REQUIRE(project.applyEdit("Preparar", [&](core::Project& p) {
        p.settings.width = 640;
        p.settings.height = 360;
        p.settings.frameRate = {30, 1};
        const core::Id track = core::edit::addTrack(p, core::TrackKind::Video);
        overlay = core::edit::placeClip(p, track, ballMedia, 0);
        if (overlay == core::kNoId)
            return false;
        // Sobre la tarjeta tal como está en t = 0 (centro 200,180; 120 × 80 px).
        core::Clip* c = p.findClip(overlay);
        c->transform.x = core::Animated((200.0 - 320.0) / 640.0);
        c->transform.scale = core::Animated(120.0 / 640.0);
        return true;
    }));
    project.select(qint64(overlay), false);
    project.player()->seekFrame(0);

    ai.trackPlane();
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 60000));
    INFO((errors.isEmpty() ? QString() : errors.last().at(0).toString()).toStdString());
    REQUIRE(errors.isEmpty());
    const core::Clip* c = project.project().findClip(overlay);
    REQUIRE(c);
    REQUIRE(c->pin.active());
    CHECK(c->pin.keys.size() >= std::size_t(c->duration) - 2);
    CHECK(project.clipInfo(qint64(overlay))["pin"].toMap()["tracked"].toBool());

    // La tarjeta en t segundos está en (200 + 120 t, 180), a escala 1 + 0,4 t y girada 0,6 t rad.
    const double hw = 60.0, hh = 33.75; // el rectángulo del clip (640 × 360 reducido a 120 de ancho)
    const double lx[4] = {-hw, hw, hw, -hw}, ly[4] = {-hh, -hh, hh, hh};
    auto errorAt = [&](int frame) {
        const double t = frame / 30.0, k = 1 + 0.4 * t, a = 0.6 * t;
        const auto got = c->pin.at(frame);
        double worst = 0;
        for (size_t i = 0; i < 4; ++i) {
            const double x = 200 + 120 * t + k * (lx[i] * std::cos(a) - ly[i] * std::sin(a));
            const double y = 180 + k * (lx[i] * std::sin(a) + ly[i] * std::cos(a));
            worst = std::max(worst, std::hypot(got[2 * i] * 640 - x, got[2 * i + 1] * 360 - y));
        }
        return worst;
    };
    for (int f : {6, 12, 18, 27}) {
        INFO("fotograma " << f);
        CHECK(errorAt(f) < 5.0);
    }

    // Deshacer quita el clavado; rehacer lo devuelve; quitarlo y desactivarlo.
    project.undo();
    CHECK_FALSE(project.project().findClip(overlay)->pin.active());
    project.redo();
    REQUIRE(project.project().findClip(overlay)->pin.active());
    project.setPinEnabled(qint64(overlay), false);
    CHECK_FALSE(project.project().findClip(overlay)->pin.active());
    project.removePin(qint64(overlay));
    CHECK(project.project().findClip(overlay)->pin.keys.empty());

    // Sin un clip de video debajo, avisa.
    project.select(qint64(project.project().videoTracks[0].clips[0].id), false);
    errors.clear();
    ai.trackPlane();
    CHECK_FALSE(errors.isEmpty());
}
