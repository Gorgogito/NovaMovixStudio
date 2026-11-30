// F8: transiciones de la GPU. Con MOVIX_TR_SHEET=<carpeta> se guardan hojas de contacto de todo el
// catálogo (0,3, 0,5 y 0,7 del avance) para revisarlo a la vista.
#include "ProjectController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "core/Otio.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"
#include "core/Transitions.h"
#include "engine/MediaImport.h"
#include "engine/Sources.h"
#include "render/OffscreenRenderer.h"

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QFontDatabase>
#include <QImage>
#include <QPainter>
#include <QTest>
#include <QUrl>

#include <cmath>
#include <set>

using namespace movix;
using namespace movix::core;

namespace {

// Dos imágenes bien distintas: franjas cálidas y una «A»; cuadros fríos y una «B».
QImage picture(bool second, int w, int h)
{
    QImage image(w, h, QImage::Format_RGBA8888);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    if (!second) {
        for (int i = 0; i < 8; ++i)
            p.fillRect(QRectF(w * i / 8.0, 0, w / 8.0 + 1, h), QColor::fromHsv(i * 7, 220, 235 - i * 8));
    } else {
        for (int y = 0; y < 6; ++y)
            for (int x = 0; x < 10; ++x)
                p.fillRect(QRectF(w * x / 10.0, h * y / 6.0, w / 10.0 + 1, h / 6.0 + 1),
                           QColor::fromHsv(180 + (x * 9 + y * 13) % 70, 200, (x + y) % 2 ? 110 : 190));
    }
    // Una letra dibujada con trazos (no depende de las fuentes instaladas).
    p.setPen(QPen(Qt::white, h * 0.07, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const QPointF c(w * 0.5, h * 0.5);
    const double u = h * 0.28;
    if (!second) {
        p.drawPolyline(QPolygonF{c + QPointF(-u * 0.7, u), c + QPointF(0, -u), c + QPointF(u * 0.7, u)});
        p.drawLine(c + QPointF(-u * 0.38, u * 0.25), c + QPointF(u * 0.38, u * 0.25));
    } else {
        p.drawLine(c + QPointF(-u * 0.5, -u), c + QPointF(-u * 0.5, u));
        p.drawArc(QRectF(c.x() - u, c.y() - u, u * 1.6, u), -90 * 16, 180 * 16);
        p.drawArc(QRectF(c.x() - u * 1.05, c.y(), u * 1.75, u), -90 * 16, 180 * 16);
    }
    return image;
}

std::shared_ptr<media::VideoFrame> frameOf(const QImage& image)
{
    auto f = std::make_shared<media::VideoFrame>();
    f->format = media::PixelFormat::RGBA;
    f->width = image.width();
    f->height = image.height();
    f->rgba.resize(size_t(f->width) * size_t(f->height) * 4);
    for (int y = 0; y < f->height; ++y)
        std::memcpy(f->rgba.data() + size_t(y) * size_t(f->width) * 4, image.constScanLine(y), size_t(f->width) * 4);
    return f;
}

double difference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
{
    REQUIRE(a.size() == b.size());
    double sum = 0;
    for (size_t i = 0; i < a.size(); ++i)
        if (i % 4 != 3)
            sum += std::abs(int(a[i]) - int(b[i]));
    return sum / double(a.size() / 4 * 3);
}

struct Stage {
    static constexpr int W = 640, H = 360;
    render::OffscreenRenderer renderer;
    engine::FrameBundle from, to;

    Stage()
    {
        QString error;
        REQUIRE(renderer.init(W, H, &error));
        for (auto* side : {&from, &to}) {
            side->canvasWidth = W;
            side->canvasHeight = H;
            engine::LayerFrame layer;
            layer.clipId = side == &from ? 1 : 2;
            layer.frame = frameOf(picture(side == &to, W, H));
            side->layers = {layer};
        }
    }
    std::vector<uint8_t> draw(const engine::FrameBundle& bundle)
    {
        std::vector<uint8_t> rgba;
        REQUIRE(renderer.render(bundle, rgba));
        return rgba;
    }
    std::vector<uint8_t> mix(const std::string& name, double progress)
    {
        engine::FrameBundle bundle;
        bundle.canvasWidth = W;
        bundle.canvasHeight = H;
        engine::LayerFrame layer;
        layer.clipId = 2;
        layer.nested = std::make_shared<engine::FrameBundle>(from);
        layer.nestedTo = std::make_shared<engine::FrameBundle>(to);
        layer.transition = name;
        layer.progress = progress;
        layer.rawSignal = true;
        bundle.layers = {layer};
        return draw(bundle);
    }
};

} // namespace

TEST_CASE("F8: el catálogo de transiciones tiene su sombreador", "[core][f8][transiciones]")
{
    const auto& catalog = transitionCatalog();
    CHECK(catalog.size() >= 50);
    std::set<std::string> ids, names;
    for (const TransitionDef& d : catalog) {
        INFO(d.id);
        CHECK(ids.insert(d.id).second);
        CHECK(names.insert(d.name).second);
        CHECK_FALSE(d.category.empty());
        CHECK(findTransition(d.id) == &d);
        CHECK(QFile::exists(QStringLiteral(":/movix/shaders/transitions/%1.frag.qsb").arg(QString::fromStdString(d.id))));
    }
    CHECK(findTransition("NoExiste") == nullptr);
}

TEST_CASE("F8: cada transición empieza en un clip y termina en el otro", "[render][f8][transiciones]")
{
    Stage stage;
    const auto first = stage.draw(stage.from), last = stage.draw(stage.to);
    REQUIRE(difference(first, last) > 40);

    const QString folder = qEnvironmentVariable("MOVIX_TR_SHEET");
    constexpr int kRows = 10, kW = 213, kH = 120, kLabel = 18;
    QImage sheet;
    int page = 0, row = 0;
    auto savePage = [&] {
        if (!sheet.isNull())
            CHECK(sheet.save(folder + QStringLiteral("/transiciones-%1.png").arg(++page)));
        sheet = {};
        row = 0;
    };
    if (!folder.isEmpty())
        QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/segoeui.ttf"));

    for (const TransitionDef& d : transitionCatalog()) {
        INFO(d.id);
        const auto start = stage.mix(d.id, 0.0), end = stage.mix(d.id, 1.0);
        const auto early = stage.mix(d.id, 0.3), middle = stage.mix(d.id, 0.5), late = stage.mix(d.id, 0.7);
        const double atStart = difference(start, first), atEnd = difference(end, last);
        INFO("inicio " << atStart << ", final " << atEnd);
        CHECK(atStart < 6.0);
        CHECK(atEnd < 6.0);
        // En el camino no es ninguna de las dos imágenes.
        const double change = std::max({std::min(difference(early, first), difference(early, last)),
                                        std::min(difference(middle, first), difference(middle, last)),
                                        std::min(difference(late, first), difference(late, last))});
        INFO("cambio " << change);
        CHECK(change > 3.0);
        CHECK(difference(middle, stage.mix(d.id, 0.5)) == 0.0); // siempre igual

        if (!folder.isEmpty()) {
            if (sheet.isNull()) {
                sheet = QImage(3 * kW + 8, kRows * (kH + kLabel), QImage::Format_RGB32);
                sheet.fill(Qt::black);
            }
            QPainter p(&sheet);
            p.setPen(Qt::white);
            QFont font(QStringLiteral("Segoe UI"));
            font.setPixelSize(13);
            p.setFont(font);
            const int y = row * (kH + kLabel);
            p.drawText(QRect(4, y, 600, kLabel), Qt::AlignVCenter,
                       QStringLiteral("%1 — %2").arg(QString::fromStdString(d.id), QString::fromStdString(d.name)));
            int column = 0;
            for (const auto* image : {&early, &middle, &late}) {
                const QImage view(image->data(), Stage::W, Stage::H, Stage::W * 4, QImage::Format_RGBA8888);
                p.drawImage(QRect(column++ * (kW + 4), y + kLabel, kW, kH),
                            view.scaled(kW, kH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
            }
            p.end();
            if (++row == kRows)
                savePage();
        }
    }
    savePage();
}

TEST_CASE("F8: transiciones en el proyecto, el archivo, OTIO y la aplicación", "[core][render][app][f8][transiciones]")
{
    Project p = Project::createDefault();
    p.settings.width = 640;
    p.settings.height = 360;
    p.settings.frameRate = {30, 1};
    auto item = engine::probeMediaItem(test::mediaPath("shaky.mp4"));
    REQUIRE(item);
    const Id media = edit::addMedia(p, *item);
    const Id track = p.videoTracks[0].id;
    const Id first = edit::placeClip(p, track, media, 0);
    REQUIRE(edit::trimClip(p, first, edit::Edge::End, 45));
    const Id second = edit::placeClip(p, track, media, 45);
    REQUIRE(edit::trimClip(p, second, edit::Edge::End, 90));

    CHECK_FALSE(edit::setTransition(p, second, TransitionType::Shader, 20, "NoExiste"));
    CHECK_FALSE(edit::setTransition(p, second, TransitionType::Shader, 20));
    CHECK_FALSE(edit::setTransition(p, first, TransitionType::Shader, 20, "Cube")); // no hay corte antes
    REQUIRE(edit::setTransition(p, second, TransitionType::Shader, 20, "Cube"));
    CHECK(p.findClip(second)->transitionIn.shader == "Cube");
    CHECK(p.validate());

    const auto layers = videoLayersAt(p, 45);
    REQUIRE(layers.size() == 1);
    REQUIRE(layers[0].shaderTransition);
    CHECK(*layers[0].shaderTransition == "Cube");
    CHECK(layers[0].nested.size() == 2);
    CHECK(layers[0].transitionProgress > 0.4);
    CHECK(layers[0].transitionProgress < 0.6);
    CHECK_FALSE(videoLayersAt(p, 20)[0].shaderTransition);

    render::OffscreenRenderer renderer;
    QString error;
    REQUIRE(renderer.init(640, 360, &error));
    engine::VideoSources sources(false);
    std::vector<uint8_t> middle, plain;
    const engine::FrameBundle bundle = sources.build(p, 45);
    REQUIRE(bundle.layers.size() == 1);
    CHECK(bundle.layers[0].nested);
    CHECK(bundle.layers[0].nestedTo);
    REQUIRE(renderer.render(bundle, middle));
    Project cut = p;
    REQUIRE(edit::setTransition(cut, second, TransitionType::None, 0));
    REQUIRE(renderer.render(sources.build(cut, 45), plain));
    CHECK(difference(middle, plain) > 5);
    // Dentro de un clip compuesto también.
    Project nested = p;
    const Id compound = edit::createCompound(nested, {first, second}, "Compuesto");
    REQUIRE(compound != kNoId);
    std::vector<uint8_t> inside;
    REQUIRE(renderer.render(sources.build(nested, 45), inside));
    CHECK(difference(inside, middle) < 1.0);

    const auto loaded = deserializeProject(serializeProject(p, "C:/p/t.mxproj"), "C:/p/t.mxproj");
    REQUIRE(loaded.project);
    CHECK(loaded.project->findClip(second)->transitionIn == p.findClip(second)->transitionIn);
    const auto otioText = otio::exportTimeline(p, "t");
    const auto back = otio::importTimeline(otioText, "C:/p/t.otio",
                                          [](const std::string& path) { return engine::probeMediaItem(path); });
    REQUIRE(back.project);
    const Clip& imported = back.project->videoTracks[0].clips.at(1);
    CHECK(imported.transitionIn.type == TransitionType::Shader);
    CHECK(imported.transitionIn.shader == "Cube");

    // Una de una versión más nueva se ve como disolvencia y se conserva.
    Project future = p;
    future.findClip(second)->transitionIn.shader = "DelFuturo";
    const auto dissolve = videoLayersAt(future, 45);
    CHECK(dissolve.size() == 2);
    const auto kept = deserializeProject(serializeProject(future, "C:/p/f.mxproj"), "C:/p/f.mxproj");
    CHECK(kept.project->findClip(second)->transitionIn.shader == "DelFuturo");

    ProjectController controller;
    controller.newProject();
    controller.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("shaky.mp4")))});
    REQUIRE(QTest::qWaitFor([&] { return controller.importing() == 0 && !controller.project().media.empty(); }, 10000));
    const qint64 item0 = qint64(controller.project().media[0].id);
    REQUIRE(controller.appendToTimeline(item0));
    REQUIRE(controller.appendToTimeline(item0));
    const qint64 clip = qint64(controller.project().videoTracks[0].clips[1].id);
    CHECK(controller.transitionCatalog().size() == int(transitionCatalog().size()) + 7);
    REQUIRE(controller.setTransition(clip, "gl:Doorway", 1.0));
    CHECK(controller.clipInfo(clip).value("transition").toString() == "gl:Doorway");
    REQUIRE(controller.setTransition(clip, controller.clipInfo(clip).value("transition").toString(), 0.5)); // cambia la duración
    CHECK(controller.project().findClip(Id(clip))->transitionIn.duration == 15);
    CHECK(controller.setTransition(clip, "dissolve", 1.0));
    CHECK(controller.project().findClip(Id(clip))->transitionIn.shader.empty());
}
