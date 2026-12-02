// Pixelado de caras: zonas por instante, mosaico, detector (YuNet) y seguimiento, y el recorrido
// completo desde la aplicación hasta el fotograma que se exporta. La única cara de las pruebas es
// la de una foto de dominio público (NASA).
#include "AiController.h"
#include "ProjectController.h"
#include "ai/Faces.h"
#include "core/Edits.h"
#include "core/Otio.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"
#include "engine/MediaImport.h"
#include "engine/Sources.h"
#include "export/Exporter.h"
#include "media/ImageDecoder.h"
#include "media/Pixelate.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFloat16>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <atomic>
#include <cmath>
#include <filesystem>

using namespace movix;
using Catch::Approx;

namespace {

std::string faceModelPath()
{
    return (std::filesystem::path(MOVIX_TEST_MODELS_DIR) / "yunet" / "model.onnx").string();
}

std::string photoPath()
{
    return QDir::toNativeSeparators(QString::fromStdString((std::filesystem::path(MOVIX_TEST_MODELS_DIR) / "faces" / "astronaut.png").string()))
        .toStdString();
}

bool filesAvailable()
{
    return std::filesystem::exists(faceModelPath()) && std::filesystem::exists(photoPath());
}

std::shared_ptr<media::VideoFrame> frameOf(const QImage& image)
{
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    auto f = std::make_shared<media::VideoFrame>();
    f->format = media::PixelFormat::RGBA;
    f->width = rgba.width();
    f->height = rgba.height();
    f->fullRange = true;
    for (int y = 0; y < rgba.height(); ++y)
        f->rgba.insert(f->rgba.end(), rgba.constScanLine(y), rgba.constScanLine(y) + rgba.width() * 4);
    return f;
}

std::vector<ai::DetectedFace> detect(const media::VideoFrame& frame, float threshold = 0.6f)
{
    std::vector<ai::DetectedFace> faces;
    std::string error;
    const bool ok = ai::detectFaces(faceModelPath(), frame, threshold, faces, &error);
    INFO(error);
    REQUIRE(ok);
    return faces;
}

core::FaceBlur blurWith(std::vector<core::FaceTrack> tracks, TimeUs from, TimeUs to)
{
    auto data = std::make_shared<core::FaceData>();
    data->from = from;
    data->to = to;
    data->tracks = std::move(tracks);
    core::FaceBlur blur;
    blur.data = core::FaceDataRef(std::shared_ptr<const core::FaceData>(std::move(data)));
    return blur;
}

core::Id addFile(core::Project& p, const std::string& path)
{
    std::string error;
    auto item = engine::probeMediaItem(path, &error);
    INFO(error);
    REQUIRE(item);
    return core::edit::addMedia(p, *item);
}

// Video de 2 s en el que la foto cruza el lienzo de izquierda a derecha.
std::string movingFaceVideo(const QTemporaryDir& dir)
{
    auto p = core::Project::createDefault();
    p.settings.width = 640;
    p.settings.height = 360;
    p.settings.frameRate = {30, 1};
    const core::Id clip = core::edit::placeClip(p, p.videoTracks[0].id, addFile(p, photoPath()), 0);
    REQUIRE(clip != core::kNoId);
    core::Clip& c = *p.findClip(clip);
    c.duration = 60;
    c.transform.x.setKey(0, -0.2);
    c.transform.x.setKey(59, 0.2);
    exporting::ExportSettings settings;
    settings.path = QDir::toNativeSeparators(dir.filePath("cara.mp4"));
    settings.width = 640;
    settings.height = 360;
    settings.includeAudio = false;
    settings.quality = 16;
    std::atomic<bool> cancel{false};
    QString error;
    exporting::Exporter exporter;
    const bool ok = exporter.run(p, settings, cancel, {}, &error);
    INFO(error.toStdString());
    REQUIRE(ok);
    return settings.path.toStdString();
}

} // namespace

TEST_CASE("Caras: zonas por instante, con margen, huecos y exclusiones", "[core][caras]")
{
    const core::FaceTrack a{{{1'000'000, 0.2f, 0.5f, 0.1f, 0.2f}, {2'000'000, 0.4f, 0.5f, 0.2f, 0.2f}}};
    const core::FaceTrack b{{{1'500'000, 0.8f, 0.3f, 0.1f, 0.1f}}};
    core::FaceBlur blur = blurWith({a, b}, 0, 3'000'000);
    blur.margin = 0.5;

    CHECK(core::facesAt(blur, 500'000).empty());
    // Un instante antes de detectarse y después de perderse también se tapa.
    REQUIRE(core::facesAt(blur, 850'000).size() == 1);
    CHECK(core::facesAt(blur, 850'000)[0].x == Approx(0.2f));
    CHECK(core::facesAt(blur, 750'000).empty());
    REQUIRE(core::facesAt(blur, 2'150'000).size() == 1);
    CHECK(core::facesAt(blur, 2'150'000)[0].x == Approx(0.4f));
    const auto middle = core::facesAt(blur, 1'500'000);
    REQUIRE(middle.size() == 2);
    CHECK(middle[0].x == Approx(0.3f));
    CHECK(middle[0].width == Approx(0.15f * 1.5f));
    CHECK(middle[0].height == Approx(0.2f * 1.5f));
    blur.excluded = {0};
    REQUIRE(core::facesAt(blur, 1'500'000).size() == 1);
    CHECK(core::facesAt(blur, 1'500'000)[0].x == Approx(0.8f));
    blur.enabled = false;
    CHECK(core::facesAt(blur, 1'500'000).empty());

    CHECK(blur.covers(0, 3'000'000));
    CHECK(blur.covers(0, 3'050'000));
    CHECK_FALSE(blur.covers(0, 4'000'000));
    CHECK_FALSE(core::FaceBlur{}.covers(0, 1));
}

TEST_CASE("Caras: en el clip, al guardar, en las transiciones y al cambiar el medio", "[core][caras]")
{
    auto p = core::Project::createDefault();
    p.settings.frameRate = {30, 1};
    core::MediaItem video;
    video.path = "C:/no/existe.mp4";
    video.name = "video";
    video.hasVideo = true;
    video.width = 640;
    video.height = 360;
    video.duration = 10'000'000;
    video.frameRate = 30;
    const core::Id media = core::edit::addMedia(p, video);
    const core::Id first = core::edit::placeClip(p, p.videoTracks[0].id, media, 0);
    REQUIRE(first != core::kNoId);
    p.findClip(first)->duration = 30;
    p.findClip(first)->sourceIn = 1'000'000;

    core::FaceBlur blur = blurWith({{{{1'200'000, 0.5f, 0.5f, 0.1f, 0.2f}}}}, 500'000, 2'500'000);
    blur.blocks = 100; // fuera de rango
    blur.excluded = {3, 0, 0};
    REQUIRE(core::edit::setFaceBlur(p, first, blur));
    const core::Clip* c = p.findClip(first);
    CHECK(c->faces->blocks == core::kMaxFaceBlocks);
    CHECK(c->faces->excluded == std::vector<int>{0});
    CHECK_FALSE(core::edit::setFaceBlur(p, first, c->faces));

    // La capa lleva las zonas del instante del medio que muestra.
    blur.excluded.clear();
    blur.blocks = 7;
    REQUIRE(core::edit::setFaceBlur(p, first, blur));
    auto layers = core::videoLayersAt(p, 6); // medio: 1,2 s
    REQUIRE(layers.size() == 1);
    CHECK(layers[0].faceBlur);
    REQUIRE(layers[0].faces.size() == 1);
    layers = core::videoLayersAt(p, 25);
    CHECK(layers[0].faceBlur);
    CHECK(layers[0].faces.empty());

    // Tramo que se ve: el del clip y, con una transición, lo que asoma de más.
    const core::Track& track = p.videoTracks[0];
    auto range = core::shownSourceRange(p.settings, track, *p.findClip(first), video.duration);
    CHECK(range.first == 1'000'000);
    CHECK(range.second == 2'000'000);
    CHECK_FALSE(core::facesNeedAnalysis(p, track, *p.findClip(first)));
    const core::Id second = core::edit::placeClip(p, p.videoTracks[0].id, media, 30);
    REQUIRE(second != core::kNoId);
    p.findClip(second)->transitionIn.type = core::TransitionType::Dissolve;
    p.findClip(second)->transitionIn.duration = 60; // asoma 1 s más del primero
    range = core::shownSourceRange(p.settings, p.videoTracks[0], *p.findClip(first), video.duration);
    CHECK(range.second == 3'000'000);
    CHECK(core::facesNeedAnalysis(p, p.videoTracks[0], *p.findClip(first)));
    p.findClip(second)->transitionIn = {};
    p.findClip(first)->reverse = true;
    range = core::shownSourceRange(p.settings, p.videoTracks[0], *p.findClip(first), video.duration);
    CHECK(range.first == 1'000'000);
    CHECK(range.second == 2'000'000);
    p.findClip(first)->reverse = false;

    // Guardar y abrir, y OTIO.
    const auto loaded = core::deserializeProject(core::serializeProject(p, "C:/no/existe.mxproj"), "C:/no/existe.mxproj");
    INFO(loaded.error.toStdString());
    REQUIRE(loaded.project);
    CHECK(loaded.project->findClip(first)->faces == p.findClip(first)->faces);
    CHECK_FALSE(loaded.project->findClip(second)->faces);
    const auto imported = core::otio::importTimeline(core::otio::exportTimeline(p, "caras"), "C:/no/caras.otio",
                                                     [&](const std::string&) { return std::optional<core::MediaItem>(video); });
    INFO(imported.error.toStdString());
    REQUIRE(imported.project);
    REQUIRE(imported.project->videoTracks[0].clips.size() == 2);
    CHECK(imported.project->videoTracks[0].clips[0].faces == p.findClip(first)->faces);

    // Dividir conserva el pixelado en las dos partes.
    REQUIRE(core::edit::splitClip(p, first, 10));
    CHECK(p.videoTracks[0].clips[1].faces == p.videoTracks[0].clips[0].faces);

    // Al cambiar el medio, el análisis ya no vale y queda pendiente (no se pierde en silencio).
    core::MediaItem other = video;
    other.path = "C:/no/existe2.mp4";
    const core::Id otherMedia = core::edit::addMedia(p, other);
    REQUIRE(core::edit::replaceClipMedia(p, first, otherMedia, 0));
    const core::Clip& replaced = *p.findClip(first);
    REQUIRE(replaced.faces);
    CHECK_FALSE(replaced.faces->data);
    CHECK(core::facesNeedAnalysis(p, p.videoTracks[0], replaced));
    const auto again = core::deserializeProject(core::serializeProject(p, "C:/no/existe.mxproj"), "C:/no/existe.mxproj");
    REQUIRE(again.project);
    REQUIRE(again.project->findClip(first)->faces);
    CHECK_FALSE(again.project->findClip(first)->faces->data);
    REQUIRE(core::edit::setFaceBlur(p, first, std::nullopt));
    CHECK_FALSE(p.findClip(first)->faces);
}

TEST_CASE("Caras: el mosaico tapa solo el óvalo, en todos los formatos", "[media][caras]")
{
    constexpr int kSize = 64;
    const std::vector<media::OvalRegion> middle{{0.5f, 0.5f, 0.5f, 0.5f}};

    SECTION("RGBA, sin tocar la transparencia")
    {
        media::VideoFrame f;
        f.format = media::PixelFormat::RGBA;
        f.width = f.height = kSize;
        for (int i = 0; i < kSize * kSize; ++i)
            for (int v : {i % 251, (i / kSize) * 3, i % 13, i % 256})
                f.rgba.push_back(uint8_t(v));
        const auto out = media::pixelate(f, middle, 4);
        REQUIRE(out);
        auto at = [&](const std::vector<uint8_t>& d, int x, int y, int c) { return d[size_t((y * kSize + x) * 4 + c)]; };
        for (int c = 0; c < 3; ++c)
            CHECK(at(out->rgba, 32, 32, c) == at(out->rgba, 39, 39, c));
        for (int y = 32; y < 40; ++y)
            for (int x = 32; x < 40; ++x)
                REQUIRE(at(out->rgba, x, y, 3) == at(f.rgba, x, y, 3));
        for (int c = 0; c < 4; ++c) {
            CHECK(at(out->rgba, 2, 2, c) == at(f.rgba, 2, 2, c));
            CHECK(at(out->rgba, 17, 17, c) == at(f.rgba, 17, 17, c)); // esquina fuera del óvalo
        }
    }

    SECTION("NV12 y P016")
    {
        for (const auto format : {media::PixelFormat::NV12, media::PixelFormat::P016}) {
            const int bytes = format == media::PixelFormat::P016 ? 2 : 1;
            media::VideoFrame f;
            f.format = format;
            f.width = f.height = kSize;
            f.y.resize(size_t(kSize * kSize * bytes));
            f.uv.resize(size_t(kSize * kSize / 2 * bytes));
            for (size_t i = 0; i < f.y.size(); ++i)
                f.y[i] = uint8_t(i * 7 % 253);
            for (size_t i = 0; i < f.uv.size(); ++i)
                f.uv[i] = uint8_t(i * 5 % 241);
            const auto out = media::pixelate(f, middle, 4);
            REQUIRE(out);
            for (int b = 0; b < bytes; ++b) {
                CHECK(out->y[size_t((32 * kSize + 32) * bytes + b)] == out->y[size_t((39 * kSize + 39) * bytes + b)]);
                // Croma: la mitad de resolución, cuadros de la mitad de lado.
                CHECK(out->uv[size_t((16 * 32 + 16) * 2 * bytes + b)] == out->uv[size_t((19 * 32 + 19) * 2 * bytes + b)]);
            }
            CHECK(out->y[0] == f.y[0]);
            CHECK(out->uv[0] == f.uv[0]);
            CHECK(out->y != f.y);
        }
    }

    SECTION("En coma flotante, y nunca sobre un fotograma que está en la GPU")
    {
        media::VideoFrame f;
        f.format = media::PixelFormat::RGBA16F;
        f.width = f.height = kSize;
        f.rgba.resize(size_t(kSize * kSize * 8));
        auto* values = reinterpret_cast<qfloat16*>(f.rgba.data());
        for (int i = 0; i < kSize * kSize * 4; ++i)
            values[i] = qfloat16(float(i % 97) / 40.0f);
        const auto out = media::pixelate(f, middle, 4);
        REQUIRE(out);
        const auto* result = reinterpret_cast<const qfloat16*>(out->rgba.data());
        CHECK(float(result[(32 * kSize + 32) * 4]) == float(result[(39 * kSize + 39) * 4]));
        int dummy = 0;
        f.gpuTexture = &dummy;
        CHECK_FALSE(media::pixelate(f, middle, 4));
    }
}

TEST_CASE("Caras: el seguimiento une detecciones y descarta las dudosas sueltas", "[ai][caras]")
{
    ai::FaceTracker tracker;
    auto face = [](float x, float score) { return ai::DetectedFace{x, 0.5f, 0.1f, 0.2f, score}; };
    tracker.add(0, {face(0.2f, 0.9f), face(0.8f, 0.4f)});
    tracker.add(40'000, {face(0.21f, 0.4f)});
    tracker.add(80'000, {face(0.28f, 0.5f)}); // se movió deprisa
    tracker.add(400'000, {face(0.29f, 0.9f)}); // reaparece pronto: la misma
    tracker.add(2'000'000, {face(0.29f, 0.7f)}); // mucho después: otra
    tracker.add(2'040'000, {face(0.7f, 0.45f)}); // dudosa y sola
    const auto tracks = tracker.tracks();
    REQUIRE(tracks.size() == 2);
    CHECK(tracks[0].keys.size() == 4);
    CHECK(tracks[1].keys.size() == 1);
}

TEST_CASE("Caras: YuNet encuentra la cara de una foto, también pequeña o girada", "[ai][caras]")
{
    if (!filesAvailable())
        SKIP("Faltan el modelo de caras o la foto de prueba");
    std::string error;
    const auto photo = media::decodeImageRgba(photoPath(), &error);
    REQUIRE(photo);
    const auto faces = detect(*photo);
    REQUIRE(faces.size() == 1);
    INFO("cara en " << faces[0].x << ", " << faces[0].y << " de " << faces[0].width << " x " << faces[0].height << " (" << faces[0].score
                    << ")");
    CHECK(faces[0].score > 0.8f);
    CHECK(faces[0].x == Approx(0.43).margin(0.05));
    CHECK(faces[0].y == Approx(0.23).margin(0.05));
    CHECK(faces[0].width == Approx(0.18).margin(0.06));
    CHECK(faces[0].height == Approx(0.24).margin(0.07));

    // Pequeña y descentrada en un lienzo apaisado (la cara mide unos 25 px de ancho).
    const QImage image(QString::fromStdString(photoPath()));
    REQUIRE_FALSE(image.isNull());
    QImage canvas(1280, 720, QImage::Format_RGBA8888);
    canvas.fill(Qt::darkGray);
    const QImage tiny = image.scaled(144, 144, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    for (int y = 0; y < tiny.height(); ++y)
        for (int x = 0; x < tiny.width(); ++x)
            canvas.setPixel(900 + x, 400 + y, tiny.pixel(x, y));
    const auto small = detect(*frameOf(canvas));
    REQUIRE(small.size() == 1);
    CHECK(small[0].x * 1280 == Approx(900 + 0.43 * 144).margin(10));
    CHECK(small[0].y * 720 == Approx(400 + 0.23 * 144).margin(10));

    // Girada: un video de móvil mal orientado.
    for (int angle : {30, 90, 180, 270}) {
        INFO("girada " << angle << "°");
        const QImage turned = image.transformed(QTransform().rotate(angle), Qt::SmoothTransformation);
        CHECK(detect(*frameOf(turned)).size() == 1);
    }

    // Sin caras.
    QImage empty(640, 360, QImage::Format_RGBA8888);
    empty.fill(Qt::blue);
    CHECK(detect(*frameOf(empty), 0.35f).empty());
}

TEST_CASE("Caras: se siguen en un video y desaparecen del fotograma exportado", "[ai][caras][render]")
{
    if (!filesAvailable())
        SKIP("Faltan el modelo de caras o la foto de prueba");
    QTemporaryDir dir;
    const std::string video = movingFaceVideo(dir);

    core::FaceData data;
    std::string error;
    double lastProgress = 0;
    REQUIRE(ai::analyzeFaces(faceModelPath(), video, 0, 0, data, &error, [&](double v) { lastProgress = v; }));
    INFO(error);
    CHECK(lastProgress > 0.8);
    CHECK(data.from == 0);
    CHECK(data.to >= 1'900'000);
    REQUIRE(data.tracks.size() == 1);
    const auto& keys = data.tracks[0].keys;
    CHECK(keys.size() >= 58);
    // Cruza el lienzo: 0,4 anchos en 2 s.
    CHECK(keys.back().x - keys.front().x == Approx(0.4).margin(0.02));

    // Un tramo empieza con la cara que se ve en ese instante, no con la del fotograma clave anterior.
    core::FaceData tail;
    REQUIRE(ai::analyzeFaces(faceModelPath(), video, 1'010'000, 1'500'000, tail, &error));
    REQUIRE(tail.tracks.size() == 1);
    CHECK(tail.tracks[0].keys.front().time == 1'010'000);
    CHECK(tail.tracks[0].keys.front().x == Approx(keys[30].x).margin(0.01));
    CHECK(tail.tracks[0].keys.back().time < 1'500'000);

    // Cancelar.
    core::FaceData none;
    CHECK_FALSE(ai::analyzeFaces(faceModelPath(), video, 0, 0, none, &error, {}, [] { return true; }));
    CHECK(error == "cancelado");

    auto p = core::Project::createDefault();
    p.settings.width = 640;
    p.settings.height = 360;
    p.settings.frameRate = {30, 1};
    const core::Id clip = core::edit::placeClip(p, p.videoTracks[0].id, addFile(p, video), 0);
    REQUIRE(clip != core::kNoId);

    auto render = [&](core::FramePos frame, const char* name) {
        const QString path = dir.filePath(name);
        QString message;
        const bool ok = exporting::saveFrameImage(p, frame, path, &message);
        INFO(message.toStdString());
        REQUIRE(ok);
        QImage image(path);
        REQUIRE_FALSE(image.isNull());
        return image;
    };
    std::vector<QImage> originals;
    const core::FramePos frames[] = {0, 17, 30, 59};
    for (core::FramePos f : frames) {
        originals.push_back(render(f, "original.png"));
        CHECK(detect(*frameOf(originals.back())).size() == 1);
    }
    core::FaceBlur blur = blurWith(data.tracks, data.from, data.to);
    REQUIRE(core::edit::setFaceBlur(p, clip, blur));
    for (size_t i = 0; i < 4; ++i) {
        const QImage hidden = render(frames[i], "tapada.png");
        const auto found = detect(*frameOf(hidden), 0.35f);
        UNSCOPED_INFO("fotograma " << frames[i] << ": " << found.size() << " (" << (found.empty() ? 0.0f : found[0].score) << ")");
        CHECK(detect(*frameOf(hidden)).empty());
        // Lejos de la cara, la imagen es la misma.
        CHECK(hidden.pixel(5, 5) == originals[i].pixel(5, 5));
        CHECK(hidden.pixel(320, 350) == originals[i].pixel(320, 350));
        CHECK(hidden != originals[i]);
    }

    // El motor entrega el fotograma en memoria y ya tapado, aunque pida decodificar en la GPU.
    engine::VideoSources sources(true);
    const auto bundle = sources.build(p, 30);
    REQUIRE(bundle.layers.size() == 1);
    REQUIRE(bundle.layers[0].frame);
    CHECK_FALSE(bundle.layers[0].frame->onGpu());
}

TEST_CASE("Caras: desde la aplicación, con el proceso de IA", "[ai][app][caras]")
{
    if (!filesAvailable())
        SKIP("Faltan el modelo de caras o la foto de prueba");
    qputenv("MOVIX_MODELS_DIR", MOVIX_TEST_MODELS_DIR);
    QTemporaryDir dir;
    const std::string video = movingFaceVideo(dir);
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    QSignalSpy errors(&ai, &AiController::errorOccurred);
    QSignalSpy notices(&ai, &AiController::notice);
    QSignalSpy warnings(&project, &ProjectController::notice);

    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(video)), QUrl::fromLocalFile(QString::fromStdString(photoPath()))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && project.project().media.size() == 2; }, 10000));
    auto place = [&](bool still) {
        for (const auto& m : project.project().media)
            if (m.isStill == still)
                REQUIRE(project.appendToTimeline(qint64(m.id)));
        return project.project().videoTracks[0].clips.back().id;
    };
    auto run = [&](core::Id clip) {
        project.select(qint64(clip), false);
        ai.pixelateFaces();
        CHECK(ai.busy());
        REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 120000));
        INFO((errors.isEmpty() ? QString() : errors.last().at(0).toString()).toStdString());
        REQUIRE(errors.isEmpty());
    };

    const core::Id moving = place(false);
    // Se analiza un clip recortado: solo la primera mitad (con margen).
    project.trimClip(qint64(moving), false, 20);
    REQUIRE(project.project().findClip(moving)->duration == 20);
    run(moving);
    const auto* c = project.project().findClip(moving);
    REQUIRE(c->faces);
    REQUIRE(c->faces->data);
    CHECK(c->faces->data->tracks.size() == 1);
    CHECK(c->faces->data->to < 1'500'000);
    CHECK(notices.size() == 1);
    QVariantMap info = project.clipInfo(qint64(moving))["faces"].toMap();
    CHECK_FALSE(info["outdated"].toBool());
    CHECK_FALSE(info["still"].toBool());
    REQUIRE(info["tracks"].toList().size() == 1);
    CHECK(info["tracks"].toList()[0].toMap()["hidden"].toBool());

    // Opciones, dejar una cara visible y deshacer.
    project.setFaceOptions(qint64(moving), {{"blocks", 5}});
    project.endInteraction();
    CHECK(project.project().findClip(moving)->faces->blocks == 5);
    project.setFaceHidden(qint64(moving), 0, false);
    CHECK(project.project().findClip(moving)->faces->excluded == std::vector<int>{0});
    project.undo();
    CHECK(project.project().findClip(moving)->faces->excluded.empty());
    project.showFace(qint64(moving), 0);
    CHECK(project.player()->position() < 20);

    // Alargar el clip más allá de lo analizado: se avisa; volver a analizar conserva los ajustes.
    warnings.clear(); // los avisos de la importación
    project.trimClip(qint64(moving), false, 60);
    REQUIRE(project.project().findClip(moving)->duration == 60);
    CHECK(warnings.size() == 1);
    CHECK(project.clipInfo(qint64(moving))["faces"].toMap()["outdated"].toBool());
    run(moving);
    c = project.project().findClip(moving);
    CHECK(c->faces->blocks == 5);
    CHECK(c->faces->data->to >= 2'000'000);
    CHECK_FALSE(project.clipInfo(qint64(moving))["faces"].toMap()["outdated"].toBool());

    // Una imagen fija.
    const core::Id still = place(true);
    run(still);
    c = project.project().findClip(still);
    REQUIRE(c->faces);
    CHECK(c->faces->data->tracks.size() == 1);
    CHECK(project.clipInfo(qint64(still))["faces"].toMap()["still"].toBool());
    const auto layers = core::videoLayersAt(project.project(), c->start + c->duration - 1);
    REQUIRE(layers.size() == 1);
    CHECK(layers[0].faces.size() == 1);
    project.removeFaceBlur(qint64(still));
    CHECK_FALSE(project.project().findClip(still)->faces);

    // Retocar en lugar de pixelar: mismo análisis, otro tratamiento; volver a analizar lo conserva.
    project.select(qint64(still), false);
    ai.retouchFaces();
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 120000));
    REQUIRE(errors.isEmpty());
    c = project.project().findClip(still);
    REQUIRE(c->faces);
    CHECK(c->faces->mode == core::FaceMode::Retouch);
    CHECK(project.clipInfo(qint64(still))["faces"].toMap()["retouch"].toBool());
    project.setFaceOptions(qint64(still), {{"smooth", 0.9}, {"shine", 0.2}});
    project.endInteraction();
    ai.reanalyzeFaces();
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 120000));
    REQUIRE(errors.isEmpty());
    c = project.project().findClip(still);
    CHECK(c->faces->mode == core::FaceMode::Retouch);
    CHECK(c->faces->smooth == Approx(0.9));
    CHECK(c->faces->shine == Approx(0.2));
    // Pixelar de nuevo cambia el modo.
    ai.pixelateFaces();
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 120000));
    CHECK(project.project().findClip(still)->faces->mode == core::FaceMode::Pixelate);
}
