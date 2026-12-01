// F8: formas vectoriales, dibujo a mano, stickers animados (Lottie) y pantalla dividida.
#include "ProjectController.h"
#include "core/Edits.h"
#include "core/Layouts.h"
#include "core/Otio.h"
#include "core/ProjectFile.h"
#include "core/Shapes.h"
#include "core/Timeline.h"
#include "engine/Sources.h"
#include "render/GraphicsRenderer.h"
#include "render/OffscreenRenderer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QImage>
#include <QPainter>
#include <QSettings>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <set>

using namespace movix;
using namespace movix::core;
using Catch::Approx;

namespace {

constexpr int W = 640, H = 360;

QImage toImage(const std::shared_ptr<const media::VideoFrame>& f)
{
    REQUIRE(f);
    return QImage(f->rgba.data(), f->width, f->height, f->width * 4, QImage::Format_RGBA8888).copy();
}

QImage draw(const ShapeStyle& s, double progress = 1.0, int w = W, int h = H)
{
    return toImage(render::QtGraphicsRenderer().shape(sanitizedShape(s), w, h, progress));
}

QRect ink(const QImage& image, int threshold = 40)
{
    int left = image.width(), top = image.height(), right = -1, bottom = -1;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (qAlpha(image.pixel(x, y)) > threshold) {
                left = std::min(left, x), right = std::max(right, x);
                top = std::min(top, y), bottom = std::max(bottom, y);
            }
    return right < 0 ? QRect() : QRect(QPoint(left, top), QPoint(right, bottom));
}

int count(const QImage& image, int threshold = 40)
{
    int n = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            n += qAlpha(image.pixel(x, y)) > threshold ? 1 : 0;
    return n;
}

// Un relleno blanco de 0,8 × 0,5 del alto: 288 × 180 píxeles en el centro.
ShapeStyle box()
{
    ShapeStyle s;
    s.width = 0.8;
    s.height = 0.5;
    s.fill = 0xFFFFFFFF;
    return s;
}

// Rectángulo (en fracciones del lienzo) que se ve de una capa sin giro.
struct Visible {
    double left, top, right, bottom;
};
Visible visibleRect(const Project& p, const Clip& c, double aspect)
{
    const double W_ = p.settings.width, H_ = p.settings.height;
    const double fitW = std::min(W_, H_ * aspect), fitH = fitW / aspect;
    const Transform& t = c.transform;
    const double w = fitW * t.scale.value, h = fitH * t.scale.value;
    const double x = W_ / 2 + t.x.value * W_ - w / 2, y = H_ / 2 + t.y.value * H_ - h / 2;
    return {(x + w * t.cropLeft.value) / W_, (y + h * t.cropTop.value) / H_, (x + w * (1 - t.cropRight.value)) / W_,
            (y + h * (1 - t.cropBottom.value)) / H_};
}

const Clip& clipOf(const Project& p, Id id)
{
    const Clip* c = p.findClip(id);
    REQUIRE(c);
    return *c;
}

} // namespace

TEST_CASE("F8: contornos de las formas", "[core][f8][elementos]")
{
    for (int k = 0; k < kShapeKindCount - 1; ++k) {
        ShapeStyle s;
        s.kind = ShapeKind(k);
        for (double radius : {0.0, 0.5, 1.0}) {
            s.radius = radius;
            INFO(shapeKindName(s.kind) << " " << radius);
            const auto points = shapeOutline(s);
            REQUIRE(points.size() >= 2);
            double left = 1, right = -1, top = 1, bottom = -1;
            for (const PathPoint& p : points) {
                CHECK(std::isfinite(p.x + p.y + p.inX + p.inY + p.outX + p.outY));
                left = std::min(left, p.x), right = std::max(right, p.x);
                top = std::min(top, p.y), bottom = std::max(bottom, p.y);
            }
            CHECK(left >= -0.5001);
            CHECK(right <= 0.5001);
            CHECK(top >= -0.5001);
            CHECK(bottom <= 0.5001);
            CHECK(shapeIsClosed(s) == (s.kind != ShapeKind::Line));
            const ShapeStyle path = toPathShape(s);
            CHECK(path.kind == ShapeKind::Path);
            CHECK(path.points == points);
            CHECK(path.closed == shapeIsClosed(s));
        }
    }
    // Los valores fuera de rango se limitan.
    ShapeStyle s;
    s.width = -3;
    s.height = std::nan("");
    s.sides = 1000;
    s.inner = 7;
    s.radius = -1;
    s.points = {{0, 0}, {1, 1}};
    const ShapeStyle ok = sanitizedShape(s);
    CHECK(ok.width > 0);
    CHECK(ok.height == Approx(0.3));
    CHECK(ok.sides == 24);
    CHECK(ok.inner == Approx(0.95));
    CHECK(ok.radius == 0);
    CHECK(ok.points.empty()); // solo los trazados tienen puntos
    s.kind = ShapeKind::Path;
    s.points = {{0, 0}};
    CHECK(sanitizedShape(s).points.size() >= 3); // un trazado sin puntos suficientes no vale
}

TEST_CASE("F8: dibujo a mano", "[core][f8][elementos]")
{
    // Una recta con temblores diminutos y una esquina.
    std::vector<PathPoint> stroke;
    for (int i = 0; i <= 50; ++i)
        stroke.push_back({double(i * 2), 100.0 + (i % 2) * 0.4});
    for (int i = 1; i <= 50; ++i)
        stroke.push_back({100.0, 100.0 + i * 2.0});
    const auto simple = simplifyStroke(stroke, 1.0);
    CHECK(simple.size() < 8);
    CHECK(simple.front().x == stroke.front().x);
    CHECK(simple.back().y == stroke.back().y);

    const auto smooth = smoothPath({{0, 0}, {10, 0}, {10, 10}}, false);
    CHECK(smooth[1].outX == Approx(10.0 / 6));
    CHECK(smooth[1].inX == Approx(-10.0 / 6));
    CHECK(smooth[1].outY == Approx(10.0 / 6));

    // La forma queda donde se dibujó: esquina superior izquierda en (100, 50), 200 × 100 píxeles.
    const DrawnShape d = shapeFromDrawing({{100, 50}, {300, 50}, {300, 150}}, true, 800, 400, {});
    CHECK(d.style.kind == ShapeKind::Path);
    CHECK(d.style.width == Approx(0.5));
    CHECK(d.style.height == Approx(0.25));
    CHECK(d.x == Approx(200.0 / 800 - 0.5));
    CHECK(d.y == Approx(100.0 / 400 - 0.5));
    CHECK(d.style.points[0].x == Approx(-0.5));
    CHECK(d.style.points[2].y == Approx(0.5));
    // Una raya horizontal tiene caja con algo de alto.
    CHECK(shapeFromDrawing({{0, 100}, {200, 100}}, false, 800, 400, {}).style.height >= 0.02);
}

TEST_CASE("F8: dibujo de las formas", "[render][f8][elementos]")
{
    const QImage base = draw(box());
    const QRect r = ink(base);
    CHECK(std::abs(r.width() - 288) <= 2);
    CHECK(std::abs(r.height() - 180) <= 2);
    CHECK(std::abs(r.center().x() - W / 2) <= 1);
    CHECK(std::abs(r.center().y() - H / 2) <= 1);
    CHECK(qRed(base.pixel(W / 2, H / 2)) == 255);

    SECTION("redondeo, contorno y guiones")
    {
        ShapeStyle s = box();
        s.radius = 0.6;
        const QImage round = draw(s);
        CHECK(qAlpha(base.pixel(r.left() + 3, r.top() + 3)) == 255);
        CHECK(qAlpha(round.pixel(r.left() + 3, r.top() + 3)) == 0);

        s = box();
        s.fill = 0;
        s.strokeWidth = 0.05; // 18 px, mitad fuera de la caja
        s.stroke = 0xFFFF0000;
        const QImage outline = draw(s);
        CHECK(qAlpha(outline.pixel(W / 2, H / 2)) == 0);
        CHECK(qRed(outline.pixel(W / 2, r.top())) == 255);
        CHECK(std::abs(ink(outline).width() - (288 + 18)) <= 3);
        s.dash = 2;
        CHECK(count(draw(s)) < count(outline) * 7 / 10);
    }
    SECTION("degradado, sombra y brillo")
    {
        ShapeStyle s = box();
        s.fill = 0xFFFF0000;
        s.fill2 = 0xFF0000FF;
        s.gradientAngle = 0;
        const QImage g = draw(s);
        CHECK(qRed(g.pixel(r.left() + 5, H / 2)) > 200);
        CHECK(qBlue(g.pixel(r.right() - 5, H / 2)) > 200);

        s = box();
        s.shadow = true;
        const QImage shadow = draw(s);
        CHECK(ink(shadow, 20).bottom() > r.bottom() + 2);
        CHECK(qRed(shadow.pixel(W / 2, r.bottom() + 2)) < 30); // negra

        s = box();
        s.glow = 0.4;
        s.glowColor = 0xFF00FF00;
        const QImage glow = draw(s);
        CHECK(ink(glow, 20).width() > r.width() + 20);
        CHECK(qGreen(glow.pixel(W / 2, r.top() - 8)) > 150);
    }
    SECTION("el trazo se dibuja poco a poco")
    {
        ShapeStyle s = box();
        s.strokeWidth = 0.03;
        s.stroke = 0xFFFF0000;
        const QImage start = draw(s, 0.02), half = draw(s, 0.5), almost = draw(s, 0.8), done = draw(s);
        CHECK(count(start) < count(half));
        CHECK(count(half) < count(almost));
        CHECK(qAlpha(half.pixel(W / 2, H / 2)) == 0);      // aún sin relleno
        CHECK(qAlpha(almost.pixel(W / 2, H / 2)) > 60);    // apareciendo
        CHECK(qAlpha(almost.pixel(W / 2, H / 2)) < 200);
        CHECK(qAlpha(done.pixel(W / 2, H / 2)) == 255);
        // Sin contorno, se traza con el color del relleno mientras se dibuja y luego desaparece.
        s.strokeWidth = 0;
        CHECK(count(draw(s, 0.3)) > 100);
        CHECK(ink(draw(s)) == r);
    }
    SECTION("un trazado abierto no se rellena")
    {
        ShapeStyle s;
        s.kind = ShapeKind::Path;
        s.width = 0.8;
        s.height = 0.5;
        s.points = {{-0.5, 0.5}, {0.0, -0.5}, {0.5, 0.5}};
        s.closed = false;
        s.fill = 0xFFFFFFFF;
        s.strokeWidth = 0.01;
        CHECK(qAlpha(draw(s).pixel(W / 2, H / 2 + 40)) == 0);
        s.closed = true;
        CHECK(qAlpha(draw(s).pixel(W / 2, H / 2 + 40)) == 255);
    }
    SECTION("casos extremos")
    {
        for (int k = 0; k < kShapeKindCount; ++k) {
            ShapeStyle s;
            s.kind = ShapeKind(k);
            s.width = 8;
            s.height = 0.005;
            s.strokeWidth = 0.25;
            s.glow = 0.5;
            s.dash = 12;
            s.shadow = true;
            for (double progress : {0.0, 0.001, 0.999, 1.0})
                CHECK(draw(s, progress, 64, 36).size() == QSize(64, 36));
        }
    }
}

TEST_CASE("F8: formas incluidas", "[core][render][f8][elementos]")
{
    std::set<std::string> ids, names, categories;
    for (const ShapePreset& p : shapePresets()) {
        INFO(p.id);
        CHECK(ids.insert(p.id).second);
        CHECK(names.insert(p.name).second);
        categories.insert(p.category);
        CHECK(sanitizedShape(p.style) == p.style); // dentro de los límites
        CHECK(shapeFromJson(shapeToJson(p.style)) == p.style);
        const QImage image = draw(p.style);
        CHECK(count(image, 10) > 100);
    }
    CHECK(shapePresets().size() >= 28);
    CHECK(categories.size() == 5);
}

TEST_CASE("F8: stickers incluidos", "[render][f8][elementos]")
{
    render::QtGraphicsRenderer renderer;
    std::set<std::string> ids;
    // Se salen a propósito del recuadro de su animación (caen o suben).
    const std::set<std::string> overflowing{"confeti", "globos"};
    for (const BuiltinSticker& b : builtinStickers()) {
        INFO(b.id);
        CHECK(ids.insert(b.id).second);
        StickerStyle s;
        s.source = kBuiltinStickerPrefix + b.id;
        s.size = 0.8;
        const auto info = render::stickerInfo(s.source);
        REQUIRE(info);
        CHECK(info->width == 512);
        CHECK(info->height == 512);
        CHECK(info->seconds > 0.9);
        CHECK(info->seconds < 6);
        // En un cuadro del tamaño de la animación más un margen: nada se sale ni se queda vacío.
        s.size = 0.8;
        constexpr int side = 400;
        std::vector<QImage> frames;
        int painted = 0;
        for (int i = 0; i < 8; ++i) {
            frames.push_back(toImage(renderer.sticker(s, side, side, info->seconds * i / 8.0)));
            painted = std::max(painted, count(frames.back()));
            const QRect r = ink(frames.back());
            if (!r.isNull() && !overflowing.contains(b.id)) {
                CHECK(r.left() >= 36); // 0,8 de 400 deja 40 a cada lado
                CHECK(r.right() <= side - 37);
                CHECK(r.top() >= 36);
                CHECK(r.bottom() <= side - 37);
            }
        }
        CHECK(painted > 600);
        CHECK(std::any_of(frames.begin() + 1, frames.end(), [&](const QImage& f) { return f != frames.front(); })); // se mueve
        // Al repetir vuelve a lo mismo; sin repetir se queda al final.
        CHECK(toImage(renderer.sticker(s, side, side, info->seconds * 3 / 8.0 + info->seconds * 2)) == frames[3]);
        s.loop = false;
        CHECK(toImage(renderer.sticker(s, side, side, info->seconds * 10))
              == toImage(renderer.sticker(s, side, side, info->seconds * 20)));
    }
    CHECK(ids.size() == 20);
}

TEST_CASE("F8: stickers de archivo", "[render][f8][elementos]")
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("caja año ñ.json"));
    {
        // Un cuadrado verde de 100 × 50 en una animación de 200 × 100 con una imagen que se desplaza.
        QFile f(path);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(R"({"v":"5.7.0","fr":10,"ip":0,"op":10,"w":200,"h":100,"layers":[{"ty":4,"ind":1,"ip":0,"op":10,"st":0,
            "ks":{"p":{"a":1,"k":[{"t":0,"s":[50,50],"o":{"x":[0],"y":[0]},"i":{"x":[1],"y":[1]}},{"t":10,"s":[150,50]}]}},
            "shapes":[{"ty":"gr","it":[{"ty":"rc","p":{"a":0,"k":[0,0]},"s":{"a":0,"k":[100,50]},"r":{"a":0,"k":0}},
            {"ty":"fl","c":{"a":0,"k":[0,1,0,1]},"o":{"a":0,"k":50}},{"ty":"tr"}]}]}]})");
    }
    const std::string source = path.toStdString();
    const auto info = render::stickerInfo(source);
    REQUIRE(info);
    CHECK(info->width == 200);
    CHECK(info->seconds == Approx(1.0));
    render::QtGraphicsRenderer renderer;
    StickerStyle s;
    s.source = source;
    s.size = 0.5; // el lado mayor, 180 px de 360
    const QImage first = toImage(renderer.sticker(s, W, H, 0.0));
    const QRect r = ink(first);
    CHECK(std::abs(r.width() - 90) <= 2);
    CHECK(std::abs(r.height() - 45) <= 2);
    CHECK(std::abs(r.left() - (W / 2 - 90)) <= 2);
    // Sin premultiplicar: verde pleno con la mitad de opacidad.
    const QRgb pixel = first.pixel(r.center());
    CHECK(qAlpha(pixel) == Approx(128).margin(3));
    CHECK(qGreen(pixel) > 250);
    CHECK(qRed(pixel) < 5);
    CHECK(ink(toImage(renderer.sticker(s, W, H, 0.5))).left() == Approx(r.left() + 45).margin(2));

    // Archivos que no son animaciones.
    const QString bad = dir.filePath("malo.json");
    {
        QFile f(bad);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write("{\"hola\": 1}");
    }
    CHECK_FALSE(render::stickerInfo(bad.toStdString()));
    CHECK_FALSE(render::stickerInfo(dir.filePath("no-existe.json").toStdString()));
    CHECK_FALSE(render::stickerInfo("nova:no-existe"));
    s.source = bad.toStdString();
    CHECK_FALSE(renderer.sticker(s, W, H, 0.0));
    CHECK(stickerName(source) == "caja año ñ");
    CHECK(stickerName("nova:corazon") == "Corazón");
}

TEST_CASE("F8: clips de formas y stickers", "[core][f8][elementos]")
{
    Project p = Project::createDefault(); // 30 fps
    const Id v1 = p.videoTracks[0].id;
    ShapeStyle shape = shapePresets()[0].style;
    shape.drawSeconds = 1.0;
    const Id a = edit::placeShape(p, v1, 0, 90, shape);
    StickerStyle sticker;
    sticker.source = "nova:corazon";
    sticker.speed = 2.0;
    const Id b = edit::placeSticker(p, v1, 90, 90, sticker);
    REQUIRE(a != kNoId);
    REQUIRE(b != kNoId);
    CHECK(edit::placeSticker(p, v1, 200, 30, {}) == kNoId); // sin origen
    CHECK(p.validate());

    // El trazo avanza durante el primer segundo.
    auto layer = [&](FramePos f) {
        const auto layers = videoLayersAt(p, f);
        REQUIRE(layers.size() == 1);
        return layers[0];
    };
    CHECK(layer(0).shapeProgress == Approx(1.0 / 30));
    CHECK(layer(14).shapeProgress == Approx(0.5));
    CHECK(layer(60).shapeProgress == 1.0);
    // El sticker va al doble de velocidad y, al dividirlo, la segunda parte sigue por donde iba.
    CHECK(layer(90 + 15).stickerSeconds == Approx(1.0));
    const Id right = edit::splitClip(p, b, 120);
    REQUIRE(right != kNoId);
    CHECK(layer(135).stickerSeconds == Approx(3.0));
    // Sin límite al alargarlos.
    CHECK(edit::trimClip(p, right, edit::Edge::End, 3000) == FramePos(3000));

    const auto loaded = deserializeProject(serializeProject(p, "C:/p/a.mxproj"), "C:/p/a.mxproj");
    INFO(loaded.error.toStdString());
    REQUIRE(loaded.project);
    CHECK(*loaded.project == p);

    const auto imported = otio::importTimeline(otio::exportTimeline(p, "a"), {}, {});
    REQUIRE(imported.project);
    const auto& clips = imported.project->videoTracks[0].clips;
    REQUIRE(clips.size() == 3);
    CHECK(clips[0].shape == p.findClip(a)->shape);
    CHECK(clips[1].sticker == p.findClip(b)->sticker);
    CHECK(clips[2].sourceIn == p.findClip(right)->sourceIn);

    // Editar el estilo.
    ShapeStyle changed = shape;
    changed.sides = 99;
    CHECK(edit::setShapeStyle(p, a, changed));
    CHECK(p.findClip(a)->shape->sides == 24);
    CHECK_FALSE(edit::setShapeStyle(p, b, changed)); // no es una forma
    StickerStyle big = sticker;
    big.size = 50;
    CHECK(edit::setStickerStyle(p, b, big));
    CHECK(p.findClip(b)->sticker->size == 2.0);
}

TEST_CASE("F8: pantalla dividida", "[core][f8][elementos]")
{
    std::set<std::string> ids;
    for (const SplitLayout& l : splitLayouts()) {
        INFO(l.id);
        CHECK(ids.insert(l.id).second);
        CHECK(l.cells.size() >= 2);
        for (const LayoutCell& c : l.cells) {
            CHECK(c.x >= 0);
            CHECK(c.y >= 0);
            CHECK(c.x + c.width <= 1.0001);
            CHECK(c.y + c.height <= 1.0001);
        }
    }
    CHECK(splitLayouts().size() >= 16);

    Project p = Project::createDefault(); // 1920 × 1080
    MediaItem wide;
    wide.path = "C:/v/a.mp4";
    wide.hasVideo = true;
    wide.width = 1920;
    wide.height = 1080;
    wide.duration = 60 * kUsPerSecond;
    MediaItem tall = wide;
    tall.path = "C:/v/b.mp4";
    tall.width = 1080;
    tall.height = 1920;
    const Id m1 = edit::addMedia(p, wide), m2 = edit::addMedia(p, tall);
    const Id v1 = p.videoTracks[0].id;
    // En la misma pista, uno tras otro, y con animaciones de posición y recorte previas.
    const Id a = edit::placeClip(p, v1, m1, 30, 0, 90);
    const Id b = edit::placeClip(p, v1, m2, 120, 0, 60);
    REQUIRE(edit::toggleKeyframe(p, a, edit::Property::PositionX, 0));

    auto check = [&](const SplitLayout& layout, const std::vector<std::pair<Id, double>>& clips, double gap) {
        const double W_ = p.settings.width, H_ = p.settings.height;
        const double half = gap * H_ / 2;
        for (size_t i = 0; i < clips.size(); ++i) {
            const Clip& c = clipOf(p, clips[i].first);
            const LayoutCell& cell = layout.cells[i];
            const Visible v = visibleRect(p, c, clips[i].second);
            INFO(layout.id << " celda " << i);
            CHECK(v.left * W_ == Approx(2 * half + cell.x * (W_ - 2 * half)).margin(0.01));
            CHECK(v.right * W_ == Approx((cell.x + cell.width) * (W_ - 2 * half)).margin(0.01));
            CHECK(v.top * H_ == Approx(2 * half + cell.y * (H_ - 2 * half)).margin(0.01));
            CHECK(v.bottom * H_ == Approx((cell.y + cell.height) * (H_ - 2 * half)).margin(0.01));
            CHECK_FALSE(c.transform.x.isAnimated());
        }
    };
    const std::vector<std::pair<Id, double>> both{{a, 16.0 / 9}, {b, 9.0 / 16}};
    for (const char* id : {"columnas2", "filas2", "pip-abajo-derecha"}) {
        Project copy = p;
        const SplitLayout& layout = *findSplitLayout(id);
        REQUIRE(edit::applyLayout(p, {b, a}, layout) == 2);
        check(layout, both, 0.0);
        CHECK(p.validate());
        // Se apilan: a abajo, b en la pista de encima, los dos desde el inicio del primero.
        CHECK(p.videoTracks.size() == 2);
        CHECK(p.trackOfClip(a)->id == v1);
        CHECK(p.trackOfClip(b)->id != v1);
        CHECK(clipOf(p, a).start == 30);
        CHECK(clipOf(p, b).start == 30);
        p = copy;
    }
    const SplitLayout& columns = *findSplitLayout("columnas2");
    REQUIRE(edit::applyLayout(p, {a, b}, columns, 0.02) == 2);
    check(columns, both, 0.02);
    // Repetirlo no cambia nada.
    CHECK(edit::applyLayout(p, {a, b}, columns, 0.02) == 0);
    // Ya a la vez en pistas distintas, no se mueven en el tiempo.
    REQUIRE(edit::moveClips(p, {b}, 15));
    const SplitLayout& rows = *findSplitLayout("filas2");
    REQUIRE(edit::applyLayout(p, {a, b}, rows) == 2);
    CHECK(clipOf(p, b).start == 45);
    check(rows, both, 0.0);

    // Más clips que huecos: los de arriba no cambian. Pistas bloqueadas, tampoco.
    const Id extra = edit::placeShape(p, edit::addTrack(p, TrackKind::Video), 30, 90, {});
    const Clip untouched = clipOf(p, extra);
    CHECK(edit::applyLayout(p, {a, b, extra}, columns) == 2);
    CHECK(clipOf(p, extra) == untouched);
    CHECK(edit::setTrackLocked(p, v1, true));
    const Clip locked = clipOf(p, a);
    CHECK(edit::applyLayout(p, {a, b, extra}, columns) == 2); // los otros dos
    CHECK(clipOf(p, a) == locked);
    CHECK(edit::applyLayout(p, {}, columns) == 0);
    CHECK(p.validate());
}

TEST_CASE("F8: formas, stickers y pantalla dividida compuestos en la GPU", "[render][f8][elementos]")
{
    render::OffscreenRenderer renderer;
    if (!renderer.init(W, H))
        SKIP("Sin GPU");
    engine::VideoSources sources(false);
    sources.setGraphicsRenderer(std::make_shared<render::QtGraphicsRenderer>());
    Project p = Project::createDefault();
    p.settings.width = W;
    p.settings.height = H;
    ShapeStyle red;
    red.width = double(W) / H;
    red.height = 1.0;
    red.fill = 0xFFFF0000;
    ShapeStyle blue = red;
    blue.fill = 0xFF0000FF;
    const Id a = edit::placeShape(p, p.videoTracks[0].id, 0, 30, red);
    const Id b = edit::placeShape(p, edit::addTrack(p, TrackKind::Video), 0, 30, blue);
    REQUIRE(edit::applyLayout(p, {a, b}, *findSplitLayout("columnas2"), 0.02) == 2);

    std::vector<uint8_t> rgba;
    auto pixel = [&](int x, int y) {
        const uint8_t* px = rgba.data() + (size_t(y) * W + size_t(x)) * 4;
        return QColor(px[0], px[1], px[2]);
    };
    REQUIRE(renderer.render(sources.build(p, 0), rgba));
    CHECK(pixel(W / 4, H / 2) == QColor(255, 0, 0));
    CHECK(pixel(3 * W / 4, H / 2) == QColor(0, 0, 255));
    CHECK(pixel(W / 2, H / 2) == QColor(0, 0, 0)); // la separación
    CHECK(pixel(2, H / 2) == QColor(0, 0, 0));

    // Un sticker encima, a media pantalla.
    StickerStyle s;
    s.source = "nova:grabando";
    s.size = 0.5;
    REQUIRE(edit::placeSticker(p, edit::addTrack(p, TrackKind::Video), 0, 30, s) != kNoId);
    REQUIRE(renderer.render(sources.build(p, 0), rgba));
    CHECK(pixel(W / 2, H / 2).red() > 200); // el punto rojo del centro
    CHECK(pixel(W / 2, H / 2).blue() < 120);
}

TEST_CASE("F8: formas, stickers y dibujo desde la aplicación", "[app][f8][elementos]")
{
    QSettings().remove(QStringLiteral("biblioteca/stickers"));
    ProjectController project;
    project.newProject();
    auto added = [&] { return *project.project().findClip(Id(project.selection()[0].toLongLong())); };

    const QVariantList shapes = project.shapeCatalog();
    REQUIRE(shapes.size() == int(shapePresets().size()));
    CHECK(shapes[0].toMap()["preview"].toString() == "shape/rectangulo");
    int at = 0;
    for (const ShapePreset& preset : shapePresets()) {
        INFO(preset.id);
        REQUIRE(project.addShape(QString::fromStdString(preset.id), -1, at));
        at += 200;
        const Clip c = added();
        REQUIRE(c.shape);
        if (!preset.fullWidth)
            CHECK(*c.shape == preset.style);
        else
            CHECK(c.shape->width == Approx(16.0 / 9));
        CHECK(c.transform.y.value == preset.y);
        for (size_t i = 0; i < preset.animations.size(); ++i)
            CHECK(c.animations[i].type == preset.animations[i].type);
    }
    CHECK_FALSE(project.addShape("no-existe"));

    for (const QVariant& v : project.stickerCatalog()) {
        const QString source = v.toMap()["source"].toString();
        INFO(source.toStdString());
        REQUIRE(project.addSticker(source, -1, at));
        at += 200;
        CHECK(added().sticker->source == source.toStdString());
    }
    CHECK_FALSE(project.addSticker("nova:no-existe"));

    // En vertical: las formas anchas y los stickers se reducen; los fondos cubren el cuadro.
    project.setProjectSettings(1080, 1920, 30, 1);
    REQUIRE(project.addShape("linea", -1, at));
    CHECK(added().shape->width <= 0.9 * 1080 / 1920 + 1e-9);
    REQUIRE(project.addShape("fondo-color", -1, at + 200));
    CHECK(added().shape->width == Approx(1080.0 / 1920));
    REQUIRE(project.addSticker("nova:destellos", -1, at + 400));
    CHECK(added().sticker->size <= 0.9 * 1080 / 1920 + 1e-9);
    project.setProjectSettings(1920, 1080, 30, 1);
    at += 600;

    // Propiedades.
    REQUIRE(project.addShape("rectangulo", -1, at));
    const qint64 id = qint64(added().id);
    project.setShapeStyle(id, {{"fill", "#ff102030"}, {"fill2", "#ff405060"}, {"strokeWidth", 0.02}, {"radius", 0.5},
                               {"drawSeconds", 1.5}, {"glow", 0.2}, {"shadow", true}});
    project.endInteraction();
    QVariantMap info = project.clipInfo(id);
    CHECK(info["isShape"].toBool());
    CHECK(info["name"].toString() == "Forma: Rectángulo");
    CHECK(info["shape"].toMap()["fill"].toString().compare("#ff102030", Qt::CaseInsensitive) == 0);
    CHECK(info["shape"].toMap()["radius"].toDouble() == 0.5);
    project.setShapeStyle(id, {{"fill", ""}});
    CHECK(project.clipInfo(id)["shape"].toMap()["fill"].toString().isEmpty());
    // El recuadro del visor rodea la forma, no todo el lienzo.
    QVariantMap geo = project.clipGeometry(id);
    CHECK(geo["contentWidth"].toDouble() == Approx(0.55 * 1080 / 1920));
    CHECK(geo["contentHeight"].toDouble() == Approx(0.32));
    CHECK(geo["shapePath"].toMap().isEmpty());
    // Convertir en trazado y mover un punto.
    project.setShapeStyle(id, {{"kind", int(ShapeKind::Path)}});
    CHECK(added().shape->kind == ShapeKind::Path);
    geo = project.clipGeometry(id);
    QVariantList points = geo["shapePath"].toMap()["points"].toList();
    REQUIRE(points.size() == 8); // las cuatro esquinas redondeadas
    QVariantList first = points[0].toList();
    first[0] = -0.7;
    points[0] = QVariant(first);
    project.setShapePoints(id, points);
    CHECK(added().shape->points[0].x == Approx(-0.7));
    project.undo();
    CHECK(added().shape->points[0].x != Approx(-0.7));

    // Dibujo con la pluma: un triángulo en la mitad izquierda.
    auto point = [](double x, double y) { return QVariant(QVariantList{x, y, 0.0, 0.0, 0.0, 0.0}); };
    const QVariantMap look{{"stroke", "#ffff0000"}, {"strokeWidth", 0.01}, {"fill", "#8000ff00"}};
    REQUIRE(project.addDrawing({point(0.1, 0.2), point(0.4, 0.2), point(0.25, 0.8)}, true, false, look));
    Clip drawing = added();
    CHECK(drawing.shape->closed);
    CHECK(drawing.shape->fill == 0x8000FF00);
    CHECK(drawing.shape->points.size() == 3);
    CHECK(drawing.shape->width == Approx(0.3 * 1920 / 1080));
    CHECK(drawing.transform.x.value == Approx(-0.25));
    CHECK(drawing.transform.y.value == Approx(0.0).margin(1e-9));
    // Con el lápiz: el trazo se simplifica y suaviza.
    QVariantList hand;
    for (int i = 0; i <= 200; ++i)
        hand.append(point(0.2 + 0.003 * i, 0.5 + 0.2 * std::sin(i / 200.0 * 6.283)));
    REQUIRE(project.addDrawing(hand, false, true, look));
    drawing = added();
    CHECK_FALSE(drawing.shape->closed);
    CHECK(drawing.shape->fill == 0); // abierto: sin relleno
    CHECK(drawing.shape->points.size() < 40);
    CHECK(drawing.shape->points.size() > 4);
    CHECK_FALSE(project.addDrawing({point(0.5, 0.5)}, false, false, look));

    // Arrastrar en el visor es un solo paso de deshacer, aunque cambien x e y.
    const qint64 moved = qint64(drawing.id);
    project.setClipPosition(moved, 0.1, 0.2);
    project.setClipPosition(moved, 0.2, 0.3);
    project.endInteraction();
    CHECK(added().transform.x.value == Approx(0.2));
    CHECK(added().transform.y.value == Approx(0.3));
    project.undo();
    CHECK(added().transform.x.value == drawing.transform.x.value);
    CHECK(added().transform.y.value == drawing.transform.y.value);

    // Stickers importados.
    QTemporaryDir dir;
    const QString file = dir.filePath("mio.json");
    REQUIRE(QFile::copy(":/movix/stickers/visto.json", file));
    CHECK_FALSE(project.importSticker(QUrl::fromLocalFile(dir.filePath("nada.json"))));
    const int before = int(project.stickerCatalog().size());
    REQUIRE(project.importSticker(QUrl::fromLocalFile(file)));
    REQUIRE(project.importSticker(QUrl::fromLocalFile(file))); // sin repetirlo
    REQUIRE(project.stickerCatalog().size() == before + 1);
    const QVariantMap mine = project.stickerCatalog().last().toMap();
    CHECK(mine["user"].toBool());
    CHECK(mine["name"].toString() == "mio");
    REQUIRE(project.addSticker(mine["source"].toString(), -1, at + 600));
    const qint64 sticker = qint64(added().id);
    CHECK(project.clipInfo(sticker)["name"].toString() == "mio");
    project.setStickerStyle(sticker, {{"size", 0.6}, {"speed", 2.0}, {"loop", false}});
    CHECK(added().sticker->size == 0.6);
    CHECK_FALSE(added().sticker->loop);
    CHECK(project.clipGeometry(sticker)["contentHeight"].toDouble() == Approx(0.6));
    project.removeUserSticker(mine["source"].toString());
    CHECK(project.stickerCatalog().size() == before);

    // Pantalla dividida desde la aplicación.
    QString notice;
    QObject::connect(&project, &ProjectController::notice, [&](const QString& text) { notice = text; });
    project.clearSelection();
    CHECK_FALSE(project.applyLayout("columnas2"));
    CHECK_FALSE(notice.isEmpty());
    project.select(id, false);
    project.select(sticker, true);
    notice.clear();
    REQUIRE(project.applyLayout("columnas3", 0.01));
    CHECK(notice.contains("3"));
    CHECK(project.project().validate());
    CHECK(project.layoutCatalog().size() == int(splitLayouts().size()));
}

// Hoja para revisar a la vista las formas y los stickers: MOVIX_ELEMENTS_SHEET.
TEST_CASE("F8: hoja de formas y stickers", "[.hoja-elementos]")
{
    const QString path = qEnvironmentVariable("MOVIX_ELEMENTS_SHEET");
    REQUIRE_FALSE(path.isEmpty());
    constexpr int tw = 240, th = 135, columns = 5;
    const int shapeRows = (int(shapePresets().size()) + columns - 1) / columns;
    QImage sheet(columns * (tw + 6), shapeRows * (th + 20) + int(builtinStickers().size()) * (th + 20), QImage::Format_RGB32);
    sheet.fill(QColor(30, 34, 46));
    QPainter p(&sheet);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    int i = 0;
    for (const ShapePreset& preset : shapePresets()) {
        const QPoint at(i % columns * (tw + 6), i / columns * (th + 20));
        p.fillRect(QRect(at, QSize(tw, th)), QColor(80, 100, 120));
        ShapeStyle s = preset.style;
        p.drawImage(QRect(at + QPoint(int(preset.x * tw), 0), QSize(tw, th)), draw(s, 1.0, 960, 540));
        p.setPen(Qt::white);
        p.drawText(at + QPoint(4, th + 14), QString::fromStdString(preset.category + " · " + preset.name));
        ++i;
    }
    render::QtGraphicsRenderer renderer;
    int row = 0;
    for (const BuiltinSticker& b : builtinStickers()) {
        StickerStyle s;
        s.source = kBuiltinStickerPrefix + b.id;
        s.size = 0.8;
        const auto info = render::stickerInfo(s.source);
        REQUIRE(info);
        const int y = shapeRows * (th + 20) + row * (th + 20);
        for (int k = 0; k < columns; ++k) {
            const QPoint at(k * (tw + 6), y);
            p.fillRect(QRect(at, QSize(tw, th)), QColor(80, 100, 120));
            const QImage image = toImage(renderer.sticker(s, 270, 270, info->seconds * (k + 0.5) / columns));
            p.drawImage(QRect(at + QPoint((tw - th) / 2, 0), QSize(th, th)), image);
        }
        p.setPen(Qt::white);
        p.drawText(QPoint(4, y + th + 14), QString::fromStdString(b.category + " · " + b.name));
        ++row;
    }
    p.end();
    CHECK(sheet.save(path));
}
