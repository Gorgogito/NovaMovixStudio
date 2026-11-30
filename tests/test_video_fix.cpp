// F7: reducción de ruido, corrección de lente, estabilización y parpadeo.
#include "ProjectController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"
#include "engine/MediaImport.h"
#include "engine/MotionAnalysis.h"
#include "engine/Sources.h"
#include "render/OffscreenRenderer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QTest>
#include <QUrl>

#include <cmath>
#include <numbers>
#include <random>

using namespace movix;
using namespace movix::core;
using Catch::Approx;

namespace {

constexpr double kPi = std::numbers::pi;

std::shared_ptr<MotionTrack> motionOf(int frames, const std::function<FrameMotion(double)>& at)
{
    auto track = std::make_shared<MotionTrack>();
    for (int i = 0; i < frames; ++i) {
        FrameMotion m = at(i / 30.0);
        m.time = TimeUs(i) * kUsPerSecond / 30;
        track->frames.push_back(m);
    }
    return track;
}

VideoFix stabilized(std::shared_ptr<MotionTrack> motion, double smoothing = 1.0)
{
    VideoFix fix;
    fix.motion = MotionRef(std::shared_ptr<const MotionTrack>(motion));
    fix.stabilize = smoothing;
    fix.zoom = stabilizeZoom(*motion, smoothing, 16.0 / 9.0);
    return fix;
}

std::shared_ptr<media::VideoFrame> rgbaFrame(int w, int h, const std::function<int(int, int)>& value)
{
    auto f = std::make_shared<media::VideoFrame>();
    f->format = media::PixelFormat::RGBA;
    f->width = w;
    f->height = h;
    f->rgba.resize(size_t(w) * size_t(h) * 4);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint8_t* px = f->rgba.data() + (size_t(y) * size_t(w) + size_t(x)) * 4;
            px[0] = px[1] = px[2] = uint8_t(std::clamp(value(x, y), 0, 255));
            px[3] = 255;
        }
    }
    return f;
}

// Composición a 640×360 de los fotogramas `frames` del proyecto, en gris.
std::vector<std::vector<int>> composed(const Project& p, const std::vector<FramePos>& frames)
{
    render::OffscreenRenderer renderer;
    QString error;
    REQUIRE(renderer.init(640, 360, &error));
    engine::VideoSources sources(false);
    std::vector<std::vector<int>> out;
    std::vector<uint8_t> rgba;
    for (FramePos f : frames) {
        REQUIRE(renderer.render(sources.build(p, f), rgba));
        std::vector<int> gray(640 * 360);
        for (size_t i = 0; i < gray.size(); ++i)
            gray[i] = rgba[i * 4 + 1];
        out.push_back(std::move(gray));
    }
    return out;
}

// Diferencia media entre fotogramas seguidos, en la zona central.
double jitter(const std::vector<std::vector<int>>& frames)
{
    double sum = 0;
    int64_t n = 0;
    for (size_t i = 1; i < frames.size(); ++i) {
        for (int y = 60; y < 300; ++y) {
            for (int x = 100; x < 540; ++x) {
                sum += std::abs(frames[i][size_t(y * 640 + x)] - frames[i - 1][size_t(y * 640 + x)]);
                ++n;
            }
        }
    }
    return sum / double(n);
}

Project clipProject(const char* name, Id& clip)
{
    Project p = Project::createDefault();
    p.settings.width = 640;
    p.settings.height = 360;
    p.settings.frameRate = {30, 1};
    auto item = engine::probeMediaItem(test::mediaPath(name));
    REQUIRE(item);
    const Id media = edit::addMedia(p, *item);
    clip = edit::placeClip(p, p.videoTracks[0].id, media, 0);
    REQUIRE(clip != kNoId);
    return p;
}

} // namespace

TEST_CASE("F7: el acercamiento de la estabilización tapa justo los bordes", "[core][f7]")
{
    constexpr double A = 16.0 / 9.0;
    CHECK(coverZoom(0, 0, 0, A) == Approx(1.0));
    CHECK(coverZoom(0.05, 0, 0, A) == Approx(1.0 / 0.9));
    CHECK(coverZoom(0, -0.1, 0, A) == Approx(1.0 / 0.8));
    CHECK(coverZoom(0, 0, 0.1, A) == Approx(A * std::sin(0.1) + std::cos(0.1)));
    CHECK(std::isinf(coverZoom(0.5, 0, 0, A)));
    // Comprobación geométrica: con ese acercamiento las esquinas del cuadro caen dentro de la imagen.
    std::mt19937 random(7);
    std::uniform_real_distribution<double> shift(-0.08, 0.08), turn(-0.08, 0.08);
    for (int i = 0; i < 200; ++i) {
        const double x = shift(random), y = shift(random), a = turn(random), s = coverZoom(x, y, a, A);
        double worst = 0;
        for (double cx : {-A / 2, A / 2}) {
            for (double cy : {-0.5, 0.5}) {
                // Inversa de q = s·(R(a)·p + t).
                const double qx = cx / s - x * A, qy = cy / s - y;
                const double px = std::cos(a) * qx + std::sin(a) * qy, py = -std::sin(a) * qx + std::cos(a) * qy;
                worst = std::max({worst, std::abs(px) / (A / 2), std::abs(py) / 0.5});
            }
        }
        CHECK(worst <= 1.0 + 1e-9);
        CHECK(worst > 0.98); // y no se acerca más de lo necesario
    }
}

TEST_CASE("F7: la estabilización quita el temblor y respeta los paneos", "[core][f7]")
{
    // Paneo uniforme: no hay nada que corregir.
    const auto pan = stabilized(motionOf(90, [](double t) { return FrameMotion{0, float(0.1 * t), 0, 0, 0.5f}; }));
    for (double t : {0.0, 0.5, 1.5, 2.9})
        CHECK(fixAt(pan, TimeUs(t * kUsPerSecond), 16.0 / 9).x == Approx(0.0).margin(1e-4));
    CHECK(pan.zoom == Approx(1.0).margin(1e-3));

    // Temblor de 3 Hz: la corrección lo anula (lejos de los extremos).
    const auto shake = stabilized(motionOf(90, [](double t) { return FrameMotion{0, float(0.02 * std::sin(2 * kPi * 3 * t)), 0, 0, 0.5f}; }));
    for (double t : {1.0, 1.2, 1.55, 2.0}) {
        const double raw = 0.02 * std::sin(2 * kPi * 3 * t);
        CHECK(fixAt(shake, TimeUs(t * kUsPerSecond), 16.0 / 9).x == Approx(-raw).margin(0.003));
    }
    CHECK(shake.zoom > 1.03);
    CHECK(shake.zoom < 1.06);

    // Una sacudida enorme: el acercamiento se limita y la corrección se recorta para no dejar bordes.
    const auto wild = stabilized(motionOf(90, [](double t) { return FrameMotion{0, float(0.4 * std::sin(2 * kPi * 3 * t)), 0, 0, 0.5f}; }));
    CHECK(wild.zoom == kMaxStabilizeZoom);
    const FixAt fix = fixAt(wild, TimeUs(1.4166 * kUsPerSecond), 16.0 / 9);
    CHECK(coverZoom(fix.x, fix.y, fix.angle, 16.0 / 9) <= kMaxStabilizeZoom + 1e-6);
    CHECK(std::abs(fix.x) > 0.05);

    // Sin análisis o apagada no hace nada.
    CHECK(fixAt(VideoFix{}, 0, 1.5).zoom == 1.0);
    VideoFix off = shake;
    off.stabilize = 0;
    CHECK(fixAt(off, kUsPerSecond, 16.0 / 9).zoom == 1.0);

    // La capa se desplaza y acerca; en espejo, hacia el otro lado.
    LayerTransform t;
    t.stabX = 0.1;
    t.stabZoom = 1.2;
    t.stabRotation = 5;
    const LayerPlacement a = placeLayer(t, 1000, 500, 1000, 500);
    CHECK(a.centerX == Approx(500 + 0.1 * 1000 * 1.2));
    CHECK(a.halfWidth == Approx(600));
    CHECK(a.rotation == Approx(5));
    t.flipX = true;
    const LayerPlacement b = placeLayer(t, 1000, 500, 1000, 500);
    CHECK(b.centerX == Approx(500 - 120));
    CHECK(b.rotation == Approx(-5));
}

TEST_CASE("F7: reducir ruido alisa sin borrar bordes y la lente deforma como se espera", "[render][f7]")
{
    constexpr int W = 320, H = 180;
    render::OffscreenRenderer renderer;
    QString error;
    REQUIRE(renderer.init(W, H, &error));
    engine::FrameBundle bundle;
    bundle.canvasWidth = W;
    bundle.canvasHeight = H;
    engine::LayerFrame layer;
    layer.clipId = 1;
    std::vector<uint8_t> rgba;
    auto at = [&](int x, int y) { return int(rgba[(size_t(y) * W + size_t(x)) * 4]); };

    // Dos tonos planos con ruido.
    std::mt19937 random(3);
    std::normal_distribution<double> noise(0, 8);
    layer.frame = rgbaFrame(W, H, [&](int x, int) { return int(std::lround((x < W / 2 ? 60 : 190) + noise(random))); });
    auto spread = [&] {
        double sum = 0, squares = 0;
        int n = 0;
        for (int y = 20; y < 160; ++y) {
            for (int x = 20; x < 130; ++x, ++n) {
                sum += at(x, y);
                squares += double(at(x, y)) * at(x, y);
            }
        }
        return std::sqrt(squares / n - (sum / n) * (sum / n));
    };
    bundle.layers = {layer};
    REQUIRE(renderer.render(bundle, rgba));
    const double before = spread();
    bundle.layers[0].denoise = 1.0;
    REQUIRE(renderer.render(bundle, rgba));
    const double after = spread();
    INFO(before << " → " << after);
    CHECK(after < before / 2.5);
    CHECK(at(W / 2 - 3, 90) < 85); // el borde sigue nítido
    CHECK(at(W / 2 + 3, 90) > 165);

    // Lente: sobre un degradado horizontal, cada punto muestra de dónde se tomó.
    layer.frame = rgbaFrame(W, H, [](int x, int) { return x * 255 / 319; });
    layer.lens = 0.4;
    bundle.layers = {layer};
    REQUIRE(renderer.render(bundle, rgba));
    const double aspect = double(W) / H, k = -0.4, corner = 0.25 * (aspect * aspect + 1);
    const double fit = std::max({1.0, 1 + k * (0.25 * aspect * aspect / corner - 1), 1 + k * (0.25 / corner - 1)});
    for (int x : {10, 60, 160, 250, 300}) {
        for (int y : {10, 90, 150}) {
            const double u = (x + 0.5) / W - 0.5, v = (y + 0.5) / H - 0.5;
            const double r2 = (u * u * aspect * aspect + v * v) / corner;
            const double source = 0.5 + u * (1 + k * (r2 - 1)) / fit;
            CHECK(at(x, y) == Approx((source * W - 0.5) * 255.0 / 319).margin(2.0));
        }
    }
}

TEST_CASE("F7: el análisis mide el temblor conocido y la composición queda quieta", "[engine][render][f7]")
{
    double last = 0;
    const auto motion = engine::analyzeMotion(test::mediaPath("shaky.mp4"), 0, 3 * kUsPerSecond, [&](double v) {
        CHECK(v >= last);
        last = v;
    });
    REQUIRE(motion);
    CHECK(motion->frames.size() == 90);
    CHECK(motion->covers(0, 3 * kUsPerSecond - 100'000));
    CHECK_FALSE(motion->covers(0, 10 * kUsPerSecond));
    double errorX = 0, errorY = 0, errorA = 0;
    for (const FrameMotion& f : motion->frames) {
        const double t = toSeconds(f.time);
        // Respecto del primer fotograma (t = 0, sin temblor): la imagen se mueve contra el recorte.
        errorX += std::pow(f.x * 640 + 12 * std::sin(2 * kPi * 2.1 * t), 2);
        errorY += std::pow(f.y * 360 + 9 * std::sin(2 * kPi * 3.3 * t), 2);
        errorA += std::pow(f.angle - 0.025 * std::sin(2 * kPi * 2.9 * t), 2);
    }
    INFO("error x " << std::sqrt(errorX / 90) << " px, y " << std::sqrt(errorY / 90) << " px, giro " << std::sqrt(errorA / 90));
    CHECK(std::sqrt(errorX / 90) < 1.5);
    CHECK(std::sqrt(errorY / 90) < 1.5);
    CHECK(std::sqrt(errorA / 90) < 0.004);

    Id clip = kNoId;
    Project p = clipProject("shaky.mp4", clip);
    std::vector<FramePos> frames;
    for (FramePos f = 30; f < 60; ++f)
        frames.push_back(f);
    const double shaking = jitter(composed(p, frames));
    VideoFix fix;
    fix.motion = MotionRef(motion);
    fix.stabilize = 1.0;
    REQUIRE(edit::setVideoFix(p, clip, fix));
    CHECK(p.findClip(clip)->fix.zoom > 1.03);
    const double steady = jitter(composed(p, frames));
    INFO("diferencia entre fotogramas: " << shaking << " → " << steady);
    CHECK(steady < shaking / 3);

    CHECK_FALSE(engine::analyzeMotion(test::mediaPath("shaky.mp4"), 0, kUsPerSecond, {}, [] { return true; }));
    CHECK_FALSE(engine::analyzeMotion(test::mediaPath("tone_44k_mono.wav"), 0, kUsPerSecond));
}

TEST_CASE("F7: reducir parpadeo iguala el brillo", "[engine][render][f7]")
{
    const auto motion = engine::analyzeMotion(test::mediaPath("flicker.mp4"), 0, 3 * kUsPerSecond);
    REQUIRE(motion);
    Id clip = kNoId;
    Project p = clipProject("flicker.mp4", clip);
    std::vector<FramePos> frames;
    for (FramePos f = 30; f < 60; ++f)
        frames.push_back(f);
    auto variation = [&] {
        std::vector<double> means;
        for (const auto& image : composed(p, frames)) {
            double sum = 0;
            for (int v : image)
                sum += v;
            means.push_back(sum / double(image.size()));
        }
        double mean = 0, squares = 0;
        for (double m : means)
            mean += m / double(means.size());
        for (double m : means)
            squares += (m - mean) * (m - mean) / double(means.size());
        return std::sqrt(squares);
    };
    const double before = variation();
    VideoFix fix;
    fix.motion = MotionRef(motion);
    fix.deflicker = 1.0;
    REQUIRE(edit::setVideoFix(p, clip, fix));
    const double after = variation();
    INFO("variación del brillo: " << before << " → " << after);
    CHECK(before > 8);
    CHECK(after < before / 4);
}

TEST_CASE("F7: la reparación en el modelo, el archivo y la aplicación", "[core][app][f7]")
{
    ProjectController project;
    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("shaky.mp4")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && !project.project().media.empty(); }, 10000));
    REQUIRE(project.appendToTimeline(qint64(project.project().media[0].id)));
    const Id clip = project.project().videoTracks[0].clips[0].id;
    auto fix = [&] { return project.project().findClip(clip)->fix; };

    // Ruido y lente se aplican al momento.
    project.repairVideo(qint64(clip), {{"denoise", 0.5}, {"lens", 9.0}});
    CHECK(project.analysisProgress() < 0);
    CHECK(fix().denoise == 0.5);
    CHECK(fix().lens == 0.5); // limitado
    CHECK_FALSE(fix().motion);

    // Estabilizar analiza primero; cancelar no cambia nada.
    project.repairVideo(qint64(clip), {{"stabilize", 1.0}});
    CHECK(project.analysisProgress() >= 0);
    project.cancelAnalysis();
    CHECK(project.analysisProgress() < 0);
    QTest::qWait(300);
    CHECK(fix().stabilize == 0.0);

    project.repairVideo(qint64(clip), {{"stabilize", 1.0}});
    REQUIRE(QTest::qWaitFor([&] { return project.analysisProgress() < 0; }, 60000));
    REQUIRE(fix().motion);
    CHECK(fix().stabilize == 1.0);
    CHECK(fix().zoom > 1.03);
    CHECK(fix().denoise == 0.5); // lo anterior se conserva
    CHECK_FALSE(project.clipInfo(qint64(clip)).value("fix").toMap().value("outdated").toBool());
    // Ya analizado: cambiar el suavizado o el parpadeo es inmediato.
    const auto analyzed = fix().motion;
    project.repairVideo(qint64(clip), {{"stabilize", 2.0}, {"deflicker", 0.7}});
    CHECK(project.analysisProgress() < 0);
    CHECK(fix().deflicker == 0.7);
    CHECK(fix().motion.get() == analyzed.get());

    // La geometría del visor sigue a la imagen estabilizada.
    project.player()->seekFrame(40);
    const QVariantMap geometry = project.clipGeometry(qint64(clip));
    CHECK(geometry.value("hw").toDouble() == Approx(0.5 * fix().zoom));

    const Project p = project.project();
    const auto loaded = deserializeProject(serializeProject(p, "C:/p/fix.mxproj"), "C:/p/fix.mxproj");
    REQUIRE(loaded.project);
    const VideoFix& read = loaded.project->findClip(clip)->fix;
    CHECK(read.denoise == 0.5);
    CHECK(read.stabilize == 2.0);
    REQUIRE(read.motion);
    CHECK(read.motion->frames.size() == fix().motion->frames.size());
    CHECK(read.motion->frames[40].x == Approx(fix().motion->frames[40].x));

    // Solo en clips de un medio con imagen.
    Project other = p;
    TitleStyle style;
    const Id title = edit::placeTitle(other, other.videoTracks[1].id, 0, 30, style);
    CHECK_FALSE(edit::acceptsVideoRepair(other, title));
    // Al dividir, las dos partes comparten el análisis.
    const Id right = edit::splitClip(other, clip, 45);
    REQUIRE(right != kNoId);
    CHECK(other.findClip(right)->fix.motion.get() == other.findClip(clip)->fix.motion.get());
}
