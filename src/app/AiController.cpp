#include "AiController.h"

#include "ai/GpuMemory.h"
#include "ai/Tracking.h"
#include "ai/WorkerProtocol.h"
#include "core/Edits.h"
#include "core/Subtitles.h"
#include "core/ProjectFile.h"
#include "core/Timeline.h"
#include "engine/MediaImport.h"
#include "export/Cover.h"
#include "export/Exporter.h"
#include "media/AudioFilter.h"

#include <QBuffer>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QLocale>
#include <QRegularExpression>
#include <QDateTime>
#include <QSaveFile>
#include <QSettings>
#include <QThreadPool>
#include <QStandardPaths>

#include <cstring>
#include <map>
#include <numbers>
#include <set>
#include <utility>

using namespace movix;
using namespace movix::core;

namespace {

constexpr const char* kOwnVoice = "propia:"; // delante del nombre, en el id de las voces propias

// Perfiles de las voces propias (.voz).
QString voicesFolder()
{
    QString dir = qEnvironmentVariable("MOVIX_VOICES_DIR");
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/MovixStudio/voces");
    QDir().mkpath(dir);
    return QDir::cleanPath(dir);
}

// Dónde está la capa de un clip con medio en el fotograma `rel` de él, en píxeles del lienzo.
struct LayerSpot {
    double cx = 0, cy = 0, hw = 1, hh = 1, rotation = 0; // rotación en radianes
    bool flipX = false, flipY = false;

    // Punto del medio (fracciones, y hacia abajo) → píxeles del lienzo.
    std::pair<double, double> toCanvas(double u, double v) const
    {
        const double lx = (flipX ? 0.5 - u : u - 0.5) * 2 * hw, ly = (flipY ? 0.5 - v : v - 0.5) * 2 * hh;
        return {cx + lx * std::cos(rotation) - ly * std::sin(rotation), cy + lx * std::sin(rotation) + ly * std::cos(rotation)};
    }
    // Píxel del lienzo → punto del medio.
    std::pair<double, double> toMedia(double x, double y) const
    {
        const double dx = x - cx, dy = y - cy;
        const double lx = dx * std::cos(rotation) + dy * std::sin(rotation), ly = -dx * std::sin(rotation) + dy * std::cos(rotation);
        const double u = lx / (2 * hw), v = ly / (2 * hh);
        return {flipX ? 0.5 - u : 0.5 + u, flipY ? 0.5 - v : 0.5 + v};
    }
};

LayerSpot layerSpot(const Project& p, const Clip& c, FramePos rel)
{
    const ProjectSettings& s = p.settings;
    const MediaItem* m = p.findMedia(c.mediaId);
    const double aspect = m && m->height ? double(m->width) / m->height : double(s.width) / s.height;
    const double canvasAspect = double(s.width) / s.height;
    const double fitW = std::min(1.0, aspect / canvasAspect), fitH = std::min(1.0, canvasAspect / aspect);
    const LayerTransform lt = layerTransformAt(c, rel, sourceTimeAt(s, c, c.start + rel), aspect);
    const LayerPlacement at = placeLayer(lt, s.width, s.height, fitW * s.width, fitH * s.height);
    return {at.centerX, at.centerY, at.halfWidth, at.halfHeight, at.rotation * std::numbers::pi / 180.0, lt.flipX, lt.flipY};
}

} // namespace

// El audio (reproducción y exportación) usa el modelo de RNNoise si está instalado.
static void publishDenoiseModel()
{
    const ai::ModelInfo* m = ai::findModel(ai::defaultDenoiseModel());
    media::setDenoiseModel(m && ai::isModelInstalled(*m) ? QDir::toNativeSeparators(ai::modelPath(*m)).toStdString() : std::string());
}

AiController::AiController(QObject* parent)
    : QObject(parent)
{
    connect(&m_downloader, &ai::ModelDownloader::progress, this, [this](const QString& id, qint64 received, qint64 total) {
        const ai::ModelInfo* m = ai::findModel(id);
        const double p = total > 0 ? double(received) / double(total) : -1.0;
        setState(m_task, tr("Descargando %1… %2 de %3 MB").arg(m ? m->name : id).arg(received / 1e6, 0, 'f', 0).arg(total / 1e6, 0, 'f', 0),
                 p);
    });
    connect(&m_downloader, &ai::ModelDownloader::finished, this, &AiController::onDownloadFinished);
    connect(this, &AiController::modelsChanged, this, &publishDenoiseModel);
    publishDenoiseModel();
    connect(&m_images, &ai::ImageServer::ready, this, [this](const QStringList& models, const QString& current) {
        m_imageState = QStringLiteral("ready");
        m_imageModels = models;
        m_imageCurrent = current;
        emit imageServerChanged();
    });
    connect(&m_images, &ai::ImageServer::unavailable, this, [this](const QString& reason) {
        m_imageState = QStringLiteral("off");
        m_imageMessage = reason;
        emit imageServerChanged();
    });
    connect(&m_images, &ai::ImageServer::progress, this, [this](double value, bool queued, double secondsLeft) {
        if (m_task != Task::Images)
            return;
        QString status = queued ? tr("Stable Diffusion está ocupado; esperando turno…") : tr("Creando imágenes…");
        if (!queued && value > 0.05 && secondsLeft >= 1) // al principio la estimación no vale
            status += QLatin1Char(' ')
                + (secondsLeft < 90 ? tr("quedan unos %1 s").arg(int(std::ceil(secondsLeft / 5) * 5)) : tr("quedan unos %1 min").arg(int(std::ceil(secondsLeft / 60))));
        setState(m_task, status, queued ? -1.0 : value);
    });
    connect(&m_images, &ai::ImageServer::failed, this, [this](const QString& message) {
        if (m_task == Task::Images)
            failTask(message);
    });
    connect(&m_images, &ai::ImageServer::finished, this, &AiController::onImages);
    for (ai::ToolEngine* engine : {static_cast<ai::ToolEngine*>(&m_music), static_cast<ai::ToolEngine*>(&m_sound)}) {
        const auto mine = [this, engine] { return m_task == (engine == &m_music ? Task::Music : Task::Sound); };
        connect(engine, &ai::ToolEngine::progress, this, [this, mine](double value) {
            if (mine())
                setState(m_task, m_status, value);
        });
        connect(engine, &ai::ToolEngine::failed, this, [this, mine](const QString& message) {
            if (mine())
                failTask(message);
        });
    }
    connect(&m_music, &ai::MusicEngine::finished, this, &AiController::onMusic);
    connect(&m_sound, &ai::SoundEngine::finished, this, &AiController::onSounds);
    connect(&m_worker, &ai::AiWorkerClient::finished, this, &AiController::onJobFinished);
    connect(&m_worker, &ai::AiWorkerClient::failed, this, &AiController::onJobFailed);
    connect(&m_worker, &ai::AiWorkerClient::progress, this, [this](int job, double value, const QString& stage) {
        if (job != m_currentJob)
            return;
        if (m_totalJobs <= 0) { // trabajos de una sola petición
            setState(m_task, m_status, value);
            return;
        }
        const int done = m_totalJobs - int(m_queue.size()) - 1;
        QString what;
        if (stage == QLatin1String("decode"))
            what = tr("Leyendo el audio de «%1»…");
        else if (m_task == Task::Silences)
            what = tr("Buscando la voz en «%1»…");
        else if (m_task == Task::Beats)
            what = tr("Buscando el ritmo de «%1»…");
        else if (m_task == Task::Scenes)
            what = tr("Buscando cambios de escena en «%1»…");
        else if (m_task == Task::Faces && stage == QLatin1String("skin"))
            what = tr("Separando la piel en «%1»…");
        else if (m_task == Task::Faces)
            what = tr("Buscando caras en «%1»…");
        else
            what = tr("Transcribiendo «%1»…");
        setState(m_task, what.arg(m_current.name) + (m_totalJobs > 1 ? QStringLiteral(" (%1/%2)").arg(done + 1).arg(m_totalJobs) : QString()),
                 (done + value) / m_totalJobs);
    });
}

bool AiController::denoiseAvailable() const
{
    const ai::ModelInfo* m = ai::findModel(ai::defaultDenoiseModel());
    return m && ai::isModelInstalled(*m);
}

AiController::~AiController()
{
    m_basePool.waitForDone();
    m_worker.shutdown();
}

void AiController::setProject(ProjectController* project)
{
    if (m_project == project)
        return;
    if (m_project)
        m_project->disconnect(this);
    m_project = project;
    if (m_project)
        connect(m_project, &ProjectController::timelineChanged, this, &AiController::rebuildWords);
    rebuildWords();
    emit projectChanged();
}

QVariantList AiController::models() const
{
    QVariantList list;
    for (const ai::ModelInfo& m : ai::modelCatalog()) {
        list.append(QVariantMap{
            {"id", m.id},
            {"name", m.name},
            {"description", m.description},
            {"task", m.task == ai::ModelTask::Transcription ? QStringLiteral("transcription")
                     : m.task == ai::ModelTask::Faces       ? QStringLiteral("faces")
                     : m.task == ai::ModelTask::Denoise     ? QStringLiteral("denoise")
                                                            : QStringLiteral("vad")},
            {"sizeMB", double(m.totalSize()) / 1e6},
            {"installed", ai::isModelInstalled(m)},
            {"downloading", m_downloader.busy() && m_downloader.currentModel() == m.id},
            {"license", m.license},
            {"downloadable", m.downloadable()},
        });
    }
    return list;
}

QString AiController::modelsFolder() const
{
    return QDir::toNativeSeparators(ai::modelsDirectory());
}

void AiController::openModelsFolder() const
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(ai::modelsDirectory()));
}

QVariantList AiController::languages() const
{
    const std::pair<const char*, QString> list[] = {
        {"auto", tr("Detectar automáticamente")}, {"es", tr("Español")}, {"en", tr("Inglés")},   {"pt", tr("Portugués")},
        {"fr", tr("Francés")},                    {"it", tr("Italiano")}, {"de", tr("Alemán")},   {"ca", tr("Catalán")},
        {"gl", tr("Gallego")},                    {"eu", tr("Euskera")},  {"ja", tr("Japonés")},  {"zh", tr("Chino")},
    };
    QVariantList out;
    for (const auto& [code, name] : list)
        out.append(QVariantMap{{"code", QLatin1String(code)}, {"name", name}});
    return out;
}

double AiController::pendingDownloadMB(const QString& modelId) const
{
    double mb = 0;
    for (const QString& id : {modelId, ai::defaultVadModel()})
        if (const ai::ModelInfo* m = ai::findModel(id); m && !ai::isModelInstalled(*m))
            mb += double(m->totalSize()) / 1e6;
    return mb;
}

// --- Estado de la tarea ---

void AiController::setState(Task task, const QString& status, double progress)
{
    m_task = task;
    m_status = status;
    m_progress = progress;
    emit stateChanged();
}

void AiController::finishTask()
{
    m_queue.clear();
    m_downloads.clear();
    m_speech.clear();
    m_canceling = false;
    m_localColor = 0;
    m_currentJob = -1;
    m_totalJobs = 0;
    setState(Task::None, {}, -1.0);
    emit modelsChanged();
}

void AiController::failTask(const QString& message)
{
    finishTask();
    emit errorOccurred(message);
}

void AiController::cancel()
{
    if (!busy())
        return;
    if (m_task == Task::Reserved) { // quien la reservó se detiene y la suelta
        emit reservationCanceled();
        return;
    }
    m_canceling = true;
    if (m_task == Task::Images) {
        m_images.cancel();
    } else if (m_music.busy()) {
        m_music.cancel();
    } else if (m_sound.busy()) {
        m_sound.cancel();
    } else if (m_downloader.busy()) {
        m_downloader.cancel(); // onDownloadFinished termina la tarea (ahora o al volver al bucle)
    } else if (m_currentJob >= 0) {
        m_worker.cancel(m_currentJob); // onJobFailed(canceled) termina la tarea
        return;
    }
    if (busy()) {
        finishTask();
        emit notice(tr("Operación cancelada."));
    }
}

bool AiController::reserve(const QString& status, qint64 gpuBytes)
{
    if (busy())
        return false;
    setState(Task::Reserved, status, -1.0);
    if (gpuBytes > 0)
        warnIfGpuBelow(gpuBytes);
    return true;
}

void AiController::showReserved(const QString& status, double progress)
{
    if (m_task == Task::Reserved)
        setState(Task::Reserved, status, progress);
}

void AiController::release()
{
    if (m_task == Task::Reserved)
        setState(Task::None, {}, -1.0);
}

// --- Modelos ---

void AiController::downloadModel(const QString& id)
{
    const ai::ModelInfo* m = ai::findModel(id);
    if (!m || busy())
        return;
    setState(Task::Download, tr("Descargando %1…").arg(m->name), 0.0);
    m_downloader.start(*m); // si falla, finished() ya informó
    emit modelsChanged();
}

void AiController::removeModel(const QString& id)
{
    const ai::ModelInfo* m = ai::findModel(id);
    if (!m || (m_downloader.busy() && m_downloader.currentModel() == id))
        return;
    bool removed = true;
    for (const ai::ModelFile& file : m->files) {
        const QString path = ai::modelFilePath(*m, file.name);
        removed = (!QFile::exists(path) || QFile::remove(path)) && removed;
    }
    if (!removed)
        emit errorOccurred(tr("No se pudo eliminar el modelo (¿está en uso?)."));
    emit modelsChanged();
}

void AiController::onDownloadFinished(const QString& modelId, bool ok, const QString& error)
{
    emit modelsChanged();
    if (m_task == Task::None)
        return; // tarea ya cancelada
    if (!ok && m_canceling) {
        finishTask();
        emit notice(tr("Operación cancelada."));
        return;
    }
    if (!ok) {
        failTask(tr("No se pudo descargar el modelo: %1").arg(error));
        return;
    }
    if (m_task == Task::Download) {
        const ai::ModelInfo* m = ai::findModel(modelId);
        finishTask();
        emit notice(tr("Modelo %1 instalado.").arg(m ? m->name : modelId));
    } else {
        continueTask();
    }
}

// --- Tareas sobre los medios de la línea de tiempo ---

std::vector<AiController::MediaJob> AiController::audibleMedia(bool onlyUntranscribed) const
{
    std::vector<MediaJob> jobs;
    if (!m_project)
        return jobs;
    const Project& p = m_project->project();
    std::set<Id> seen;
    for (const AudioSegment& seg : audioSegmentsIn(p, 0, p.durationTime())) {
        if (!seg.media || !seg.media->hasAudio || !seen.insert(seg.media->id).second)
            continue;
        if (onlyUntranscribed && seg.media->transcript)
            continue;
        jobs.push_back({seg.media->id, QString::fromStdString(seg.media->path), QString::fromStdString(seg.media->name)});
    }
    return jobs;
}

bool AiController::startTask(Task task, std::vector<MediaJob> media, QStringList models)
{
    if (task != Task::Separate && task != Task::Matte && task != Task::Upscale && task != Task::SlowMotion && task != Task::Erase && task != Task::Depth && task != Task::Track && task != Task::Plane && task != Task::Tags
        && task != Task::Reframe)
        m_current = {};
    m_queue.assign(media.begin(), media.end());
    m_totalJobs = int(m_queue.size());
    m_downloads.clear();
    for (const QString& id : models)
        if (const ai::ModelInfo* m = ai::findModel(id); m && !ai::isModelInstalled(*m))
            m_downloads.append(id);
    m_speech.clear();
    setState(task, tr("Preparando…"), -1.0);
    warnIfGpuBusy();
    continueTask();
    return true;
}

void AiController::warnIfGpuBusy()
{
    static const std::set<Task> heavy{Task::Transcribe, Task::Separate, Task::Matte, Task::Upscale, Task::SlowMotion,
                                      Task::Erase,      Task::Depth,    Task::Track, Task::Reframe};
    // La voz imitada ocupa unos 5,5 GB de la tarjeta.
    const bool clone = m_task == Task::Learn || m_request.value("engine") == QLatin1String("clone");
    const bool music = m_task == Task::Music; // hasta 3,8 GB con las pistas largas
    const bool sound = m_task == Task::Sound; // 5,4 GB
    if (!heavy.contains(m_task) && !clone && !music && !sound)
        return;
    warnIfGpuBelow(clone || sound ? 5'800'000'000 : music ? 4'200'000'000 : 1'500'000'000);
}

void AiController::warnIfGpuBelow(qint64 needed)
{
    const auto gpu = ai::gpuMemory();
    if (!gpu || qint64(gpu->available()) >= needed)
        return;
    emit notice(tr("A la tarjeta gráfica le quedan %1 GB libres de %2. Si otro programa la está usando (por ejemplo, Stable Diffusion), esta tarea puede tardar mucho más o fallar.")
                    .arg(QLocale().toString(double(gpu->available()) / (1 << 30), 'f', 1), QLocale().toString(double(gpu->total) / (1 << 30), 'f', 0)));
}

void AiController::continueTask()
{
    if (!busy() || !m_project)
        return;
    // 1. Modelos que falten.
    if (!m_downloads.isEmpty()) {
        const ai::ModelInfo* m = ai::findModel(m_downloads.takeFirst());
        setState(m_task, tr("Descargando %1…").arg(m->name), 0.0);
        m_downloader.start(*m);
        emit modelsChanged();
        return;
    }
    // 2. Medios por procesar, de uno en uno.
    if (!m_queue.empty()) {
        m_current = m_queue.front();
        m_queue.pop_front();
        const ai::ModelInfo* vad = ai::findModel(ai::defaultVadModel());
        QJsonObject request{{"media", m_current.path}};
        if (m_task == Task::Tags) {
            request["type"] = QLatin1String(ai::protocol::kTagMedia);
            request["model"] = ai::modelPath(*ai::findModel(ai::tagModel()));
        } else if (m_task == Task::Faces) {
            const ai::ModelInfo* detector = ai::findModel(ai::faceModel());
            const MediaItem* media = m_project->project().findMedia(m_current.mediaId);
            const bool still = media && media->isStill;
            request["type"] = QLatin1String(ai::protocol::kDetectFaces);
            request["model"] = ai::modelPath(*detector);
            request["still"] = still;
            // Retoque: el modelo que separa la piel y dónde dejar su mapa.
            if (m_faceMode == 1) {
                request["skinModel"] = ai::modelPath(*ai::findModel(ai::skinModel()));
                request["skinOutput"] = QDir::toNativeSeparators(generatedFolder() + QLatin1Char('/') + QFileInfo(m_current.path).completeBaseName()
                                                                 + QStringLiteral(" - piel %1.mp4").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))));
            }
            // Lo que se ve del clip, con medio segundo de margen a cada lado.
            request["from"] = qint64(std::max<TimeUs>(0, m_clip.shownFrom - 500'000));
            request["to"] = qint64(m_clip.shownTo + 500'000);
        } else if (m_task == Task::Beats || m_task == Task::Scenes) {
            request["type"] = QLatin1String(m_task == Task::Beats ? ai::protocol::kDetectBeats : ai::protocol::kDetectScenes);
            request["from"] = qint64(m_clip.sourceIn);
            request["to"] = qint64(m_clip.sourceIn
                                   + TimeUs(double(m_project->project().settings.frameToTime(m_clip.duration)) * m_clip.speed));
        } else if (m_task == Task::Transcribe) {
            const ai::ModelInfo* model = ai::findModel(m_modelId);
            request["type"] = QLatin1String(ai::protocol::kTranscribe);
            request["model"] = ai::modelPath(*model);
            request["modelName"] = model->id;
            request["vadModel"] = ai::modelPath(*vad);
            request["language"] = m_language;
        } else {
            request["type"] = QLatin1String(ai::protocol::kDetectSpeech);
            request["model"] = ai::modelPath(*vad);
            request["threshold"] = m_vadThreshold;
            request["minSilenceMs"] = std::max(100, m_minSilenceMs / 2); // los silencios cortos los filtra silentRanges
            request["padMs"] = 0;
        }
        m_currentJob = m_worker.submit(request);
        const int done = m_totalJobs - int(m_queue.size()) - 1;
        const QString first = m_task == Task::Faces  ? tr("Buscando caras en «%1»…")
                              : m_task == Task::Tags ? tr("Mirando «%1»…")
                                                     : tr("Leyendo el audio de «%1»…");
        setState(m_task, first.arg(m_current.name), double(done) / m_totalJobs);
        return;
    }
    // 3. Trabajos que no recorren medios (texto a voz, traducción, separación): una sola petición.
    if ((m_task == Task::Speak || m_task == Task::Learn || m_task == Task::Translate || m_task == Task::Separate || m_task == Task::Matte
         || m_task == Task::Upscale || m_task == Task::SlowMotion || m_task == Task::Erase || m_task == Task::Depth || m_task == Task::Track || m_task == Task::Plane || m_task == Task::Reframe)
        && !m_request.isEmpty()) {
        m_currentJob = m_worker.submit(m_request);
        m_request = {};
        setState(m_task, m_task == Task::Speak       ? tr("Generando la voz…")
                         : m_task == Task::Learn     ? tr("Aprendiendo la voz…")
                         : m_task == Task::Translate ? tr("Traduciendo los subtítulos…")
                         : m_task == Task::Matte     ? tr("Recortando el fondo de «%1»…").arg(m_current.name)
                         : m_task == Task::Upscale   ? tr("Aumentando la resolución de «%1»…").arg(m_current.name)
                         : m_task == Task::Erase     ? tr("Borrando el objeto de «%1»…").arg(m_current.name)
                         : m_task == Task::Depth     ? tr("Estimando la profundidad de «%1»…").arg(m_current.name)
                         : m_task == Task::SlowMotion ? tr("Creando fotogramas intermedios de «%1»…").arg(m_current.name)
                         : m_task == Task::Track      ? tr("Siguiendo el movimiento en «%1»…").arg(m_current.name)
                         : m_task == Task::Plane      ? tr("Siguiendo el plano en «%1»…").arg(m_current.name)
                         : m_task == Task::Reframe    ? tr("Buscando el sujeto de «%1»…").arg(m_current.name)
                                                     : tr("Separando la voz de la música…"),
                 0.0);
        return;
    }
    if (m_task == Task::Music || m_task == Task::Sound) {
        if (m_request.isEmpty()) {
            m_task == Task::Music ? startMusic() : startSounds();
            return;
        }
        m_currentJob = m_worker.submit(m_request); // la descripción, al inglés
        m_request = {};
        setState(m_task, tr("Preparando la descripción…"), -1.0);
        return;
    }
    // 4. Resultado sobre la línea de tiempo.
    if (m_task == Task::Transcribe)
        completeTranscription();
    else if (m_task == Task::Silences)
        completeSilences();
    else if (m_task == Task::Duck)
        completeDucking();
    else if (m_task == Task::Tags) {
        const int media = m_taggedMedia, tags = m_tagged;
        finishTask();
        emit notice(media == 0 ? tr("No se reconoció nada en los medios. Prueba a etiquetarlos a mano.")
                               : tr("Etiquetados %n medios (%1 etiquetas). Búscalos por su contenido en la biblioteca.", nullptr, media).arg(tags));
    } else
        finishTask(); // el medio cambió durante el análisis: no hay nada que aplicar
}

void AiController::onJobFinished(int job, const QJsonObject& result)
{
    if (job != m_currentJob || !m_project)
        return;
    m_currentJob = -1;
    // El medio puede haberse quitado o cambiado mientras tanto.
    const MediaItem* m = m_project->project().findMedia(m_current.mediaId);
    const bool sameMedia = m && QString::fromStdString(m->path) == m_current.path;
    if (m_task == Task::Transcribe && sameMedia) {
        auto transcript = std::make_shared<const Transcript>(transcriptFromJson(result["transcript"].toObject()));
        m_project->applyEdit(tr("Transcribir «%1»").arg(m_current.name), [&](Project& p) {
            return edit::setTranscript(p, m_current.mediaId, transcript);
        });
    } else if (m_task == Task::Speak) {
        const QString path = result["output"].toString();
        core::Id clip = kNoId;
        m_project->applyEdit(tr("Texto a voz"), [&](Project& p) {
            clip = addGeneratedAudio(p, path, m_atFrame, 1.0, tr("Voz").toStdString());
            return clip != kNoId;
        });
        finishTask();
        if (clip == kNoId)
            emit errorOccurred(tr("No se pudo añadir el audio generado."));
        else
            emit notice(tr("Voz generada (%1 s).").arg(toSeconds(result["duration"].toInteger()), 0, 'f', 1));
        if (const QJsonArray doubtful = result["doubtful"].toArray(); clip != kNoId && !doubtful.isEmpty())
            emit notice(tr("Escucha estas partes: puede que la voz no diga exactamente el texto. %1")
                            .arg(QStringLiteral("«") + doubtful.toVariantList().first().toString() + QStringLiteral("»")
                                 + (doubtful.size() > 1 ? tr(" y %n más", nullptr, int(doubtful.size()) - 1) : QString())));
        return;
    } else if (m_task == Task::Music) {
        const QString details = result["texts"].toArray().at(0).toString().trimmed();
        QString& description = m_musicRequest.description;
        description = description.isEmpty() ? details : details.isEmpty() ? description : description + QStringLiteral(". ") + details;
        startMusic();
        return;
    } else if (m_task == Task::Sound) {
        m_soundRequest.description = result["texts"].toArray().at(0).toString().trimmed();
        startSounds();
        return;
    } else if (m_task == Task::Learn) {
        finishTask(); // avisa de que cambió la lista de voces
        const QString name = QFileInfo(result["output"].toString()).completeBaseName();
        emit voiceLearned(QLatin1String(kOwnVoice) + name);
        emit notice(tr("La voz «%1» ya está en «Texto a voz».").arg(name));
        return;
    } else if (m_task == Task::Translate) {
        const QJsonArray texts = result["texts"].toArray();
        int created = 0;
        m_project->applyEdit(tr("Traducir subtítulos"), [&](Project& p) {
            const Track* source = p.findTrack(m_sourceTrack);
            if (!source)
                return false;
            std::vector<Clip> titles;
            for (const Clip& c : source->clips)
                if (c.title && c.enabled)
                    titles.push_back(c);
            // addTrack puede reubicar las pistas: `source` deja de ser válido.
            const std::string name = source->name + " (" + m_trackSuffix.toStdString() + ")";
            const Id track = edit::addTrack(p, TrackKind::Video);
            p.findTrack(track)->name = name;
            for (size_t i = 0; i < titles.size() && i < size_t(texts.size()); ++i) {
                TitleStyle style = *titles[i].title;
                style.text = balanceLines(texts.at(qsizetype(i)).toString().toStdString(), 42, 2);
                const Id id = edit::placeTitle(p, track, titles[i].start, titles[i].duration, style);
                if (Clip* c = p.findClip(id)) {
                    c->transform = titles[i].transform;
                    ++created;
                }
            }
            // La pista original queda oculta: se ve la traducción.
            edit::setTrackHidden(p, m_sourceTrack, true);
            return created > 0;
        });
        finishTask();
        emit notice(tr("Se tradujeron %n subtítulos.", nullptr, created));
        return;
    } else if (m_task == Task::Separate && sameMedia) {
        const QString vocals = result["vocals"].toString(), music = result["accompaniment"].toString();
        bool ok = false;
        m_project->applyEdit(tr("Separar voz y música"), [&](Project& p) {
            const Id v = addGeneratedAudio(p, vocals, m_clip.start, m_clip.speed, tr("Voz").toStdString());
            const Id a = addGeneratedAudio(p, music, m_clip.start, m_clip.speed, tr("Música").toStdString());
            if (v == kNoId || a == kNoId)
                return false;
            // Mismo tramo que el original; el audio original deja de sonar.
            for (Id id : {v, a})
                if (Clip* c = p.findClip(id))
                    c->duration = std::min(c->duration, m_clip.duration);
            auto loc = p.locateClip(m_clip.clipId);
            if (Clip* c = loc.clip()) {
                if (loc.track->kind == TrackKind::Video)
                    c->audioDetached = true;
                else
                    c->enabled = false;
            }
            ok = true;
            return true;
        });
        finishTask();
        if (ok)
            emit notice(tr("Voz y música separadas en dos pistas nuevas."));
        else
            emit errorOccurred(tr("No se pudieron añadir las pistas separadas."));
        return;
    } else if (m_task == Task::Plane && sameMedia) {
        const QJsonArray points = result["points"].toArray();
        FramePos keys = 0, lostAt = -1;
        m_project->applyEdit(tr("Seguir un plano"), [&](Project& p) {
            const Clip* overlay = p.findClip(m_clip.clipId);
            const Clip* background = p.findClip(m_planeBackground);
            if (!overlay || !background || points.isEmpty())
                return false;
            const ProjectSettings& s = p.settings;
            auto timeOf = [&](int i) { return TimeUs(points.at(i).toArray().at(0).toInteger()); };
            PlanarPin pin;
            int k = 0;
            for (FramePos rel = m_trackStartRel; rel < overlay->duration; ++rel) {
                const FramePos frame = overlay->start + rel;
                if (frame < background->start || frame >= background->end())
                    break;
                const TimeUs source = sourceTimeAt(s, *background, frame);
                while (k + 1 < points.size() && timeOf(k + 1) <= source)
                    ++k;
                const QJsonArray a = points.at(k).toArray(), b = points.at(std::min(k + 1, int(points.size()) - 1)).toArray();
                const double span = double(b.at(0).toInteger() - a.at(0).toInteger());
                const double t = span > 0 && timeOf(k) < source ? std::clamp(double(source - timeOf(k)) / span, 0.0, 1.0) : 0.0;
                const LayerSpot spot = layerSpot(p, *background, frame - background->start);
                PinKey key;
                key.frame = rel;
                for (int i = 0; i < 4; ++i) {
                    const double u = a.at(1 + 2 * i).toDouble() * (1 - t) + b.at(1 + 2 * i).toDouble() * t;
                    const double v = a.at(2 + 2 * i).toDouble() * (1 - t) + b.at(2 + 2 * i).toDouble() * t;
                    const auto [x, y] = spot.toCanvas(u, v);
                    key.corners[size_t(2 * i)] = x / s.width;
                    key.corners[size_t(2 * i + 1)] = y / s.height;
                }
                if (lostAt < 0 && a.at(9).toDouble(1.0) < 0.5)
                    lostAt = rel;
                pin.keys.push_back(key);
            }
            keys = FramePos(pin.keys.size());
            return edit::setPlanarPin(p, overlay->id, pin);
        });
        finishTask();
        if (keys == 0)
            emit errorOccurred(tr("No se pudo seguir el plano."));
        else if (lostAt >= 0)
            emit notice(tr("Plano seguido, pero se perdió hacia el segundo %1: revisa esa parte.")
                            .arg(toSeconds(m_project->project().settings.frameToTime(lostAt)), 0, 'f', 1));
        else
            emit notice(tr("Plano seguido en %n fotogramas. Revisa el resultado en la vista previa.", nullptr, int(keys)));
        return;
    } else if (m_task == Task::Track && sameMedia) {
        const QJsonArray points = result["points"].toArray();
        int keys = 0;
        m_project->applyEdit(tr("Seguir el movimiento"), [&](Project& p) {
            Clip* tracked = p.findClip(m_clip.clipId);
            if (!tracked || tracked->masks.empty() || points.isEmpty())
                return false;
            const ProjectSettings& s = p.settings;
            const double W = s.width, H = s.height;
            // Ajuste de la capa seguida al lienzo, para llevar el movimiento a los clips adjuntos.
            const MediaItem* m = p.findMedia(tracked->mediaId);
            const double layerAspect = m && m->height ? double(m->width) / m->height : 16.0 / 9.0;
            const double canvasAspect = W / H;
            const double fitW = std::min(1.0, layerAspect / canvasAspect), fitH = std::min(1.0, canvasAspect / layerAspect);
            // Punto (cx, cy) del medio en píxeles del lienzo (desde su centro) en el fotograma `rel` de
            // la capa seguida, con su posición, escala y giro.
            auto onCanvas = [&](const Clip& c, FramePos rel, double cx, double cy) {
                const Transform& t = c.transform;
                const LayerTransform lt = layerTransformAt(c, rel, sourceTimeAt(s, c, c.start + rel), layerAspect);
                const LayerPlacement at = placeLayer(lt, W, H, fitW * W, fitH * H);
                const double r = at.rotation * std::numbers::pi / 180.0;
                const double lx = (t.flipX ? 0.5 - cx : cx - 0.5) * 2 * at.halfWidth;
                const double ly = (t.flipY ? 0.5 - cy : cy - 0.5) * 2 * at.halfHeight;
                return std::pair{at.centerX - W / 2 + lx * std::cos(r) - ly * std::sin(r),
                                 at.centerY - H / 2 + lx * std::sin(r) + ly * std::cos(r)};
            };
            // Visto en un solo espejo, el objeto gira en sentido contrario.
            const bool mirrored = tracked->transform.flipX != tracked->transform.flipY;
            const QJsonArray first = points.at(0).toArray();
            const auto [ox, oy] = onCanvas(*tracked, m_trackStartRel, first.at(1).toDouble(), first.at(2).toDouble());
            const Mask& mask = tracked->masks.front();
            const double maskW = mask.width.at(m_trackStartRel), maskH = mask.height.at(m_trackStartRel);
            const double maskRotation = mask.rotation.at(m_trackStartRel);
            // Los clips adjuntos guardan su separación del objeto, que crece y gira con él.
            struct Attached {
                double dx, dy, scale, rotation;
            };
            std::map<Id, Attached> attached;
            for (Id id : m_clip.targets)
                if (const Clip* c = p.findClip(id); c && id != m_clip.clipId) {
                    const FramePos rel = m_trackStartRel + m_clip.start - c->start;
                    attached[id] = {c->transform.x.at(rel) * W - ox, c->transform.y.at(rel) * H - oy, c->transform.scale.at(rel),
                                    c->transform.rotation.at(rel)};
                }
            FramePos lastRel = -1;
            for (const QJsonValue& v : points) {
                const QJsonArray a = v.toArray();
                const FramePos rel = toTimeline(a.at(0).toInteger()) - m_clip.start;
                if (rel < 0 || rel >= m_clip.duration || rel == lastRel)
                    continue;
                lastRel = rel;
                const double cx = a.at(1).toDouble(), cy = a.at(2).toDouble();
                const double scale = m_trackScaleRotation ? a.at(4).toDouble(1.0) : 1.0;
                const double angle = m_trackScaleRotation ? a.at(5).toDouble(0.0) : 0.0;
                Clip* c = p.findClip(m_clip.clipId);
                std::vector<std::pair<edit::Property, double>> values{{edit::Property::MaskX, cx}, {edit::Property::MaskY, cy}};
                if (m_trackScaleRotation)
                    values.insert(values.end(), {{edit::Property::MaskWidth, maskW * scale},
                                                 {edit::Property::MaskHeight, maskH * scale},
                                                 {edit::Property::MaskRotation, maskRotation + angle}});
                for (auto [prop, value] : values)
                    edit::property(*c, prop, 0)->setKey(rel, value, Interpolation::Linear);
                const auto [px, py] = onCanvas(*c, rel, cx, cy);
                const double canvasAngle = mirrored ? -angle : angle;
                const double rad = canvasAngle * std::numbers::pi / 180.0;
                for (const auto& [id, base] : attached) {
                    Clip* clip = p.findClip(id);
                    const FramePos crel = rel + m_clip.start - clip->start;
                    if (crel < 0 || crel >= clip->duration)
                        continue;
                    const double dx = scale * (base.dx * std::cos(rad) - base.dy * std::sin(rad));
                    const double dy = scale * (base.dx * std::sin(rad) + base.dy * std::cos(rad));
                    clip->transform.x.setKey(crel, (px + dx) / W, Interpolation::Linear);
                    clip->transform.y.setKey(crel, (py + dy) / H, Interpolation::Linear);
                    if (m_trackScaleRotation) {
                        clip->transform.scale.setKey(crel, base.scale * scale, Interpolation::Linear);
                        clip->transform.rotation.setKey(crel, base.rotation + canvasAngle, Interpolation::Linear);
                    }
                }
                ++keys;
            }
            return keys > 0;
        });
        finishTask();
        emit notice(tr("Movimiento seguido en %n fotogramas.", nullptr, keys));
        return;
    } else if (m_task == Task::Reframe && sameMedia) {
        const QJsonArray points = result["points"].toArray();
        bool ok = false;
        m_project->applyEdit(tr("Reencuadre automático"), [&](Project& p) {
            // Nuevo formato ("ancho:alto"): se conserva el lado corto del proyecto.
            const QStringList ratio = m_aspect.split(QLatin1Char(':'));
            const int rw = ratio.size() == 2 ? std::max(1, ratio[0].toInt()) : 1, rh = ratio.size() == 2 ? std::max(1, ratio[1].toInt()) : 1;
            const int shortSide = std::min(p.settings.width, p.settings.height);
            int w = shortSide, h = shortSide;
            if (rw > rh)
                w = (shortSide * rw / rh) & ~1;
            else
                h = (shortSide * rh / rw) & ~1;
            edit::setResolution(p, w, h);
            Clip* c = p.findClip(m_clip.clipId);
            const MediaItem* m = c ? p.findMedia(c->mediaId) : nullptr;
            if (!c || !m || !m->width || !m->height)
                return false;
            std::vector<ai::TrackPoint> subject;
            for (const QJsonValue& v : points) {
                const QJsonArray a = v.toArray();
                ai::TrackPoint s{a.at(0).toInteger(), a.at(1).toDouble(0.5), a.at(2).toDouble(0.5), 1.0f};
                s.width = a.at(6).toDouble(0.0);
                s.height = a.at(7).toDouble(0.0);
                subject.push_back(s);
            }
            const auto keys = ai::planReframe(subject, double(m->width) / m->height, double(w) / h, m_reframeZoom);
            if (keys.empty())
                return false;
            Transform& t = c->transform;
            t.scale = Animated(keys.front().scale);
            t.x = Animated(0.0);
            t.y = Animated(0.0);
            t.anchorX = Animated(0.5); // el encuadre se calcula desde el centro
            t.anchorY = Animated(0.5);
            for (const ai::FramingKey& k : keys) {
                const FramePos rel = toTimeline(k.time) - c->start;
                if (rel < 0 || rel >= c->duration)
                    continue;
                // En espejo, el sujeto está al otro lado.
                t.x.setKey(rel, t.flipX ? -k.x : k.x, Interpolation::Smooth);
                t.y.setKey(rel, t.flipY ? -k.y : k.y, Interpolation::Smooth);
                if (m_reframeZoom)
                    t.scale.setKey(rel, k.scale, Interpolation::Smooth);
            }
            // Un eje en el que no hay nada que desplazar (la capa ya llena el lienzo) queda fijo.
            for (Animated* a : {&t.x, &t.y, &t.scale})
                if (std::all_of(a->keys.begin(), a->keys.end(), [&](const Keyframe& k) { return std::abs(k.value - a->keys.front().value) < 1e-6; })) {
                    const double v = a->keys.empty() ? a->value : a->keys.front().value;
                    *a = Animated(v);
                }
            ok = true;
            return true;
        });
        finishTask();
        if (ok)
            emit notice(tr("Proyecto reencuadrado a %1.").arg(m_aspect));
        else
            emit errorOccurred(tr("No se pudo reencuadrar el clip."));
        return;
    } else if ((m_task == Task::Upscale || m_task == Task::SlowMotion || m_task == Task::Erase) && sameMedia) {
        const QString path = result["output"].toString();
        bool ok = false;
        m_project->applyEdit(m_task == Task::Upscale ? tr("Aumentar la resolución")
                             : m_task == Task::Erase ? tr("Borrar un objeto") : tr("Cámara lenta suave"),
                             [&](Project& p) {
            std::string err;
            const auto item = engine::probeMediaItem(QDir::toNativeSeparators(path).toStdString(), &err);
            if (!item)
                return false;
            // El video nuevo no tiene sonido: el audio original se separa antes a su pista.
            auto loc = p.locateClip(m_clip.clipId);
            if (!loc.clip())
                return false;
            const MediaItem* old = p.findMedia(loc.clip()->mediaId);
            if (old && old->hasAudio && loc.track->kind == TrackKind::Video && !loc.clip()->audioDetached)
                edit::detachAudio(p, m_clip.clipId);
            const Id media = edit::addMedia(p, *item);
            if (!edit::replaceClipMedia(p, m_clip.clipId, media, 0))
                return false;
            if (m_task == Task::SlowMotion)
                edit::setClipSpeed(p, m_clip.clipId, m_clip.speed / m_factor);
            ok = true;
            return true;
        });
        const Task task = m_task;
        finishTask();
        if (!ok)
            emit errorOccurred(tr("No se pudo usar el video generado."));
        else if (task == Task::Erase)
            emit notice(tr("Objeto borrado (%n fotogramas). Revisa el resultado: el relleno es una estimación.", nullptr,
                           result["frames"].toInt()));
        else if (task == Task::Upscale)
            emit notice(tr("Resolución aumentada a %1 × %2.").arg(result["width"].toInt()).arg(result["height"].toInt()));
        else
            emit notice(tr("Cámara lenta suave a %1 fps.").arg(result["fps"].toDouble(), 0, 'f', 2));
        return;
    } else if (m_task == Task::Matte && sameMedia) {
        AiMatte matte{QDir::toNativeSeparators(result["output"].toString()).toStdString(), result["start"].toInteger(), false};
        if (m_localColor != 0) {
            matte.invert = m_localColor == 2;
            m_localColor = 0;
            Id copy = kNoId;
            m_project->applyEdit(tr("Color local"), [&](Project& p) { return (copy = edit::addMattedCopy(p, m_clip.clipId, matte)) != kNoId; });
            finishTask();
            if (copy == kNoId) {
                emit errorOccurred(tr("El clip ya no existe."));
            } else {
                m_project->select(qint64(copy), false);
                emit notice(tr("Listo: encima del clip hay una copia recortada, ya seleccionada. Dale el color en el panel Color: solo se verá en %1.")
                                .arg(matte.invert ? tr("el fondo") : tr("el sujeto")));
            }
            return;
        }
        bool ok = false;
        m_project->applyEdit(tr("Recortar el fondo"), [&](Project& p) { return ok = edit::setMatte(p, m_clip.clipId, matte); });
        finishTask();
        if (ok)
            emit notice(tr("Fondo recortado (%n fotogramas).", nullptr, result["frames"].toInt()));
        else
            emit errorOccurred(tr("El clip ya no existe."));
        return;
    } else if (m_task == Task::Faces && sameMedia) {
        FaceBlur found = facesFromJson(result["faces"].toObject());
        bool retouch = false;
        const int count = found.data ? int(found.data->tracks.size()) : 0;
        const Clip* c = m_project->project().findClip(m_clip.clipId);
        bool ok = false;
        if (c && count > 0) {
            // Se conservan la intensidad y el margen que tuviera; las caras excluidas eran de otro análisis.
            if (c->faces) {
                found.blocks = c->faces->blocks;
                found.margin = c->faces->margin;
                found.mode = c->faces->mode;
                found.smooth = c->faces->smooth;
                found.shine = c->faces->shine;
            }
            if (m_faceMode >= 0)
                found.mode = m_faceMode == 1 ? FaceMode::Retouch : FaceMode::Pixelate;
            retouch = found.mode == FaceMode::Retouch;
            if (retouch && result.contains("skin")) {
                const QJsonObject skin = result["skin"].toObject();
                found.skinPath = QDir::toNativeSeparators(skin["output"].toString()).toStdString();
                found.skinStart = skin["start"].toInteger();
            }
            ok = m_project->applyEdit(retouch ? tr("Retocar caras") : tr("Pixelar caras"), [&](Project& p) { return edit::setFaceBlur(p, m_clip.clipId, found); });
        }
        finishTask();
        if (!c)
            emit errorOccurred(tr("El clip ya no existe."));
        else if (count == 0)
            emit notice(tr("No se encontraron caras en el clip."));
        else if (ok)
            emit notice(retouch ? (count == 1 ? tr("Una cara retocada.") : tr("%1 caras retocadas.").arg(count)) + QLatin1Char(' ')
                                      + tr("Ajusta el suavizado y los brillos en la pestaña Clip.")
                                : (count == 1 ? tr("Una cara pixelada.") : tr("%1 caras pixeladas.").arg(count)) + QLatin1Char(' ')
                                      + tr("Revisa el video completo: la detección puede fallar."));
        return;
    } else if (m_task == Task::Depth && sameMedia) {
        Relight relight;
        if (const Clip* c = m_project->project().findClip(m_clip.clipId))
            relight = c->relight; // se conservan los ajustes de la luz
        relight.path = QDir::toNativeSeparators(result["output"].toString()).toStdString();
        relight.start = result["start"].toInteger();
        relight.enabled = true;
        bool ok = false;
        m_project->applyEdit(tr("Reiluminar"), [&](Project& p) { return ok = edit::setRelight(p, m_clip.clipId, relight); });
        finishTask();
        if (ok)
            emit notice(tr("Profundidad lista (%n fotogramas). Mueve la luz en la pestaña Clip.", nullptr, result["frames"].toInt()));
        else
            emit errorOccurred(tr("El clip ya no existe."));
        return;
    } else if (m_task == Task::Beats && sameMedia) {
        std::vector<FramePos> frames;
        for (const QJsonValue& v : result["beats"].toArray()) {
            const FramePos f = toTimeline(v.toInteger());
            if (f >= m_clip.start && f < m_clip.start + m_clip.duration)
                frames.push_back(f);
        }
        const QString label = tr("Pulso");
        int added = 0;
        m_project->applyEdit(tr("Marcar pulsos"), [&](Project& p) {
            const bool cleared = edit::clearMarkers(p, label.toStdString());
            added = edit::addMarkers(p, frames, label.toStdString(), 0xFF4FC3F7);
            return cleared || added > 0;
        });
        const double bpm = result["bpm"].toDouble();
        finishTask();
        if (result["variableTempo"].toBool())
            emit notice(tr("%n pulsos marcados (tempo variable, en torno a %1 BPM).", nullptr, added).arg(bpm, 0, 'f', 0));
        else
            emit notice(tr("%n pulsos marcados (%1 BPM).", nullptr, added).arg(bpm, 0, 'f', 1));
        return;
    } else if (m_task == Task::Scenes && sameMedia) {
        std::vector<FramePos> frames;
        for (const QJsonValue& v : result["cuts"].toArray()) {
            const FramePos f = toTimeline(v.toInteger());
            if (f > m_clip.start && f < m_clip.start + m_clip.duration)
                frames.push_back(f);
        }
        std::sort(frames.begin(), frames.end());
        frames.erase(std::unique(frames.begin(), frames.end()), frames.end());
        // De derecha a izquierda: la parte izquierda conserva el id y sigue conteniendo los cortes anteriores.
        int pieces = 0;
        m_project->applyEdit(tr("Dividir en escenas"), [&](Project& p) {
            for (auto it = frames.rbegin(); it != frames.rend(); ++it)
                pieces += int(edit::splitAt(p, *it, m_clip.targets).size());
            return pieces > 0;
        });
        finishTask();
        emit notice(frames.empty() ? tr("No se encontraron cambios de escena en el clip.")
                                   : tr("Se encontraron %n cambios de escena.", nullptr, int(frames.size())));
        return;
    } else if (m_task == Task::Tags && sameMedia) {
        std::vector<std::string> names;
        for (const QJsonValue& v : result["tags"].toArray())
            names.push_back(v.toObject()["name"].toString().toStdString());
        m_project->applyEdit(tr("Etiquetar por contenido"), [&](Project& p) { return edit::setMediaContentTags(p, m_current.mediaId, names); });
        if (!names.empty()) {
            ++m_taggedMedia;
            m_tagged += int(names.size());
        }
    } else if ((m_task == Task::Silences || m_task == Task::Duck) && sameMedia) {
        std::vector<SpeechRange>& spans = m_speech[m_current.mediaId];
        for (const QJsonValue& v : result["speech"].toArray()) {
            const QJsonArray a = v.toArray();
            spans.push_back({a.at(0).toInteger(), a.at(1).toInteger()});
        }
    }
    continueTask();
}

void AiController::onJobFailed(int job, const QString& error, bool canceled)
{
    if (job != m_currentJob)
        return;
    m_currentJob = -1;
    if (canceled) {
        finishTask();
        emit notice(tr("Operación cancelada."));
        return;
    }
    failTask(m_current.name.isEmpty() ? tr("La tarea de IA falló: %1").arg(error)
                                      : tr("No se pudo analizar «%1»: %2").arg(m_current.name, error));
}

// --- Transcripción y subtítulos ---

QVariantList AiController::subtitleStyles() const
{
    QVariantList list;
    for (const SubtitleStylePreset& p : movix::core::subtitleStyles())
        list.append(QVariantMap{{"id", QString::fromStdString(p.id)}, {"name", QString::fromStdString(p.name)},
                                {"maxCharsPerLine", p.maxCharsPerLine}, {"maxLines", p.maxLines}});
    return list;
}

void AiController::transcribe(const QString& modelId, const QString& language, bool retranscribe, bool createTrack,
                              int maxCharsPerLine, int maxLines, const QString& style)
{
    if (busy() || !m_project)
        return;
    const ai::ModelInfo* model = ai::findModel(modelId);
    if (!model || model->task != ai::ModelTask::Transcription) {
        emit errorOccurred(tr("Modelo de transcripción desconocido."));
        return;
    }
    if (audibleMedia(false).empty()) {
        emit errorOccurred(tr("No hay audio en la línea de tiempo para transcribir."));
        return;
    }
    m_modelId = modelId;
    m_language = language.isEmpty() ? QStringLiteral("auto") : language;
    m_createTrack = createTrack;
    m_subtitleStyle = style;
    m_maxChars = std::clamp(maxCharsPerLine, 8, 80);
    m_maxLines = std::clamp(maxLines, 1, 3);
    startTask(Task::Transcribe, audibleMedia(!retranscribe), {modelId, ai::defaultVadModel()});
}

void AiController::completeTranscription()
{
    if (!m_createTrack) {
        finishTask();
        emit notice(m_words.empty() ? tr("No se reconoció voz en la línea de tiempo.")
                                    : tr("Transcripción lista: %n palabras.", nullptr, int(m_words.size())));
        return;
    }
    CueOptions options;
    options.maxCharsPerLine = m_maxChars;
    options.maxLines = m_maxLines;
    auto cues = makeCues(timelineWords(m_project->project()), options);
    finishTask();
    if (cues.empty()) {
        emit notice(tr("No se reconoció voz en la línea de tiempo."));
        return;
    }
    const SubtitleStylePreset* preset = findSubtitleStyle(m_subtitleStyle.toStdString());
    if (preset && preset->uppercase)
        for (Cue& cue : cues)
            cue.text = QString::fromStdString(cue.text).toUpper().toStdString();
    const std::string name = tr("Subtítulos").toStdString();
    m_project->applyEdit(tr("Generar subtítulos"), [&](Project& p) {
        return edit::addSubtitleTrack(p, cues, preset ? preset->style : subtitleStyle(), name,
                                      preset ? preset->y : kSubtitleOffsetY)
               != kNoId;
    });
    emit notice(tr("Se crearon %n subtítulos.", nullptr, int(cues.size())));
}

// --- Silencios ---

void AiController::removeSilences(double threshold, int minSilenceMs, int paddingMs)
{
    if (busy() || !m_project)
        return;
    auto media = audibleMedia(false);
    if (media.empty()) {
        emit errorOccurred(tr("No hay audio en la línea de tiempo."));
        return;
    }
    m_vadThreshold = std::clamp(threshold, 0.05, 0.95);
    m_minSilenceMs = std::clamp(minSilenceMs, 100, 10000);
    m_paddingMs = std::clamp(paddingMs, 0, 2000);
    startTask(Task::Silences, std::move(media), {ai::defaultVadModel()});
}

void AiController::completeSilences()
{
    const auto ranges = silentRanges(m_project->project(), m_speech, TimeUs(m_minSilenceMs) * 1000, TimeUs(m_paddingMs) * 1000);
    finishTask();
    if (ranges.empty()) {
        emit notice(tr("No se encontraron silencios que eliminar."));
        return;
    }
    FramePos removed = 0;
    m_project->applyEdit(tr("Eliminar silencios"), [&](Project& p) { return (removed = edit::removeRanges(p, ranges)) > 0; });
    const double seconds = toSeconds(m_project->project().settings.frameToTime(removed));
    emit notice(tr("Se eliminaron %n silencios (%1 s).", nullptr, int(ranges.size())).arg(seconds, 0, 'f', 1));
}

// --- Atenuar la música bajo la voz ---

Project AiController::voiceOnly() const
{
    Project voice = m_project->project();
    for (Id id : m_duckTargets)
        if (Clip* c = voice.findClip(id))
            c->enabled = false;
    return voice;
}

void AiController::duckMusic(double reductionDb, double fadeSeconds)
{
    if (busy() || !m_project)
        return;
    const Project& p = m_project->project();
    m_duckTargets.clear();
    for (Id id : m_project->selectedClips()) {
        const Clip* c = p.findClip(id);
        const Track* t = p.trackOfClip(id);
        if (!c || !t || c->isSynthetic() || (t->kind == TrackKind::Video && c->audioDetached))
            continue;
        const MediaItem* m = c->isCompound() ? nullptr : p.findMedia(c->mediaId);
        if (c->isCompound() || (m && m->hasAudio))
            m_duckTargets.push_back(id);
    }
    if (m_duckTargets.empty()) {
        emit errorOccurred(tr("Selecciona en la línea de tiempo los clips de música que quieres atenuar."));
        return;
    }
    // Se busca voz en todo lo demás que suena.
    const Project voice = voiceOnly();
    std::vector<MediaJob> media;
    std::set<Id> seen;
    for (const AudioSegment& seg : audioSegmentsIn(voice, 0, voice.durationTime()))
        if (seg.media && seen.insert(seg.media->id).second)
            media.push_back({seg.media->id, QString::fromStdString(seg.media->path), QString::fromStdString(seg.media->name)});
    if (media.empty()) {
        emit errorOccurred(tr("No hay otro audio con voz en la línea de tiempo además de los clips elegidos."));
        return;
    }
    m_duckGain = std::pow(10.0, -std::clamp(reductionDb, 1.0, 60.0) / 20.0);
    m_duckFade = std::clamp(fadeSeconds, 0.05, 5.0);
    m_vadThreshold = 0.5;
    m_minSilenceMs = 400;
    startTask(Task::Duck, std::move(media), {ai::defaultVadModel()});
}

void AiController::completeDucking()
{
    const auto speech = speechRanges(voiceOnly(), m_speech);
    finishTask();
    if (speech.empty()) {
        emit notice(tr("No se detectó voz: la música queda como estaba."));
        return;
    }
    int clips = 0;
    m_project->applyEdit(tr("Atenuar la música bajo la voz"), [&](Project& p) {
        const FramePos fade = p.settings.framesIn(TimeUs(m_duckFade * kUsPerSecond));
        clips = edit::setDucking(p, m_duckTargets, speech, m_duckGain, fade);
        return clips > 0;
    });
    if (clips > 0)
        emit notice(tr("Música atenuada bajo la voz en %n clips.", nullptr, clips));
    else
        emit notice(tr("La voz no coincide en el tiempo con los clips elegidos."));
}

// --- Ortografía ---

bool AiController::spellingAvailable(const QString& language) const
{
    const ai::ModelInfo* m = ai::findModel(ai::dictionaryModel(language));
    return m && ai::isModelInstalled(*m);
}

void AiController::installDictionary(const QString& language)
{
    if (const QString id = ai::dictionaryModel(language); !id.isEmpty())
        downloadModel(id);
}

QVariantList AiController::checkSpelling(const QString& language)
{
    QVariantList out;
    const ai::ModelInfo* model = ai::findModel(ai::dictionaryModel(language));
    if (!m_project || !model || !ai::isModelInstalled(*model))
        return out;
    if (!m_speller || m_spellerLanguage != language) {
        auto speller = std::make_unique<ai::Speller>();
        const QString folder = ai::modelFolder(*model);
        QString error;
        // El .dic es el primero; el .aff comparte nombre.
        const QString dic = folder + QLatin1Char('/') + model->files[0].name;
        if (!speller->load(QString(dic).replace(QStringLiteral(".dic"), QStringLiteral(".aff")), dic, &error)) {
            emit errorOccurred(tr("No se pudo cargar el diccionario: %1").arg(error));
            return out;
        }
        for (const QString& w : QSettings().value(QStringLiteral("ortografia/personal")).toStringList())
            speller->addWord(w);
        m_speller = std::move(speller);
        m_spellerLanguage = language;
    }
    struct Found {
        Id clip;
        FramePos start;
        QString text;
        ai::Misspelling issue;
    };
    std::vector<Found> found;
    const Project& p = m_project->project();
    for (const Track& t : p.videoTracks)
        for (const Clip& c : t.clips) {
            if (!c.title || !c.enabled)
                continue;
            const QString text = QString::fromStdString(c.title->text);
            for (const ai::Misspelling& m : ai::findMisspellings(*m_speller, text))
                if (!m_ignoredWords.contains(m.word.toLower()))
                    found.push_back({c.id, c.start, text, m});
        }
    std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.start < b.start; });
    for (const Found& f : found)
        out.append(QVariantMap{{"clipId", qint64(f.clip)},
                               {"word", f.issue.word},
                               {"start", f.issue.start},
                               {"length", f.issue.length},
                               {"text", f.text},
                               {"seconds", toSeconds(p.settings.frameToTime(f.start))},
                               {"suggestions", m_speller->suggest(f.issue.word)}});
    return out;
}

bool AiController::replaceMisspelling(qint64 clipId, int start, int length, const QString& word, const QString& replacement)
{
    if (!m_project)
        return false;
    const Clip* c = m_project->project().findClip(Id(clipId));
    if (!c || !c->title)
        return false;
    QString text = QString::fromStdString(c->title->text);
    if (start < 0 || length <= 0 || start + length > text.size() || text.mid(start, length) != word)
        return false;
    text.replace(start, length, replacement);
    m_project->setTitleStyle(clipId, {{"text", text}});
    return true;
}

void AiController::ignoreWord(const QString& word)
{
    m_ignoredWords.insert(word.toLower());
}

void AiController::addToDictionary(const QString& word)
{
    QSettings settings;
    QStringList words = settings.value(QStringLiteral("ortografia/personal")).toStringList();
    if (!words.contains(word)) {
        words.append(word);
        settings.setValue(QStringLiteral("ortografia/personal"), words);
    }
    if (m_speller)
        m_speller->addWord(word);
}

// --- Pulsos y escenas ---

std::optional<AiController::ClipContext> AiController::selectedClip(
    const std::function<bool(const Clip&, const MediaItem&)>& accept) const
{
    if (!m_project)
        return std::nullopt;
    const Project& p = m_project->project();
    // En el orden de la línea de tiempo, para que el resultado no dependa del orden de selección.
    std::vector<const Clip*> selected;
    for (Id id : m_project->selectedClips())
        if (const Clip* c = p.findClip(id))
            selected.push_back(c);
    std::sort(selected.begin(), selected.end(), [](const Clip* a, const Clip* b) { return a->start < b->start; });
    for (const Clip* c : selected) {
        // Los fotogramas congelados no tienen tramo que analizar ni procesar.
        const MediaItem* m = c->title || c->isCompound() || c->freeze ? nullptr : p.findMedia(c->mediaId);
        if (m && accept(*c, *m)) {
            ClipContext ctx{c->id, c->start, c->duration, c->sourceIn, c->speed, {}};
            for (const Clip* other : selected)
                ctx.targets.push_back(other->id);
            return ctx;
        }
    }
    return std::nullopt;
}

FramePos AiController::toTimeline(TimeUs source) const
{
    const ProjectSettings& s = m_project->project().settings;
    const TimeUs t = s.frameToTime(m_clip.start) + TimeUs(std::llround(double(source - m_clip.sourceIn) / m_clip.speed));
    return s.timeToFrame(t + s.frameDuration() / 2);
}

void AiController::pixelateFaces()
{
    m_faceMode = 0;
    startFaces();
}

void AiController::retouchFaces()
{
    m_faceMode = 1;
    startFaces();
}

void AiController::reanalyzeFaces()
{
    m_faceMode = -1;
    startFaces();
}

void AiController::relight()
{
    if (busy() || !m_project)
        return;
    const auto ctx = selectedClip([&](const Clip&, const MediaItem& m) { return m.hasVideo; });
    const Track* t = ctx ? m_project->project().trackOfClip(ctx->clipId) : nullptr;
    if (!ctx || !t || t->kind != TrackKind::Video) {
        emit errorOccurred(tr("Selecciona en la línea de tiempo un clip de video o de imagen."));
        return;
    }
    m_clip = *ctx;
    const Project& p = m_project->project();
    const MediaItem* media = p.findMedia(p.findClip(ctx->clipId)->mediaId);
    const ai::ModelInfo* model = ai::findModel(ai::depthModel());
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    m_request = QJsonObject{
        {"type", QLatin1String(ai::protocol::kEstimateDepth)},
        {"model", ai::modelPath(*model)},
        {"still", media->isStill},
        {"media", QString::fromStdString(media->path)},
        {"from", qint64(ctx->sourceIn)},
        {"to", qint64(ctx->sourceIn + TimeUs(double(p.settings.frameToTime(ctx->duration)) * ctx->speed))},
        {"output", QDir::toNativeSeparators(generatedFolder() + QLatin1Char('/')
                                            + QFileInfo(QString::fromStdString(media->path)).completeBaseName()
                                            + QStringLiteral(" - profundidad %1.mp4").arg(stamp))},
    };
    m_current = {media->id, QString::fromStdString(media->path), QString::fromStdString(media->name)};
    startTask(Task::Depth, {}, {model->id});
}

void AiController::startFaces()
{
    if (busy() || !m_project)
        return;
    const auto ctx = selectedClip([](const Clip&, const MediaItem& m) { return m.hasVideo; });
    const Clip* c = ctx ? m_project->project().findClip(ctx->clipId) : nullptr;
    const Track* t = c ? m_project->project().trackOfClip(c->id) : nullptr;
    if (!c || !t || t->kind != TrackKind::Video) {
        emit errorOccurred(tr("Selecciona en la línea de tiempo un clip de video o una imagen."));
        return;
    }
    m_clip = *ctx;
    const MediaItem* m = m_project->project().findMedia(c->mediaId);
    std::tie(m_clip.shownFrom, m_clip.shownTo) = shownSourceRange(m_project->project().settings, *t, *c, m->duration);
    QStringList models{ai::faceModel()};
    if (m_faceMode == 1)
        models << ai::skinModel();
    startTask(Task::Faces, {{m->id, QString::fromStdString(m->path), QString::fromStdString(m->name)}}, models);
}

void AiController::markBeats()
{
    if (busy() || !m_project)
        return;
    const auto ctx = selectedClip([](const Clip&, const MediaItem& m) { return m.hasAudio; });
    if (!ctx) {
        emit errorOccurred(tr("Selecciona en la línea de tiempo un clip con música."));
        return;
    }
    m_clip = *ctx;
    const MediaItem* m = m_project->project().findMedia(m_project->project().findClip(ctx->clipId)->mediaId);
    startTask(Task::Beats, {{m->id, QString::fromStdString(m->path), QString::fromStdString(m->name)}}, {});
}

void AiController::cancelShorts()
{
    if (m_shortsCancel)
        m_shortsCancel->store(true);
}

void AiController::findShorts(double targetSeconds, int count)
{
    if (m_findingShorts || busy() || !m_project)
        return;
    const auto ctx = selectedClip([](const Clip&, const MediaItem& m) { return m.hasAudio; });
    const Clip* c = ctx ? m_project->project().findClip(ctx->clipId) : nullptr;
    const MediaItem* m = c ? m_project->project().findMedia(c->mediaId) : nullptr;
    if (!c || !m) {
        emit errorOccurred(tr("Selecciona en la línea de tiempo un clip largo con audio."));
        return;
    }
    if (c->speed != 1.0 || c->hasRamp() || c->reverse) {
        emit errorOccurred(tr("Este clip tiene la velocidad cambiada o va al revés: use uno a velocidad normal."));
        return;
    }
    const Project& project = m_project->project();
    const TimeUs from = c->sourceIn, to = from + project.settings.frameToTime(c->duration);
    ai::HighlightOptions options;
    options.target = fromSeconds(std::clamp(targetSeconds, 5.0, 180.0));
    options.count = std::clamp(count, 1, 20);
    if (to - from < options.target * 7 / 10) {
        emit errorOccurred(tr("El clip dura menos que un corto de esa duración."));
        return;
    }
    std::vector<TranscriptWord> words;
    if (m->transcript)
        for (const TranscriptWord& w : m->transcript->words)
            if (w.end >= from && w.start < to)
                words.push_back(w);
    m_findingShorts = true;
    m_shortsClip = c->id;
    m_shortsCancel = std::make_shared<std::atomic<bool>>(false);
    m_shortsList.clear();
    m_status = tr("Buscando los mejores tramos de «%1»…").arg(QString::fromStdString(m->name));
    emit shortsChanged();
    emit stateChanged();
    const std::string path = m->path;
    const FramePos start = c->start;
    const ProjectSettings settings = project.settings;
    QPointer<AiController> self(this);
    auto cancel = m_shortsCancel;
    QThreadPool::globalInstance()->start([self, path, from, to, words, options, start, settings, cancel] {
        std::vector<ai::Highlight> found;
        std::string error;
        const bool ok = ai::findHighlights(path, from, to, words, options, found, &error, {}, [cancel] { return cancel->load(); });
        QMetaObject::invokeMethod(self.data(), [self, ok, found, error, from, start, settings, cancel] {
            if (!self)
                return;
            self->m_findingShorts = false;
            self->m_status.clear();
            if (cancel->load()) {
                emit self->shortsChanged();
                emit self->stateChanged();
                return;
            }
            self->m_shortsRanges.clear();
            self->m_shortsList.clear();
            for (const ai::Highlight& h : found) {
                const FramePos a = start + settings.timeToFrame(h.from - from), b = start + settings.timeToFrame(h.to - from);
                self->m_shortsList.append(QVariantMap{{"index", int(self->m_shortsRanges.size())},
                                                      {"startFrame", qint64(a)},
                                                      {"endFrame", qint64(b)},
                                                      {"seconds", toSeconds(h.to - h.from)},
                                                      {"score", h.score},
                                                      {"text", QString::fromStdString(h.text)}});
                self->m_shortsRanges.push_back({a, b});
            }
            emit self->shortsChanged();
            emit self->stateChanged();
            if (!ok)
                emit self->errorOccurred(QString::fromStdString(error).isEmpty() ? tr("No se pudo leer el audio del clip.")
                                                                                  : QString::fromStdString(error));
            else if (found.empty())
                emit self->notice(tr("No se encontraron tramos para sacar: pruebe con otra duración."));
        }, Qt::QueuedConnection);
    });
}

int AiController::createShorts(const QVariantList& indexes)
{
    if (!m_project || m_shortsClip == kNoId)
        return 0;
    std::vector<std::pair<FramePos, FramePos>> ranges;
    for (const QVariant& v : indexes) {
        const int i = v.toInt();
        if (i >= 0 && size_t(i) < m_shortsRanges.size())
            ranges.push_back(m_shortsRanges[size_t(i)]);
    }
    std::sort(ranges.begin(), ranges.end());
    if (ranges.empty())
        return 0;
    int made = 0;
    const FramePos gap = std::max<FramePos>(1, m_project->project().settings.timeToFrame(1'000'000));
    const Id clip = m_shortsClip;
    m_project->applyEdit(tr("Clips cortos"), [&](Project& p) {
        made = edit::extractShorts(p, clip, ranges, gap);
        return made > 0;
    });
    if (made > 0)
        emit notice(made == 1 ? tr("Se colocó un clip corto después del final de la línea de tiempo.")
                              : tr("Se colocaron %1 clips cortos después del final de la línea de tiempo, cada uno con su marcador.").arg(made));
    return made;
}

void AiController::splitScenes()
{
    if (busy() || !m_project)
        return;
    const auto ctx = selectedClip([](const Clip&, const MediaItem& m) { return m.hasVideo && !m.isStill; });
    if (!ctx) {
        emit errorOccurred(tr("Selecciona en la línea de tiempo un clip de video."));
        return;
    }
    m_clip = *ctx;
    const MediaItem* m = m_project->project().findMedia(m_project->project().findClip(ctx->clipId)->mediaId);
    startTask(Task::Scenes, {{m->id, QString::fromStdString(m->path), QString::fromStdString(m->name)}}, {});
}

// --- Texto a voz, traducción y separación ---

QString AiController::generatedFolder(bool create) const
{
    QString dir;
    if (m_project && m_project->fileUrl().isLocalFile()) {
        const QFileInfo file(m_project->fileUrl().toLocalFile());
        dir = file.absolutePath() + QLatin1Char('/') + file.completeBaseName() + QStringLiteral(" - IA");
    } else {
        dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/MovixStudio/generado");
    }
    if (create)
        QDir().mkpath(dir);
    return dir;
}

Id AiController::addGeneratedAudio(Project& p, const QString& path, FramePos frame, double speed, const std::string& trackName)
{
    std::string err;
    const auto item = engine::probeMediaItem(QDir::toNativeSeparators(path).toStdString(), &err);
    if (!item)
        return kNoId;
    const Id media = edit::addMedia(p, *item);
    const MediaItem* m = p.findMedia(media);
    const FramePos length = std::max<FramePos>(1, edit::availableFrames(p, *m, 0, speed));
    // Primera pista de audio sin nada en el tramo; si no hay, una nueva.
    Id track = kNoId;
    for (const Track& t : p.audioTracks) {
        const bool free = !t.locked && std::none_of(t.clips.begin(), t.clips.end(), [&](const Clip& c) {
            return c.start < frame + length && c.end() > frame;
        });
        if (free) {
            track = t.id;
            break;
        }
    }
    if (track == kNoId) {
        track = edit::addTrack(p, TrackKind::Audio);
        p.findTrack(track)->name = trackName;
    }
    const Id clip = edit::placeClip(p, track, media, frame, 0, length);
    if (Clip* c = p.findClip(clip); c && speed != 1.0)
        edit::setClipSpeed(p, clip, speed);
    return clip;
}

// --- Imágenes ---

namespace {
const QString kImageServerKey = QStringLiteral("imagenes/direccion");
}

QVariantMap AiController::imageServer() const
{
    QString memory;
    if (const auto gpu = ai::gpuMemory())
        memory = tr("Tarjeta gráfica: %1 GB libres de %2 (contando lo que ya ocupa Stable Diffusion).")
                     .arg(QLocale().toString(double(gpu->available()) / (1 << 30), 'f', 1), QLocale().toString(double(gpu->total) / (1 << 30), 'f', 0));
    return {{"state", m_imageState}, {"message", m_imageMessage}, {"address", m_images.address().toString()},
            {"models", m_imageModels}, {"current", m_imageCurrent}, {"memory", memory}};
}

QVariantList AiController::generatedImages() const
{
    QVariantList list;
    for (const Picture& p : m_pictures)
        list.append(QVariantMap{{"url", QUrl::fromLocalFile(p.path)}, {"seed", p.seed}, {"added", p.added}});
    return list;
}

void AiController::checkImageServer()
{
    const QUrl saved = ai::imageServerUrl(QSettings().value(kImageServerKey).toString());
    m_images.setAddress(saved.isEmpty() ? QUrl(QStringLiteral("http://127.0.0.1:7860")) : saved);
    m_imageState = QStringLiteral("checking");
    emit imageServerChanged();
    m_images.probe();
}

void AiController::setImageServerAddress(const QString& address)
{
    const QUrl url = ai::imageServerUrl(address);
    if (url.isEmpty() && !address.trimmed().isEmpty()) {
        m_imageState = QStringLiteral("off");
        m_imageMessage = tr("«%1» no es una dirección válida. Ejemplo: http://127.0.0.1:7860").arg(address.trimmed());
        emit imageServerChanged();
        return;
    }
    if (url.isEmpty())
        QSettings().remove(kImageServerKey);
    else
        QSettings().setValue(kImageServerKey, url.toString());
    checkImageServer();
}

QSize AiController::imageSize(double megapixels) const
{
    const double aspect = m_project ? double(m_project->canvasWidth()) / std::max(1, m_project->canvasHeight()) : 16.0 / 9;
    return ai::imageSizeFor(aspect, megapixels);
}

void AiController::prepareImageBase(bool clean)
{
    const int request = ++m_baseRequest;
    m_basePicture = {};
    const auto project = m_project ? m_project->snapshot() : nullptr;
    if (!project || project->duration() <= 0) {
        m_imageBase = {{"state", "off"}, {"message", tr("La línea de tiempo está vacía: no hay fotograma que variar.")}};
        emit imageBaseChanged();
        return;
    }
    if (!m_pictureDir)
        m_pictureDir = std::make_unique<QTemporaryDir>();
    const FramePos frame = std::clamp<FramePos>(m_project->player()->positionFrame(), 0, project->duration() - 1);
    const QString time = m_project->timecode(frame);
    const QString file = m_pictureDir->filePath(QStringLiteral("base-%1.jpg").arg(request));
    m_imageBase = {{"state", "loading"}, {"time", time}};
    emit imageBaseChanged();
    m_basePool.start([this, project, frame, clean, request, time, file] {
        const Project composed = clean ? exporting::withoutTitles(*project) : *project;
        QString error;
        QImage image;
        {
            exporting::FrameGrabber grabber(composed);
            if (grabber.ready(&error)) {
                image = grabber.grab(frame);
                if (image.isNull())
                    error = clean ? tr("En ese momento del video solo hay títulos. Mueve el cabezal o desmarca «Sin títulos».")
                                  : tr("No se pudo componer el fotograma.");
            }
        }
        if (!image.isNull())
            image.scaled(640, 640, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(file, "JPG", 90);
        QMetaObject::invokeMethod(this, [this, image, error, request, time, file] {
            if (request != m_baseRequest) {
                QFile::remove(file);
                return;
            }
            m_basePicture = image;
            m_imageBase = image.isNull() ? QVariantMap{{"state", "off"}, {"message", error}, {"time", time}}
                                         : QVariantMap{{"state", "ready"}, {"url", QUrl::fromLocalFile(file)}, {"time", time}};
            emit imageBaseChanged();
        }, Qt::QueuedConnection);
    });
}

void AiController::createImages(const QVariantMap& options)
{
    ai::ImageRequest r;
    r.prompt = options.value("prompt").toString().trimmed();
    const bool vary = options.value("vary").toBool();
    if (busy() || (vary ? m_basePicture.isNull() : r.prompt.isEmpty()))
        return;
    r.negative = options.value("negative").toString().trimmed();
    r.model = options.value("model").toString();
    r.size = imageSize(options.value("megapixels", 1.0).toDouble());
    r.count = std::clamp(options.value("count", 1).toInt(), 1, 4);
    r.steps = std::clamp(options.value("steps", 25).toInt(), 1, 100);
    r.seed = options.value("seed", -1).toLongLong();
    if (vary) {
        // A la medida exacta del encargo: la proporción solo difiere en lo que redondean los múltiplos de 8.
        QBuffer buffer(&r.base);
        buffer.open(QIODevice::WriteOnly);
        m_basePicture.scaled(r.size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).save(&buffer, "PNG");
        r.strength = std::clamp(options.value("strength", 0.5).toDouble(), 0.05, 1.0);
    }
    m_varying = vary;
    setState(Task::Images, tr("Enviando a Stable Diffusion…"), -1.0);
    m_images.generate(r);
}

void AiController::onImages(const QList<ai::GeneratedImage>& images)
{
    if (m_task != Task::Images)
        return;
    if (!m_pictureDir)
        m_pictureDir = std::make_unique<QTemporaryDir>();
    std::vector<Picture> pictures;
    for (const ai::GeneratedImage& image : images) {
        const QString path = m_pictureDir->filePath(QStringLiteral("%1.png").arg(++m_pictureCount));
        QFile file(path);
        if (QImage::fromData(image.png).isNull() || !file.open(QIODevice::WriteOnly) || file.write(image.png) != image.png.size())
            continue;
        pictures.push_back({path, image.seed, false});
    }
    if (pictures.empty()) {
        failTask(tr("No se pudieron leer las imágenes que devolvió Stable Diffusion."));
        return;
    }
    for (const Picture& p : m_pictures) // las anteriores que no se eligieron
        QFile::remove(p.path);
    m_pictures = std::move(pictures);
    const int count = int(m_pictures.size());
    finishTask();
    emit generatedImagesChanged();
    emit imagesCreated();
    if (m_varying)
        emit notice(count == 1 ? tr("La variante está lista en «Variar el fotograma actual».") : tr("Las %1 variantes están listas en «Variar el fotograma actual».").arg(count));
    else
        emit notice(count == 1 ? tr("La imagen está lista en «Crear imágenes».") : tr("Las %1 imágenes están listas en «Crear imágenes».").arg(count));
}

int AiController::addGeneratedImages(const QVariantList& indexes)
{
    if (!m_project)
        return 0;
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QList<QUrl> files;
    for (const QVariant& v : indexes) {
        const int i = v.toInt();
        if (i < 0 || i >= int(m_pictures.size()) || m_pictures[size_t(i)].added)
            continue;
        Picture& p = m_pictures[size_t(i)];
        const QString path = generatedFolder() + QStringLiteral("/imagen %1 %2.png").arg(stamp).arg(p.seed >= 0 ? QString::number(p.seed) : QString::number(i + 1));
        if (!QFile::copy(p.path, path)) {
            emit errorOccurred(tr("No se pudo guardar la imagen en «%1».").arg(QDir::toNativeSeparators(path)));
            continue;
        }
        p.added = true;
        files.append(QUrl::fromLocalFile(path));
    }
    if (!files.isEmpty()) {
        m_project->importFiles(files);
        emit generatedImagesChanged();
    }
    return int(files.size());
}

// --- Música ---

QVariantList AiController::tuneList(const std::vector<Tune>& tunes)
{
    QVariantList list;
    for (const Tune& t : tunes)
        list.append(QVariantMap{{"url", QUrl::fromLocalFile(t.path)}, {"seconds", t.seconds}, {"added", t.added}});
    return list;
}

QString AiController::tuneFolder()
{
    if (!m_tuneDir)
        m_tuneDir = std::make_unique<QTemporaryDir>();
    return m_tuneDir->path();
}

bool AiController::takeTunes(const QStringList& files, std::vector<Tune>& tunes, QStringList& old)
{
    std::vector<Tune> fresh;
    for (const QString& path : files)
        if (const auto item = engine::probeMediaItem(QDir::toNativeSeparators(path).toStdString(), nullptr); item && item->hasAudio)
            fresh.push_back({path, toSeconds(item->duration), false});
    if (fresh.empty()) {
        failTask(tr("No se pudo leer el audio creado."));
        return false;
    }
    for (const Tune& t : tunes)
        old << t.path;
    tunes = std::move(fresh);
    return true;
}

bool AiController::addTune(std::vector<Tune>& tunes, int index, const QString& action, const QString& track)
{
    if (!m_project || index < 0 || index >= int(tunes.size()) || tunes[size_t(index)].added)
        return false;
    Tune& tune = tunes[size_t(index)];
    const QString path = generatedFolder() + QLatin1Char('/') + QFileInfo(tune.path).fileName();
    if (!QFile::exists(path) && !QFile::copy(tune.path, path)) {
        emit errorOccurred(tr("No se pudo guardar el audio en «%1».").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    Id clip = kNoId;
    m_project->applyEdit(action, [&](Project& p) {
        clip = addGeneratedAudio(p, path, m_project->player()->positionFrame(), 1.0, track.toStdString());
        return clip != kNoId;
    });
    if (clip == kNoId) {
        emit errorOccurred(tr("No se pudo añadir el audio generado."));
        return false;
    }
    tune.added = true;
    return true;
}

QJsonObject AiController::toEnglish(const QString& text, QStringList& models) const
{
    const QString translator = ai::translationModel(QStringLiteral("es"), QStringLiteral("en"));
    models << translator;
    return {{"type", QLatin1String(ai::protocol::kTranslate)},
            {"model", ai::modelFolder(*ai::findModel(translator))},
            {"texts", QJsonArray{text}}};
}

QVariantList AiController::generatedMusic() const
{
    return tuneList(m_tunes);
}

void AiController::createMusic(const QVariantMap& options)
{
    if (busy() || !m_project)
        return;
    m_musicRequest = {};
    m_musicRequest.description = options.value("style").toString().trimmed();
    m_musicRequest.seconds = options.value("seconds", 60).toDouble();
    m_musicRequest.count = options.value("count", 1).toInt();
    const QString details = options.value("details").toString().simplified();
    if (m_musicRequest.description.isEmpty() && details.isEmpty()) {
        emit errorOccurred(tr("Elige un estilo o describe la música que quieres."));
        return;
    }
    QStringList models{ai::musicModel()};
    m_request = {};
    if (!details.isEmpty())
        m_request = toEnglish(details, models);
    startTask(Task::Music, {}, models);
}

void AiController::startMusic()
{
    // Sin letra ya es instrumental; decirlo además evita coros.
    if (!m_musicRequest.description.contains(QLatin1String("instrumental"), Qt::CaseInsensitive))
        m_musicRequest.description += QStringLiteral(", instrumental");
    setState(Task::Music, tr("Creando la música…"), 0.0);
    m_music.generate(m_musicRequest, tuneFolder());
}

void AiController::onMusic(const QStringList& files)
{
    if (m_task != Task::Music)
        return;
    QStringList old;
    if (!takeTunes(files, m_tunes, old))
        return;
    finishTask();
    emit generatedMusicChanged(); // la interfaz deja de reproducir las anteriores
    for (const QString& path : old)
        QFile::remove(path);
    emit musicCreated();
    emit notice(m_tunes.size() == 1 ? tr("La música está lista en «Crear música».") : tr("Las %1 propuestas están listas en «Crear música».").arg(m_tunes.size()));
}

bool AiController::addGeneratedMusic(int index)
{
    if (!addTune(m_tunes, index, tr("Añadir música creada"), tr("Música")))
        return false;
    emit generatedMusicChanged();
    return true;
}

// --- Efectos de sonido ---

QVariantList AiController::generatedSounds() const
{
    return tuneList(m_sounds);
}

void AiController::createSounds(const QVariantMap& options)
{
    if (busy() || !m_project)
        return;
    const QString text = options.value("text").toString().simplified();
    if (text.isEmpty()) {
        emit errorOccurred(tr("Describe el sonido que quieres."));
        return;
    }
    m_soundRequest = {};
    m_soundRequest.description = text;
    m_soundRequest.seconds = options.value("seconds", 5).toDouble();
    m_soundRequest.count = options.value("count", 1).toInt();
    m_soundRequest.steps = options.value("steps", 30).toInt();
    QStringList models{ai::soundModel()};
    m_request = {};
    if (!options.value("english").toBool())
        m_request = toEnglish(text, models);
    startTask(Task::Sound, {}, models);
}

void AiController::startSounds()
{
    emit soundPromptChanged();
    setState(Task::Sound, tr("Creando el sonido…"), 0.0);
    m_sound.generate(m_soundRequest, tuneFolder());
}

void AiController::onSounds(const QStringList& files)
{
    if (m_task != Task::Sound)
        return;
    QStringList old;
    if (!takeTunes(files, m_sounds, old))
        return;
    finishTask();
    emit generatedSoundsChanged();
    for (const QString& path : old)
        QFile::remove(path);
    emit soundsCreated();
    emit notice(m_sounds.size() == 1 ? tr("El sonido está listo en «Crear efecto de sonido».")
                                     : tr("Los %1 sonidos están listos en «Crear efecto de sonido».").arg(m_sounds.size()));
}

bool AiController::addGeneratedSound(int index)
{
    if (!addTune(m_sounds, index, tr("Añadir efecto de sonido"), tr("Efectos")))
        return false;
    emit generatedSoundsChanged();
    return true;
}

QVariantList AiController::voices() const
{
    const std::pair<const char*, QString> names[] = {
        {"ef_dora", tr("Dora (español, mujer)")},      {"em_alex", tr("Álex (español, hombre)")},
        {"em_santa", tr("Santa (español, hombre)")},   {"af_heart", tr("Heart (inglés, mujer)")},
        {"am_michael", tr("Michael (inglés, hombre)")},
    };
    QVariantList list;
    auto add = [&](const QString& id, const QString& name, const QString& modelId, bool own) {
        const ai::ModelInfo* model = ai::findModel(modelId);
        list.append(QVariantMap{{"id", id}, {"name", name}, {"own", own}, {"model", modelId}, {"installed", model && ai::isModelInstalled(*model)}});
    };
    for (const QFileInfo& f : QDir(voicesFolder()).entryInfoList({QStringLiteral("*.voz")}, QDir::Files, QDir::Name))
        add(QLatin1String(kOwnVoice) + f.completeBaseName(), tr("%1 (voz propia)").arg(f.completeBaseName()), ai::cloneModel(), true);
    for (const auto& [id, name] : names)
        add(QLatin1String(id), name, ai::speechModel(), false);
    add(ai::mexicanVoiceModel(), tr("Claude (español de México)"), ai::mexicanVoiceModel(), false);
    return list;
}

void AiController::learnVoice(const QString& name, const QUrl& sample, bool allowed)
{
    if (busy() || !m_project)
        return;
    static const QRegularExpression forbidden(QStringLiteral(R"([\\/:*?"<>|\x00-\x1f])"));
    QString clean = name.trimmed().remove(forbidden);
    while (clean.endsWith(QLatin1Char('.')))
        clean.chop(1);
    const QString output = voicesFolder() + QLatin1Char('/') + clean + QStringLiteral(".voz");
    if (!allowed)
        emit errorOccurred(tr("Confirma que la voz es tuya o que su dueño te dio permiso."));
    else if (clean.isEmpty())
        emit errorOccurred(tr("Ponle un nombre a la voz."));
    else if (QFile::exists(output))
        emit errorOccurred(tr("Ya hay una voz llamada «%1».").arg(clean));
    else if (!QFile::exists(sample.toLocalFile()))
        emit errorOccurred(tr("No se encontró la grabación."));
    else {
        const ai::ModelInfo* model = ai::findModel(ai::cloneModel());
        m_request = QJsonObject{{"type", QLatin1String(ai::protocol::kLearnVoice)},
                                {"model", ai::modelFolder(*model)},
                                {"media", QDir::toNativeSeparators(sample.toLocalFile())},
                                {"output", QDir::toNativeSeparators(output)}};
        startTask(Task::Learn, {}, {model->id});
    }
}

void AiController::removeVoice(const QString& id)
{
    if (!id.startsWith(QLatin1String(kOwnVoice)))
        return;
    const QString name = id.mid(qsizetype(std::strlen(kOwnVoice)));
    if (!QDir(voicesFolder()).entryList({QStringLiteral("*.voz")}, QDir::Files).contains(name + QStringLiteral(".voz")))
        return;
    if (!QFile::moveToTrash(voicesFolder() + QLatin1Char('/') + name + QStringLiteral(".voz")))
        emit errorOccurred(tr("No se pudo quitar la voz «%1».").arg(name));
    emit modelsChanged();
}

void AiController::speak(const QString& text, const QString& voice, double speed)
{
    if (busy() || !m_project)
        return;
    if (text.trimmed().isEmpty()) {
        emit errorOccurred(tr("Escribe el texto que quieres convertir en voz."));
        return;
    }
    const QString output = generatedFolder() + QStringLiteral("/voz-%1.wav").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    m_atFrame = m_project->player()->positionFrame();
    QStringList models;
    m_request = voiceRequest(text, voice, speed, output, models);
    startTask(Task::Speak, {}, models);
}

QJsonObject AiController::voiceRequest(const QString& text, const QString& voice, double speed, const QString& output, QStringList& models) const
{
    const bool own = voice.startsWith(QLatin1String(kOwnVoice));
    const bool piper = voice == ai::mexicanVoiceModel();
    const ai::ModelInfo* model = ai::findModel(own ? ai::cloneModel() : piper ? voice : ai::speechModel());
    QJsonObject request{{"type", QLatin1String(ai::protocol::kSynthesize)},
                            {"model", ai::modelFolder(*model)},
                            {"text", text},
                            {"voice", voice},
                            {"speed", speed},
                            {"output", QDir::toNativeSeparators(output)}};
    models << model->id;
    if (own) {
        const ai::ModelInfo* whisper = ai::findModel(ai::defaultTranscriptionModel());
        request["engine"] = QStringLiteral("clone");
        request["voiceFile"] = QDir::toNativeSeparators(voicesFolder() + QLatin1Char('/') + voice.mid(qsizetype(std::strlen(kOwnVoice))) + QStringLiteral(".voz"));
        request["whisper"] = ai::modelPath(*whisper);
        models << whisper->id;
    } else if (piper) {
        request["engine"] = QStringLiteral("piper");
    }
    return request;
}

void AiController::translateSubtitles(const QString& from, const QString& to)
{
    if (busy() || !m_project)
        return;
    const QString modelId = ai::translationModel(from, to);
    const Track* track = exportTrack();
    if (modelId.isEmpty() || !track) {
        emit errorOccurred(modelId.isEmpty() ? tr("No hay modelo de traducción para ese par de idiomas.")
                                             : tr("No hay ninguna pista con subtítulos que traducir."));
        return;
    }
    QJsonArray texts;
    for (const Clip& c : track->clips)
        if (c.title && c.enabled)
            texts.append(QString::fromStdString(c.title->text));
    m_sourceTrack = track->id;
    m_trackSuffix = to.toUpper();
    const ai::ModelInfo* model = ai::findModel(modelId);
    m_request = QJsonObject{{"type", QLatin1String(ai::protocol::kTranslate)}, {"model", ai::modelFolder(*model)}, {"texts", texts}};
    startTask(Task::Translate, {}, {modelId});
}

void AiController::separateVoice()
{
    if (busy() || !m_project)
        return;
    const auto ctx = selectedClip([](const Clip& c, const MediaItem& m) { return m.hasAudio && !c.audioDetached; });
    if (!ctx) {
        emit errorOccurred(tr("Selecciona en la línea de tiempo un clip con audio."));
        return;
    }
    m_clip = *ctx;
    const Project& p = m_project->project();
    const MediaItem* media = p.findMedia(p.findClip(ctx->clipId)->mediaId);
    const ai::ModelInfo* model = ai::findModel(ai::separationModel());
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString base = generatedFolder() + QLatin1Char('/') + QFileInfo(QString::fromStdString(media->path)).completeBaseName();
    m_request = QJsonObject{
        {"type", QLatin1String(ai::protocol::kSeparate)},
        {"model", ai::modelPath(*model)},
        {"media", QString::fromStdString(media->path)},
        {"from", qint64(ctx->sourceIn)},
        {"to", qint64(ctx->sourceIn + TimeUs(double(p.settings.frameToTime(ctx->duration)) * ctx->speed))},
        {"vocals", QDir::toNativeSeparators(base + QStringLiteral(" - voz %1.wav").arg(stamp))},
        {"accompaniment", QDir::toNativeSeparators(base + QStringLiteral(" - música %1.wav").arg(stamp))},
    };
    // Se trata como trabajo de una petición (sin cola de medios), pero se comprueba el medio al final.
    m_current = {media->id, QString::fromStdString(media->path), QString::fromStdString(media->name)};
    startTask(Task::Separate, {}, {model->id});
}

// --- Recorte de fondo ---

void AiController::removeBackground(const QString& kind)
{
    if (busy() || !m_project)
        return;
    const auto ctx = selectedClip([&](const Clip&, const MediaItem& m) { return m.hasVideo && !m.isStill; });
    if (!ctx || !m_project->project().trackOfClip(ctx->clipId) || m_project->project().trackOfClip(ctx->clipId)->kind != TrackKind::Video) {
        emit errorOccurred(tr("Selecciona en la línea de tiempo un clip de video."));
        return;
    }
    m_clip = *ctx;
    const Project& p = m_project->project();
    const MediaItem* media = p.findMedia(p.findClip(ctx->clipId)->mediaId);
    const bool general = kind == QLatin1String("general");
    const ai::ModelInfo* model = ai::findModel(general ? ai::generalMatteModel() : ai::portraitMatteModel());
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString output = generatedFolder() + QLatin1Char('/') + QFileInfo(QString::fromStdString(media->path)).completeBaseName()
        + QStringLiteral(" - recorte %1.mp4").arg(stamp);
    m_request = QJsonObject{
        {"type", QLatin1String(ai::protocol::kRemoveBackground)},
        {"model", ai::modelPath(*model)},
        {"kind", general ? QStringLiteral("general") : QStringLiteral("portrait")},
        {"media", QString::fromStdString(media->path)},
        {"from", qint64(ctx->sourceIn)},
        {"to", qint64(ctx->sourceIn + TimeUs(double(p.settings.frameToTime(ctx->duration)) * ctx->speed))},
        {"output", QDir::toNativeSeparators(output)},
    };
    m_current = {media->id, QString::fromStdString(media->path), QString::fromStdString(media->name)};
    startTask(Task::Matte, {}, {model->id});
}

void AiController::localColor(const QString& kind, bool background)
{
    if (busy() || !m_project)
        return;
    m_localColor = background ? 2 : 1;
    removeBackground(kind);
    if (!busy()) // no arrancó (sin selección): no hay nada que marcar
        m_localColor = 0;
}

void AiController::segmentObject(double u, double v)
{
    if (busy() || !m_project)
        return;
    const FramePos playhead = m_project->player()->positionFrame();
    const auto ctx = selectedClip([&](const Clip& c, const MediaItem& m) {
        return m.hasVideo && !m.isStill && playhead >= c.start && playhead < c.end();
    });
    if (!ctx) {
        emit errorOccurred(tr("Selecciona un clip de video y pon el cabezal sobre él."));
        return;
    }
    m_clip = *ctx;
    const Project& p = m_project->project();
    const Clip* c = p.findClip(ctx->clipId);
    const MediaItem* media = p.findMedia(c->mediaId);
    const ai::ModelInfo* model = ai::findModel(ai::segmentationModel());
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    m_request = QJsonObject{
        {"type", QLatin1String(ai::protocol::kSegmentObject)},
        {"model", ai::modelFolder(*model)},
        {"media", QString::fromStdString(media->path)},
        // Todo el clip: desde el clic hacia delante y hacia atrás (al revés, el principio del
        // clip es el final del tramo del medio).
        {"from", qint64(std::min(sourceTimeAt(p.settings, *c, c->start), sourceTimeAt(p.settings, *c, c->end())))},
        {"to", qint64(std::max(sourceTimeAt(p.settings, *c, c->start), sourceTimeAt(p.settings, *c, c->end())))},
        {"at", qint64(sourceTimeAt(p.settings, *c, playhead))},
        {"x", std::clamp(u, 0.0, 1.0)},
        {"y", std::clamp(v, 0.0, 1.0)},
        {"output", QDir::toNativeSeparators(generatedFolder() + QLatin1Char('/')
                                            + QFileInfo(QString::fromStdString(media->path)).completeBaseName()
                                            + QStringLiteral(" - objeto %1.mp4").arg(stamp))},
    };
    m_current = {media->id, QString::fromStdString(media->path), QString::fromStdString(media->name)};
    startTask(Task::Matte, {}, {model->id});
}

void AiController::eraseObject(double u, double v)
{
    if (busy() || !m_project)
        return;
    const FramePos playhead = m_project->player()->positionFrame();
    const auto ctx = selectedClip([&](const Clip& c, const MediaItem& m) {
        return m.hasVideo && !m.isStill && playhead >= c.start && playhead < c.end();
    });
    if (!ctx) {
        emit errorOccurred(tr("Selecciona un clip de video y pon el cabezal sobre él."));
        return;
    }
    const Project& p = m_project->project();
    const Clip* c = p.findClip(ctx->clipId);
    if (c->reverse || c->hasRamp()) {
        emit errorOccurred(tr("Este clip va al revés o tiene una rampa de velocidad: use uno a velocidad constante."));
        return;
    }
    m_clip = *ctx;
    const MediaItem* media = p.findMedia(c->mediaId);
    const ai::ModelInfo* lama = ai::findModel(ai::inpaintModel());
    const ai::ModelInfo* sam = ai::findModel(ai::segmentationModel());
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    // Como al escalar: el tramo del medio que se ve, a su velocidad. El clic va en el instante del cabezal.
    const TimeUs from = ctx->sourceIn;
    const TimeUs to = ctx->sourceIn + TimeUs(double(p.settings.frameToTime(ctx->duration)) * ctx->speed);
    m_request = QJsonObject{
        {"type", QLatin1String(ai::protocol::kEraseObject)},
        {"model", ai::modelPath(*lama)},
        {"segmenter", ai::modelFolder(*sam)},
        {"media", QString::fromStdString(media->path)},
        {"from", qint64(from)},
        {"to", qint64(to)},
        {"at", qint64(std::clamp(sourceTimeAt(p.settings, *c, playhead), from, to))},
        {"x", std::clamp(u, 0.0, 1.0)},
        {"y", std::clamp(v, 0.0, 1.0)},
        {"output", QDir::toNativeSeparators(generatedFolder() + QLatin1Char('/')
                                            + QFileInfo(QString::fromStdString(media->path)).completeBaseName()
                                            + QStringLiteral(" - sin objeto %1.mp4").arg(stamp))},
    };
    m_current = {media->id, QString::fromStdString(media->path), QString::fromStdString(media->name)};
    startTask(Task::Erase, {}, {lama->id, sam->id});
}

// --- Escalado y cámara lenta ---

void AiController::startVideoJob(Task task, const QString& modelId, const char* type, const QString& suffix, int factor)
{
    if (busy() || !m_project)
        return;
    const auto ctx = selectedClip([&](const Clip&, const MediaItem& m) { return m.hasVideo && !m.isStill; });
    if (!ctx) {
        emit errorOccurred(tr("Selecciona en la línea de tiempo un clip de video."));
        return;
    }
    m_clip = *ctx;
    m_factor = factor;
    const Project& p = m_project->project();
    const MediaItem* media = p.findMedia(p.findClip(ctx->clipId)->mediaId);
    const ai::ModelInfo* model = ai::findModel(modelId);
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString output = generatedFolder() + QLatin1Char('/') + QFileInfo(QString::fromStdString(media->path)).completeBaseName()
        + QStringLiteral(" - %1 %2.mp4").arg(suffix, stamp);
    m_request = QJsonObject{
        {"type", QLatin1String(type)},
        {"model", ai::modelPath(*model)},
        {"media", QString::fromStdString(media->path)},
        {"from", qint64(ctx->sourceIn)},
        {"to", qint64(ctx->sourceIn + TimeUs(double(p.settings.frameToTime(ctx->duration)) * ctx->speed))},
        {"scale", factor},
        {"factor", factor},
        {"output", QDir::toNativeSeparators(output)},
    };
    m_current = {media->id, QString::fromStdString(media->path), QString::fromStdString(media->name)};
    startTask(task, {}, {model->id});
}

void AiController::upscale(int scale)
{
    startVideoJob(Task::Upscale, ai::upscaleModel(), ai::protocol::kUpscale, QStringLiteral("x%1").arg(scale), scale == 4 ? 4 : 2);
}

void AiController::slowMotion(int factor)
{
    factor = std::clamp(factor, 2, 8);
    startVideoJob(Task::SlowMotion, ai::interpolationModel(), ai::protocol::kInterpolate, QStringLiteral("lento x%1").arg(factor), factor);
}

// --- Seguimiento y reencuadre ---

void AiController::trackMotion(bool scaleRotation)
{
    if (busy() || !m_project)
        return;
    const FramePos playhead = m_project->player()->positionFrame();
    const auto ctx = selectedClip([&](const Clip& c, const MediaItem& m) {
        return m.hasVideo && !m.isStill && !c.masks.empty() && playhead >= c.start && playhead < c.end() - 1;
    });
    if (!ctx) {
        emit errorOccurred(tr("Selecciona un clip de video con una máscara (la región que se seguirá) y pon el cabezal sobre él."));
        return;
    }
    m_clip = *ctx;
    const Project& p = m_project->project();
    const Clip* c = p.findClip(ctx->clipId);
    const MediaItem* media = p.findMedia(c->mediaId);
    m_trackStartRel = playhead - c->start;
    const Mask& mask = c->masks.front();
    const double w = std::clamp(mask.width.at(m_trackStartRel), 0.02, 1.0), h = std::clamp(mask.height.at(m_trackStartRel), 0.02, 1.0);
    m_request = QJsonObject{
        {"type", QLatin1String(ai::protocol::kTrack)},
        {"media", QString::fromStdString(media->path)},
        {"from", qint64(sourceTimeAt(p.settings, *c, playhead))},
        {"to", qint64(sourceTimeAt(p.settings, *c, c->end()))},
        {"region", QJsonArray{mask.x.at(m_trackStartRel), mask.y.at(m_trackStartRel), w, h, mask.rotation.at(m_trackStartRel)}},
        {"scaleRotation", scaleRotation},
    };
    m_trackScaleRotation = scaleRotation;
    m_current = {media->id, QString::fromStdString(media->path), QString::fromStdString(media->name)};
    startTask(Task::Track, {}, {});
}

void AiController::trackPlane()
{
    if (busy() || !m_project)
        return;
    const FramePos playhead = m_project->player()->positionFrame();
    const auto ctx = selectedClip([&](const Clip& c, const MediaItem& m) {
        return m.hasVideo && !c.adjustment && !c.isCompound() && playhead >= c.start && playhead < c.end();
    });
    const Project& p = m_project->project();
    const Track* overlayTrackPtr = ctx ? p.trackOfClip(ctx->clipId) : nullptr;
    if (!ctx || !overlayTrackPtr || overlayTrackPtr->kind != TrackKind::Video) {
        emit errorOccurred(tr("Selecciona el clip de imagen o de video que se pegará al plano y pon el cabezal sobre él."));
        return;
    }
    // El fondo: el clip de video que se ve justo debajo, en el cabezal.
    const Clip* background = nullptr;
    const MediaItem* backgroundMedia = nullptr;
    const int overlayTrack = int(overlayTrackPtr - p.videoTracks.data());
    for (int ti = overlayTrack - 1; ti >= 0 && !background; --ti)
        for (const Clip& c : p.videoTracks[size_t(ti)].clips) {
            const MediaItem* m = c.isGenerated() || c.freeze || c.isCompound() ? nullptr : p.findMedia(c.mediaId);
            if (c.enabled && m && m->hasVideo && !m->isStill && playhead >= c.start && playhead < c.end() - 1) {
                background = &c;
                backgroundMedia = m;
                break;
            }
        }
    if (!background) {
        emit errorOccurred(tr("Debajo del clip, en el cabezal, tiene que haber un clip de video con el plano que se seguirá."));
        return;
    }
    m_clip = *ctx;
    const Clip& overlay = *p.findClip(ctx->clipId);
    const ProjectSettings& s = p.settings;
    const FramePos rel = playhead - overlay.start;
    // Esquinas de partida en píxeles del lienzo: las del clavado actual o las del rectángulo del clip.
    double corners[8];
    if (overlay.pin.active()) {
        const auto k = overlay.pin.at(rel);
        for (int i = 0; i < 4; ++i) {
            corners[2 * i] = k[size_t(2 * i)] * s.width;
            corners[2 * i + 1] = k[size_t(2 * i + 1)] * s.height;
        }
    } else {
        const LayerSpot spot = layerSpot(p, overlay, rel);
        const double u[4] = {0, 1, 1, 0}, v[4] = {0, 0, 1, 1};
        for (int i = 0; i < 4; ++i)
            std::tie(corners[2 * i], corners[2 * i + 1]) = spot.toCanvas(u[i], v[i]);
    }
    const LayerSpot under = layerSpot(p, *background, playhead - background->start);
    QJsonArray quad;
    for (int i = 0; i < 4; ++i) {
        const auto [u, v] = under.toMedia(corners[2 * i], corners[2 * i + 1]);
        quad.append(u);
        quad.append(v);
    }
    m_planeBackground = background->id;
    m_trackStartRel = rel;
    const FramePos until = std::min(overlay.end(), background->end());
    m_request = QJsonObject{
        {"type", QLatin1String(ai::protocol::kTrackPlane)},
        {"media", QString::fromStdString(backgroundMedia->path)},
        {"from", qint64(sourceTimeAt(s, *background, playhead))},
        {"to", qint64(sourceTimeAt(s, *background, until))},
        {"quad", quad},
    };
    m_current = {backgroundMedia->id, QString::fromStdString(backgroundMedia->path), QString::fromStdString(backgroundMedia->name)};
    startTask(Task::Plane, {}, {});
}

void AiController::tagByContent()
{
    if (busy() || !m_project)
        return;
    const Project& p = m_project->project();
    std::set<Id> wanted;
    for (Id clip : m_project->selectedClips())
        if (const Clip* c = p.findClip(clip); c && !c->isGenerated())
            wanted.insert(c->mediaId);
    std::vector<MediaJob> jobs;
    for (const MediaItem& m : p.media) {
        const bool picked = wanted.empty() ? m.contentTags.empty() : wanted.contains(m.id);
        if (picked && m.hasVideo)
            jobs.push_back({m.id, QString::fromStdString(m.path), QString::fromStdString(m.name)});
    }
    if (jobs.empty()) {
        emit notice(wanted.empty() ? tr("Todos los medios ya tienen etiquetas de contenido. Selecciona clips para volver a etiquetar sus medios.")
                                   : tr("Los clips seleccionados no tienen imagen que etiquetar."));
        return;
    }
    m_tagged = 0;
    m_taggedMedia = 0;
    startTask(Task::Tags, std::move(jobs), {ai::tagModel()});
}

void AiController::autoReframe(const QString& aspect, bool zoom)
{
    if (busy() || !m_project)
        return;
    const auto ctx = selectedClip([](const Clip&, const MediaItem& m) { return m.hasVideo && !m.isStill; });
    if (!ctx) {
        emit errorOccurred(tr("Selecciona en la línea de tiempo un clip de video."));
        return;
    }
    m_clip = *ctx;
    m_aspect = aspect;
    m_reframeZoom = zoom;
    const Project& p = m_project->project();
    const MediaItem* media = p.findMedia(p.findClip(ctx->clipId)->mediaId);
    const ai::ModelInfo* modnet = ai::findModel(ai::portraitMatteModel());
    m_request = QJsonObject{
        {"type", QLatin1String(ai::protocol::kSubjectCenters)},
        {"media", QString::fromStdString(media->path)},
        {"from", qint64(ctx->sourceIn)},
        {"to", qint64(ctx->sourceIn + TimeUs(double(p.settings.frameToTime(ctx->duration)) * ctx->speed))},
        {"step", qint64(250'000)},
        {"model", ai::modelPath(*modnet)},
    };
    m_current = {media->id, QString::fromStdString(media->path), QString::fromStdString(media->name)};
    startTask(Task::Reframe, {}, {modnet->id});
}

// --- Edición por texto ---

void AiController::rebuildWords()
{
    m_words = m_project ? timelineWords(m_project->project()) : std::vector<TimedWord>{};
    m_wordsList.clear();
    m_wordsList.reserve(qsizetype(m_words.size()));
    const ProjectSettings settings = m_project ? m_project->project().settings : ProjectSettings{};
    for (const TimedWord& w : m_words) {
        m_wordsList.append(QVariantMap{
            {"text", QString::fromStdString(w.text)},
            {"start", toSeconds(w.start)},
            {"end", toSeconds(w.end)},
            {"startFrame", qint64(settings.timeToFrame(w.start))},
            {"endFrame", qint64(settings.timeToFrame(w.end))},
        });
    }
    m_untranscribed = !audibleMedia(true).empty();
    emit wordsChanged();
}

int AiController::wordAt(qint64 frame) const
{
    if (!m_project)
        return -1;
    const TimeUs t = m_project->project().settings.frameToTime(frame);
    // La última palabra que empieza antes del instante, si aún no ha terminado.
    const auto it = std::upper_bound(m_words.begin(), m_words.end(), t, [](TimeUs v, const TimedWord& w) { return v < w.start; });
    if (it == m_words.begin())
        return -1;
    const auto prev = std::prev(it);
    return t < prev->end ? int(prev - m_words.begin()) : -1;
}

void AiController::deleteWords(int first, int last)
{
    if (!m_project || m_words.empty())
        return;
    first = std::clamp(first, 0, int(m_words.size()) - 1);
    last = std::clamp(last, 0, int(m_words.size()) - 1);
    if (last < first)
        std::swap(first, last);
    const std::vector<TimedWord> selected(m_words.begin() + first, m_words.begin() + last + 1);
    const FrameRange range = wordsRange(m_project->project(), selected);
    m_project->applyEdit(tr("Eliminar texto"), [&](Project& p) { return edit::removeRanges(p, {range}) > 0; });
}

// --- SRT ---

bool AiController::importSrt(const QUrl& file)
{
    if (!m_project)
        return false;
    QFile in(file.toLocalFile());
    if (!in.open(QIODevice::ReadOnly)) {
        emit errorOccurred(tr("No se pudo abrir %1").arg(QDir::toNativeSeparators(file.toLocalFile())));
        return false;
    }
    const auto cues = parseSrt(in.readAll().toStdString());
    if (cues.empty()) {
        emit errorOccurred(tr("El archivo no contiene subtítulos válidos (SubRip .srt)."));
        return false;
    }
    const std::string name = QFileInfo(file.toLocalFile()).completeBaseName().toStdString();
    m_project->applyEdit(tr("Importar subtítulos"), [&](Project& p) {
        return edit::addSubtitleTrack(p, cues, subtitleStyle(), name) != kNoId;
    });
    emit notice(tr("Se importaron %n subtítulos.", nullptr, int(cues.size())));
    return true;
}

const Track* AiController::exportTrack() const
{
    const Project& p = m_project->project();
    for (Id id : m_project->selectedClips())
        if (const Clip* c = p.findClip(id); c && c->title)
            return p.trackOfClip(id);
    for (auto it = p.videoTracks.rbegin(); it != p.videoTracks.rend(); ++it)
        if (std::any_of(it->clips.begin(), it->clips.end(), [](const Clip& c) { return c.title.has_value(); }))
            return &*it;
    return nullptr;
}

bool AiController::hasSubtitleTrack() const
{
    return m_project && exportTrack();
}

bool AiController::exportSrt(const QUrl& file)
{
    if (!m_project)
        return false;
    const Track* track = exportTrack();
    if (!track) {
        emit errorOccurred(tr("No hay ninguna pista con subtítulos o títulos que exportar."));
        return false;
    }
    QSaveFile out(file.toLocalFile());
    const QByteArray data = QByteArray::fromStdString(toSrt(cuesOfTrack(m_project->project(), *track)));
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
        emit errorOccurred(tr("No se pudo guardar %1").arg(QDir::toNativeSeparators(file.toLocalFile())));
        return false;
    }
    emit notice(tr("Subtítulos de la pista %1 exportados.").arg(QString::fromStdString(track->name)));
    return true;
}
