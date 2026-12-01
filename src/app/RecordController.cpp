#include "RecordController.h"

#include "ProjectController.h"
#include "core/Edits.h"
#include "engine/MediaImport.h"
#include "playback/AudioRecorder.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace movix;
using namespace movix::core;

namespace {

// Identificadores de los atajos globales.
constexpr int kStopKey = 0x4D01, kMarkerKey = 0x4D02, kAnnotateKey = 0x4D03, kClearKey = 0x4D04, kPromptKey = 0x4D05;

QStringList audioNames(const std::vector<playback::AudioRecorder::Device>& devices)
{
    QStringList names;
    for (const auto& d : devices) {
        const QString name = QString::fromStdString(d.name);
        d.isDefault ? names.prepend(name) : names.append(name);
    }
    return names;
}

} // namespace

RecordController::RecordController(ProjectController* project) : QObject(project), m_project(project)
{
    m_timer.setInterval(80);
    connect(&m_timer, &QTimer::timeout, this, &RecordController::poll);
}

RecordController::~RecordController()
{
    ++m_generation;
    joinStarter();
    setHotkeys(false);
    setAnnotationHotkeys(false);
    setTeleprompterHotkey(false);
    if (m_recorder && m_recorder->isRecording())
        m_recorder->stop(); // los archivos se conservan
}

double RecordController::seconds() const
{
    return m_state == QLatin1String("recording") ? m_recorder->seconds() : 0.0;
}

double RecordController::microphoneLevel() const
{
    return m_state == QLatin1String("recording") ? m_recorder->level(record::Track::Microphone) : 0.0;
}

double RecordController::systemLevel() const
{
    return m_state == QLatin1String("recording") ? m_recorder->level(record::Track::System) : 0.0;
}

QVariantMap RecordController::sources() const
{
    QVariantList monitors, windows, cameras;
    int index = 0;
    for (const record::Monitor& m : record::monitors()) {
        const QString name = tr("Pantalla %1 (%2 × %3)").arg(index + 1).arg(m.width).arg(m.height)
                             + (m.primary ? tr(", principal") : QString());
        monitors.append(QVariantMap{{"index", index++}, {"name", name}, {"x", m.x}, {"y", m.y}, {"width", m.width},
                                    {"height", m.height}, {"primary", m.primary}});
    }
    for (const record::Window& w : record::windows())
        windows.append(QVariantMap{{"id", QString::number(qulonglong(w.handle))}, {"title", QString::fromStdString(w.title)}});
    for (const record::Camera& c : record::cameras())
        cameras.append(QVariantMap{{"id", QString::fromStdString(c.id)}, {"name", QString::fromStdString(c.name)}});
    return {{"monitors", monitors},
            {"windows", windows},
            {"cameras", cameras},
            {"microphones", audioNames(playback::AudioRecorder::captureDevices(m_test))},
            {"outputs", audioNames(playback::AudioRecorder::playbackDevices(m_test))}};
}

QString RecordController::recordingsFolder() const
{
    // Junto al proyecto guardado; si no, en la carpeta de videos (quedan a la vista).
    // MOVIX_RECORDINGS_DIR la cambia (pruebas).
    QString dir = qEnvironmentVariable("MOVIX_RECORDINGS_DIR");
    if (dir.isEmpty() && m_project->fileUrl().isLocalFile()) {
        const QFileInfo file(m_project->fileUrl().toLocalFile());
        dir = file.absolutePath() + QLatin1Char('/') + file.completeBaseName() + tr(" - Grabaciones");
    }
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + QStringLiteral("/Nova MovixStudio");
    return dir;
}

void RecordController::setState(const QString& state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
    emit tick();
}

bool RecordController::start(const QVariantMap& o)
{
    if (m_state != QLatin1String("idle"))
        return false;
    record::Settings s;
    s.fps = o.value("fps", 30).toInt();
    s.nullAudio = m_test;
    if (o.value("screen").toBool()) {
        record::ScreenOptions screen;
        screen.window = std::uintptr_t(o.value("window").toString().toULongLong());
        screen.monitor = o.value("monitor", 0).toInt();
        const QVariantList region = o.value("region").toList();
        if (region.size() == 4 && screen.window == 0) {
            screen.x = std::clamp(region[0].toDouble(), 0.0, 0.99);
            screen.y = std::clamp(region[1].toDouble(), 0.0, 0.99);
            screen.width = std::clamp(region[2].toDouble(), 0.01, 1.0 - screen.x);
            screen.height = std::clamp(region[3].toDouble(), 0.01, 1.0 - screen.y);
        }
        screen.cursor = o.value("cursor", true).toBool();
        s.screen = screen;
    }
    if (const QString id = o.value("camera").toString(); !id.isEmpty()) {
        record::CameraOptions camera;
        camera.device = id.toStdString();
        if (m_test)
            camera.format = "lavfi";
        camera.width = 1280; // si la cámara no lo ofrece, usa el suyo
        camera.height = 720;
        s.camera = camera;
    }
    if (o.value("microphone").toBool())
        s.microphone = o.value("microphoneName").toString().toStdString();
    if (o.value("system").toBool())
        s.system = o.value("systemName").toString().toStdString();
    if (!s.screen && !s.camera && !s.microphone && !s.system) {
        emit m_project->errorOccurred(tr("Elige al menos una fuente que grabar."));
        return false;
    }
    m_settings = s;
    m_markers = 0;
    m_countdown = std::clamp(o.value("countdown", 0).toInt(), 0, 30);
    m_project->player()->pause();
    if (m_countdown > 0) {
        m_countdownEnd = QDateTime::currentMSecsSinceEpoch() + 1000ll * m_countdown;
        setState(QStringLiteral("countdown"));
        m_timer.start();
    } else {
        begin();
    }
    return true;
}

void RecordController::begin()
{
    setState(QStringLiteral("preparing"));
    m_timer.start();
    const QString folder = recordingsFolder();
    const QString base = tr("Grabación %1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH-mm-ss")));
    // Un nombre que no pise una grabación anterior.
    QString name = base;
    for (int n = 2; !QDir(folder).entryList({name + QStringLiteral(" - *")}, QDir::Files).isEmpty(); ++n)
        name = QStringLiteral("%1 (%2)").arg(base).arg(n);
    m_settings.folder = folder.toStdString();
    m_settings.name = name.toStdString();
    joinStarter();
    m_recorder = std::make_unique<record::Recorder>();
    const int generation = ++m_generation;
    // Abrir las fuentes puede tardar (una cámara, un par de segundos): fuera del hilo de la interfaz.
    m_starter = std::thread([this, recorder = m_recorder.get(), settings = m_settings, generation] {
        std::string error;
        const bool ok = recorder->start(settings, &error);
        QMetaObject::invokeMethod(
            this,
            [this, ok, generation, why = QString::fromStdString(error)] {
                if (generation == m_generation)
                    started(ok, why);
            },
            Qt::QueuedConnection);
    });
}

void RecordController::joinStarter()
{
    if (m_starter.joinable())
        m_starter.join();
}

void RecordController::started(bool ok, const QString& error)
{
    joinStarter();
    if (!ok) {
        m_timer.stop();
        setState(QStringLiteral("idle"));
        emit m_project->errorOccurred(tr("No se pudo empezar a grabar. %1").arg(error));
        emit finished(false);
        return;
    }
    setHotkeys(true);
    setState(QStringLiteral("recording"));
}

void RecordController::poll()
{
    if (m_state == QLatin1String("countdown")) {
        const qint64 left = m_countdownEnd - QDateTime::currentMSecsSinceEpoch();
        m_countdown = int(std::max<qint64>(0, (left + 999) / 1000));
        emit tick();
        if (left <= 0)
            begin();
        return;
    }
    if (m_state != QLatin1String("recording"))
        return;
    emit tick();
    // Si algo deja de funcionar (disco lleno, ventana cerrada...), se detiene y se conserva lo grabado.
    if (const std::string error = m_recorder->takeError(); !error.empty()) {
        emit m_project->errorOccurred(tr("La grabación se detuvo: %1").arg(QString::fromStdString(error)));
        stop();
    }
}

void RecordController::addMarker()
{
    if (m_state != QLatin1String("recording"))
        return;
    m_recorder->addMarker();
    ++m_markers;
    emit tick();
}

void RecordController::stop()
{
    if (m_state != QLatin1String("recording")) {
        cancel();
        return;
    }
    m_timer.stop();
    setHotkeys(false);
    const record::Recording recording = m_recorder->stop();
    setState(QStringLiteral("idle"));
    place(recording);
}

void RecordController::cancel()
{
    if (m_state == QLatin1String("idle"))
        return;
    ++m_generation; // un arranque en curso ya no cuenta
    joinStarter();
    m_timer.stop();
    setHotkeys(false);
    if (m_recorder && m_recorder->isRecording())
        m_recorder->cancel();
    m_countdown = 0;
    setState(QStringLiteral("idle"));
    emit finished(false);
}

void RecordController::interrupt()
{
    if (m_state != QLatin1String("recording")) {
        cancel();
        return;
    }
    m_timer.stop();
    setHotkeys(false);
    m_recorder->stop();
    setState(QStringLiteral("idle"));
    emit m_project->notice(tr("La grabación se detuvo. Los archivos quedaron en «%1».")
                               .arg(QDir::toNativeSeparators(QString::fromStdString(m_settings.folder))));
    emit finished(false);
}

void RecordController::place(const record::Recording& recording)
{
    std::vector<std::pair<record::Track, MediaItem>> items;
    for (const record::RecordedFile& f : recording.files) {
        const QString path = QDir::toNativeSeparators(QString::fromStdString(f.path));
        if (auto item = engine::probeMediaItem(path.toStdString()); item && item->duration >= kUsPerSecond / 5)
            items.emplace_back(f.track, std::move(*item));
    }
    const QString folder = QDir::toNativeSeparators(QString::fromStdString(m_settings.folder));
    if (items.empty()) {
        emit m_project->notice(tr("La grabación era demasiado corta o quedó vacía. Revisa «%1».").arg(folder));
        emit finished(false);
        return;
    }
    const std::string markerName = tr("Grabación").toStdString();
    const std::string microphone = tr("Micrófono").toStdString(), system = tr("Audio del sistema").toStdString();
    const bool placed = m_project->applyEdit(tr("Grabar"), [&](Project& p) {
        // En un proyecto vacío, la resolución y la velocidad son las de la grabación.
        for (const auto& [track, item] : items)
            if (item.hasVideo) {
                edit::matchSettingsToMedia(p, item);
                break;
            }
        const FramePos start = p.duration(); // al final: todas las pistas están libres
        const bool screen = std::any_of(items.begin(), items.end(),
                                        [](const auto& i) { return i.first == record::Track::Screen; });
        size_t video = 0;
        bool any = false;
        auto audioTrack = [&](const std::string& name) {
            for (const Track& t : p.audioTracks)
                if (t.name == name && !t.locked)
                    return t.id;
            for (size_t i = 0; i < p.audioTracks.size(); ++i) { // una sin usar, con su nombre de origen
                Track& t = p.audioTracks[i];
                if (t.clips.empty() && !t.locked && t.name == "A" + std::to_string(i + 1)) {
                    t.name = name;
                    return t.id;
                }
            }
            const Id id = edit::addTrack(p, TrackKind::Audio);
            p.findTrack(id)->name = name;
            return id;
        };
        for (const auto& [track, item] : items) {
            const Id media = edit::addMedia(p, item);
            Id target = kNoId;
            if (item.hasVideo) {
                while (video < p.videoTracks.size() && p.videoTracks[video].locked)
                    ++video;
                if (video >= p.videoTracks.size())
                    edit::addTrack(p, TrackKind::Video);
                target = p.videoTracks[std::min(video, p.videoTracks.size() - 1)].id;
                ++video;
            } else {
                target = audioTrack(track == record::Track::Microphone ? microphone : system);
            }
            const Id clip = edit::placeClip(p, target, media, start);
            any = any || clip != kNoId;
            // La cámara sobre la pantalla va en un recuadro abajo a la derecha.
            if (Clip* c = p.findClip(clip); c && screen && track == record::Track::Camera && item.width > 0 && item.height > 0) {
                const double W = p.settings.width, H = p.settings.height, aspect = double(item.width) / item.height;
                const double scale = 0.28, margin = 0.03 * H;
                const double width = std::min(W, H * aspect) * scale, height = width / aspect;
                c->transform.scale = Animated(scale);
                c->transform.x = Animated((W / 2 - width / 2 - margin) / W);
                c->transform.y = Animated((H / 2 - height / 2 - margin) / H);
            }
        }
        std::vector<FramePos> markers;
        for (double t : recording.markers)
            markers.push_back(start + p.settings.timeToFrame(fromSeconds(t)));
        edit::addMarkers(p, markers, markerName, 0xFFFFC266);
        return any;
    });
    if (placed)
        emit m_project->notice(tr("Grabación guardada en «%1» y colocada al final de la línea de tiempo.").arg(folder));
    emit finished(placed);
}

void RecordController::excludeFromCapture(QWindow* window)
{
#ifdef _WIN32
    if (window)
        SetWindowDisplayAffinity(reinterpret_cast<HWND>(window->winId()), 0x00000011 /* WDA_EXCLUDEFROMCAPTURE */);
#else
    Q_UNUSED(window)
#endif
}

bool RecordController::setHotkey(int id, unsigned key, bool on)
{
#ifdef _WIN32
    if (m_test || !QCoreApplication::instance())
        return false;
    if (on && !m_registered.contains(id)) {
        if (!RegisterHotKey(nullptr, id, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, key))
            return false; // otra aplicación lo tiene
        if (m_registered.isEmpty())
            QCoreApplication::instance()->installNativeEventFilter(this);
        m_registered.insert(id);
    } else if (!on && m_registered.remove(id)) {
        UnregisterHotKey(nullptr, id);
        if (m_registered.isEmpty())
            QCoreApplication::instance()->removeNativeEventFilter(this);
    }
    return true;
#else
    Q_UNUSED(id)
    Q_UNUSED(key)
    Q_UNUSED(on)
    return false;
#endif
}

void RecordController::setHotkeys(bool on)
{
#ifdef _WIN32
    const bool stop = setHotkey(kStopKey, VK_F9, on);
    const bool marker = setHotkey(kMarkerKey, VK_F10, on);
    m_hotkeys = on && stop && marker;
#else
    Q_UNUSED(on)
#endif
}

bool RecordController::setAnnotationHotkeys(bool on)
{
#ifdef _WIN32
    const bool toggle = setHotkey(kAnnotateKey, VK_F7, on);
    const bool clear = setHotkey(kClearKey, VK_F6, on);
    return toggle && clear;
#else
    Q_UNUSED(on)
    return false;
#endif
}

bool RecordController::setTeleprompterHotkey(bool on)
{
#ifdef _WIN32
    return setHotkey(kPromptKey, VK_F8, on);
#else
    Q_UNUSED(on)
    return false;
#endif
}

QString RecordController::readTextFile(const QUrl& url) const
{
    QFile file(url.toLocalFile());
    if (!file.open(QIODevice::ReadOnly) || file.size() > 200 * 1024) {
        emit m_project->errorOccurred(tr("No se pudo abrir el guion (texto de hasta 200 KB)."));
        return {};
    }
    QByteArray data = file.readAll();
    if (data.startsWith("\xEF\xBB\xBF"))
        data.remove(0, 3);
    QString text = QString::fromUtf8(data);
    // Un archivo que no es UTF-8 (el Bloc de notas antiguo): la página de códigos del sistema.
    if (text.contains(QChar::ReplacementCharacter))
        text = QString::fromLocal8Bit(data);
    return text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
}

bool RecordController::nativeEventFilter(const QByteArray&, void* message, qintptr*)
{
#ifdef _WIN32
    const MSG* m = static_cast<const MSG*>(message);
    if (m->message == WM_HOTKEY && m->wParam >= kStopKey && m->wParam <= kPromptKey) {
        // Fuera del filtro: detener cambia la interfaz.
        const int id = int(m->wParam);
        QMetaObject::invokeMethod(
            this,
            [this, id] {
                switch (id) {
                case kStopKey: stop(); break;
                case kMarkerKey: addMarker(); break;
                case kAnnotateKey: emit annotationRequested(QStringLiteral("toggle")); break;
                case kClearKey: emit annotationRequested(QStringLiteral("clear")); break;
                case kPromptKey: emit teleprompterRequested(); break;
                }
            },
            Qt::QueuedConnection);
        return true;
    }
#else
    Q_UNUSED(message)
#endif
    return false;
}
