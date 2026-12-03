// F9: grabación. Nunca se enciende el micrófono ni la cámara del equipo ni se graba la pantalla:
// se usan fuentes sintéticas, dispositivos de audio virtuales y, en la prueba aparte de captura,
// una ventana creada por la propia prueba.
#include "ProjectController.h"
#include "media/MediaInfo.h"
#include "media/VideoDecoder.h"
#include "record/AudioClock.h"
#include "record/Recorder.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QProcess>
#include <QQuickWindow>
#include <QScreen>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace movix;
using namespace movix::core;
using Catch::Approx;

namespace {

// Un dispositivo cuyo reloj va a `speed` veces el real, con bloques de 10 ms que llegan con un
// temblor de ±`jitter` s. Devuelve la mayor diferencia (s) entre lo escrito y el tiempo.
struct Simulation {
    double worst = 0.0;
    std::int64_t silence = 0;
    std::int64_t written = 0;
};
Simulation simulate(double speed, double seconds, double jitter = 0.012)
{
    constexpr int rate = 48000, block = 480;
    record::AudioClock clock(rate, 1);
    std::mt19937 random(7);
    std::uniform_real_distribution<double> noise(-jitter, jitter);
    const std::vector<float> samples(block, 0.5f);
    std::vector<float> out;
    Simulation s;
    std::int64_t initial = -1;
    for (std::int64_t k = 1;; ++k) {
        const double captured = double(k) * block / rate / speed; // cuándo termina de capturarse el bloque
        if (captured > seconds)
            break;
        out.clear();
        clock.push(samples.data(), block, captured + 0.02 + noise(random), out);
        if (initial < 0)
            initial = clock.silence();
        if (captured > 5.0) // pasado el arranque
            s.worst = std::max(s.worst, std::abs(double(clock.written()) / rate - (captured + 0.02)));
    }
    s.silence = clock.silence() - initial;
    s.written = clock.written();
    return s;
}

record::Settings synthetic(const QTemporaryDir& dir, const std::string& name)
{
    record::Settings s;
    s.folder = (dir.path() + "/grabaciones ñ").toStdString();
    s.name = name;
    s.nullAudio = true;
    return s;
}

record::CameraOptions testCamera(int w = 320, int h = 240)
{
    record::CameraOptions c;
    c.format = "lavfi";
    c.device = "testsrc2=size=" + std::to_string(w) + "x" + std::to_string(h) + ":rate=30,realtime";
    return c;
}

int videoFrames(const std::string& path, int* width = nullptr, int* height = nullptr)
{
    media::VideoDecoder decoder;
    REQUIRE(decoder.open(path, {.hardware = false}));
    if (width)
        *width = decoder.width();
    if (height)
        *height = decoder.height();
    int n = 0;
    while (decoder.decodeNext())
        ++n;
    return n;
}

#ifdef _WIN32
// Una ventana propia de 320 × 240 de un color liso, con su hilo de mensajes.
class TestWindow {
public:
    explicit TestWindow(bool topmost = false) : m_topmost(topmost)
    {
        m_thread = std::thread([this] { run(); });
        while (!m_handle)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    ~TestWindow() { close(); }
    std::uintptr_t id() const { return reinterpret_cast<std::uintptr_t>(m_handle.load()); }
    void shrink() { m_shrink = true; } // a la mitad de alto
    void close()
    {
        m_close = true;
        if (m_thread.joinable())
            m_thread.join();
    }

private:
    void run()
    {
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"MovixPruebaGrabar";
        wc.hbrBackground = CreateSolidBrush(RGB(220, 40, 90));
        RegisterClassW(&wc);
        HWND window = CreateWindowExW(WS_EX_NOACTIVATE | (m_topmost ? WS_EX_TOPMOST : 0), wc.lpszClassName, L"Prueba de grabación", WS_POPUP, 40, 40, 320, 240,
                                      nullptr, nullptr, wc.hInstance, nullptr);
        ShowWindow(window, SW_SHOWNOACTIVATE);
        UpdateWindow(window);
        m_handle = window;
        bool shrunk = false;
        while (!m_close) {
            MSG message;
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                DispatchMessageW(&message);
            if (m_shrink && !shrunk) {
                SetWindowPos(window, nullptr, 40, 40, 320, 120, SWP_NOZORDER | SWP_NOACTIVATE);
                RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
                shrunk = true;
            }
            Sleep(5);
        }
        DestroyWindow(window);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
    }

    bool m_topmost = false;
    std::thread m_thread;
    std::atomic<HWND> m_handle = nullptr;
    std::atomic<bool> m_close = false;
    std::atomic<bool> m_shrink = false;
};
#endif

// Carga un componente QML del código de la aplicación.
std::unique_ptr<QObject> loadQml(QQmlEngine& engine, const char* file, const QVariantMap& properties = {})
{
    const QString path = QStringLiteral(MOVIX_TEST_DATA_DIR "/../../src/app/qml/") + QLatin1String(file);
    QQmlComponent component(&engine, QUrl::fromLocalFile(path));
    std::unique_ptr<QObject> object(component.createWithInitialProperties(properties));
    INFO(component.errorString().toStdString());
    REQUIRE(object);
    return object;
}

QVariant call(QObject* object, const char* method, const QVariantList& args = {})
{
    QVariant result;
    bool ok = false;
    if (args.isEmpty())
        ok = QMetaObject::invokeMethod(object, method, Q_RETURN_ARG(QVariant, result));
    else if (args.size() == 1)
        ok = QMetaObject::invokeMethod(object, method, Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, args[0]));
    else
        ok = QMetaObject::invokeMethod(object, method, Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, args[0]),
                                       Q_ARG(QVariant, args[1]));
    if (!ok) // sin valor de retorno
        ok = args.isEmpty() ? QMetaObject::invokeMethod(object, method)
                            : QMetaObject::invokeMethod(object, method, Q_ARG(QVariant, args[0]));
    REQUIRE(ok);
    return result;
}

} // namespace

TEST_CASE("F9: el audio de una grabación larga no se desfasa", "[f9][grabar]")
{
    // Media hora con un dispositivo un 0,05 % rápido o un 0,1 % lento: sin corregir serían 0,9 y
    // 1,8 segundos de desfase.
    for (double speed : {1.0, 1.0005, 0.999}) {
        INFO(speed);
        const Simulation s = simulate(speed, 1800.0);
        CHECK(s.worst < 0.025);
        CHECK(s.silence == 0); // se corrige estirando, sin huecos
        CHECK(double(s.written) / 48000.0 == Approx(1800.02).margin(0.03));
    }
}

TEST_CASE("F9: huecos, silencios y canales en el reloj de audio", "[f9][grabar]")
{
    record::AudioClock clock(1000, 2);
    std::vector<float> out;
    const std::vector<float> block{1, -1, 2, -2, 3, -3, 4, -4, 5, -5, 6, -6, 7, -7, 8, -8, 9, -9, 10, -10};
    // El primer bloque acaba a los 0,5 s: antes hay silencio.
    clock.push(block.data(), 10, 0.5, out);
    CHECK(clock.written() == 500);
    CHECK(clock.silence() == 490);
    REQUIRE(out.size() == 1000);
    CHECK(out[2 * 490] == 1.0f);
    CHECK(out[2 * 490 + 1] == -1.0f);
    CHECK(out.back() == -10.0f);
    // Seguidos: se copian tal cual.
    out.clear();
    clock.push(block.data(), 10, 0.51, out);
    CHECK(out == block);
    // Sin sonido durante 3 s (el audio del sistema no entrega nada): silencio hasta casi el momento.
    out.clear();
    clock.idle(3.5, out);
    CHECK(clock.written() == 3250);
    CHECK(std::all_of(out.begin(), out.end(), [](float v) { return v == 0.0f; }));
    out.clear();
    clock.idle(3.6, out); // poco: aún puede llegar
    CHECK(out.empty());
    // Vuelve el sonido: se coloca en su sitio.
    clock.push(block.data(), 10, 3.7, out);
    CHECK(clock.written() == 3700);
    CHECK(out.back() == -10.0f);
    out.clear();
    clock.finish(4.0, out);
    CHECK(clock.written() == 4000);
    CHECK(out.size() == 600);
}

TEST_CASE("F9: grabar cámara, micrófono y sistema sincronizados", "[f9][grabar]")
{
    QTemporaryDir dir;
    record::Settings s = synthetic(dir, "Prueba");
    s.camera = testCamera();
    s.microphone = "";
    s.system = "";
    s.videoCodec = "libx264";
    record::Recorder recorder;
    std::string error;
    INFO(error);
    REQUIRE(recorder.start(s, &error));
    CHECK(recorder.isRecording());
    CHECK_FALSE(recorder.start(s, &error));
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    recorder.addMarker();
    std::this_thread::sleep_for(std::chrono::milliseconds(1300));
    CHECK(recorder.seconds() > 1.9);
    CHECK(recorder.takeError().empty());
    const record::Recording r = recorder.stop();
    CHECK_FALSE(recorder.isRecording());
    CHECK(r.warnings.empty());
    CHECK(r.seconds > 1.9);
    CHECK(r.seconds < 3.0);
    REQUIRE(r.markers.size() == 1);
    CHECK(r.markers[0] == Approx(0.7).margin(0.2));
    REQUIRE(r.files.size() == 3);
    for (const record::RecordedFile& f : r.files) {
        INFO(f.path);
        const auto info = media::probe(f.path);
        REQUIRE(info);
        // Todos duran lo mismo (a menos de dos fotogramas).
        CHECK(double(info->duration) / kUsPerSecond == Approx(r.seconds).margin(0.07));
        if (f.track == record::Track::Camera) {
            int w = 0, h = 0;
            CHECK(videoFrames(f.path, &w, &h) == Approx(r.seconds * 30).margin(1.01));
            CHECK(w == 320);
            CHECK(h == 240);
        } else {
            REQUIRE(info->audio);
            CHECK(info->audio->channels == (f.track == record::Track::System ? 2 : 1));
            CHECK(info->audio->sampleRate == 48000);
        }
    }
    // El mismo nombre otra vez no sobrescribe.
    CHECK_FALSE(recorder.start(s, &error));
    CHECK(error.find("Ya existe") != std::string::npos);
}

TEST_CASE("F9: fallos y cancelación al grabar", "[f9][grabar]")
{
    QTemporaryDir dir;
    record::Recorder recorder;
    std::string error;
    CHECK_FALSE(recorder.start(synthetic(dir, "nada"), &error));
    CHECK_FALSE(error.empty());

    // Una fuente que no se abre: no se graba nada ni quedan archivos.
    record::Settings s = synthetic(dir, "mala");
    s.microphone = "";
    s.camera = testCamera();
    s.camera->device = "esto_no_existe=1";
    error.clear();
    CHECK_FALSE(recorder.start(s, &error));
    CHECK(error.find("cámara") != std::string::npos);
    CHECK(QDir(QString::fromStdString(s.folder)).entryList(QDir::Files).isEmpty());

    s.camera = testCamera();
    s.name = "cancelada";
    s.fps = 25;
    REQUIRE(recorder.start(s, &error));
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    recorder.cancel();
    CHECK_FALSE(recorder.isRecording());
    CHECK(QDir(QString::fromStdString(s.folder)).entryList(QDir::Files).isEmpty());

    // Enumerar no enciende nada.
    CHECK_NOTHROW(record::cameras());
    CHECK_NOTHROW(record::windows());
}

TEST_CASE("F9: grabar desde la aplicación y colocar en la línea de tiempo", "[app][f9][grabar]")
{
    QTemporaryDir dir;
    qputenv("MOVIX_RECORDINGS_DIR", dir.path().toUtf8());
    ProjectController project;
    project.newProject();
    RecordController& recorder = *project.recorder();
    recorder.setTestSources(true);
    QString error, notice;
    QObject::connect(&project, &ProjectController::errorOccurred, [&](const QString& e) { error = e; });
    QObject::connect(&project, &ProjectController::notice, [&](const QString& text) { notice = text; });
    auto wait = [&](const QString& state) { return QTest::qWaitFor([&] { return recorder.state() == state; }, 15000); };
    auto files = [&] { return QDir(dir.path()).entryList(QDir::Files); };
    const QString camera = "testsrc2=size=640x360:rate=30,realtime";
    const QVariantMap all{{"camera", camera}, {"microphone", true}, {"system", true}, {"fps", 30}, {"countdown", 1}};

    CHECK_FALSE(recorder.sources()["microphones"].toStringList().isEmpty());
    CHECK_FALSE(recorder.start({})); // nada elegido
    CHECK_FALSE(error.isEmpty());
    CHECK(recorder.state() == "idle");

    REQUIRE(recorder.start(all));
    CHECK(recorder.state() == "countdown");
    CHECK_FALSE(recorder.start(all));
    REQUIRE(wait("recording"));
    QTest::qWait(600);
    recorder.addMarker();
    QTest::qWait(900);
    CHECK(recorder.markerCount() == 1);
    CHECK(recorder.seconds() > 1.3);
    recorder.stop();
    CHECK(recorder.state() == "idle");
    CHECK(files().size() == 3);
    {
        const Project& p = project.project();
        CHECK(p.validate());
        REQUIRE(p.media.size() == 3);
        // En un proyecto vacío toma el tamaño de la grabación.
        CHECK(p.settings.width == 640);
        CHECK(p.settings.height == 360);
        REQUIRE(p.videoTracks[0].clips.size() == 1);
        const Clip& video = p.videoTracks[0].clips[0];
        CHECK(video.start == 0);
        CHECK(video.transform.scale.value == 1.0); // sin pantalla, la cámara ocupa todo
        std::vector<std::string> names;
        for (const Track& t : p.audioTracks)
            if (!t.clips.empty()) {
                names.push_back(t.name);
                CHECK(t.clips[0].start == 0);
                CHECK(std::abs(t.clips[0].duration - video.duration) <= 1);
            }
        std::sort(names.begin(), names.end());
        CHECK(names == std::vector<std::string>{"Audio del sistema", "Micrófono"});
        REQUIRE(p.markers.size() == 1);
        CHECK(double(p.markers[0].frame) / 30.0 == Approx(0.6).margin(0.25));
    }
    CHECK(notice.contains("Grabación"));

    // La siguiente va a continuación, en las mismas pistas.
    const FramePos end = project.project().duration();
    REQUIRE(recorder.start({{"microphone", true}}));
    REQUIRE(wait("recording"));
    QTest::qWait(700);
    recorder.stop();
    {
        const Project& p = project.project();
        CHECK(p.media.size() == 4);
        const auto track = std::find_if(p.audioTracks.begin(), p.audioTracks.end(),
                                        [](const Track& t) { return t.name == "Micrófono"; });
        REQUIRE(track != p.audioTracks.end());
        REQUIRE(track->clips.size() == 2);
        CHECK(track->clips[1].start == end);
    }
    project.undo(); // cada grabación es un paso
    CHECK(project.project().media.size() == 3);

    // Descartar borra los archivos, también mientras se prepara.
    const qsizetype before = files().size();
    REQUIRE(recorder.start({{"camera", camera}}));
    REQUIRE(wait("recording"));
    QTest::qWait(300);
    recorder.cancel();
    CHECK(recorder.state() == "idle");
    CHECK(files().size() == before);
    REQUIRE(recorder.start({{"camera", camera}}));
    recorder.cancel();
    QTest::qWait(300);
    CHECK(recorder.state() == "idle");
    CHECK(files().size() == before);
    REQUIRE(recorder.start({{"microphone", true}, {"countdown", 5}}));
    recorder.stop(); // en la cuenta regresiva, detener es cancelar
    CHECK(recorder.state() == "idle");

    // Abrir otro proyecto detiene la grabación y conserva los archivos.
    REQUIRE(recorder.start({{"microphone", true}}));
    REQUIRE(wait("recording"));
    QTest::qWait(300);
    project.newProject();
    CHECK(recorder.state() == "idle");
    CHECK(files().size() == before + 1);
    CHECK(project.project().media.empty());

    // Una fuente que no se puede abrir.
    error.clear();
    REQUIRE(recorder.start({{"camera", "esto_no_existe=1"}}));
    REQUIRE(wait("idle"));
    CHECK(error.contains("cámara"));
    qunsetenv("MOVIX_RECORDINGS_DIR");
}

TEST_CASE("F9: teleprompter", "[app][f9][grabar]")
{
    QSettings().remove(QStringLiteral("teleprompter"));
    QQmlEngine engine;
    QQmlComponent fakeComponent(&engine);
    fakeComponent.setData("import QtQml\nQtObject { property string state: 'idle'\n"
                          "function excludeFromCapture(w) {}\nfunction readTextFile(u) { return '' } }",
                          QUrl());
    std::unique_ptr<QObject> recorder(fakeComponent.create());
    REQUIRE(recorder);
    const auto prompter = loadQml(engine, "Teleprompter.qml", {{"recorder", QVariant::fromValue(recorder.get())}});
    QObject* t = prompter.get();
    t->setProperty("text", QString("Una línea del guion\n").repeated(60));
    call(t, "open");
    QTest::qWait(300);
    CHECK_FALSE(t->property("editing").toBool());
    const double end = t->property("end").toDouble();
    REQUIRE(end > 1000);
    auto position = [&] { return t->property("position").toDouble(); };
    // La velocidad va en líneas por minuto.
    t->setProperty("speed", 60.0);
    const double perSecond = t->property("pixelsPerSecond").toDouble();
    CHECK(perSecond > 30);
    call(t, "advance", {1.0});
    CHECK(position() == 0); // en pausa no avanza
    call(t, "toggle");
    t->setProperty("playing", false); // se detiene la animación: avanza solo lo que se le pide
    t->setProperty("playing", true);
    const double from = position();
    for (int i = 0; i < 60; ++i)
        call(t, "advance", {1.0 / 60});
    CHECK(position() - from == Approx(perSecond).margin(perSecond * 0.15 + 1));
    // Moverlo a mano mientras avanza se respeta.
    t->setProperty("position", 500.0);
    call(t, "advance", {0.5});
    CHECK(position() == Approx(500 + perSecond / 2).margin(perSecond * 0.1 + 1));
    // Al llegar al final se para; volver a empezar lo lleva al principio.
    call(t, "advance", {10000.0});
    CHECK(position() == Approx(end));
    CHECK_FALSE(t->property("playing").toBool());
    call(t, "toggle");
    CHECK(position() < 5);
    CHECK(t->property("playing").toBool());
    call(t, "toggle");
    // Sigue a la grabación.
    recorder->setProperty("state", "recording");
    CHECK(t->property("playing").toBool());
    recorder->setProperty("state", "idle");
    CHECK_FALSE(t->property("playing").toBool());
    t->setProperty("followRecording", false);
    recorder->setProperty("state", "recording");
    CHECK_FALSE(t->property("playing").toBool());
    // Se cierra: no sigue avanzando.
    call(t, "toggle");
    QMetaObject::invokeMethod(t, "close");
    QTest::qWait(100);
    CHECK_FALSE(t->property("playing").toBool());
    QSettings().remove(QStringLiteral("teleprompter"));
}

TEST_CASE("F9: anotaciones en vivo", "[app][f9][grabar]")
{
    QQmlEngine engine;
    const auto overlay = loadQml(engine, "AnnotationOverlay.qml");
    auto* window = qobject_cast<QQuickWindow*>(overlay.get());
    REQUIRE(window);
    call(window, "cover", {QRectF(0, 0, 400, 300)});
    QTest::qWait(300);
    CHECK(window->height() == 299);
    auto strokes = [&] { return window->property("strokes").toList(); };
    auto drag = [&](QPoint a, QPoint b) {
        QTest::mousePress(window, Qt::LeftButton, {}, a);
        QTest::mouseMove(window, (a + b) / 2);
        QTest::mouseMove(window, b);
        QTest::mouseRelease(window, Qt::LeftButton, {}, b);
        QTest::qWait(20);
    };
    drag({20, 20}, {120, 80});
    REQUIRE(strokes().size() == 1);
    CHECK(strokes()[0].toMap()["tool"].toString() == "pen");
    CHECK(strokes()[0].toMap()["points"].toList().size() >= 4);
    for (const char* tool : {"marker", "arrow", "rect", "ellipse"}) {
        INFO(tool);
        window->setProperty("tool", tool);
        drag({30, 100}, {200, 200});
        const QVariantMap s = strokes().last().toMap();
        CHECK(s["tool"].toString() == tool);
        CHECK(call(window, "path", {s}).toString().startsWith("M "));
        if (QString(tool) != "marker")
            CHECK(s["points"].toList().size() == 4); // las figuras, sus dos extremos
    }
    CHECK(strokes().size() == 5);
    drag({50, 50}, {50, 50}); // un clic suelto no es una figura
    CHECK(strokes().size() == 5);
    call(window, "undo");
    CHECK(strokes().size() == 4);
    QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
    CHECK(strokes().size() == 3);
    QTest::keyClick(window, Qt::Key_Delete);
    CHECK(strokes().isEmpty());
    // De paso: no recoge el ratón.
    CHECK_FALSE(window->flags().testFlag(Qt::WindowTransparentForInput));
    QTest::keyClick(window, Qt::Key_Escape);
    CHECK_FALSE(window->property("drawing").toBool());
    CHECK(window->flags().testFlag(Qt::WindowTransparentForInput));
    drag({20, 20}, {120, 80});
    CHECK(strokes().isEmpty());
    // Los trazos que se desvanecen.
    window->setProperty("drawing", true);
    window->setProperty("fadeAfter", 400);
    window->setProperty("fading", true);
    window->setProperty("tool", "pen");
    QTest::qWait(100);
    drag({20, 20}, {120, 80});
    CHECK(strokes().size() == 1);
    CHECK(QTest::qWaitFor([&] { return strokes().isEmpty(); }, 3000));
}

TEST_CASE("F9: atajos globales y guiones", "[app][f9][grabar]")
{
    ProjectController project;
    RecordController& recorder = *project.recorder();
    recorder.setTestSources(true);
    CHECK_FALSE(recorder.setAnnotationHotkeys(true)); // en las pruebas no se registran
    int prompts = 0;
    QStringList annotations;
    QObject::connect(&recorder, &RecordController::teleprompterRequested, [&] { ++prompts; });
    QObject::connect(&recorder, &RecordController::annotationRequested, [&](const QString& a) { annotations << a; });
#ifdef _WIN32
    auto press = [&](WPARAM id) {
        MSG m{};
        m.message = WM_HOTKEY;
        m.wParam = id;
        qintptr result = 0;
        return recorder.nativeEventFilter("windows_generic_MSG", &m, &result);
    };
    CHECK(press(0x4D03));
    CHECK(press(0x4D04));
    CHECK(press(0x4D05));
    CHECK_FALSE(press(0x1234)); // de otra cosa
    QTest::qWait(50);
    CHECK(prompts == 1);
    CHECK(annotations == QStringList{"toggle", "clear"});
#endif
    QTemporaryDir dir;
    auto write = [&](const QByteArray& data) {
        QFile f(dir.filePath("guion.txt"));
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(data);
        f.close();
        return recorder.readTextFile(QUrl::fromLocalFile(f.fileName()));
    };
    CHECK(write("\xEF\xBB\xBFHola, se\xC3\xB1or\r\nAdi\xC3\xB3s") == QString::fromUtf8("Hola, se\xC3\xB1or\nAdi\xC3\xB3s"));
    CHECK(write("sin acentos") == "sin acentos");
    CHECK(write(QByteArray(300 * 1024, 'a')).isEmpty());
    CHECK(recorder.readTextFile(QUrl::fromLocalFile(dir.filePath("no.txt"))).isEmpty());
}

#ifdef _WIN32
// Necesita un escritorio: se ejecuta aparte («movix_tests [.pantalla]»). Solo capta la ventana que
// crea, que aparece unos segundos en la esquina de la pantalla.
TEST_CASE("F9: capturar una ventana y una región de ella", "[.pantalla]")
{
    TestWindow window;

    QTemporaryDir dir;
    auto record = [&](const std::string& name, const record::ScreenOptions& screen, const std::string& codec, bool shrink) {
        record::Settings s = synthetic(dir, name);
        s.screen = screen;
        s.videoCodec = codec;
        record::Recorder recorder;
        std::string error;
        const bool started = recorder.start(s, &error);
        INFO(error);
        REQUIRE(started);
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        if (shrink)
            window.shrink();
        std::this_thread::sleep_for(std::chrono::milliseconds(800));
        const record::Recording r = recorder.stop();
        INFO((r.warnings.empty() ? std::string() : r.warnings.front()));
        CHECK(r.warnings.empty());
        REQUIRE(r.files.size() == 1);
        // La imagen quieta se repite: el video tiene todos sus fotogramas.
        CHECK(videoFrames(r.files[0].path) == Approx(r.seconds * 30).margin(1.01));
        return r.files[0].path;
    };
    auto pixel = [](const std::string& path, double x, double y, double at) {
        media::VideoDecoder decoder;
        REQUIRE(decoder.open(path, {.hardware = false}));
        std::shared_ptr<media::VideoFrame> frame;
        while (auto next = decoder.decodeNext()) {
            frame = next;
            if (double(next->pts) / kUsPerSecond >= at)
                break;
        }
        REQUIRE(frame);
        const int px = int(x * (frame->width - 1)), py = int(y * (frame->height - 1));
        // BT.709 de rango limitado a RGB.
        const double Y = (frame->y[size_t(py) * size_t(frame->width) + size_t(px)] - 16) / 219.0;
        const size_t chroma = size_t(py / 2) * size_t(frame->chromaWidth() * 2) + size_t(px / 2 * 2);
        const double U = (frame->uv[chroma] - 128) / 224.0, V = (frame->uv[chroma + 1] - 128) / 224.0;
        return std::array<double, 3>{255 * (Y + 1.5748 * V), 255 * (Y - 0.1873 * U - 0.4681 * V), 255 * (Y + 1.8556 * U)};
    };

    record::ScreenOptions screen;
    screen.window = window.id();
    screen.cursor = false;
    for (const char* codec : {"libx264", ""}) { // por CPU y con la tarjeta gráfica si la hay
        INFO(codec);
        const std::string path = record(std::string("ventana") + codec, screen, codec, false);
        int w = 0, h = 0;
        videoFrames(path, &w, &h);
        CHECK(w == 320);
        CHECK(h == 240);
        const auto color = pixel(path, 0.5, 0.5, 0.5);
        CHECK(color[0] == Approx(220).margin(6));
        CHECK(color[1] == Approx(40).margin(6));
        CHECK(color[2] == Approx(90).margin(6));
    }
    record::ScreenOptions region = screen;
    region.x = 0.25;
    region.width = 0.5;
    region.height = 0.5;
    int w = 0, h = 0;
    videoFrames(record("region", region, "libx264", false), &w, &h);
    CHECK(w == 160);
    CHECK(h == 120);

    // La ventana se encoge a media altura: el video conserva su tamaño, con franjas negras.
    const std::string path = record("encogida", screen, "libx264", true);
    videoFrames(path, &w, &h);
    CHECK(w == 320);
    CHECK(h == 240);
    CHECK(pixel(path, 0.5, 0.05, 1.3)[0] < 10);
    CHECK(pixel(path, 0.5, 0.5, 1.3)[0] == Approx(220).margin(6));

    window.close();
    // Una ventana cerrada no se puede grabar.
    record::Settings s = synthetic(dir, "cerrada");
    s.screen = screen;
    record::Recorder recorder;
    std::string error;
    CHECK_FALSE(recorder.start(s, &error));
    CHECK_FALSE(error.empty());
}
TEST_CASE("F9: pantalla y cámara en la línea de tiempo", "[.pantalla]")
{
    TestWindow window;
    QTemporaryDir dir;
    qputenv("MOVIX_RECORDINGS_DIR", dir.path().toUtf8());
    ProjectController project;
    project.newProject();
    RecordController& recorder = *project.recorder();
    recorder.setTestSources(true);
    REQUIRE(recorder.start({{"screen", true}, {"window", QString::number(qulonglong(window.id()))},
                            {"camera", "testsrc2=size=640x360:rate=30,realtime"}}));
    REQUIRE(QTest::qWaitFor([&] { return recorder.state() == "recording"; }, 15000));
    QTest::qWait(800);
    recorder.stop();
    const Project& p = project.project();
    CHECK(p.settings.width == 320); // la de la pantalla
    CHECK(p.settings.height == 240);
    REQUIRE(p.videoTracks.size() >= 2);
    REQUIRE(p.videoTracks[0].clips.size() == 1);
    REQUIRE(p.videoTracks[1].clips.size() == 1);
    const Clip& camera = p.videoTracks[1].clips[0];
    CHECK(camera.transform.scale.value == Approx(0.28));
    // El recuadro (320 × 180 reducido) queda abajo a la derecha, con su margen.
    CHECK(camera.transform.x.value * 320 + 320 * 0.28 / 2 == Approx(160 - 0.03 * 240));
    CHECK(camera.transform.y.value * 240 + 180 * 0.28 / 2 == Approx(120 - 0.03 * 240));
    qunsetenv("MOVIX_RECORDINGS_DIR");
}
// Necesita la plataforma de Windows (QT_QPA_PLATFORM=windows). Solo lee puntos de la pantalla que
// cubren ventanas creadas por la propia prueba (se comprueba antes de leer cada uno).
TEST_CASE("F9: la hoja de anotaciones es transparente y deja pasar los clics", "[.anotar]")
{
    REQUIRE(QGuiApplication::platformName() == "windows");
    TestWindow background(true); // 320 × 240 en (40, 40), siempre encima
    QQmlEngine engine;
    const auto overlay = loadQml(engine, "AnnotationOverlay.qml");
    auto* window = qobject_cast<QQuickWindow*>(overlay.get());
    REQUIRE(window);
    const double dpr = QGuiApplication::primaryScreen()->devicePixelRatio();
    window->setProperty("ink", QColor(0, 255, 0));
    window->setProperty("thickness", 24.0 / dpr);
    call(window, "cover", {QRectF(40 / dpr, 40 / dpr, 320 / dpr, 241 / dpr)});
    call(window, "begin", {20 / dpr, 120 / dpr});
    call(window, "extend", {300 / dpr, 120 / dpr});
    call(window, "finish");
    QTest::qWait(1000);
    const HWND sheet = reinterpret_cast<HWND>(window->winId());
    const HWND below = reinterpret_cast<HWND>(background.id());
    auto colorAt = [&](int x, int y) {
        const HWND at = WindowFromPoint(POINT{x, y});
        REQUIRE((at == sheet || at == below)); // nunca se lee lo que no sea de la prueba
        HDC screen = GetDC(nullptr);
        const COLORREF c = GetPixel(screen, x, y);
        ReleaseDC(nullptr, screen);
        return QColor(GetRValue(c), GetGValue(c), GetBValue(c));
    };
    const QColor stroke = colorAt(200, 160), clear = colorAt(200, 80);
    INFO(stroke.name().toStdString() << " " << clear.name().toStdString());
    CHECK(stroke.green() > 230);
    CHECK(stroke.red() < 40);
    CHECK(clear.red() > 205); // se ve la ventana de debajo
    CHECK(clear.green() < 60);
    CHECK(clear.blue() == Approx(90).margin(8));
    CHECK(WindowFromPoint(POINT{200, 80}) == sheet); // dibujando, el ratón es de la hoja
    window->setProperty("drawing", false);
    QTest::qWait(600);
    CHECK(WindowFromPoint(POINT{200, 80}) == below); // de paso, de lo que hay debajo
    CHECK(WindowFromPoint(POINT{200, 160}) == below);
    CHECK(colorAt(200, 160).green() > 230); // y el trazo sigue a la vista

    // El teleprompter no sale en las capturas.
    ProjectController project;
    const auto prompter = loadQml(engine, "Teleprompter.qml",
                                  {{"recorder", QVariant::fromValue(static_cast<QObject*>(project.recorder()))}});
    auto* promptWindow = qobject_cast<QQuickWindow*>(prompter.get());
    REQUIRE(promptWindow);
    call(promptWindow, "open");
    QTest::qWait(500);
    DWORD affinity = 0;
    REQUIRE(GetWindowDisplayAffinity(reinterpret_cast<HWND>(promptWindow->winId()), &affinity));
    CHECK(affinity == 0x00000011); // WDA_EXCLUDEFROMCAPTURE
    QSettings().remove(QStringLiteral("teleprompter"));
}
#endif

// Prueba manual en el equipo real: `movix_tests "[.equipo]"`. Graba la pantalla, la primera cámara
// que haya, el micrófono y el audio del sistema predeterminados durante MOVIX_EQUIPO_SEGUNDOS (20),
// con un tono sonando por los altavoces si MOVIX_EQUIPO_TONO apunta a un .wav, y deja los archivos en
// MOVIX_EQUIPO_CARPETA para revisarlos. Solo informa; la comprobación de si suena y se ve es de quien la lee.
TEST_CASE("F9: grabación en el equipo real", "[.equipo]")
{
    const char* folderEnv = std::getenv("MOVIX_EQUIPO_CARPETA");
    REQUIRE(folderEnv);
    const char* secondsEnv = std::getenv("MOVIX_EQUIPO_SEGUNDOS");
    const double wanted = secondsEnv ? std::atof(secondsEnv) : 20.0;
    const auto screens = record::monitors();
    const auto cams = record::cameras();
    std::printf("[equipo] pantallas: %zu, ventanas: %zu, camaras: %zu\n", screens.size(), record::windows().size(), cams.size());
    for (const auto& m : screens)
        std::printf("[equipo]   pantalla %s %dx%d%s\n", m.name.c_str(), m.width, m.height, m.primary ? " (principal)" : "");
    for (const auto& c : cams)
        std::printf("[equipo]   camara %s\n", c.name.c_str());

    record::Settings s;
    s.folder = folderEnv;
    s.name = "equipo";
    s.fps = 30;
    s.screen = record::ScreenOptions{};
    if (!cams.empty()) {
        record::CameraOptions camera;
        camera.device = cams[0].id;
        s.camera = camera;
    }
    s.microphone = "";
    s.system = "";
    record::Recorder recorder;
    std::string error;
    bool started = recorder.start(s, &error);
    if (!started) { // un equipo sin micrófono: se informa y se sigue sin él
        std::printf("[equipo] no se pudo empezar: %s\n", error.c_str());
        s.microphone.reset();
        started = recorder.start(s, &error);
    }
    INFO(error);
    REQUIRE(started);

    if (const char* tone = std::getenv("MOVIX_EQUIPO_TONO"))
        QProcess::startDetached("powershell", {"-NoProfile", "-Command", QStringLiteral("(New-Object Media.SoundPlayer '%1').PlaySync()").arg(tone)});
    float peak[record::kTrackCount] = {};
    int marks = 0;
    const auto begin = std::chrono::steady_clock::now();
    while (std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < wanted) {
        for (int t = 0; t < record::kTrackCount; ++t)
            peak[t] = std::max(peak[t], recorder.level(record::Track(t)));
        if (marks == 0 && std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() > wanted / 2) {
            recorder.addMarker();
            ++marks;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const std::string failed = recorder.takeError();
        if (!failed.empty())
            std::printf("[equipo] fallo durante la grabacion: %s\n", failed.c_str());
    }
    const record::Recording r = recorder.stop();
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    std::printf("[equipo] duracion informada %.3f s (reloj de pared %.3f s), marcadores %zu\n", r.seconds, wall, r.markers.size());
    for (const auto& w : r.warnings)
        std::printf("[equipo] aviso: %s\n", w.c_str());
    static const char* names[] = {"pantalla", "camara", "microfono", "sistema"};
    for (const record::RecordedFile& f : r.files) {
        const auto info = media::probe(f.path);
        REQUIRE(info);
        const double duration = double(info->duration) / kUsPerSecond;
        if (f.track == record::Track::Screen || f.track == record::Track::Camera) {
            int w = 0, h = 0;
            const int frames = videoFrames(f.path, &w, &h);
            std::printf("[equipo] %s: %dx%d, %d fotogramas (%.1f fps), dura %.3f s\n", names[int(f.track)], w, h, frames,
                        duration > 0 ? frames / duration : 0.0, duration);
        } else {
            std::printf("[equipo] %s: %d canales, %d Hz, dura %.3f s, pico del nivel %.3f\n", names[int(f.track)],
                        info->audio ? info->audio->channels : 0, info->audio ? info->audio->sampleRate : 0, duration, peak[int(f.track)]);
        }
        // Todos duran lo mismo que la grabación (a menos de dos fotogramas).
        CHECK(duration == Approx(r.seconds).margin(0.07));
    }
    CHECK(r.seconds == Approx(wanted).margin(0.5));
}
