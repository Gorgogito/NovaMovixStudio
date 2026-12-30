#include "ExportController.h"

#include "media/Encoder.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

namespace {

using movix::exporting::ExportFormat;

struct CodecDescription {
    const char* name;
    const char* label;     // nombre técnico, igual en todos los idiomas
    const char* extension;
    const char* audioCodec;
    int crfHigh;           // valor de calidad "alta"; media = +5, baja = +10
};

// Salidas que no son un video: GIF, secuencias de imágenes y solo audio.
struct OtherFormat {
    const char* name;
    const char* label;
    const char* extension;
    ExportFormat format;
    const char* audioCodec; // solo en las de audio
    bool bitRate;           // se puede elegir la tasa de bits del audio
};

constexpr OtherFormat kOtherFormats[] = {
    {"gif", QT_TRANSLATE_NOOP("ExportController", "GIF animado"), "gif", ExportFormat::Gif, "", false},
    {"png-seq", QT_TRANSLATE_NOOP("ExportController", "Secuencia de imágenes PNG"), "png", ExportFormat::Images, "", false},
    {"jpg-seq", QT_TRANSLATE_NOOP("ExportController", "Secuencia de imágenes JPEG"), "jpg", ExportFormat::Images, "", false},
    {"mp3", QT_TRANSLATE_NOOP("ExportController", "Solo audio · MP3"), "mp3", ExportFormat::Audio, "libmp3lame", true},
    {"m4a", QT_TRANSLATE_NOOP("ExportController", "Solo audio · AAC (M4A)"), "m4a", ExportFormat::Audio, "aac", true},
    {"wav", QT_TRANSLATE_NOOP("ExportController", "Solo audio · WAV (sin compresión)"), "wav", ExportFormat::Audio, "pcm_s16le", false},
    {"flac", QT_TRANSLATE_NOOP("ExportController", "Solo audio · FLAC (sin pérdida)"), "flac", ExportFormat::Audio, "flac", false},
};

const char* kindName(ExportFormat format)
{
    switch (format) {
    case ExportFormat::Gif: return "gif";
    case ExportFormat::Images: return "images";
    case ExportFormat::Audio: return "audio";
    case ExportFormat::Video: break;
    }
    return "video";
}

const OtherFormat* otherFormat(const QString& name)
{
    for (const auto& f : kOtherFormats)
        if (name == QLatin1String(f.name))
            return &f;
    return nullptr;
}

constexpr CodecDescription kCodecs[] = {
    {"libx264", "H.264", "mp4", "aac", 18},
    {"h264_nvenc", "H.264 · NVIDIA NVENC", "mp4", "aac", 19},
    {"h264_amf", "H.264 · AMD AMF", "mp4", "aac", 20},
    {"h264_qsv", "H.264 · Intel Quick Sync", "mp4", "aac", 20},
    {"libx265", "HEVC (H.265)", "mp4", "aac", 20},
    {"hevc_nvenc", "HEVC · NVIDIA NVENC", "mp4", "aac", 21},
    {"hevc_amf", "HEVC · AMD AMF", "mp4", "aac", 22},
    {"hevc_qsv", "HEVC · Intel Quick Sync", "mp4", "aac", 22},
    {"libsvtav1", "AV1 (SVT-AV1)", "mp4", "aac", 28},
    {"av1_nvenc", "AV1 · NVIDIA NVENC", "mp4", "aac", 28},
    {"av1_amf", "AV1 · AMD AMF", "mp4", "aac", 28},
    {"av1_qsv", "AV1 · Intel Quick Sync", "mp4", "aac", 28},
    {"libvpx-vp9", "VP9 (WebM)", "webm", "libopus", 28},
    {"prores_ks", "Apple ProRes 422 HQ", "mov", "pcm_s16le", 0},
};

const CodecDescription* describe(const QString& name)
{
    for (const auto& c : kCodecs)
        if (name == QLatin1String(c.name))
            return &c;
    return nullptr;
}

} // namespace

ExportController::ExportController(SnapshotSource source, QObject* parent) : QObject(parent), m_source(std::move(source)) {}

ExportController::~ExportController()
{
    m_cancel = true;
    if (m_thread.joinable())
        m_thread.join();
}

QVariantList ExportController::videoCodecs() const
{
    QVariantList list;
    const auto& available = movix::media::Encoder::availableVideoEncoders();
    for (const auto& c : kCodecs) {
        const auto it = std::find_if(available.begin(), available.end(), [&](const auto& e) { return e.name == c.name; });
        if (it == available.end())
            continue;
        list.append(QVariantMap{
            {"name", QString::fromLatin1(c.name)},
            {"label", it->hardware ? QString::fromUtf8(c.label) + QStringLiteral(" (GPU)") : QString::fromUtf8(c.label)},
            {"hardware", it->hardware},
            {"extension", QString::fromLatin1(c.extension)},
            {"audioCodec", QString::fromLatin1(c.audioCodec)},
            {"kind", QStringLiteral("video")},
            {"audioBitRate", QLatin1String(c.audioCodec) != QLatin1String("pcm_s16le")},
        });
    }
    for (const auto& f : kOtherFormats) {
        list.append(QVariantMap{
            {"name", QString::fromLatin1(f.name)},
            {"label", tr(f.label)},
            {"hardware", false},
            {"extension", QString::fromLatin1(f.extension)},
            {"audioCodec", QString::fromLatin1(f.audioCodec)},
            {"kind", QString::fromLatin1(kindName(f.format))},
            {"audioBitRate", f.bitRate},
        });
    }
    return list;
}

QUrl ExportController::suggestedFile(const QString& projectName, const QString& extension) const
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (dir.isEmpty())
        dir = QDir::homePath();
    QString base = projectName.isEmpty() ? QStringLiteral("Nova MovixStudio") : projectName;
    QString path = QDir(dir).filePath(base + QLatin1Char('.') + extension);
    // En una secuencia de imágenes lo que existe es su primer fotograma, dentro de su carpeta.
    const bool image = extension == QLatin1String("png") || extension == QLatin1String("jpg");
    auto taken = [&](const QString& p) { return queued(p) || QFileInfo::exists(image ? movix::exporting::imageSequenceFile(p, 1) : p); };
    for (int n = 2; taken(path); ++n)
        path = QDir(dir).filePath(QStringLiteral("%1 (%2).%3").arg(base).arg(n).arg(extension));
    return QUrl::fromLocalFile(path);
}

movix::exporting::ExportSettings ExportController::settingsFrom(const QVariantMap& s) const
{
    movix::exporting::ExportSettings settings;
    settings.path = s.value("path").toUrl().toLocalFile();
    settings.width = s.value("width").toInt() & ~1;
    settings.height = s.value("height").toInt() & ~1;
    settings.frameRate = {s.value("fpsNum").toLongLong(), std::max<qint64>(1, s.value("fpsDen").toLongLong())};
    settings.videoCodec = s.value("codec").toString().toStdString();
    const auto* codec = describe(s.value("codec").toString());
    const QString quality = s.value("quality").toString();
    const int base = codec ? codec->crfHigh : 20;
    settings.quality = quality == QLatin1String("baja") ? base + 10 : quality == QLatin1String("media") ? base + 5 : base;
    settings.videoBitRate = s.value("bitRateKbps").toLongLong() * 1000;
    settings.includeAudio = s.value("includeAudio", true).toBool();
    settings.audioCodec = codec ? codec->audioCodec : "aac";
    settings.audioBitRate = s.value("audioKbps", 192).toLongLong() * 1000;
    settings.tenBit = s.value("tenBit", false).toBool();
    settings.rangeStart = s.value("rangeStart", 0).toLongLong();
    settings.rangeEnd = s.value("rangeEnd", -1).toLongLong();
    if (const OtherFormat* other = otherFormat(s.value("codec").toString())) {
        settings.format = other->format;
        settings.audioCodec = other->audioCodec;
        settings.videoCodec.clear();
        settings.imageQuality = quality == QLatin1String("baja") ? 70 : quality == QLatin1String("media") ? 85 : 95;
    }
    return settings;
}

void ExportController::start(const QVariantMap& s)
{
    if (m_running)
        return;
    auto project = m_source();
    if (!project)
        return;
    launch(Job{std::move(project), settingsFrom(s), State::Running, {}});
}

// --- Cola ---

QVariantList ExportController::queue() const
{
    static const char* const kStates[] = {"pending", "running", "done", "failed"};
    QVariantList list;
    for (const Job& job : m_jobs) {
        list.append(QVariantMap{
            {"file", QUrl::fromLocalFile(job.settings.path)},
            {"name", QFileInfo(job.settings.path).fileName()},
            {"kind", QString::fromLatin1(kindName(job.settings.format))},
            {"state", QString::fromLatin1(kStates[int(job.state)])},
            {"message", job.message},
        });
    }
    return list;
}

int ExportController::pending() const
{
    return int(std::count_if(m_jobs.begin(), m_jobs.end(), [](const Job& j) { return j.state == State::Pending; }));
}

bool ExportController::queued(const QString& path) const
{
    return std::any_of(m_jobs.begin(), m_jobs.end(), [&](const Job& j) {
        return (j.state == State::Pending || j.state == State::Running) && j.settings.path.compare(path, Qt::CaseInsensitive) == 0;
    });
}

bool ExportController::enqueue(const QVariantMap& s)
{
    auto project = m_source();
    Job job{std::move(project), settingsFrom(s), State::Pending, {}};
    if (!job.project || job.settings.path.isEmpty() || queued(job.settings.path))
        return false;
    m_jobs.push_back(std::move(job));
    emit queueChanged();
    return true;
}

void ExportController::startQueue()
{
    if (m_running)
        return;
    m_done = m_failed = 0;
    launchNext();
}

bool ExportController::launchNext()
{
    const auto next = std::find_if(m_jobs.begin(), m_jobs.end(), [](const Job& j) { return j.state == State::Pending; });
    if (next == m_jobs.end())
        return false;
    m_current = int(next - m_jobs.begin());
    next->state = State::Running;
    next->message.clear();
    emit queueChanged();
    launch(*next);
    return true;
}

void ExportController::removeJob(int index)
{
    if (index < 0 || index >= int(m_jobs.size()) || index == m_current)
        return;
    m_jobs.erase(m_jobs.begin() + index);
    if (index < m_current)
        --m_current;
    emit queueChanged();
}

void ExportController::clearFinishedJobs()
{
    for (int i = int(m_jobs.size()) - 1; i >= 0; --i)
        if (m_jobs[size_t(i)].state == State::Done || m_jobs[size_t(i)].state == State::Failed)
            removeJob(i);
}

// --- Ejecución ---

void ExportController::launch(const Job& job)
{
    if (m_thread.joinable())
        m_thread.join();
    m_cancel = false;
    m_running = true;
    m_progress = m_speed = m_remaining = 0;
    m_bottleneck.clear();
    emit runningChanged();
    emit progressChanged();

    m_thread = std::thread([this, project = job.project, settings = job.settings] {
        movix::exporting::Exporter exporter;
        QString error;
        const bool ok = exporter.run(*project, settings, m_cancel, [this](const movix::exporting::ExportProgress& p) {
            const double progress = p.framesTotal ? double(p.framesDone) / double(p.framesTotal) : 0.0;
            const double remaining = p.fps > 0 ? double(p.framesTotal - p.framesDone) / p.fps : 0.0;
            // Etapa más lenta: indica qué limita la velocidad (decodificar, componer o codificar).
            QString bottleneck = tr("codificación");
            double slowest = p.encodeMs;
            if (p.decodeMs > slowest) {
                bottleneck = tr("decodificación");
                slowest = p.decodeMs;
            }
            if (p.renderMs > slowest)
                bottleneck = tr("composición");
            QMetaObject::invokeMethod(this, [this, progress, fps = p.fps, remaining, bottleneck] {
                m_progress = progress;
                m_speed = fps;
                m_remaining = remaining;
                m_bottleneck = bottleneck;
                emit progressChanged();
            }, Qt::QueuedConnection);
        }, &error);
        const bool cancelled = exporter.wasCancelled();
        const QUrl file = QUrl::fromLocalFile(settings.format == movix::exporting::ExportFormat::Images
                                                  ? movix::exporting::imageSequenceFile(settings.path, 1)
                                                  : settings.path);
        QMetaObject::invokeMethod(this, [this, ok, cancelled, error, file] { jobEnded(ok, cancelled, error, file); },
                                  Qt::QueuedConnection);
    });
}

void ExportController::jobEnded(bool ok, bool cancelled, const QString& error, const QUrl& file)
{
    if (m_current < 0) { // exportación suelta
        m_running = false;
        emit runningChanged();
        emit finished(ok, ok ? QString() : (cancelled ? tr("Exportación cancelada.") : error), file);
        return;
    }
    Job& job = m_jobs[size_t(m_current)];
    job.state = ok ? State::Done : cancelled ? State::Pending : State::Failed;
    job.message = ok || cancelled ? QString() : error;
    m_done += ok ? 1 : 0;
    m_failed += job.state == State::Failed ? 1 : 0;
    // Cancelar detiene la cola, aunque llegue cuando el trabajo ya había terminado.
    const bool stop = cancelled || m_cancel.load();
    if (!stop && launchNext())
        return;
    m_current = -1;
    m_running = false;
    emit queueChanged();
    emit runningChanged();
    emit queueFinished(m_done, m_failed, stop);
}

void ExportController::cancel()
{
    m_cancel = true;
}

void ExportController::revealInExplorer(const QUrl& file) const
{
#ifdef Q_OS_WIN
    QProcess::startDetached(QStringLiteral("explorer.exe"), {QStringLiteral("/select,"), QDir::toNativeSeparators(file.toLocalFile())});
#else
    Q_UNUSED(file);
#endif
}
