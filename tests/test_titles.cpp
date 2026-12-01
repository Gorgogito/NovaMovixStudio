// F8: degradado, brillo, curva y separación en los títulos, y las plantillas incluidas.
#include "ProjectController.h"
#include "core/Animations.h"
#include "core/Edits.h"
#include "core/Otio.h"
#include "core/ProjectFile.h"
#include "core/TitleTemplates.h"
#include "render/GraphicsRenderer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <set>

using namespace movix;
using namespace movix::core;
using Catch::Approx;

namespace {

constexpr int W = 640, H = 360;

// Una fuente cargada del archivo: así las letras son las mismas con cualquier plataforma de Qt (la
// de las pruebas, sin pantalla, no tiene las del sistema).
std::string loadedFont()
{
    static const std::string family = [] {
        const int id = QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/arialbd.ttf"));
        const QStringList families = QFontDatabase::applicationFontFamilies(id);
        return families.isEmpty() ? std::string() : families.front().toStdString();
    }();
    REQUIRE_FALSE(family.empty());
    return family;
}

TitleStyle plain(const std::string& text, double size = 0.2)
{
    TitleStyle s;
    s.text = text;
    s.font = loadedFont();
    s.size = size;
    s.shadow = false;
    return s;
}

QImage draw(const TitleStyle& s, int w = W, int h = H, int chars = -1)
{
    const auto frame = render::QtGraphicsRenderer().render(s, w, h, chars);
    return QImage(frame->rgba.data(), frame->width, frame->height, frame->width * 4, QImage::Format_RGBA8888).copy();
}

// Rectángulo que ocupan los píxeles con alfa mayor que `threshold`.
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

// Color medio de las letras (píxeles casi opacos) dentro de `area`.
QColor meanColor(const QImage& image, const QRect& area)
{
    double r = 0, g = 0, b = 0;
    int n = 0;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x) {
            const QRgb p = image.pixel(x, y);
            if (qAlpha(p) > 240)
                r += qRed(p), g += qGreen(p), b += qBlue(p), ++n;
        }
    REQUIRE(n > 0);
    return QColor(int(r / n), int(g / n), int(b / n));
}

// Fila más alta con letras en una franja de columnas.
int topAt(const QImage& image, int from, int to)
{
    return ink(image.copy(from, 0, to - from, image.height())).top();
}

} // namespace

TEST_CASE("F8: degradado, brillo y separación de los títulos", "[render][f8][titulos]")
{
    TitleStyle s = plain("MMMM");
    const QImage base = draw(s);
    const QRect box = ink(base);
    REQUIRE(box.width() > 200);

    SECTION("degradado hacia abajo y hacia la derecha")
    {
        s.color = 0xFFFF0000;
        s.color2 = 0xFF0000FF;
        const QImage down = draw(s);
        const QRect half(box.left(), box.top(), box.width(), box.height() / 3);
        const QRect low(box.left(), box.bottom() - box.height() / 3, box.width(), box.height() / 3);
        CHECK(meanColor(down, half).red() > meanColor(down, half).blue() + 60);
        CHECK(meanColor(down, low).blue() > meanColor(down, low).red() + 60);
        s.gradientAngle = 0;
        const QImage right = draw(s);
        const QRect first(box.left(), box.top(), box.width() / 4, box.height());
        const QRect last(box.right() - box.width() / 4, box.top(), box.width() / 4, box.height());
        CHECK(meanColor(right, first).red() > meanColor(right, first).blue() + 100);
        CHECK(meanColor(right, last).blue() > meanColor(right, last).red() + 100);
        CHECK(ink(right) == box); // solo cambia el color
    }
    SECTION("brillo alrededor de las letras, de su color")
    {
        s.glowColor = 0xFF00FF00;
        CHECK(draw(s) == base); // sin alcance no hay brillo
        s.glow = 0.4;
        const QImage glow = draw(s);
        CHECK(ink(glow, 20).width() > box.width() + 20);
        CHECK(ink(glow, 20).height() > box.height() + 20);
        const QRgb halo = glow.pixel(box.center().x(), box.top() - 8);
        CHECK(qAlpha(halo) > 20);
        CHECK(qGreen(halo) > qRed(halo) + 80);
        // Se apaga con la distancia y las letras siguen encima.
        CHECK(qAlpha(glow.pixel(box.center().x(), box.top() - 8)) > qAlpha(glow.pixel(box.center().x(), box.top() - 28)));
        CHECK(meanColor(glow, box).red() > 150);
        s.glowColor = 0x4000FF00; // más transparente, más tenue
        CHECK(qAlpha(draw(s).pixel(box.center().x(), box.top() - 8)) < qAlpha(halo));
    }
    SECTION("separación entre letras, sin descentrar")
    {
        s.spacing = 0.3;
        const QRect wide = ink(draw(s));
        CHECK(wide.width() > box.width() + 3 * 0.25 * 0.2 * H);
        CHECK(std::abs(wide.center().x() - box.center().x()) <= 2);
    }
}

TEST_CASE("F8: texto en curva", "[render][f8][titulos]")
{
    TitleStyle s = plain("MMMMMMMMM", 0.09);
    const QImage straight = draw(s);
    const QRect box = ink(straight);
    const int edge = box.width() / 9;
    auto ends = [&](const QImage& image) {
        const QRect r = ink(image);
        return std::pair(topAt(image, r.left(), r.left() + edge), topAt(image, W / 2 - edge / 2, W / 2 + edge / 2));
    };
    {
        const auto [side, middle] = ends(straight);
        CHECK(std::abs(side - middle) <= 1);
    }
    s.curve = 100;
    const QImage arch = draw(s);
    CHECK(ends(arch).first > ends(arch).second + 20); // los extremos más abajo
    CHECK(ink(arch).height() > box.height() + 20);
    CHECK(std::abs(ink(arch).center().x() - W / 2) <= 3);
    CHECK(std::abs(ink(arch).center().y() - H / 2) <= 3);
    s.curve = -100;
    const QImage smile = draw(s);
    CHECK(ends(smile).first + 20 < ends(smile).second);
    CHECK(std::abs(ink(smile).center().y() - H / 2) <= 3);

    // Un círculo completo: redondo, centrado y con el centro vacío.
    s.text = "MMMMMMMMMMMMMMMMMMMMMMMM";
    s.size = 0.07;
    s.curve = 360;
    const QImage ring = draw(s);
    const QRect r = ink(ring);
    CHECK(std::abs(r.width() - r.height()) <= 8);
    CHECK(std::abs(r.center().x() - W / 2) <= 4);
    CHECK(std::abs(r.center().y() - H / 2) <= 4);
    CHECK(count(ring.copy(QRect(r.center() - QPoint(r.width() / 5, r.height() / 5), QSize(2 * r.width() / 5, 2 * r.height() / 5))))
          == 0);

    // Máquina de escribir: lo escrito está donde estará en el texto completo.
    s.curve = 120;
    s.text = "ABCDE\nFGHIJ";
    const QImage full = draw(s), part = draw(s, W, H, 7);
    CHECK(count(part) > count(full) / 3);
    CHECK(count(part) < count(full) * 9 / 10);
    int outside = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            outside += qAlpha(part.pixel(x, y)) > 200 && qAlpha(full.pixel(x, y)) < 100 ? 1 : 0;
    CHECK(outside == 0);

    // Casos raros: sin texto, líneas vacías, letras fuera del plano básico y muchas líneas.
    for (const char* text : {"", "\n\n", "Uno\n\nDos", "\xF0\x9F\x8E\xAC \xC3\xB1", "a\nb\nc\nd\ne\nf\ng\nh"}) {
        s.text = text;
        for (double curve : {-360.0, -1.0, 0.4, 5.0, 360.0}) {
            s.curve = curve;
            s.glow = 0.5;
            s.color2 = 0xFFFF0000;
            CHECK(draw(s, 160, 90, 3).size() == QSize(160, 90));
        }
    }
}

TEST_CASE("F8: estilos nuevos de título al guardar", "[core][f8][titulos]")
{
    Project p = Project::createDefault();
    TitleStyle s;
    s.color2 = 0xFF112233;
    s.gradientAngle = 45;
    s.glow = 0.5;
    s.glowColor = 0x80445566;
    s.curve = -120;
    s.spacing = 0.15;
    const Id clip = edit::placeTitle(p, p.videoTracks[0].id, 0, 60, s);
    REQUIRE(clip != kNoId);

    const auto loaded = deserializeProject(serializeProject(p, "C:/p/a.mxproj"), "C:/p/a.mxproj");
    REQUIRE(loaded.project);
    CHECK(*loaded.project == p);
    const auto imported = otio::importTimeline(otio::exportTimeline(p, "a"), {}, {});
    REQUIRE(imported.project);
    CHECK(*imported.project->videoTracks[0].clips[0].title == s);

    // Los valores fuera de rango se limitan.
    QJsonObject o = titleToJson(s);
    o["gradientAngle"] = 900;
    o["glow"] = 7;
    o["curve"] = -999;
    o["spacing"] = -3;
    const TitleStyle read = titleFromJson(o);
    CHECK(read.gradientAngle == 360);
    CHECK(read.glow == 1);
    CHECK(read.curve == -360);
    CHECK(read.spacing == Approx(-0.1));
}

TEST_CASE("F8: catálogo de plantillas de título", "[core][f8][titulos]")
{
    const auto& list = titleTemplates();
    REQUIRE(list.size() == 34); // las 4 de siempre y 30 nuevas
    CHECK(list[0].id == "titulo");
    CHECK(list[1].id == "rotulo");
    CHECK(list[2].id == "fondo");
    CHECK(list[3].id == "subtitulo");
    std::set<std::string> ids, names, categories;
    for (const TitleTemplate& t : list) {
        INFO(t.id);
        CHECK(ids.insert(t.id).second);
        CHECK(names.insert(t.name).second);
        categories.insert(t.category);
        CHECK_FALSE(t.style.text.empty());
        CHECK(t.seconds >= 3.0);
        CHECK(titleFromJson(titleToJson(t.style)) == t.style); // dentro de los límites
        for (int slot = 0; slot < kAnimationSlots; ++slot) {
            const std::string& type = t.animations[size_t(slot)].type;
            if (type.empty())
                continue;
            INFO(type);
            const AnimationDef* def = findAnimation(type);
            REQUIRE(def);
            CHECK(def->combo == (slot == int(AnimationSlot::Combo)));
        }
    }
    CHECK(categories.size() == 8);
}

TEST_CASE("F8: plantillas de título desde la aplicación", "[app][f8][titulos]")
{
    QTemporaryDir dir;
    qputenv("MOVIX_TEMPLATES_DIR", dir.path().toUtf8());
    {
        ProjectController project;
        project.newProject();
        const QVariantList presets = project.titlePresets();
        REQUIRE(presets.size() == int(titleTemplates().size()));
        CHECK(presets[4].toMap()["category"].toString() == QStringLiteral("Básicos"));
        CHECK(presets[4].toMap()["id"].toString() == "limpio");

        auto added = [&] { return *project.project().findClip(Id(project.selection()[0].toLongLong())); };
        for (int i = 0; i < int(presets.size()); ++i) {
            const TitleTemplate& t = titleTemplates()[size_t(i)];
            INFO(t.id);
            REQUIRE(project.addTitle(i, -1, 400 * i));
            const Clip clip = added();
            CHECK(*clip.title == t.style); // 16:9: tal cual
            CHECK(clip.transform.x.value == t.x);
            CHECK(clip.transform.rotation.value == t.rotation);
            for (size_t slot = 0; slot < t.animations.size(); ++slot)
                CHECK(clip.animations[slot].type == t.animations[slot].type);
        }
        CHECK(project.project().validate());

        // En vertical, el texto se reduce y se acerca al centro.
        project.setProjectSettings(1080, 1920, 30, 1);
        REQUIRE(project.addTitle(1, -1, 20000));
        CHECK(added().title->size < titleTemplates()[1].style.size * 0.6);
        CHECK(std::abs(added().transform.x.value) < std::abs(titleTemplates()[1].x) * 0.5);
        project.setProjectSettings(1920, 1080, 30, 1);

        // Los estilos nuevos desde las propiedades.
        REQUIRE(project.addTitle(0, -1, 30000));
        const qint64 id = qint64(added().id);
        project.setTitleStyle(id, {{"color2", "#ff102030"}, {"gradientAngle", 30}, {"glow", 0.4}, {"glowColor", "#80ff0000"},
                                   {"curve", 200}, {"spacing", 0.2}});
        project.endInteraction();
        const QVariantMap info = project.clipInfo(id)["title"].toMap();
        CHECK(info["color2"].toString().compare("#ff102030", Qt::CaseInsensitive) == 0);
        CHECK(info["curve"].toDouble() == 200);
        CHECK(info["glow"].toDouble() == Approx(0.4));
        CHECK(info["spacing"].toDouble() == Approx(0.2));
        project.setTitleStyle(id, {{"color2", ""}});
        CHECK(project.clipInfo(id)["title"].toMap()["color2"].toString().isEmpty());

        // La plantilla propia guarda también las animaciones del clip.
        project.select(id, false);
        REQUIRE(project.setSelectionAnimation(0, "pop"));
        REQUIRE(project.setSelectionAnimation(2, "float"));
        REQUIRE(project.saveTitleTemplate(id, "Con movimiento"));
        const Clip original = *project.project().findClip(Id(id));
        const int own = int(titleTemplates().size());
        REQUIRE(project.titlePresets().size() == own + 1);
        CHECK(project.titlePresets()[own].toMap()["category"].toString() == "Propias");
        CHECK(project.titlePresets()[own].toMap()["id"].toString() == "propia:Con movimiento");
    }
    {
        ProjectController project; // leída del disco
        project.newProject();
        REQUIRE(project.addTitle(int(titleTemplates().size()), -1, 0));
        const Clip& copy = *project.project().findClip(Id(project.selection()[0].toLongLong()));
        CHECK(copy.title->curve == 200);
        CHECK(copy.animation(AnimationSlot::In).type == "pop");
        CHECK(copy.animation(AnimationSlot::Combo).type == "float");
    }
    qunsetenv("MOVIX_TEMPLATES_DIR");
}

// Necesita las fuentes del sistema: se ejecuta aparte, con la plataforma de Windows (ver
// tests/CMakeLists.txt). Con MOVIX_TITLE_SHEET guarda además una hoja con todas las plantillas.
TEST_CASE("F8: las plantillas usan fuentes de Windows y caben en el cuadro", "[.fuentes]")
{
    REQUIRE(QGuiApplication::platformName() == "windows");
    QTemporaryDir dir;
    qputenv("MOVIX_TEMPLATES_DIR", dir.path().toUtf8());
    ProjectController project;
    project.newProject();
    const int count_ = int(titleTemplates().size());
    constexpr int kTileW = 480, kTileH = 270, kColumns = 4;
    QImage sheet(kColumns * (kTileW + 6), (count_ + kColumns - 1) / kColumns * (kTileH + 24), QImage::Format_RGB32);
    sheet.fill(QColor(40, 44, 56));
    for (const QSize canvas : {QSize(1920, 1080), QSize(1080, 1920), QSize(1080, 1080)}) {
        project.setProjectSettings(canvas.width(), canvas.height(), 30, 1);
        for (int i = 0; i < count_; ++i) {
            const TitleTemplate& t = titleTemplates()[size_t(i)];
            INFO(t.id << " en " << canvas.width() << "x" << canvas.height());
            CHECK(QFontDatabase::hasFamily(QString::fromStdString(t.style.font)));
            REQUIRE(project.addTitle(i, -1, 0));
            const Clip& clip = *project.project().findClip(Id(project.selection()[0].toLongLong()));
            const QImage image = draw(*clip.title, canvas.width(), canvas.height());
            const QRect box = ink(image, 100).translated(int(clip.transform.x.value * canvas.width()),
                                                          int(clip.transform.y.value * canvas.height()));
            REQUIRE_FALSE(box.isNull());
            CHECK(box.left() >= 4);
            CHECK(box.top() >= 4);
            CHECK(box.right() <= canvas.width() - 5);
            CHECK(box.bottom() <= canvas.height() - 5);
            if (canvas.width() == 1920) {
                const QPoint at(i % kColumns * (kTileW + 6), i / kColumns * (kTileH + 24));
                QPainter p(&sheet);
                p.fillRect(QRect(at, QSize(kTileW, kTileH)), QColor(70, 90, 110));
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                p.translate(at);
                p.scale(double(kTileW) / canvas.width(), double(kTileH) / canvas.height());
                p.setClipRect(QRect(QPoint(0, 0), canvas));
                const QPointF center(canvas.width() * (0.5 + clip.transform.x.value),
                                     canvas.height() * (0.5 + clip.transform.y.value));
                p.translate(center);
                p.rotate(clip.transform.rotation.value);
                p.drawImage(QPointF(-canvas.width() / 2.0, -canvas.height() / 2.0), image);
                p.resetTransform();
                p.setPen(Qt::white);
                p.drawText(at + QPoint(4, kTileH + 16), QString::fromStdString(t.category + " · " + t.name));
            }
        }
    }
    if (const QString path = qEnvironmentVariable("MOVIX_TITLE_SHEET"); !path.isEmpty())
        CHECK(sheet.save(path));
    qunsetenv("MOVIX_TEMPLATES_DIR");
}
