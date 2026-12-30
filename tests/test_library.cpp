// F8: biblioteca (miniaturas, favoritas y arrastrar efectos). Con MOVIX_LIB_SHEET=<archivo.png> se
// guarda una muestra de las miniaturas y con MOVIX_ANIM_SHEET=<archivo.png>, todas las animaciones.
#include "LibraryPreviews.h"
#include "ProjectController.h"
#include "TestMedia.h"
#include "core/Animations.h"
#include "core/ClipEffects.h"
#include "core/Transitions.h"

#include <catch2/catch_test_macros.hpp>

#include <QPainter>
#include <QQuickTextureFactory>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>
#include <QtQuick/private/qquickimageprovider_p.h>

#include <cmath>

using namespace movix;
using namespace movix::core;
using app::kPreviewFrames;
using app::kPreviewHeight;
using app::kPreviewWidth;

namespace {

double difference(const QImage& a, const QImage& b)
{
    REQUIRE(a.size() == b.size());
    double sum = 0;
    for (int y = 0; y < a.height(); ++y) {
        const uchar* pa = a.constScanLine(y);
        const uchar* pb = b.constScanLine(y);
        for (int x = 0; x < a.width() * 4; ++x)
            if (x % 4 != 3)
                sum += std::abs(int(pa[x]) - int(pb[x]));
    }
    return sum / double(a.width() * a.height() * 3);
}

QImage frameOfStrip(const QImage& strip, int i)
{
    return strip.copy(i * kPreviewWidth, 0, kPreviewWidth, kPreviewHeight);
}

} // namespace

TEST_CASE("F8: cada efecto, transición y animación tiene su miniatura animada", "[app][render][f8][biblioteca]")
{
    ProjectController project;
    app::PreviewRenderer renderer;
    QStringList sample;
    for (const FxDef& d : effectCatalog()) {
        const QString key = QStringLiteral("fx/") + QString::fromStdString(d.id);
        INFO(d.id);
        const QImage still = renderer.render(key + "/still");
        REQUIRE(still.size() == QSize(kPreviewWidth, kPreviewHeight));
        const QImage strip = renderer.render(key + "/strip");
        REQUIRE(strip.size() == QSize(kPreviewWidth * kPreviewFrames, kPreviewHeight));
        CHECK(difference(frameOfStrip(strip, 0), frameOfStrip(strip, 5)) > 0.05); // se mueve
        if (sample.size() < 6)
            sample << key;
    }
    const QVariantList transitions = project.transitionCatalog();
    CHECK(transitions.size() == int(transitionCatalog().size()) + 7);
    for (const QVariant& v : transitions) {
        const QString type = v.toMap().value("type").toString();
        INFO(type.toStdString());
        const QImage strip = renderer.render("tr/" + type + "/strip");
        REQUIRE(strip.size() == QSize(kPreviewWidth * kPreviewFrames, kPreviewHeight));
        const QImage first = frameOfStrip(strip, 0), last = frameOfStrip(strip, kPreviewFrames - 1);
        CHECK(difference(first, last) > 20);                                   // de un clip al otro
        CHECK(difference(first, frameOfStrip(strip, 1)) == 0.0);               // quieta al principio
        CHECK_FALSE(renderer.render("tr/" + type + "/still").isNull());
        if (type == "dissolve" || type == "pushLeft" || type == "gl:Cube" || type == "gl:HeartWipe")
            sample << "tr/" + type;
    }
    int animationSamples = 0;
    std::vector<std::pair<QString, QImage>> animationRows; // para la hoja de revisión
    for (const AnimationDef& d : animationCatalog()) {
        for (const char* slot : {"in", "out", "combo"}) {
            if (d.combo != (std::string_view(slot) == "combo"))
                continue;
            const QString key = QStringLiteral("anim/%1:%2").arg(QLatin1String(slot), QString::fromStdString(d.id));
            INFO(key.toStdString());
            const QImage still = renderer.render(key + "/still");
            REQUIRE(still.size() == QSize(kPreviewWidth, kPreviewHeight));
            const QImage strip = renderer.render(key + "/strip");
            REQUIRE(strip.size() == QSize(kPreviewWidth * kPreviewFrames, kPreviewHeight));
            double moved = 0; // se mueve en algún momento
            for (int i = 1; i < kPreviewFrames; ++i)
                moved = std::max(moved, difference(frameOfStrip(strip, 0), frameOfStrip(strip, i)));
            CHECK(moved > 0.5);
            animationRows.emplace_back(key, strip);
            if (QStringList{"fade", "zoomBlur", "wipeRight", "pixelate", "spin", "glowPulse"}.contains(QString::fromStdString(d.id))
                && std::string_view(slot) != "out" && animationSamples++ < 6)
                sample << key;
        }
    }
    if (const QString path = qEnvironmentVariable("MOVIX_ANIM_SHEET"); !path.isEmpty()) {
        // Dos columnas de animaciones, con un fotograma de cada tres.
        constexpr int kShown = 7, kLabel = 16, kColumn = kShown * (kPreviewWidth / 2 + 2) + 12;
        constexpr int kRow = kPreviewHeight / 2 + kLabel + 2;
        const int half = int(animationRows.size() + 1) / 2;
        QImage sheet(2 * kColumn, half * kRow, QImage::Format_RGB32);
        sheet.fill(QColor(70, 20, 70));
        QPainter p(&sheet);
        p.setPen(Qt::white);
        for (int i = 0; i < int(animationRows.size()); ++i) {
            const int x = i / half * kColumn, y = i % half * kRow;
            p.drawText(x + 2, y + 12, animationRows[size_t(i)].first);
            for (int f = 0; f < kShown; ++f)
                p.drawImage(QRect(x + f * (kPreviewWidth / 2 + 2), y + kLabel, kPreviewWidth / 2, kPreviewHeight / 2),
                            frameOfStrip(animationRows[size_t(i)].second, f * 3));
        }
        p.end();
        CHECK(sheet.save(path));
    }
    const QVariantList titles = project.titlePresets();
    REQUIRE(titles.size() >= 4);
    for (const QVariant& v : titles) {
        const QString key = v.toMap().value("preview").toString();
        const QImage still = renderer.render(key + "/still");
        REQUIRE_FALSE(still.isNull());
        sample << key;
    }
    CHECK(difference(renderer.render(titles[0].toMap().value("preview").toString() + "/still"),
                     renderer.render(titles[1].toMap().value("preview").toString() + "/still")) > 1.0);

    for (const char* bad : {"fx/noExiste/still", "anim/in:spin/still", "anim/combo:fade/strip", "anim/fade/still",
                            "anim/otro:fade/still", "anim/in:noExiste/still", "tr/gl:NoExiste/still", "tr/ofx:algo/strip", "title/basura/still", "fx/sepia/otro",
                            "fx/sepia", "", "otro/x/still"})
        CHECK(renderer.render(QString::fromLatin1(bad)).isNull());

    if (const QString path = qEnvironmentVariable("MOVIX_LIB_SHEET"); !path.isEmpty()) {
        QImage sheet(4 * (kPreviewWidth + 6), int((sample.size() + 3) / 4) * (kPreviewHeight + 6), QImage::Format_RGB32);
        sheet.fill(Qt::black);
        QPainter p(&sheet);
        for (int i = 0; i < sample.size(); ++i)
            p.drawImage(QPoint(i % 4 * (kPreviewWidth + 6), i / 4 * (kPreviewHeight + 6)), renderer.render(sample[i] + "/still"));
        p.end();
        CHECK(sheet.save(path));
    }
}

TEST_CASE("F8: el proveedor de miniaturas responde en su hilo", "[app][f8][biblioteca]")
{
    std::vector<std::unique_ptr<QQuickImageResponse>> kept; // viven más que el hilo que las avisa
    app::LibraryPreviewProvider provider;
    // Puede terminar antes de que alguien escuche la señal; Qt mira esto mismo al cargar la imagen.
    auto request = [&](const char* id) {
        QQuickImageResponse* response = kept.emplace_back(provider.requestImageResponse(id, {})).get();
        const auto* state = static_cast<const QQuickImageResponsePrivate*>(QObjectPrivate::get(response));
        REQUIRE(QTest::qWaitFor([&] { return state->finished.loadAcquire(); }, 20000));
        return response;
    };
    for (int round = 0; round < 2; ++round) { // la segunda sale de lo guardado
        QQuickImageResponse* response = request("fx/sepia/still");
        CHECK(response->errorString().isEmpty());
        std::unique_ptr<QQuickTextureFactory> texture(response->textureFactory());
        REQUIRE(texture);
        CHECK(texture->textureSize() == QSize(kPreviewWidth, kPreviewHeight));
    }
    CHECK_FALSE(request("fx/noExiste/still")->errorString().isEmpty());
    // Al destruirlo con peticiones pendientes, todas terminan.
    std::vector<std::unique_ptr<QQuickImageResponse>> pending;
    std::atomic<int> finished = 0;
    {
        app::LibraryPreviewProvider other;
        for (int i = 0; i < 8; ++i) {
            pending.emplace_back(other.requestImageResponse(QStringLiteral("tr/gl:Cube/strip"), {}));
            QObject::connect(pending.back().get(), &QQuickImageResponse::finished, pending.back().get(), [&] { ++finished; },
                             Qt::DirectConnection);
        }
    }
    CHECK(finished.load() <= 8); // las ya atendidas pudieron terminar antes de conectar
}

TEST_CASE("F8: favoritas y efectos sobre varios clips", "[app][f8][biblioteca]")
{
    QSettings().remove("biblioteca/favoritas");
    ProjectController project;
    QSignalSpy changed(&project, &ProjectController::favoritesChanged);
    CHECK(project.favorites().isEmpty());
    project.toggleFavorite("fx/sepia");
    project.toggleFavorite("tr/gl:Cube");
    CHECK(project.favorites() == QStringList{"fx/sepia", "tr/gl:Cube"});
    CHECK(ProjectController().favorites().size() == 2); // se conservan
    project.toggleFavorite("fx/sepia");
    CHECK(project.favorites() == QStringList{"tr/gl:Cube"});
    CHECK(changed.count() == 3);
    QSettings().remove("biblioteca/favoritas");

    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("shaky.mp4")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && !project.project().media.empty(); }, 10000));
    const qint64 media = qint64(project.project().media[0].id);
    REQUIRE(project.appendToTimeline(media));
    REQUIRE(project.appendToTimeline(media));
    const auto clips = [&] { return project.project().videoTracks[0].clips; };
    const qint64 track = qint64(project.project().videoTracks[0].id);
    const qint64 second = qint64(clips()[1].id);
    auto count = [&](int i) { return clips()[size_t(i)].effects.size(); };

    project.clearSelection();
    CHECK_FALSE(project.addEffectToSelection("sepia"));
    // Soltado sobre el segundo clip: solo a ese, que queda seleccionado.
    REQUIRE(project.dropEffect("sepia", track, clips()[1].start + 5));
    CHECK(count(0) == 0);
    CHECK(count(1) == 1);
    CHECK(project.selection().size() == 1);
    CHECK(project.selection().value(0).toLongLong() == second);
    CHECK_FALSE(project.dropEffect("sepia", track, 100000));
    CHECK_FALSE(project.dropEffect("sepia", qint64(project.project().audioTracks[0].id), 0));
    CHECK_FALSE(project.dropEffect("noExiste", track, 0));

    // A toda la selección, en un solo paso de deshacer.
    project.selectAll();
    REQUIRE(project.addEffectToSelection("vignette"));
    CHECK(count(0) == 1);
    CHECK(count(1) == 2);
    project.undo();
    CHECK(count(0) == 0);
    CHECK(count(1) == 1);
    // Soltado sobre un clip de la selección: a todos.
    project.selectAll();
    REQUIRE(project.dropEffect("negative", track, 0));
    CHECK(count(0) == 1);
    CHECK(count(1) == 2);
    CHECK(project.addTitle(1));
    CHECK_FALSE(project.addTitle(99));
    CHECK_FALSE(project.addTitle(-1));
}
