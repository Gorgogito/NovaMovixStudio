// Videos de móvil: se ven con la orientación con que se grabaron. La referencia es el mismo
// fotograma colocado por FFmpeg.
#include "ProjectController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "core/ProjectFile.h"
#include "engine/MediaImport.h"
#include "engine/Proxy.h"
#include "engine/Sources.h"
#include "export/Exporter.h"
#include "media/ImageDecoder.h"
#include "media/MediaInfo.h"
#include "media/Orientation.h"
#include "media/VideoDecoder.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <cstring>

using namespace movix;

namespace {

std::vector<uint8_t> rawFile(const std::string& name)
{
    QFile file(QString::fromStdString(test::mediaPath(name.c_str())));
    REQUIRE(file.open(QIODevice::ReadOnly));
    const QByteArray data = file.readAll();
    return std::vector<uint8_t>(data.begin(), data.end());
}

// El fotograma como un archivo en bruto: la luminancia seguida del color.
std::vector<uint8_t> planes(const media::VideoFrame& f)
{
    std::vector<uint8_t> out = f.y;
    out.insert(out.end(), f.uv.begin(), f.uv.end());
    return out;
}

std::string path(const char* name)
{
    return QDir::toNativeSeparators(QString::fromStdString(test::mediaPath(name))).toStdString();
}

} // namespace

TEST_CASE("Orientación: la matriz de presentación", "[media][orientacion]")
{
    auto matrix = [](double a, double b, double c, double d) {
        const std::int32_t m[9] = {std::int32_t(a * 65536), std::int32_t(b * 65536), 0, std::int32_t(c * 65536),
                                   std::int32_t(d * 65536), 0, 0, 0, 1 << 30};
        return media::orientationFromMatrix(m);
    };
    CHECK(matrix(1, 0, 0, 1).identity());
    CHECK(matrix(0, 1, -1, 0) == media::Orientation{0, 1, -1, 0});
    CHECK(matrix(0, 1, -1, 0).swapsAxes());
    CHECK_FALSE(matrix(-1, 0, 0, -1).swapsAxes());
    CHECK(matrix(0.7071, 0.7071, -0.7071, 0.7071).identity()); // un giro cualquiera no se aplica
    CHECK(matrix(0, 0, 0, 0).identity());
    CHECK(matrix(1, 0, 1, 0).identity());
}

TEST_CASE("Orientación: los fotogramas salen como los coloca FFmpeg", "[media][orientacion]")
{
    for (const char* name : {"90", "180", "270", "hflip", "vflip"}) {
        INFO(name);
        const std::string file = path(("rot_" + std::string(name) + ".mp4").c_str());
        const auto expected = rawFile("rot_" + std::string(name) + ".nv12");
        const bool turned = std::string(name) == "90" || std::string(name) == "270";
        std::string error;
        const auto info = media::probe(file, &error);
        REQUIRE(info);
        CHECK(info->video->reoriented);
        CHECK(info->video->width == (turned ? 180 : 320));
        CHECK(info->video->height == (turned ? 320 : 180));
        for (const bool hardware : {false, true}) {
            INFO("hardware " << hardware);
            media::VideoDecoder decoder;
            REQUIRE(decoder.open(file, {hardware, false}, &error));
            CHECK(decoder.width() == info->video->width);
            CHECK(decoder.height() == info->video->height);
            auto frame = decoder.decodeNext();
            REQUIRE(frame);
            CHECK(frame->width == info->video->width);
            CHECK(frame->height == info->video->height);
            CHECK(planes(*frame) == expected);
            // Y tras buscar.
            REQUIRE(decoder.seek(500'000));
            frame = decoder.decodeNext();
            REQUIRE(frame);
            CHECK(frame->width == info->video->width);
        }
        // Aunque se pida decodificar en el dispositivo del compositor: se gira en memoria (el
        // puntero no llega a usarse).
        media::VideoDecoderOptions shared;
        int notADevice = 0;
        shared.d3d11Device = &notADevice;
        media::VideoDecoder decoder;
        REQUIRE(decoder.open(file, shared, &error));
        const auto frame = decoder.decodeNext();
        REQUIRE(frame);
        CHECK_FALSE(frame->onGpu());
        CHECK(planes(*frame) == expected);
    }
    // Sin orientación anotada, nada cambia.
    const auto plain = media::probe(path("rot_base.mp4"));
    REQUIRE(plain);
    CHECK_FALSE(plain->video->reoriented);
    CHECK(plain->video->width == 320);
}

TEST_CASE("Orientación: video de 10 bits", "[media][orientacion]")
{
    const auto expected = rawFile("rot_hevc10.p016");
    for (const bool hardware : {false, true}) {
        INFO("hardware " << hardware);
        media::VideoDecoder decoder;
        std::string error;
        REQUIRE(decoder.open(path("rot_hevc10.mp4"), {hardware, true}, &error));
        const auto frame = decoder.decodeNext();
        REQUIRE(frame);
        CHECK(frame->format == media::PixelFormat::P016);
        CHECK(frame->width == 180);
        CHECK(frame->height == 320);
        const auto got = planes(*frame);
        REQUIRE(got.size() == expected.size());
        // Los 10 bits van en la parte alta: la baja puede venir distinta según el decodificador.
        int worst = 0;
        for (size_t i = 0; i + 1 < got.size(); i += 2)
            worst = std::max(worst, std::abs((got[i] | got[i + 1] << 8) - (expected[i] | expected[i + 1] << 8)));
        CHECK(worst < 64);
    }
}

TEST_CASE("Orientación: reflejos y fotogramas de medidas impares", "[media][orientacion]")
{
    media::VideoFrame f;
    f.format = media::PixelFormat::RGBA;
    f.width = 3;
    f.height = 2;
    f.sampleAspect = 2.0;
    for (int i = 0; i < 6; ++i)
        f.rgba.insert(f.rgba.end(), {uint8_t(i), 0, 0, 255});
    auto pixels = [](const media::VideoFrame& v) {
        std::vector<int> out;
        for (size_t i = 0; i < v.rgba.size(); i += 4)
            out.push_back(v.rgba[i]);
        return out;
    };
    auto turned = f;
    media::applyOrientation(turned, {0, 1, -1, 0}); // 90° a la derecha
    CHECK(turned.width == 2);
    CHECK(turned.height == 3);
    CHECK(turned.sampleAspect == Catch::Approx(0.5));
    CHECK(pixels(turned) == std::vector<int>{3, 0, 4, 1, 5, 2});
    auto left = f;
    media::applyOrientation(left, {0, -1, 1, 0});
    CHECK(pixels(left) == std::vector<int>{2, 5, 1, 4, 0, 3});
    auto mirrored = f;
    media::applyOrientation(mirrored, {-1, 0, 0, 1});
    CHECK(pixels(mirrored) == std::vector<int>{2, 1, 0, 5, 4, 3});
    auto transposed = f;
    media::applyOrientation(transposed, {0, 1, 1, 0});
    CHECK(pixels(transposed) == std::vector<int>{0, 3, 1, 4, 2, 5});

    media::VideoFrame odd;
    odd.width = 5;
    odd.height = 3;
    odd.y.resize(15, 7);
    odd.uv.resize(size_t(3 * 2 * 2), 9);
    media::applyOrientation(odd, {0, 1, -1, 0});
    CHECK(odd.width == 3);
    CHECK(odd.chromaWidth() == 2);
    CHECK(odd.chromaHeight() == 3);
    CHECK(odd.uv.size() == 12);
}

TEST_CASE("Orientación: importar, exportar y proxy de un video vertical", "[engine][orientacion]")
{
    std::string error;
    const auto item = engine::probeMediaItem(path("rot_270.mp4"), &error);
    REQUIRE(item);
    CHECK(item->width == 180);
    CHECK(item->height == 320);

    auto p = core::Project::createDefault();
    p.settings.width = 180;
    p.settings.height = 320;
    p.settings.frameRate = {30, 1};
    const core::Id media = core::edit::addMedia(p, *item);
    REQUIRE(core::edit::placeClip(p, p.videoTracks[0].id, media, 0) != core::kNoId);
    QTemporaryDir dir;
    const QString still = dir.filePath("fotograma.png");
    QString message;
    REQUIRE(exporting::saveFrameImage(p, 0, still, &message));
    const QImage image(still);
    CHECK(image.size() == QSize(180, 320));
    // Llena el lienzo: no quedan franjas negras.
    for (const QPoint at : {QPoint(2, 2), QPoint(177, 2), QPoint(90, 316)})
        CHECK(image.pixelColor(at) != QColor(Qt::black));

    const std::string proxy = engine::proxyPathFor(dir.path().toStdString(), *item);
    REQUIRE(engine::buildProxy(*item, proxy, &error, {}, {}));
    const auto info = media::probe(proxy, &error);
    REQUIRE(info);
    CHECK_FALSE(info->video->reoriented);
    CHECK(info->video->width == 180);
    CHECK(info->video->height == 320);
}

TEST_CASE("Orientación: un proyecto anterior corrige las medidas y avisa", "[app][orientacion]")
{
    QTemporaryDir dir;
    auto p = core::Project::createDefault();
    auto item = engine::probeMediaItem(path("rot_270.mp4"));
    REQUIRE(item);
    item->width = 320; // como se guardaba antes
    item->height = 180;
    core::edit::addMedia(p, *item);
    const QString file = dir.filePath("antiguo.mxproj");
    QJsonObject json = QJsonDocument::fromJson(core::serializeProject(p, file)).object();
    auto write = [&](int version) {
        json["version"] = version;
        QFile out(file);
        REQUIRE(out.open(QIODevice::WriteOnly));
        out.write(QJsonDocument(json).toJson());
    };
    ProjectController project;
    QSignalSpy messages(&project, &ProjectController::errorOccurred);

    write(core::kOrientationFormatVersion - 1);
    REQUIRE(project.openProject(QUrl::fromLocalFile(file)));
    CHECK(project.project().media[0].width == 180);
    CHECK(project.project().media[0].height == 320);
    REQUIRE(messages.size() == 1);
    CHECK(messages[0][0].toString().contains("rot_270.mp4"));

    // Guardado ya con la orientación aplicada, no se vuelve a avisar.
    messages.clear();
    write(core::kOrientationFormatVersion);
    REQUIRE(project.openProject(QUrl::fromLocalFile(file)));
    CHECK(messages.isEmpty());
}

TEST_CASE("Orientación: fotos con orientación EXIF", "[media][engine][orientacion]")
{
    QTemporaryDir dir;
    // Una foto de 40×20 con el borde izquierdo rojo, guardada con Orientation = 6 (girar 90° a la derecha).
    QImage source(40, 20, QImage::Format_RGB32);
    source.fill(Qt::blue);
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 6; ++x)
            source.setPixelColor(x, y, Qt::red);
    const QString plain = dir.filePath("plana.jpg");
    REQUIRE(source.save(plain, "JPG", 100));
    QFile in(plain);
    REQUIRE(in.open(QIODevice::ReadOnly));
    QByteArray jpeg = in.readAll();
    in.close();
    const unsigned char tiffBytes[26] = {'M', 'M', 0, 0x2a, 0, 0, 0, 8, 0, 1, 0x01, 0x12, 0, 3, 0, 0, 0, 1, 0, 6, 0, 0, 0, 0, 0, 0};
    QByteArray body("Exif", 4);
    body.append(2, char(0)).append(reinterpret_cast<const char*>(tiffBytes), 26);
    QByteArray segment;
    segment.append(char(0xff)).append(char(0xe1));
    segment.append(char((body.size() + 2) >> 8)).append(char((body.size() + 2) & 0xff)).append(body);
    jpeg.insert(2, segment);
    const QString exif = dir.filePath("movil.jpg");
    QFile out(exif);
    REQUIRE(out.open(QIODevice::WriteOnly));
    out.write(jpeg);
    out.close();

    CHECK(media::imageOrientation(plain.toStdString()).identity());
    CHECK(media::imageOrientation(exif.toStdString()) == media::Orientation{0, 1, -1, 0});

    std::string error;
    const auto frame = media::decodeImageRgba(exif.toStdString(), &error);
    REQUIRE(frame);
    CHECK(frame->width == 20);
    CHECK(frame->height == 40);
    // El borde izquierdo pasa a ser el superior.
    auto red = [&](int x, int y) { return frame->rgba[(size_t(y) * 20 + size_t(x)) * 4] > 200; };
    CHECK(red(10, 1));
    CHECK_FALSE(red(10, 30));

    const auto item = engine::probeMediaItem(exif.toStdString(), &error);
    REQUIRE(item);
    CHECK(item->width == 20);
    CHECK(item->height == 40);
    const auto flat = engine::probeMediaItem(plain.toStdString(), &error);
    REQUIRE(flat);
    CHECK(flat->width == 40);
}

TEST_CASE("Orientación: tiempo de girar un fotograma", "[.orientacion-tiempo]")
{
    for (const auto& [w, h] : {std::pair{1920, 1080}, std::pair{3840, 2160}}) {
        media::VideoFrame f;
        f.width = w;
        f.height = h;
        f.y.resize(size_t(w) * size_t(h), 90);
        f.uv.resize(size_t(w) * size_t(h) / 2, 128);
        constexpr int kRounds = 60;
        qint64 total = 0;
        for (int i = 0; i < kRounds; ++i) {
            auto copy = f;
            QElapsedTimer timer;
            timer.start();
            media::applyOrientation(copy, {0, 1, -1, 0});
            total += timer.nsecsElapsed();
        }
        WARN(w << " x " << h << ": " << total / 1e6 / kRounds << " ms");
    }
}
