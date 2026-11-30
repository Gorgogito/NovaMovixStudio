// F8: efectos propios en la GPU. Con MOVIX_FX_SHEET=<archivo.png> se guarda una hoja de contacto de
// todo el catálogo para revisarlo a la vista.
#include "ProjectController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"
#include "engine/MediaImport.h"
#include "engine/Sources.h"
#include "render/EffectPlan.h"
#include "render/OffscreenRenderer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QImage>
#include <QPainter>
#include <QTest>
#include <QUrl>

#include <cmath>
#include <set>

using namespace movix;
using namespace movix::core;
using Catch::Approx;

namespace {

// Escena con cielo en degradado, un sol brillante, suelo, bloques de colores y rayas finas.
QImage scene(int w, int h)
{
    QImage image(w, h, QImage::Format_RGBA8888);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient sky(0, 0, 0, h * 0.65);
    sky.setColorAt(0, QColor(25, 60, 140));
    sky.setColorAt(1, QColor(240, 170, 110));
    p.fillRect(QRectF(0, 0, w, h * 0.65), sky);
    p.fillRect(QRectF(0, h * 0.65, w, h * 0.35), QColor(40, 110, 50));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 250, 210));
    p.drawEllipse(QPointF(w * 0.72, h * 0.28), h * 0.13, h * 0.13);
    const QColor blocks[] = {QColor(210, 40, 40), QColor(235, 200, 40), QColor(40, 120, 220), QColor(230, 230, 230), QColor(20, 20, 20)};
    for (int i = 0; i < 5; ++i) {
        p.setBrush(blocks[i]);
        p.drawRect(QRectF(w * (0.06 + 0.12 * i), h * 0.5, w * 0.09, h * 0.32));
    }
    p.setBrush(Qt::white);
    for (int i = 0; i < 12; ++i)
        p.drawRect(QRectF(w * (0.70 + 0.022 * i), h * 0.7, w * 0.011, h * 0.22));
    p.setPen(QColor(15, 15, 30));
    QFont font(QStringLiteral("Segoe UI"));
    font.setPixelSize(std::max(1, h / 7));
    font.setBold(true);
    p.setFont(font);
    p.drawText(QRectF(w * 0.05, h * 0.08, w * 0.55, h * 0.2), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("NOVA"));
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

FxState state(const char* id, std::initializer_list<std::pair<const char*, double>> values = {})
{
    ClipEffect e{id, true, {}};
    for (const auto& [key, value] : values)
        e.params[key] = Animated(value);
    const auto out = effectsAt({e}, 0);
    REQUIRE(out.size() == 1);
    return out[0];
}

struct Stage {
    int w, h;
    render::OffscreenRenderer renderer;
    engine::FrameBundle bundle;
    std::vector<uint8_t> rgba;

    Stage(int width = 640, int height = 360) : w(width), h(height)
    {
        QString error;
        REQUIRE(renderer.init(w, h, &error));
        bundle.canvasWidth = w;
        bundle.canvasHeight = h;
        engine::LayerFrame layer;
        layer.clipId = 1;
        layer.frame = frameOf(scene(w, h));
        bundle.layers = {layer};
    }
    engine::LayerFrame& layer() { return bundle.layers[0]; }
    std::vector<uint8_t> render(std::vector<FxState> effects = {}, double time = 0.7)
    {
        layer().effects = std::move(effects);
        layer().effectTime = time;
        REQUIRE(renderer.render(bundle, rgba));
        return rgba;
    }
    QImage image() const { return QImage(rgba.data(), w, h, w * 4, QImage::Format_RGBA8888).copy(); }
};

double difference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
{
    REQUIRE(a.size() == b.size());
    double sum = 0;
    for (size_t i = 0; i < a.size(); ++i)
        if (i % 4 != 3)
            sum += std::abs(int(a[i]) - int(b[i]));
    return sum / double(a.size() / 4 * 3);
}

// Desviación del brillo: baja al desenfocar.
double contrast(const std::vector<uint8_t>& image)
{
    double sum = 0, squares = 0;
    const size_t n = image.size() / 4;
    for (size_t i = 0; i < n; ++i) {
        const double v = image[i * 4 + 1];
        sum += v;
        squares += v * v;
    }
    return std::sqrt(squares / double(n) - (sum / double(n)) * (sum / double(n)));
}

} // namespace

TEST_CASE("F8: el catálogo de efectos es coherente", "[core][f8]")
{
    const auto& catalog = effectCatalog();
    CHECK(int(catalog.size()) == kFxTypeCount);
    CHECK(catalog.size() >= 40);
    std::set<std::string> ids, names;
    for (size_t i = 0; i < catalog.size(); ++i) {
        const FxDef& d = catalog[i];
        INFO(d.id);
        CHECK(int(d.type) == int(i));
        CHECK(ids.insert(d.id).second);
        CHECK(names.insert(d.name).second);
        CHECK_FALSE(d.category.empty());
        CHECK(d.params.size() >= 1);
        CHECK(d.params.size() <= kMaxFxParams);
        std::set<std::string> keys;
        int colors = 0;
        for (const FxParam& p : d.params) {
            CHECK(keys.insert(p.key).second);
            CHECK(p.min < p.max);
            CHECK(p.def >= p.min);
            CHECK(p.def <= p.max);
            colors += p.kind == FxParamKind::Color;
        }
        CHECK(colors <= 2);
        CHECK(findEffect(d.id) == &d);
        // Todos tienen alguna pasada con sus valores por defecto.
        const auto plan = render::planEffects({state(d.id.c_str())}, QSize(1280, 720));
        REQUIRE_FALSE(plan.empty());
        CHECK(plan.back().endsEffect);
        CHECK(plan.back().divide <= 16);
    }
    CHECK(findEffect("noExiste") == nullptr);

    // Valores evaluados: por defecto, dentro del rango, animados; apagados y desconocidos no salen.
    ClipEffect blur{"gaussianBlur", true, {}};
    blur.params["radius"].setKey(0, 0);
    blur.params["radius"].setKey(10, 500); // fuera de rango
    ClipEffect off{"sepia", false, {}}, unknown{"delFuturo", true, {}};
    const auto at = effectsAt({blur, off, unknown}, 1);
    REQUIRE(at.size() == 1);
    CHECK(at[0].values[0] == Approx(50.0));
    CHECK(effectsAt({blur}, 10)[0].values[0] == 100.0);
    // Sin intensidad no hay nada que calcular en los de varias pasadas.
    CHECK(render::planEffects({state("gaussianBlur", {{"radius", 0}}), state("glow", {{"amount", 0}})}, QSize(640, 360)).empty());
    // Un radio grande se calcula reduciendo antes la imagen.
    const auto big = render::planEffects({state("gaussianBlur", {{"radius", 100}})}, QSize(3840, 2160));
    CHECK(big.back().divide >= 4);
    CHECK(big.back().p[2] <= 24.0f);
}

TEST_CASE("F8: todos los efectos cambian la imagen y dan siempre lo mismo", "[render][f8]")
{
    Stage stage;
    const auto plain = stage.render();
    const QString sheetPath = qEnvironmentVariable("MOVIX_FX_SHEET");
    QImage sheet;
    QPainter painter;
    constexpr int kColumns = 6, kW = 320, kH = 180;
    if (!sheetPath.isEmpty()) {
        const int rows = (kFxTypeCount + 1 + kColumns - 1) / kColumns;
        sheet = QImage(kColumns * kW, rows * (kH + 20), QImage::Format_RGB32);
        sheet.fill(Qt::black);
        painter.begin(&sheet);
        painter.setPen(Qt::white);
        QFont font(QStringLiteral("Segoe UI"));
        font.setPixelSize(14);
        painter.setFont(font);
    }
    auto addToSheet = [&](int cell, const QString& name) {
        if (sheet.isNull())
            return;
        const int x = cell % kColumns * kW, y = cell / kColumns * (kH + 20);
        painter.drawImage(QRect(x, y + 20, kW, kH), stage.image().scaled(kW, kH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        painter.drawText(QRect(x + 4, y, kW, 20), Qt::AlignVCenter, name);
    };
    addToSheet(0, QStringLiteral("(original)"));

    int cell = 1;
    for (const FxDef& d : effectCatalog()) {
        INFO(d.id);
        const double time = d.id == "strobe" ? 0.0 : 0.7; // el destello, en su punto de luz
        const auto once = stage.render({state(d.id.c_str())}, time);
        addToSheet(cell++, QString::fromStdString(d.name));
        const double change = difference(plain, once);
        INFO("cambio medio " << change);
        CHECK(change > 0.4);
        int transparent = 0;
        for (size_t i = 3; i < once.size(); i += 4)
            transparent += once[i] != 255;
        CHECK(transparent == 0);
        CHECK(difference(once, stage.render({state(d.id.c_str())}, time)) == 0.0);
    }
    if (!sheet.isNull()) {
        painter.end();
        CHECK(sheet.save(sheetPath));
    }
    CHECK(difference(plain, stage.render()) == 0.0); // al quitarlos vuelve el original
}

TEST_CASE("F8: lo que hace cada efecto se puede medir", "[render][f8]")
{
    Stage stage;
    const auto plain = stage.render();
    const int w = stage.w, h = stage.h;
    auto at = [&](const std::vector<uint8_t>& img, int x, int y, int c) { return int(img[(size_t(y) * size_t(w) + size_t(x)) * 4 + size_t(c)]); };

    const auto negative = stage.render({state("negative")});
    const auto gray = stage.render({state("blackWhite")});
    const auto mirror = stage.render({state("mirror")});
    const auto bars = stage.render({state("cinemaBars", {{"ratio", 2.39}})});
    for (int y = 3; y < h; y += 17) {
        for (int x = 3; x < w; x += 23) {
            for (int c = 0; c < 3; ++c) {
                CHECK(std::abs(at(negative, x, y, c) - (255 - at(plain, x, y, c))) <= 1);
                CHECK(std::abs(at(mirror, x, y, c) - at(mirror, w - 1 - x, y, c)) <= 2);
            }
            CHECK(std::abs(at(gray, x, y, 0) - at(gray, x, y, 2)) <= 1);
            const bool outside = std::abs((y + 0.5) / h - 0.5) > 0.5 * (16.0 / 9 / 2.39);
            if (outside)
                CHECK(at(bars, x, y, 1) == 0);
            else
                CHECK(std::abs(at(bars, x, y, 1) - at(plain, x, y, 1)) <= 1);
        }
    }

    // Desenfocar quita contraste sin cambiar el brillo medio; la nitidez lo añade.
    const auto soft = stage.render({state("gaussianBlur", {{"radius", 60}})});
    CHECK(contrast(soft) < contrast(plain) * 0.9);
    double meanA = 0, meanB = 0;
    for (size_t i = 1; i < plain.size(); i += 4) {
        meanA += plain[i];
        meanB += soft[i];
    }
    CHECK(meanB / double(w * h) == Approx(meanA / double(w * h)).margin(1.5));
    CHECK(contrast(stage.render({state("sharpen", {{"amount", 100}})})) > contrast(plain));
    // Más radio, más desenfoque, también con la imagen reducida por dentro.
    double last = 1e9;
    for (int radius : {10, 30, 60, 100}) {
        const double c = contrast(stage.render({state("gaussianBlur", {{"radius", double(radius)}})}));
        INFO("radio " << radius << ": " << c);
        CHECK(c < last);
        last = c;
    }

    // El orden de la pila importa.
    const FxState invert = state("negative"), threshold = state("threshold", {{"level", 30}});
    CHECK(difference(stage.render({invert, threshold}), stage.render({threshold, invert})) > 20);
    // Dos negativos se anulan, con un desenfoque en medio de la pila sin romperla.
    CHECK(difference(plain, stage.render({invert, invert})) < 1.0);
    CHECK(contrast(stage.render({invert, state("gaussianBlur"), invert})) < contrast(plain));

    // Los que se mueven cambian con el tiempo; los fijos, no.
    for (const char* id : {"wave", "ripple", "handheld", "zoomPulse", "filmGrain", "glitch", "vhs", "oldFilm", "lightLeak"}) {
        INFO(id);
        const auto a = stage.render({state(id)}, 0.10), b = stage.render({state(id)}, 0.93);
        CHECK(difference(a, b) > 0.05);
    }
    CHECK(difference(stage.render({state("sepia")}, 0.1), stage.render({state("sepia")}, 5.0)) == 0.0);
}

TEST_CASE("F8: los efectos respetan tamaño, transparencia, composición y vista previa", "[render][f8]")
{
    // La misma imagen a la mitad de resolución se ve igual (medidas relativas al alto).
    Stage full(640, 360), half(320, 180);
    for (const char* id : {"gaussianBlur", "directionalBlur", "zoomBlur", "pixelate", "vignette", "glow", "swirl", "tiles", "rgbSplit"}) {
        INFO(id);
        full.render({state(id)});
        half.render({state(id)});
        const QImage a = full.image().scaled(320, 180, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);
        std::vector<uint8_t> reduced(a.constBits(), a.constBits() + a.sizeInBytes());
        const double d = difference(reduced, half.rgba);
        INFO("diferencia " << d);
        CHECK(d < 6.0);
    }

    // Capa pequeña sobre otra: el efecto solo toca la suya, con su opacidad y su posición.
    Stage stage;
    engine::LayerFrame top = stage.layer();
    top.clipId = 2;
    top.transform.scale = 0.5;
    stage.bundle.layers.push_back(top);
    const auto both = stage.render();
    stage.bundle.layers[1].effects = {state("negative")};
    REQUIRE(stage.renderer.render(stage.bundle, stage.rgba));
    auto at = [&](const std::vector<uint8_t>& img, int x, int y) { return int(img[(size_t(y) * 640 + size_t(x)) * 4 + 1]); };
    CHECK(at(stage.rgba, 20, 20) == at(both, 20, 20));
    CHECK(std::abs(at(stage.rgba, 300, 200) - (255 - at(both, 300, 200))) <= 2);
    // Con un modo de fusión y en luz lineal.
    stage.bundle.layers[1].blend = BlendMode::Screen;
    stage.bundle.linearLight = true;
    REQUIRE(stage.renderer.render(stage.bundle, stage.rgba));
    CHECK(at(stage.rgba, 300, 200) >= at(both, 300, 200) - 2);

    // Capa transparente (como un título): el desenfoque extiende su borde sin halos oscuros.
    Stage text;
    QImage square(640, 360, QImage::Format_RGBA8888);
    square.fill(Qt::transparent);
    {
        QPainter p(&square);
        p.fillRect(QRect(270, 130, 100, 100), Qt::white);
    }
    engine::LayerFrame over = text.layer();
    over.clipId = 3;
    over.frame = frameOf(square);
    engine::LayerFrame under = text.layer();
    QImage red(640, 360, QImage::Format_RGBA8888);
    red.fill(QColor(200, 0, 0));
    under.frame = frameOf(red);
    text.bundle.layers = {under, over};
    text.bundle.layers[1].effects = {state("gaussianBlur", {{"radius", 50}})};
    REQUIRE(text.renderer.render(text.bundle, text.rgba));
    auto pixel = [&](int x, int y, int c) { return int(text.rgba[(size_t(y) * 640 + size_t(x)) * 4 + size_t(c)]); };
    CHECK(pixel(320, 180, 1) == 255);
    CHECK(pixel(50, 50, 0) == 200);
    for (int x = 235; x < 290; x += 3) { // de rojo a blanco, sin bajar nunca el rojo
        CHECK(pixel(x, 180, 0) >= 198);
        CHECK(pixel(x + 3, 180, 1) >= pixel(x, 180, 1));
    }
    CHECK(pixel(262, 180, 1) > 10);

    // Al ampliar la capa los efectos se calculan con más resolución, hasta la de la fuente.
    Stage zoom(320, 180);
    zoom.layer().frame = frameOf(scene(1280, 720));
    zoom.layer().transform.scale = 3.0;
    const auto sharp = zoom.render({state("negative")});
    zoom.layer().effects.clear();
    REQUIRE(zoom.renderer.render(zoom.bundle, zoom.rgba));
    auto inverted = zoom.rgba;
    for (size_t i = 0; i < inverted.size(); ++i)
        if (i % 4 != 3)
            inverted[i] = uint8_t(255 - inverted[i]);
    CHECK(difference(sharp, inverted) < 2.0);
}

TEST_CASE("F8: editar, animar, guardar y componer efectos desde el proyecto", "[core][render][f8]")
{
    Project p = Project::createDefault();
    p.settings.width = 640;
    p.settings.height = 360;
    p.settings.frameRate = {30, 1};
    auto item = engine::probeMediaItem(test::mediaPath("shaky.mp4"));
    REQUIRE(item);
    const Id media = edit::addMedia(p, *item);
    const Id clip = edit::placeClip(p, p.videoTracks[0].id, media, 0);
    REQUIRE(clip != kNoId);
    auto effects = [&]() -> const std::vector<ClipEffect>& { return p.findClip(clip)->effects; };

    CHECK(edit::addEffect(p, clip, "noExiste") == -1);
    CHECK(edit::addEffect(p, 9999, "sepia") == -1);
    CHECK(edit::addEffect(p, clip, "gaussianBlur") == 0);
    CHECK(edit::addEffect(p, clip, "negative") == 1);
    CHECK(edit::moveEffect(p, clip, 1, 0));
    CHECK(effects()[0].type == "negative");
    CHECK_FALSE(edit::moveEffect(p, clip, 0, 5));
    CHECK(edit::setEffectEnabled(p, clip, 0, false));
    CHECK_FALSE(edit::setEffectEnabled(p, clip, 0, false));

    CHECK_FALSE(edit::setEffectParam(p, clip, 1, "radius", 25)); // ya vale eso por defecto
    CHECK(edit::setEffectParam(p, clip, 1, "radius", 400));
    CHECK(effects()[1].params.at("radius").value == 100.0);
    CHECK_FALSE(edit::setEffectParam(p, clip, 1, "otra", 1));
    CHECK(edit::toggleEffectKey(p, clip, 1, "radius", 0));
    CHECK(edit::setEffectParam(p, clip, 1, "radius", 0, 30)); // crea el segundo keyframe
    CHECK(effects()[1].params.at("radius").keys.size() == 2);
    CHECK(edit::setEffectKeyInterpolation(p, clip, 1, "radius", 0, Interpolation::Smooth));
    CHECK(videoLayersAt(p, 15)[0].effects.at(0).values[0] == Approx(50.0));
    CHECK(videoLayersAt(p, 15)[0].effectTime == Approx(0.5));

    CHECK(edit::addEffect(p, clip, "duotone") == 2);
    CHECK_FALSE(edit::toggleEffectKey(p, clip, 2, "shadows", 0)); // los colores no se animan
    CHECK(edit::setEffectParam(p, clip, 2, "shadows", double(0xFF102030u)));
    CHECK(edit::addEffect(p, clip, "mirror") == 3);
    CHECK(edit::toggleEffectKey(p, clip, 3, "vertical", 10));
    CHECK(effects()[3].params.at("vertical").keys[0].interp == Interpolation::Hold);

    // Un tipo de otra versión se conserva.
    p.findClip(clip)->effects.push_back({"delFuturo", true, {{"x", Animated(3.0)}}});
    const auto loaded = deserializeProject(serializeProject(p, "C:/p/fx.mxproj"), "C:/p/fx.mxproj");
    REQUIRE(loaded.project);
    CHECK(loaded.project->findClip(clip)->effects == effects());

    // Dividir: los keyframes siguen en el mismo instante en las dos partes.
    Project split = p;
    const Id right = edit::splitClip(split, clip, 15);
    REQUIRE(right != kNoId);
    CHECK(videoLayersAt(split, 15)[0].effects.at(0).values[0] == Approx(50.0));
    CHECK(videoLayersAt(split, 22)[0].effects.at(0).values[0] == Approx(videoLayersAt(p, 22)[0].effects.at(0).values[0]));

    CHECK(edit::resetEffect(p, clip, 1));
    CHECK(effects()[1].params.empty());
    CHECK(edit::removeEffect(p, clip, 4));
    CHECK_FALSE(edit::removeEffect(p, clip, 4));
    p.videoTracks[0].locked = true;
    CHECK(edit::addEffect(p, clip, "sepia") == -1);
    CHECK_FALSE(edit::removeEffect(p, clip, 0));
    p.videoTracks[0].locked = false;
    while (edit::addEffect(p, clip, "sepia") >= 0) {}
    CHECK(effects().size() == kMaxClipEffects);

    // Sobre video real (NV12), en un clip compuesto y por el mismo camino que la exportación.
    p.findClip(clip)->effects.clear();
    render::OffscreenRenderer renderer;
    QString error;
    REQUIRE(renderer.init(640, 360, &error));
    engine::VideoSources sources(false);
    std::vector<uint8_t> plain, changed;
    REQUIRE(renderer.render(sources.build(p, 20), plain));
    edit::addEffect(p, clip, "negative");
    REQUIRE(renderer.render(sources.build(p, 20), changed));
    double error_ = 0;
    for (size_t i = 0; i < plain.size(); i += 4)
        error_ += std::abs(int(changed[i + 1]) - (255 - int(plain[i + 1])));
    CHECK(error_ / double(plain.size() / 4) < 2.0);
    const Id compound = edit::createCompound(p, {clip}, "Compuesto");
    REQUIRE(compound != kNoId);
    edit::addEffect(p, compound, "negative"); // negativo del compuesto: vuelve al original
    std::vector<uint8_t> nested;
    REQUIRE(renderer.render(sources.build(p, 20), nested));
    CHECK(difference(nested, plain) < 2.5);
}

TEST_CASE("F8: efectos desde la aplicación", "[app][f8]")
{
    ProjectController project;
    project.newProject();
    CHECK(project.effectCatalog().size() == kFxTypeCount);
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("shaky.mp4")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && !project.project().media.empty(); }, 10000));
    REQUIRE(project.appendToTimeline(qint64(project.project().media[0].id)));
    const Id clip = project.project().videoTracks[0].clips[0].id;
    const qint64 id = qint64(clip);

    CHECK_FALSE(project.addClipEffect(id, "noExiste"));
    REQUIRE(project.addClipEffect(id, "gaussianBlur"));
    REQUIRE(project.addClipEffect(id, "tint"));
    CHECK(project.clipInfo(id).value("effectCount").toInt() == 2);
    auto param = [&](int effect, int index) {
        return project.clipEffects(id).at(effect).toMap().value("params").toList().at(index).toMap();
    };
    CHECK(param(0, 0).value("value").toDouble() == 25.0);
    CHECK(param(1, 0).value("kind").toString() == "color");
    CHECK(param(1, 0).value("value").toString() == "#ffff8a3d");

    // Arrastrar un deslizador es un solo paso de deshacer.
    project.setClipEffectParam(id, 0, "radius", 40);
    project.setClipEffectParam(id, 0, "radius", 55);
    project.endInteraction();
    project.setClipEffectParam(id, 1, "color", "#ff00ff00");
    project.endInteraction();
    CHECK(param(1, 0).value("value").toString() == "#ff00ff00");
    project.undo();
    CHECK(param(1, 0).value("value").toString() == "#ffff8a3d");
    project.undo();
    CHECK(param(0, 0).value("value").toDouble() == 25.0);
    project.redo();
    CHECK(param(0, 0).value("value").toDouble() == 55.0);

    // Keyframes en el cabezal y navegación entre ellos.
    project.player()->seekFrame(0);
    project.toggleClipEffectKeyframe(id, 0, "radius");
    CHECK(param(0, 0).value("keyHere").toBool());
    project.player()->seekFrame(30);
    project.setClipEffectParam(id, 0, "radius", 5);
    project.endInteraction();
    std::set<qint64> frames; // sin orden definido
    for (const QVariant& v : project.keyframeFrames(id))
        frames.insert(v.toLongLong());
    CHECK(frames == std::set<qint64>{0, 30});
    project.setClipEffectKeyInterpolation(id, 0, "radius", "hold");
    CHECK(param(0, 0).value("interp").toString() == "hold");
    project.jumpToKeyframe(id, false);
    CHECK(project.player()->positionFrame() == 0);
    CHECK(param(0, 0).value("hasNext").toBool());

    project.moveClipEffect(id, 1, 0);
    CHECK(project.clipEffects(id).at(0).toMap().value("type").toString() == "tint");
    project.setClipEffectEnabled(id, 0, false);
    CHECK_FALSE(project.clipEffects(id).at(0).toMap().value("enabled").toBool());
    project.resetClipEffect(id, 1);
    CHECK(param(1, 0).value("value").toDouble() == 25.0);
    CHECK_FALSE(param(1, 0).value("animated").toBool());
    project.removeClipEffect(id, 0);
    CHECK(project.clipEffects(id).size() == 1);
}