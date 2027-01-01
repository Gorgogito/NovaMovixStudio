#include "CoverController.h"
#include "ProjectController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "engine/MediaImport.h"
#include "export/Cover.h"
#include "export/Exporter.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QFontDatabase>
#include <QGuiApplication>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace movix;
using namespace movix::core;
using namespace movix::exporting;
using Catch::Approx;

namespace {

// Mitad izquierda roja y mitad derecha azul.
QImage halves(int w, int h)
{
    QImage image(w, h, QImage::Format_RGB32);
    image.fill(Qt::red);
    QPainter(&image).fillRect(w / 2, 0, w - w / 2, h, Qt::blue);
    return image;
}

QImage noise(int w, int h, int low, int high)
{
    QImage image(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            image.setPixel(x, y, ((x / 4 + y / 4) % 2 ? qRgb(high, high / 2, low) : qRgb(low, low, high / 3)));
    return image;
}

double distance(const QImage& a, const QImage& b)
{
    REQUIRE(a.size() == b.size());
    double sum = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            sum += std::abs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y)));
    return sum / (a.width() * a.height());
}

} // namespace

TEST_CASE("Miniatura: el recorte llena la medida y sigue al encuadre", "[cover]")
{
    CHECK(coverCrop({1920, 1080}, {1280, 720}, {0.5, 0.5}) == QRectF(0, 0, 1920, 1080));
    CHECK(coverCrop({1920, 1080}, {1080, 1080}, {0, 0.5}) == QRectF(0, 0, 1080, 1080));
    CHECK(coverCrop({1920, 1080}, {1080, 1080}, {1, 0.5}) == QRectF(840, 0, 1080, 1080));
    CHECK(coverCrop({1000, 2000}, {1000, 1000}, {0.5, 1}) == QRectF(0, 1000, 1000, 1000));
    CHECK(coverCrop({1000, 2000}, {1000, 1000}, {0.5, 7}) == QRectF(0, 1000, 1000, 1000)); // fuera de rango
    CHECK(coverCrop({}, {100, 100}, {0.5, 0.5}).isEmpty());

    CoverOptions o;
    o.size = {200, 200};
    o.focus = {0, 0.5};
    QImage cover = renderCover(halves(800, 400), o);
    REQUIRE(cover.size() == QSize(200, 200));
    CHECK(cover.pixelColor(10, 100) == QColor(Qt::red));
    CHECK(cover.pixelColor(190, 100) == QColor(Qt::red));
    o.focus = {1, 0.5};
    CHECK(renderCover(halves(800, 400), o).pixelColor(10, 100) == QColor(Qt::blue));
    CHECK(renderCover({}, o).isNull());
}

TEST_CASE("Miniatura: todos los diseños dibujan el título sin salirse", "[cover]")
{
    const QImage back = noise(640, 360, 40, 220);
    for (const CoverDesign& d : coverDesigns())
        for (const QSize size : {QSize(640, 360), QSize(360, 640), QSize(360, 360)})
            for (const QString& text : {QStringLiteral("Uno"), QStringLiteral("El tren que llegaba cada noche a las tres de la madrugada sin nadie dentro"),
                                        QStringLiteral("Supercalifragilísticoespialidoso")}) {
                INFO(d.id.toStdString() << " " << size.width() << "x" << size.height() << " " << text.toStdString());
                CoverOptions o;
                o.design = d.id;
                o.size = size;
                const QImage plain = renderCover(back, o);
                o.text = text;
                const QImage cover = renderCover(back, o);
                REQUIRE(cover.size() == size);
                CHECK(distance(plain, cover) > 0.5);
            }
    // Un diseño que no existe no rompe nada; sin título, solo la imagen.
    CoverOptions o;
    o.design = "otro";
    o.text = "  \n ";
    o.size = {640, 360};
    CHECK(distance(renderCover(back, o), back) < 0.5);
}

TEST_CASE("Miniatura: guardar en JPEG por debajo del tope", "[cover]")
{
    QTemporaryDir dir;
    QImage busy(1280, 720, QImage::Format_RGB32);
    quint32 seed = 1;
    for (int y = 0; y < busy.height(); ++y)
        for (int x = 0; x < busy.width(); ++x)
            busy.setPixel(x, y, 0xFF000000 | ((seed = seed * 1664525 + 1013904223) >> 8));
    QString error;
    const QString big = dir.filePath("a.jpg"), small = dir.filePath("b.jpg"), png = dir.filePath("c.png");
    REQUIRE(saveCover(busy, big, 0, &error));
    REQUIRE(saveCover(busy, small, 900'000, &error));
    REQUIRE(saveCover(busy, png, 900'000, &error)); // el tope es solo para JPEG
    CHECK(QFileInfo(small).size() < QFileInfo(big).size());
    CHECK(QFileInfo(small).size() <= 900'000);
    CHECK(QImage(png).size() == busy.size());
    CHECK_FALSE(saveCover(busy, dir.filePath("no/existe/a.jpg"), 0, &error));
    CHECK(error.contains("a.jpg"));
}

TEST_CASE("Miniatura: los fotogramas propuestos son buenos, distintos y sin títulos", "[cover]")
{
    QImage dark(160, 90, QImage::Format_RGB32);
    dark.fill(QColor(4, 4, 4));
    QImage flat = dark;
    flat.fill(QColor(128, 128, 128));
    CHECK(frameScore(noise(160, 90, 40, 220)) > 2 * frameScore(flat));
    CHECK(frameScore(dark) < 0.05);
    CHECK(frameScore({}) == 0.0);

    Project p = Project::createDefault();
    p.settings.width = 640;
    p.settings.height = 360;
    auto item = engine::probeMediaItem(test::mediaPath("scenes_720p30.mp4"));
    REQUIRE(item);
    const Id media = edit::addMedia(p, *item);
    REQUIRE(edit::placeClip(p, p.videoTracks[0].id, media, 0, 0, p.settings.framesIn(item->duration)) != kNoId);
    REQUIRE(edit::placeTitle(p, p.videoTracks[1].id, 0, 30, TitleStyle{}) != kNoId);

    std::atomic<bool> cancel{false};
    QString error;
    const auto picks = pickFrames(withoutTitles(p), 6, cancel, &error);
    INFO(error.toStdString());
    REQUIRE(picks.size() >= 2);
    CHECK(picks.size() <= 6);
    for (size_t i = 0; i < picks.size(); ++i) {
        CHECK(picks[i].image.size() == QSize(320, 180));
        CHECK(picks[i].frame < p.duration());
        if (i > 0)
            CHECK(picks[i].frame > picks[i - 1].frame);
    }
    CHECK(withoutTitles(p).videoTracks[1].clips.empty());
    CHECK(withoutTitles(p).videoTracks[0].clips.size() == 1);

    cancel = true;
    CHECK(pickFrames(p, 6, cancel, &error).empty());
    cancel = false;
    CHECK(pickFrames(Project::createDefault(), 6, cancel, &error).empty());
}

TEST_CASE("Aplicación: miniatura de portada, de los fotogramas al archivo", "[app][cover]")
{
    QTemporaryDir dir;
    ProjectController project;
    project.newProject();
    CoverController cover;
    cover.setProject(&project);
    CHECK(cover.designs().size() == int(coverDesigns().size()));

    // Con la línea de tiempo vacía lo dice, y no se queda buscando.
    QSignalSpy previews(&cover, &CoverController::previewChanged);
    cover.findFrames(true);
    CHECK_FALSE(cover.searching());
    cover.update({{"frame", 0}, {"text", "Hola"}});
    REQUIRE(QTest::qWaitFor([&] { return previews.size() == 1; }, 20000));
    CHECK_FALSE(cover.error().isEmpty());
    CHECK(cover.preview().isEmpty());

    // Una imagen de la biblioteca.
    const QString picture = dir.filePath("imagen ñ.png");
    REQUIRE(halves(800, 400).save(picture));
    project.importFiles({QUrl::fromLocalFile(picture), QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("scenes_720p30.mp4")))});
    REQUIRE(QTest::qWaitFor([&] { return project.project().media.size() == 2; }, 20000));
    REQUIRE(cover.images().size() == 1); // el video no es una imagen
    const QString path = cover.images()[0].toMap()["path"].toString();
    QVariantMap options{{"path", path}, {"width", 1080}, {"height", 1080}, {"focusX", 1.0}};
    previews.clear();
    cover.update(options);
    REQUIRE(QTest::qWaitFor([&] { return !previews.isEmpty(); }, 20000));
    CHECK(cover.error().isEmpty());
    const QImage shown(cover.preview().toLocalFile());
    CHECK(shown.size() == QSize(960, 960)); // la vista previa va reducida
    CHECK(shown.pixelColor(20, 400) == QColor(Qt::blue));

    // Varias peticiones seguidas: se dibuja la última y los archivos viejos se borran.
    for (const char* text : {"a", "b", "c", "d", ""}) {
        options["text"] = text;
        cover.update(options);
    }
    options["focusX"] = 0.0;
    cover.update(options);
    REQUIRE(QTest::qWaitFor([&] { return QImage(cover.preview().toLocalFile()).pixelColor(20, 400) == QColor(Qt::red); }, 20000));
    CHECK(QDir(QFileInfo(cover.preview().toLocalFile()).path()).entryList({"vista-*"}).size() == 1);

    // Del video: fotogramas propuestos y guardado a la medida pedida, sin tocar el proyecto.
    Id video = kNoId;
    for (const MediaItem& m : project.project().media)
        if (!m.isStill)
            video = m.id;
    REQUIRE(project.appendToTimeline(qint64(video)));
    const Project before = project.project();
    cover.findFrames(true);
    CHECK(cover.searching());
    REQUIRE(QTest::qWaitFor([&] { return !cover.searching(); }, 60000));
    REQUIRE(cover.frames().size() >= 2);
    CHECK(QFileInfo::exists(cover.frames()[0].toMap()["url"].toUrl().toLocalFile()));

    QSignalSpy saved(&cover, &CoverController::saved), failed(&cover, &CoverController::errorOccurred);
    const QString file = dir.filePath("portada");
    cover.save(QUrl::fromLocalFile(file), {{"frame", cover.frames()[1].toMap()["frame"]}, {"text", "Un título"}, {"design", "lateral"}, {"color", "#2fd67b"},
                                           {"width", 1280}, {"height", 720}});
    REQUIRE(QTest::qWaitFor([&] { return saved.size() + failed.size() > 0; }, 30000));
    REQUIRE(saved.size() == 1);
    CHECK(QImage(file + ".jpg").size() == QSize(1280, 720)); // sin extensión, JPEG
    CHECK(project.project() == before);

    // Una imagen que ya no está.
    REQUIRE(QFile::remove(picture));
    cover.save(QUrl::fromLocalFile(file), {{"path", dir.filePath("otra.png")}});
    REQUIRE(QTest::qWaitFor([&] { return failed.size() == 1; }, 30000));
    CHECK(failed[0][0].toString().contains("otra.png"));

    // Destruirlo mientras busca no se cuelga ni falla.
    auto other = std::make_unique<CoverController>();
    other->setProject(&project);
    other->findFrames(false);
    other->update({{"frame", 3}, {"text", "x"}});
    other.reset();
}

// Con las fuentes del sistema (ver tests/CMakeLists.txt): los títulos quedan dentro y con sus fuentes.
// Con MOVIX_COVER_SHEET guarda una hoja con todos los diseños; con MOVIX_COVER_IMAGE, sobre esa imagen.
TEST_CASE("Miniatura: los diseños con las fuentes de Windows caben en el cuadro", "[.fuentes]")
{
    REQUIRE(QGuiApplication::platformName() == "windows");
    for (const char* family : {"Impact", "Segoe UI", "Georgia"})
        CHECK(QFontDatabase::hasFamily(family));
    const QImage picture(qEnvironmentVariable("MOVIX_COVER_IMAGE"));
    QImage black(1280, 720, QImage::Format_RGB32);
    black.fill(Qt::black);
    const QStringList texts{"El tren de las 3", "La ciudad que cuelga de las nubes", "¿Qué pasaría si el Sol se apagara mañana por la mañana?"};
    const int designs = int(coverDesigns().size());
    QImage sheet(3 * 490 + 2 * 200, designs * 280, QImage::Format_RGB32);
    sheet.fill(QColor(40, 44, 56));
    QPainter painter(&sheet);
    for (int d = 0; d < designs; ++d) {
        CoverOptions o;
        o.design = coverDesigns()[size_t(d)].id;
        int x = 0;
        for (const QSize size : {QSize(1280, 720), QSize(1080, 1920)})
            for (int t = 0; t < (size.width() > size.height() ? 3 : 2); ++t) {
                INFO(o.design.toStdString() << " " << texts[t].toStdString() << " " << size.width());
                o.size = size;
                o.text = texts[t];
                // Sobre negro, todo lo que se ve es del título: queda un margen en cada borde.
                const QImage cover = renderCover(black.scaled(size), o);
                QRect ink;
                for (int y = 0; y < size.height(); y += 2)
                    for (int px = 0; px < size.width(); px += 2)
                        if (qGray(cover.pixel(px, y)) > 60)
                            ink |= QRect(px, y, 1, 1);
                REQUIRE_FALSE(ink.isNull());
                CHECK(ink.left() > size.width() * 0.015);
                CHECK(ink.top() > size.height() * 0.015);
                CHECK(ink.right() < size.width() * 0.985);
                CHECK(ink.bottom() < size.height() * 0.985);
                CHECK(ink.height() > size.height() * 0.05); // se lee en pequeño
                const QImage shown = renderCover(picture.isNull() ? noise(1280, 720, 60, 190) : picture, o);
                const QSize tile = size.width() > size.height() ? QSize(480, 270) : QSize(152, 270);
                painter.drawImage(QRect(QPoint(x, d * 280), tile), shown.scaled(tile, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
                x += tile.width() + 10;
            }
    }
    painter.end();
    if (const QString file = qEnvironmentVariable("MOVIX_COVER_SHEET"); !file.isEmpty())
        CHECK(sheet.save(file));
}
