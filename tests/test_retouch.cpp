// Retoque de piel y reiluminación con profundidad: algoritmos sobre fotogramas sintéticos.
#include "TestMedia.h"
#include "ai/Depth.h"
#include "ai/Faces.h"
#include "ai/SkinParse.h"
#include "core/Edits.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"
#include "engine/MediaImport.h"
#include "engine/Sources.h"
#include "export/Exporter.h"
#include "media/FrameConvert.h"
#include "media/ImageDecoder.h"
#include "media/Relight.h"
#include "media/Retouch.h"
#include "media/VideoDecoder.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QImage>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <vector>

using namespace movix;

namespace {

media::VideoFrame rgbaFrame(int w, int h)
{
    media::VideoFrame f;
    f.format = media::PixelFormat::RGBA;
    f.width = w;
    f.height = h;
    f.rgba.assign(size_t(w) * size_t(h) * 4, 255);
    return f;
}

void setPixel(media::VideoFrame& f, int x, int y, float r, float g, float b)
{
    uint8_t* p = f.rgba.data() + (size_t(y) * size_t(f.width) + size_t(x)) * 4;
    p[0] = uint8_t(std::lround(std::clamp(r, 0.0f, 1.0f) * 255));
    p[1] = uint8_t(std::lround(std::clamp(g, 0.0f, 1.0f) * 255));
    p[2] = uint8_t(std::lround(std::clamp(b, 0.0f, 1.0f) * 255));
}

std::vector<float> toFloat(const media::VideoFrame& f)
{
    std::vector<float> px;
    REQUIRE(media::frameToRgbaF(f, px));
    return px;
}

double variance(const std::vector<float>& px, int w, int x0, int y0, int x1, int y1)
{
    double sum = 0, sum2 = 0;
    int n = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x, ++n) {
            const double v = px[(size_t(y) * size_t(w) + size_t(x)) * 4];
            sum += v;
            sum2 += v * v;
        }
    const double mean = sum / n;
    return sum2 / n - mean * mean;
}

} // namespace

TEST_CASE("Retoque: suaviza la piel con ruido y no toca lo de fuera", "[retoque]")
{
    const int w = 200, h = 200;
    auto frame = rgbaFrame(w, h);
    unsigned seed = 5;
    auto rnd = [&] {
        seed = seed * 1664525u + 1013904223u;
        return float(seed >> 8) / float(1u << 24) - 0.5f;
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float n = rnd() * 0.07f;
            setPixel(frame, x, y, 0.80f + n, 0.60f + n, 0.50f + n); // piel con grano
        }
    const auto before = toFloat(frame);
    const media::OvalRegion face{0.5f, 0.5f, 0.5f, 0.5f}; // centro, 100 × 100 píxeles
    const auto out = media::retouchFaces(frame, {face}, {0.8, 0.0});
    REQUIRE(out);
    CHECK(out->format == media::PixelFormat::RGBA16F);
    const auto after = toFloat(*out);
    CHECK(variance(after, w, 80, 80, 120, 120) < variance(before, w, 80, 80, 120, 120) * 0.6);
    // Lejos del óvalo, exactamente igual.
    for (int x = 0; x < 30; ++x)
        for (int k = 0; k < 3; ++k)
            CHECK(after[(size_t(10) * w + size_t(x)) * 4 + size_t(k)] == Catch::Approx(before[(size_t(10) * w + size_t(x)) * 4 + size_t(k)]).margin(1.0 / 1024));
    // Sin óvalos no cambia nada.
    const auto none = toFloat(*media::retouchFaces(frame, {}, {0.8, 0.5}));
    double worst = 0;
    for (size_t i = 0; i < none.size(); ++i)
        worst = std::max(worst, double(std::abs(none[i] - before[i])));
    CHECK(worst < 1.0 / 512);
}

TEST_CASE("Retoque: baja los brillos y respeta lo que no es piel", "[retoque]")
{
    const int w = 200, h = 200;
    auto frame = rgbaFrame(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            setPixel(frame, x, y, 0.80f, 0.60f, 0.50f);
    for (int y = 98; y < 103; ++y)
        for (int x = 98; x < 103; ++x)
            setPixel(frame, x, y, 0.99f, 0.85f, 0.78f); // un brillo
    for (int y = 70; y < 76; ++y)
        for (int x = 90; x < 110; ++x)
            setPixel(frame, x, y, 0.05f, 0.05f, 0.06f); // algo oscuro (ceja o pelo): no es piel
    const auto before = toFloat(frame);
    const auto after = toFloat(*media::retouchFaces(frame, {{0.5f, 0.5f, 0.6f, 0.6f}}, {0.2, 1.0}));
    const size_t spot = (size_t(100) * w + 100) * 4, dark = (size_t(72) * w + 100) * 4;
    CHECK(after[spot] < before[spot] - 0.02f);
    CHECK(after[dark] == Catch::Approx(before[dark]).margin(0.01));
    // La opción de brillos a cero lo deja casi igual.
    const auto keep = toFloat(*media::retouchFaces(frame, {{0.5f, 0.5f, 0.6f, 0.6f}}, {0.0, 0.0}));
    CHECK(keep[spot] == Catch::Approx(before[spot]).margin(0.01));
}

TEST_CASE("Retoque: un fotograma que no sirve se rechaza", "[retoque]")
{
    media::VideoFrame empty;
    CHECK(media::retouchFaces(empty, {}, {}) == nullptr);
}

TEST_CASE("Reiluminación: la luz aclara el lado que la mira", "[reiluminar]")
{
    const int w = 160, h = 120;
    auto frame = rgbaFrame(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            setPixel(frame, x, y, 0.5f, 0.5f, 0.5f);
    // Una esfera de profundidad en el centro.
    std::vector<uint8_t> depth(size_t(w) * h, 20);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double dx = (x - w / 2.0) / 40.0, dy = (y - h / 2.0) / 40.0, r2 = dx * dx + dy * dy;
            if (r2 < 1.0)
                depth[size_t(y) * w + size_t(x)] = uint8_t(20 + 200 * std::sqrt(1.0 - r2));
        }
    media::RelightOptions o;
    o.azimuth = 0; // la luz llega de la derecha
    o.elevation = 40;
    o.intensity = 0.8;
    const auto out = media::relight(frame, depth.data(), w, h, o);
    REQUIRE(out);
    const auto px = toFloat(*out);
    auto mean = [&](int x0, int x1) {
        double s = 0;
        int n = 0;
        for (int y = 50; y < 70; ++y)
            for (int x = x0; x < x1; ++x, ++n)
                s += px[(size_t(y) * w + size_t(x)) * 4];
        return s / n;
    };
    const double right = mean(95, 105), left = mean(55, 65);
    INFO("derecha " << right << " izquierda " << left);
    CHECK(right > left + 0.1);
    // El fondo plano, lejos de la esfera, no cambia.
    CHECK(px[(size_t(5) * w + 5) * 4] == Catch::Approx(0.5).margin(0.01));
    // Con la luz al revés, se invierte.
    o.azimuth = 180;
    const auto flipped = toFloat(*media::relight(frame, depth.data(), w, h, o));
    double fr = 0, fl = 0;
    for (int y = 50; y < 70; ++y) {
        for (int x = 95; x < 105; ++x)
            fr += flipped[(size_t(y) * w + size_t(x)) * 4];
        for (int x = 55; x < 65; ++x)
            fl += flipped[(size_t(y) * w + size_t(x)) * 4];
    }
    CHECK(fl > fr);
    // Intensidad cero: igual que el original.
    o.intensity = 0;
    const auto same = toFloat(*media::relight(frame, depth.data(), w, h, o));
    CHECK(same[(size_t(60) * w + 100) * 4] == Catch::Approx(0.5).margin(0.005));
}

TEST_CASE("Reiluminación: el color de la luz tiñe lo iluminado", "[reiluminar]")
{
    const int w = 160, h = 120;
    auto frame = rgbaFrame(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            setPixel(frame, x, y, 0.5f, 0.5f, 0.5f);
    std::vector<uint8_t> depth(size_t(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            depth[size_t(y) * w + size_t(x)] = uint8_t(x * 255 / (w - 1)); // rampa: más cerca a la derecha
    media::RelightOptions o;
    o.azimuth = 0;
    o.intensity = 1.0;
    o.relief = 1.0;
    o.elevation = 20;
    o.color = {1.0f, 0.4f, 0.2f}; // naranja
    const auto px = toFloat(*media::relight(frame, depth.data(), w, h, o));
    const size_t mid = (size_t(60) * w + 80) * 4;
    CHECK(px[mid] < 0.5f); // de espaldas a la luz, se oscurece
    media::RelightOptions up = o;
    up.azimuth = 180; // la profundidad crece hacia la derecha: la superficie mira a la izquierda, a la luz
    const auto lit = toFloat(*media::relight(frame, depth.data(), w, h, up));
    CHECK(lit[mid] > lit[mid + 1]);
    CHECK(lit[mid + 1] > lit[mid + 2]);
}

TEST_CASE("Reiluminación: entradas que no sirven se rechazan", "[reiluminar]")
{
    auto frame = rgbaFrame(10, 10);
    std::vector<uint8_t> depth(100, 100);
    CHECK(media::relight(frame, nullptr, 10, 10, {}) == nullptr);
    CHECK(media::relight(frame, depth.data(), 0, 10, {}) == nullptr);
    media::VideoFrame empty;
    CHECK(media::relight(empty, depth.data(), 10, 10, {}) == nullptr);
}

namespace {

std::string depthModelPath()
{
    return (std::filesystem::path(MOVIX_TEST_MODELS_DIR) / "depth-anything-v2-small" / "model.onnx").string();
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

core::FaceBlur retouchData()
{
    auto data = std::make_shared<core::FaceData>();
    data->from = 0;
    data->to = 2'000'000;
    data->tracks = {core::FaceTrack{{{0, 0.5f, 0.5f, 0.3f, 0.4f}}}};
    core::FaceBlur retouch;
    retouch.data = core::FaceDataRef(std::shared_ptr<const core::FaceData>(std::move(data)));
    retouch.mode = core::FaceMode::Retouch;
    return retouch;
}

} // namespace

TEST_CASE("Retoque y reiluminación: se guardan, se ajustan y siguen al cambiar el medio", "[core][retoque][reiluminar]")
{
    auto p = core::Project::createDefault();
    const core::Id clip = placeBall(p);

    // Retoque: el mismo análisis de caras con otro modo.
    core::FaceBlur retouch = retouchData();
    retouch.smooth = 3.0; // fuera de rango
    retouch.shine = 0.25;
    REQUIRE(core::edit::setFaceBlur(p, clip, retouch));
    CHECK(p.findClip(clip)->faces->smooth == 1.0);
    auto layers = core::videoLayersAt(p, 0);
    REQUIRE(layers.size() == 1);
    CHECK(layers[0].faceMode == core::FaceMode::Retouch);
    CHECK(layers[0].faceShine == Catch::Approx(0.25));

    // Reiluminación: ajustes acotados, solo con un video.
    core::Relight light;
    light.path = QDir::toNativeSeparators("C:/no/existe/profundidad.mp4").toStdString();
    light.azimuth = 120;
    light.elevation = 1.0; // por debajo del mínimo
    light.intensity = 5.0;
    light.color = 0xFFFFA040u;
    REQUIRE(core::edit::setRelight(p, clip, light));
    const core::Relight& r = p.findClip(clip)->relight;
    CHECK(r.elevation == core::kMinRelightElevation);
    CHECK(r.intensity == 1.0);
    CHECK_FALSE(core::edit::setRelight(p, clip, r));
    layers = core::videoLayersAt(p, 0);
    REQUIRE(layers[0].relight);
    CHECK(layers[0].relight->azimuth == 120);
    CHECK_FALSE(core::edit::setRelight(p, 9999, light));

    const auto loaded = core::deserializeProject(core::serializeProject(p, "C:/no/existe.mxproj"), "C:/no/existe.mxproj");
    REQUIRE(loaded.project);
    CHECK(loaded.project->findClip(clip)->relight == p.findClip(clip)->relight);
    CHECK(loaded.project->findClip(clip)->faces->mode == core::FaceMode::Retouch);
    CHECK(loaded.project->findClip(clip)->faces->shine == Catch::Approx(0.25));

    // Desactivada, la capa no la lleva; con otro medio, pierde el análisis pero no los ajustes.
    core::Relight off = p.findClip(clip)->relight;
    off.enabled = false;
    REQUIRE(core::edit::setRelight(p, clip, off));
    CHECK(core::videoLayersAt(p, 0)[0].relight == nullptr);
    core::MediaItem other = *p.findMedia(p.findClip(clip)->mediaId);
    other.path = "C:/no/existe2.mp4";
    REQUIRE(core::edit::replaceClipMedia(p, clip, core::edit::addMedia(p, other), 0));
    CHECK(p.findClip(clip)->relight.path.empty());
    CHECK(p.findClip(clip)->relight.azimuth == 120);
}

TEST_CASE("Retoque: el motor entrega el fotograma retocado en memoria", "[engine][retoque]")
{
    auto p = core::Project::createDefault();
    const core::Id clip = placeBall(p);
    REQUIRE(core::edit::setFaceBlur(p, clip, retouchData()));
    engine::VideoSources sources(true); // aunque pida la GPU, el retoque necesita la imagen en memoria
    const auto bundle = sources.build(p, 0);
    REQUIRE(bundle.layers.size() == 1);
    REQUIRE(bundle.layers[0].frame);
    CHECK_FALSE(bundle.layers[0].frame->onGpu());
    CHECK(bundle.layers[0].frame->format == media::PixelFormat::RGBA16F);
}

TEST_CASE("Reiluminar: Depth Anything da un mapa con relieve y la luz cambia el fotograma exportado", "[ai][reiluminar][render]")
{
    if (!std::filesystem::exists(depthModelPath()))
        SKIP("Falta el modelo de profundidad");
    QTemporaryDir dir;
    const std::string output = dir.filePath("profundidad.mp4").toStdString();
    ai::MatteResult result;
    std::string error;
    double last = 0;
    REQUIRE(ai::estimateDepth(depthModelPath(), test::mediaPath("subject_ball.mp4"), 0, 0, output, result, &error,
                              [&](double v) { last = v; }));
    INFO(error);
    CHECK(last > 0.8);
    CHECK(result.frames == 10);
    CHECK(std::filesystem::exists(output));

    // El mapa se lee como video y no es plano.
    media::VideoDecoder decoder;
    REQUIRE(decoder.open(output));
    auto depth = decoder.decodeNext();
    REQUIRE(depth);
    int lo = 255, hi = 0;
    for (size_t i = 0; i < size_t(depth->width) * size_t(depth->height); i += 7) {
        lo = std::min<int>(lo, depth->y[i]);
        hi = std::max<int>(hi, depth->y[i]);
    }
    CHECK(hi - lo > 120);

    // Cancelar.
    ai::MatteResult none;
    CHECK_FALSE(ai::estimateDepth(depthModelPath(), test::mediaPath("subject_ball.mp4"), 0, 0, dir.filePath("c.mp4").toStdString(), none,
                                  &error, {}, [] { return true; }));

    // Con la profundidad en el clip, el fotograma exportado cambia con la luz y no sin ella.
    auto p = core::Project::createDefault();
    const core::Id clip = placeBall(p);
    auto render = [&](const char* name) {
        const QString path = dir.filePath(name);
        QString message;
        const bool ok = exporting::saveFrameImage(p, 3, path, &message);
        INFO(message.toStdString());
        REQUIRE(ok);
        QImage image(path);
        REQUIRE_FALSE(image.isNull());
        return image;
    };
    const QImage before = render("antes.png");
    core::Relight light;
    light.path = output;
    light.intensity = 1.0;
    light.relief = 1.0;
    REQUIRE(core::edit::setRelight(p, clip, light));
    const QImage lit = render("luz.png");
    CHECK(lit != before);
    light.intensity = 0.0;
    REQUIRE(core::edit::setRelight(p, clip, light));
    const QImage same = render("igual.png");
    double diff = 0;
    int n = 0;
    for (int y = 0; y < same.height(); y += 3)
        for (int x = 0; x < same.width(); x += 3, ++n)
            diff += std::abs(qRed(same.pixel(x, y)) - qRed(before.pixel(x, y)));
    INFO("diferencia media " << diff / n);
    CHECK(diff / n < 1.5); // sin intensidad, igual salvo el croma de los bordes y el redondeo
    // Y con luz, claramente distinto.
    double lit2 = 0;
    for (int y = 0; y < lit.height(); y += 3)
        for (int x = 0; x < lit.width(); x += 3)
            lit2 += std::abs(qRed(lit.pixel(x, y)) - qRed(before.pixel(x, y)));
    CHECK(lit2 / n > diff / n + 1.0);
}

TEST_CASE("Reiluminar una imagen fija: la profundidad de un solo fotograma cambia la imagen exportada", "[ai][reiluminar][render]")
{
    const std::string photo = (std::filesystem::path(MOVIX_TEST_MODELS_DIR) / "faces" / "astronaut.png").string();
    if (!std::filesystem::exists(depthModelPath()) || !std::filesystem::exists(photo))
        SKIP("Falta el modelo de profundidad o la imagen");
    QTemporaryDir dir;
    const std::string output = dir.filePath("profundidad.mp4").toStdString();
    ai::MatteResult result;
    std::string error;
    const bool depthOk = ai::estimateDepth(depthModelPath(), photo, 0, 0, output, result, &error, {}, {}, true);
    INFO(error);
    REQUIRE(depthOk);
    CHECK(result.frames == 1);

    auto p = core::Project::createDefault();
    p.settings.width = 640;
    p.settings.height = 360;
    p.settings.frameRate = {30, 1};
    auto item = engine::probeMediaItem(photo, &error);
    REQUIRE(item);
    REQUIRE(item->isStill);
    const core::Id clip = core::edit::placeClip(p, p.videoTracks[0].id, core::edit::addMedia(p, *item), 0);
    REQUIRE(clip != core::kNoId);
    auto render = [&](const char* name) {
        const QString path = dir.filePath(name);
        QString message;
        REQUIRE(exporting::saveFrameImage(p, 5, path, &message));
        QImage image(path);
        REQUIRE_FALSE(image.isNull());
        return image;
    };
    const QImage before = render("antes.png");
    core::Relight light;
    light.path = output;
    light.intensity = 1.0;
    light.relief = 1.0;
    REQUIRE(core::edit::setRelight(p, clip, light));
    CHECK(render("luz.png") != before);
}

TEST_CASE("Retoque con IA: el mapa de piel se suaviza en el tiempo", "[retoque]")
{
    std::vector<uint8_t> now{0, 100, 200, 255}, before{255, 100, 0, 255};
    ai::blendSkin(now, before, 0.5f);
    CHECK(now == std::vector<uint8_t>{128, 100, 100, 255});
    std::vector<uint8_t> other{10, 20};
    ai::blendSkin(other, before, 0.5f); // tamaños distintos: no hace nada
    CHECK(other == std::vector<uint8_t>{10, 20});
    std::vector<uint8_t> same{10, 20};
    ai::blendSkin(same, {250, 250}, 0.0f);
    CHECK(same == std::vector<uint8_t>{10, 20});
}

TEST_CASE("Retoque con IA: BiSeNet marca la piel y deja fuera ojos, labios y pelo", "[ai][retoque][render]")
{
    const auto models = std::filesystem::path(MOVIX_TEST_MODELS_DIR);
    const std::string parsing = (models / "face-parsing-resnet18" / "model.onnx").string();
    const std::string yunet = (models / "yunet" / "model.onnx").string();
    const std::string photo = (models / "faces" / "astronaut.png").string();
    if (!std::filesystem::exists(parsing) || !std::filesystem::exists(yunet) || !std::filesystem::exists(photo))
        SKIP("Falta el modelo de la piel, el de caras o la imagen");
    std::string error;
    core::FaceData data;
    REQUIRE(ai::analyzeStillFaces(yunet, photo, data, &error));
    REQUIRE(data.tracks.size() == 1);
    core::FaceBlur faces;
    faces.data = core::FaceDataRef(std::make_shared<const core::FaceData>(data));

    // El mapa de piel de la imagen: alto en las mejillas, bajo en el pelo y fuera de la cara.
    auto decoded = media::decodeImageRgba(photo, &error);
    REQUIRE(decoded);
    const int w = decoded->width, h = decoded->height;
    std::vector<uint8_t> mask;
    const auto regions = core::facesAt(faces, 0);
    REQUIRE(regions.size() == 1);
    REQUIRE(ai::skinMask(parsing, decoded->rgba.data(), w, h, regions, mask, &error));
    INFO(error);
    const auto& r = regions[0];
    auto at = [&](double fx, double fy) { return int(mask[size_t(std::clamp(int(fy * h), 0, h - 1)) * size_t(w) + size_t(std::clamp(int(fx * w), 0, w - 1))]); };
    CHECK(at(0.395, 0.245) > 180); // mejilla (en la foto de la astronauta)
    CHECK(at(0.4365, 0.287) < 60);  // dentro de la boca
    CHECK(at(0.02, 0.02) == 0);     // lejos de la cara

    // El mapa como video y el retoque guiado por él: la piel se suaviza más que con el color solo.
    QTemporaryDir dir;
    const std::string output = dir.filePath("piel.mp4").toStdString();
    ai::MatteResult result;
    REQUIRE(ai::analyzeSkin(parsing, photo, faces, 0, 0, output, result, &error, {}, {}, true));
    CHECK(result.frames == 1);
    CHECK(std::filesystem::exists(output));
    media::RetouchOptions options{0.8, 0.0};
    options.skin = mask.data();
    options.skinWidth = w;
    options.skinHeight = h;
    const media::OvalRegion oval{r.x, r.y, r.width, r.height};
    const auto guided = media::retouchFaces(*decoded, {oval}, options);
    REQUIRE(guided);
    CHECK(guided->format == media::PixelFormat::RGBA16F);
    const auto before = toFloat(*decoded), after = toFloat(*guided);
    // Lo que el mapa no marca (la boca) queda igual; algo de la piel sí cambia.
    const size_t mouth = (size_t(int(0.287 * h)) * size_t(w) + size_t(int(0.4365 * w))) * 4;
    CHECK(after[mouth] == Catch::Approx(before[mouth]).margin(0.02));
    double changed = 0;
    for (size_t i = 0; i < before.size(); ++i)
        changed += std::abs(before[i] - after[i]);
    CHECK(changed > 1.0);
}
