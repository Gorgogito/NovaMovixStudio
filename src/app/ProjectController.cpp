#include "ProjectController.h"

#include "ScriptHost.h"
#include "ofx/OfxHost.h"
#include "ai/AudioSync.h"

#include "EasingNames.h"
#include "EffectNames.h"
#include "LibraryPreviews.h"

#include "core/Edits.h"
#include "core/MediaSearch.h"
#include "core/Transitions.h"
#include "core/Otio.h"
#include "core/Shapes.h"
#include "render/GraphicsRenderer.h"
#include "core/Timeline.h"
#include "core/ProjectFile.h"
#include "engine/MediaImport.h"
#include "engine/MotionAnalysis.h"
#include "engine/Proxy.h"
#include "export/Exporter.h"
#include "media/MediaInfo.h"

#include <QColor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>

#include <algorithm>
#include <map>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>

#include <cmath>
#include <tuple>

using namespace movix;
using namespace movix::core;

namespace {

std::vector<Id> toIds(const QVariantList& list)
{
    std::vector<Id> ids;
    for (const QVariant& v : list)
        ids.push_back(Id(v.toLongLong()));
    return ids;
}

// Títulos incluidos (luego, en la numeración de las plantillas, van las del usuario).
int builtinTitles() { return int(movix::core::titleTemplates().size()); }

// Pone en el clip las animaciones de una plantilla.
void applyTemplateAnimations(movix::core::Project& p, movix::core::Id clip, const TemplateStore::Title& t)
{
    for (size_t i = 0; i < t.animations.size(); ++i) {
        const auto& a = t.animations[i];
        if (!a.type.empty())
            movix::core::edit::setAnimation(p, clip, movix::core::AnimationSlot(i), a.type,
                                            a.seconds > 0 ? p.settings.framesIn(movix::TimeUs(a.seconds * movix::kUsPerSecond)) : 0);
    }
}

const Track* firstUnlocked(const std::vector<Track>& tracks)
{
    for (const Track& t : tracks)
        if (!t.locked)
            return &t;
    return nullptr;
}

} // namespace

ProjectController::ProjectController(QObject* parent)
    : QObject(parent)
    , m_player(std::make_unique<playback::TimelinePlayer>())
    , m_sourcePlayer(std::make_unique<playback::TimelinePlayer>())
    , m_exporter([this] { return m_snapshot; })
{
    m_autosaveTimer.setInterval(30'000);
    connect(&m_autosaveTimer, &QTimer::timeout, this, &ProjectController::autosave);
    m_autosaveTimer.start();
    refresh();
    reloadScripts();
    movix::ofx::Registry::instance().setExtraDirs({ofxFolder().toStdString()}); // se buscan al pedirlos
    m_linkedEditing = QSettings().value(QStringLiteral("edicion/vinculo"), true).toBool();
    m_proxies->enabled = QSettings().value(QStringLiteral("vista/proxies"), true).toBool();
    // El reproductor lee el proxy de un medio si está listo y se usan (desde su hilo).
    m_player->setPathMapper([index = m_proxies](const MediaItem& m) {
        std::lock_guard lock(index->mutex);
        if (index->enabled)
            if (auto it = index->ready.find(m.path); it != index->ready.end())
                return it->second;
        return m.path;
    });
}

ProjectController::~ProjectController() = default;

// --- Estado ---

QString ProjectController::projectName() const
{
    return m_fileUrl.isEmpty() ? tr("Sin título") : QFileInfo(m_fileUrl.toLocalFile()).completeBaseName();
}

QString ProjectController::frameRateText() const
{
    const Rational r = project().settings.frameRate;
    const double v = r.value();
    return r.den == 1 ? QString::number(r.num) : QLocale().toString(v, 'f', 3);
}

QVariantList ProjectController::selection() const
{
    QVariantList list;
    for (Id id : m_selection)
        list.append(qint64(id));
    return list;
}

QString ProjectController::timecode(qint64 frame) const
{
    const Rational r = project().settings.frameRate;
    const qint64 fpsInt = std::max<qint64>(1, std::llround(r.value()));
    const TimeUs t = project().settings.frameToTime(std::max<qint64>(0, frame));
    const qint64 secs = t / kUsPerSecond;
    // Fotograma dentro del segundo, a partir del tiempo real (correcto también a 29,97).
    const qint64 ff = std::min(fpsInt - 1, (frame - project().settings.timeToFrame(secs * kUsPerSecond)));
    return QStringLiteral("%1:%2:%3:%4")
        .arg(secs / 3600, 2, 10, QLatin1Char('0'))
        .arg((secs / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(secs % 60, 2, 10, QLatin1Char('0'))
        .arg(std::max<qint64>(0, ff), 2, 10, QLatin1Char('0'));
}

// --- Núcleo de las ediciones ---

bool ProjectController::apply(const QString& text, const std::function<bool(Project&)>& edit, const QString& mergeKey)
{
    if (!m_history.apply(text.toStdString(), edit, mergeKey.toStdString()))
        return false;
    refresh();
    return true;
}

void ProjectController::setMediaFilter(const QString& query)
{
    if (query == m_media.filter())
        return;
    m_media.setFilter(query, project());
    emit mediaFilterChanged();
}

void ProjectController::updateMediaTags()
{
    std::map<std::string, std::pair<int, std::string>> count; // clave sin acentos → usos y la etiqueta tal como se escribió
    for (const MediaItem& m : project().media)
        for (const auto* list : {&m.tags, &m.contentTags})
            for (const std::string& t : *list) {
                auto& entry = count[foldForSearch(t)];
                ++entry.first;
                entry.second = t;
            }
    std::vector<std::pair<int, std::string>> sorted;
    for (const auto& [key, entry] : count)
        sorted.push_back({-entry.first, entry.second});
    std::sort(sorted.begin(), sorted.end());
    QStringList next;
    for (const auto& s : sorted)
        next.append(QString::fromStdString(s.second));
    if (next != m_mediaTags) {
        m_mediaTags = next;
        emit mediaTagsChanged();
    }
}

bool ProjectController::setMediaTags(const QVariantList& mediaIds, const QString& text, bool add)
{
    const std::vector<std::string> typed = splitTags(text.toStdString());
    return apply(tr("Etiquetas de los medios"), [&](Project& p) {
        bool changed = false;
        for (const QVariant& v : mediaIds) {
            const MediaItem* m = p.findMedia(Id(v.toLongLong()));
            if (!m)
                continue;
            std::vector<std::string> tags = add ? m->tags : std::vector<std::string>{};
            tags.insert(tags.end(), typed.begin(), typed.end());
            changed = edit::setMediaTags(p, m->id, tags) || changed;
        }
        return changed;
    });
}

QString ProjectController::mediaTagsText(qint64 mediaId) const
{
    const MediaItem* m = project().findMedia(Id(mediaId));
    QStringList tags;
    if (m)
        for (const std::string& t : m->tags)
            tags.append(QString::fromStdString(t));
    return tags.join(QStringLiteral(", "));
}

void ProjectController::refresh()
{
    const bool settingsChangedNow = !m_snapshot || !(m_snapshot->settings == project().settings);
    m_snapshot = std::make_shared<const Project>(project());
    // La selección solo puede contener clips que existen.
    for (auto it = m_selection.begin(); it != m_selection.end();)
        it = project().findClip(*it) ? std::next(it) : m_selection.erase(it);
    m_media.setMissing(m_missing);
    m_media.sync(project());
    updateMissing();
    updateMediaTags();
    m_tracks.sync(project());
    m_clips.sync(project(), m_selection);
    checkFaceCoverage();
    if (m_multicamView) { // solo la vista previa: la exportación usa m_snapshot
        auto preview = std::make_shared<Project>(*m_snapshot);
        preview->multicamGrid = true;
        m_player->setProject(preview);
    } else {
        m_player->setProject(m_snapshot);
    }
    emit historyChanged();
    emit timelineChanged();
    emit selectionChanged();
    if (settingsChangedNow)
        emit settingsChanged();
}

void ProjectController::resetTo(Project project, const QUrl& url, const QStringList& missing)
{
    m_missing = QSet<QString>(missing.begin(), missing.end());
    m_voiceover.interrupt(); // la grabación pertenecía al proyecto anterior
    m_recording.interrupt();
    m_player->pause();
    m_player->seek(0);
    m_selection.clear();
    m_history.reset(std::move(project));
    m_fileUrl = url;
    m_autosavedRevision = m_history.revision();
    refresh();
    emit projectOpened();
    emit fileChanged();
    queueProxies();
}

void ProjectController::undo()
{
    if (m_history.undo())
        refresh();
}

void ProjectController::redo()
{
    if (m_history.redo())
        refresh();
}

void ProjectController::endInteraction()
{
    m_history.breakMerge();
}

// --- Proyecto ---

void ProjectController::newProject()
{
    resetTo(Project::createDefault(), QUrl());
    m_autosaves.discard();
}

QStringList ProjectController::adoptOrientation(LoadResult& result)
{
    QStringList names;
    if (!result.project || result.version >= kOrientationFormatVersion)
        return names;
    for (MediaItem& m : result.project->media) {
        if (!m.hasVideo)
            continue;
        if (const auto info = media::probe(m.path); info && info->video && info->video->reoriented) {
            m.width = info->video->width;
            m.height = info->video->height;
            names.append(QString::fromStdString(m.name));
        }
    }
    return names;
}

void ProjectController::reportLoad(const QStringList& reoriented)
{
    // Todo en un solo mensaje: el aviso solo muestra el último.
    QStringList problems;
    if (!reoriented.isEmpty())
        problems.append(tr("Estos medios se ven ahora con la orientación con que se grabaron:\n%1\n"
                           "Si en este proyecto había girado sus clips a mano, quite ese giro. Revise también las máscaras, "
                           "los seguimientos y los recortes hechos sobre ellos.")
                            .arg(reoriented.join(QLatin1Char('\n'))));
    if (!problems.isEmpty())
        emit errorOccurred(problems.join(QStringLiteral("\n\n")));
    if (!m_missingFiles.isEmpty())
        emit missingFilesFound();
}

bool ProjectController::openProject(const QUrl& url)
{
    LoadResult result = loadProjectFile(url.toLocalFile());
    if (!result.project) {
        emit errorOccurred(result.error);
        if (!QFileInfo::exists(url.toLocalFile()))
            rememberProject(url.toLocalFile(), false);
        return false;
    }
    const QStringList reoriented = adoptOrientation(result);
    resetTo(*result.project, url, result.missingMedia);
    m_autosaves.discard();
    rememberProject(url.toLocalFile());
    reportLoad(reoriented);
    return true;
}

bool ProjectController::save()
{
    if (m_fileUrl.isEmpty())
        return false;
    return saveAs(m_fileUrl);
}

bool ProjectController::saveAs(const QUrl& url)
{
    QString path = url.toLocalFile();
    if (QFileInfo(path).suffix().compare(QLatin1String(kProjectExtension), Qt::CaseInsensitive) != 0)
        path += QLatin1Char('.') + QLatin1String(kProjectExtension);
    m_versions.keep(path); // lo que se va a sobrescribir
    QString error;
    if (!saveProjectFile(project(), path, &error)) {
        emit errorOccurred(tr("No se pudo guardar el proyecto: %1").arg(error));
        return false;
    }
    m_history.markClean();
    m_fileUrl = QUrl::fromLocalFile(path);
    rememberProject(path);
    m_autosaves.discard();
    emit fileChanged();
    emit historyChanged();
    return true;
}

QString ProjectController::colorMode() const
{
    switch (project().settings.colorMode) {
    case ColorMode::PQ: return QStringLiteral("pq");
    case ColorMode::HLG: return QStringLiteral("hlg");
    case ColorMode::SDR: break;
    }
    return QStringLiteral("sdr");
}

void ProjectController::setColorMode(const QString& mode)
{
    const ColorMode m = mode == QLatin1String("pq") ? ColorMode::PQ : mode == QLatin1String("hlg") ? ColorMode::HLG : ColorMode::SDR;
    apply(tr("Espacio de color del proyecto"), [&](Project& p) { return edit::setColorMode(p, m); });
}

void ProjectController::setLinearLight(bool on)
{
    apply(tr("Composición en luz lineal"), [&](Project& p) { return edit::setLinearLight(p, on); });
}

void ProjectController::setProjectSettings(int width, int height, int fpsNum, int fpsDen)
{
    apply(tr("Configuración del proyecto"), [&](Project& p) {
        const bool a = edit::setResolution(p, width, height);
        const bool b = edit::setFrameRate(p, {fpsNum, std::max(1, fpsDen)});
        return a || b;
    });
}

// --- Fotogramas ---

bool ProjectController::freezeFrame(double seconds)
{
    const Project& p = project();
    const FramePos at = m_player->positionFrame();
    const FramePos frames = std::max<FramePos>(1, p.settings.framesIn(fromSeconds(seconds)));
    // El clip seleccionado bajo el cabezal o, si no hay, el video de más arriba que se ve ahí.
    auto usable = [&](const Clip& c) {
        const MediaItem* m = c.isGenerated() ? nullptr : p.findMedia(c.mediaId);
        return m && !m->isStill && !c.freeze && at >= c.start && at < c.end();
    };
    Id target = kNoId;
    for (const Track& t : p.videoTracks) {
        if (t.locked)
            continue;
        for (const Clip& c : t.clips) {
            if (!usable(c))
                continue;
            if (m_selection.contains(c.id)) {
                target = c.id;
                break;
            }
            if (!t.hidden && c.enabled)
                target = c.id; // las pistas van de abajo arriba
        }
        if (target != kNoId && m_selection.contains(target))
            break;
    }
    if (target == kNoId) {
        emit errorOccurred(tr("Para congelar un fotograma, coloca el cabezal sobre un clip de video."));
        return false;
    }
    Id frozen = kNoId;
    const bool ok = apply(tr("Congelar fotograma"), [&](Project& project) {
        frozen = edit::freezeFrame(project, target, at, frames);
        return frozen != kNoId;
    });
    if (ok) {
        m_selection = {frozen};
        m_clips.sync(project(), m_selection);
        emit selectionChanged();
    }
    return ok;
}

void ProjectController::setClipFlip(qint64 clipId, bool flipX, bool flipY)
{
    apply(tr("Voltear"), [&](Project& p) { return edit::setClipFlip(p, Id(clipId), flipX, flipY); });
}

QUrl ProjectController::suggestedFrameFile() const
{
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    QString time = timecode(m_player->positionFrame());
    time.replace(QLatin1Char(':'), QLatin1Char('-')).replace(QLatin1Char(';'), QLatin1Char('-'));
    return QUrl::fromLocalFile(QDir(folder).filePath(QStringLiteral("%1 %2.png").arg(projectName(), time)));
}

void ProjectController::saveFrame(const QUrl& url)
{
    QString path = url.toLocalFile();
    if (path.isEmpty())
        return;
    if (QFileInfo(path).suffix().isEmpty())
        path += QStringLiteral(".png");
    // Una copia de la línea de tiempo: se compone en segundo plano sin detener la edición.
    auto snapshot = std::make_shared<const Project>(project());
    const FramePos frame = m_player->positionFrame();
    QPointer<ProjectController> self(this);
    QThreadPool::globalInstance()->start([self, snapshot, frame, path] {
        QString error;
        const bool ok = exporting::saveFrameImage(*snapshot, frame, path, &error);
        if (!self)
            return;
        QMetaObject::invokeMethod(self.data(), [self, ok, error, path] {
            if (!self)
                return;
            if (ok)
                emit self->notice(tr("Fotograma guardado en «%1».").arg(QDir::toNativeSeparators(path)));
            else
                emit self->errorOccurred(error);
        }, Qt::QueuedConnection);
    });
}

// --- OpenTimelineIO ---

void ProjectController::importOtio(const QUrl& url)
{
    const QString path = url.toLocalFile();
    if (path.isEmpty())
        return;
    ++m_importing;
    emit importingChanged();
    // Se sondean todos sus medios: en segundo plano, como al importarlos.
    QThreadPool::globalInstance()->start([this, path, url] {
        auto result = std::make_shared<otio::ImportResult>(otio::importFile(path, [](const std::string& media) {
            return engine::probeMediaItem(media);
        }));
        QMetaObject::invokeMethod(this, [this, url, result] {
            if (result->project) {
                resetTo(std::move(*result->project), QUrl(), result->missingMedia);
                m_history.markDirty(); // aún no tiene archivo de proyecto
                emit historyChanged();
                m_autosaves.discard();
                QStringList problems;
                if (!result->warnings.isEmpty())
                    problems.append(tr("Algunos elementos no se importaron:\n%1").arg(result->warnings.join(QLatin1Char('\n'))));
                if (problems.isEmpty())
                    emit notice(tr("Línea de tiempo importada de «%1».").arg(QFileInfo(url.toLocalFile()).fileName()));
                else
                    emit errorOccurred(problems.join(QStringLiteral("\n\n")));
                if (!m_missingFiles.isEmpty())
                    emit missingFilesFound();
            } else {
                emit errorOccurred(tr("No se pudo importar la línea de tiempo: %1").arg(result->error));
            }
            if (--m_importing == 0)
                finishImport();
            emit importingChanged();
        }, Qt::QueuedConnection);
    });
}

bool ProjectController::exportOtio(const QUrl& url)
{
    QString path = url.toLocalFile();
    if (QFileInfo(path).suffix().compare(QLatin1String(otio::kOtioExtension), Qt::CaseInsensitive) != 0)
        path += QLatin1Char('.') + QLatin1String(otio::kOtioExtension);
    QString error;
    bool titles = false;
    const auto writeTitle = [&titles](const TitleStyle& style, int width, int height, const QString& image) {
        titles = true;
        return render::writeTitlePng(style, width, height, image);
    };
    if (!otio::exportFile(project(), path, &error, writeTitle)) {
        emit errorOccurred(tr("No se pudo exportar la línea de tiempo: %1").arg(error));
        return false;
    }
    QString message = tr("Línea de tiempo exportada a «%1». Los efectos de imagen (color, máscaras, transformaciones…) no se incluyen.")
                          .arg(QFileInfo(path).fileName());
    if (titles)
        message += QLatin1Char(' ') + tr("Para otros editores, los títulos van como imágenes en la carpeta «%1».")
                                          .arg(QFileInfo(otio::titleImagesFolder(path)).fileName());
    emit notice(message);
    return true;
}

// --- Plantillas propias ---

QStringList ProjectController::projectTemplates() const
{
    QStringList names;
    for (const auto& t : m_templates.projects())
        names.append(t.name);
    return names;
}

bool ProjectController::saveTitleTemplate(qint64 clipId, const QString& name)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c || !c->title)
        return false;
    const auto& s = project().settings;
    TemplateStore::Title t;
    t.name = name;
    t.style = *c->title;
    t.style.wordTimes.clear(); // son los de lo que se dijo en este clip
    t.x = c->transform.x.at(0);
    t.y = c->transform.y.at(0);
    t.scale = c->transform.scale.at(0);
    t.rotation = c->transform.rotation.at(0);
    t.opacity = c->transform.opacity.at(0);
    t.seconds = toSeconds(s.frameToTime(c->duration));
    t.fadeIn = toSeconds(s.frameToTime(c->fadeIn));
    t.fadeOut = toSeconds(s.frameToTime(c->fadeOut));
    for (size_t i = 0; i < t.animations.size(); ++i) {
        const ClipAnimation& a = c->animations[i];
        if (a.active())
            t.animations[i] = {a.type, toSeconds(s.frameToTime(a.frames))};
    }
    QString error;
    if (!m_templates.addTitle(t, &error)) {
        emit errorOccurred(tr("No se pudo guardar la plantilla: %1").arg(error));
        return false;
    }
    emit templatesChanged();
    emit notice(tr("Plantilla de título «%1» guardada: está en la pestaña Títulos.").arg(name.trimmed()));
    return true;
}

void ProjectController::removeTitleTemplate(int presetIndex)
{
    if (m_templates.removeTitle(presetIndex - builtinTitles()))
        emit templatesChanged();
}

bool ProjectController::saveProjectTemplate(const QString& name)
{
    QString error;
    if (!m_templates.saveProject(project(), name, &error)) {
        emit errorOccurred(tr("No se pudo guardar la plantilla: %1").arg(error));
        return false;
    }
    emit templatesChanged();
    emit notice(tr("Plantilla de proyecto «%1» guardada: está en Archivo → Nuevo desde plantilla.").arg(name.trimmed()));
    return true;
}

void ProjectController::removeProjectTemplate(const QString& name)
{
    if (m_templates.removeProject(name))
        emit templatesChanged();
}

bool ProjectController::newFromTemplate(const QString& name)
{
    LoadResult result = m_templates.loadProject(name);
    if (!result.project) {
        emit errorOccurred(result.error);
        return false;
    }
    const QStringList reoriented = adoptOrientation(result);
    resetTo(*result.project, QUrl()); // sin archivo: guardarlo no pisa la plantilla
    m_history.markDirty();
    emit historyChanged();
    m_autosaves.discard();
    reportLoad(reoriented);
    return true;
}

// --- Proxies ---

QString ProjectController::proxyFolder() const
{
    return qEnvironmentVariableIsSet("MOVIX_PROXY_DIR") ? qEnvironmentVariable("MOVIX_PROXY_DIR")
                                                       : QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/proxies");
}

bool ProjectController::useProxies() const
{
    std::lock_guard lock(m_proxies->mutex);
    return m_proxies->enabled;
}

void ProjectController::setUseProxies(bool on)
{
    {
        std::lock_guard lock(m_proxies->mutex);
        if (m_proxies->enabled == on)
            return;
        m_proxies->enabled = on;
    }
    QSettings().setValue(QStringLiteral("vista/proxies"), on);
    ++m_proxyRevision;
    emit proxiesChanged();
    refresh(); // el visor vuelve a leer con el archivo que toque
}

QString ProjectController::proxyState(qint64 mediaId) const
{
    const MediaItem* m = project().findMedia(Id(mediaId));
    if (!m)
        return {};
    if (auto it = m_proxyBuilding.find(m->path); it != m_proxyBuilding.end())
        return QString::number(it->second);
    std::lock_guard lock(m_proxies->mutex);
    return m_proxies->ready.count(m->path) ? QStringLiteral("ready") : QString();
}

void ProjectController::queueProxies()
{
    const std::string dir = proxyFolder().toStdString();
    bool changed = false;
    for (const MediaItem& m : project().media) {
        if (!m.hasVideo || m.isStill || m_proxyBuilding.count(m.path) || m_missing.contains(QString::fromStdString(m.path)))
            continue;
        {
            std::lock_guard lock(m_proxies->mutex);
            if (m_proxies->ready.count(m.path))
                continue;
        }
        const std::string proxy = engine::proxyPathFor(dir, m);
        if (QFileInfo::exists(QString::fromStdString(proxy))) { // de una sesión anterior
            std::lock_guard lock(m_proxies->mutex);
            m_proxies->ready[m.path] = proxy;
            changed = true;
        } else if (engine::needsProxy(m)) {
            startProxy(m);
        }
    }
    if (changed) {
        ++m_proxyRevision;
        emit proxiesChanged();
        refresh();
    }
}

void ProjectController::createProxy(qint64 mediaId)
{
    if (const MediaItem* m = project().findMedia(Id(mediaId)); m && m->hasVideo && !m->isStill && !m_proxyBuilding.count(m->path))
        startProxy(*m);
}

void ProjectController::removeProxy(qint64 mediaId)
{
    const MediaItem* m = project().findMedia(Id(mediaId));
    if (!m)
        return;
    std::string proxy;
    {
        std::lock_guard lock(m_proxies->mutex);
        auto it = m_proxies->ready.find(m->path);
        if (it == m_proxies->ready.end())
            return;
        proxy = it->second;
        m_proxies->ready.erase(it);
    }
    refresh(); // primero deja de leerse; el archivo se borra cuando el lector lo suelta
    QTimer::singleShot(2000, this, [proxy] { QFile::remove(QString::fromStdString(proxy)); });
    ++m_proxyRevision;
    emit proxiesChanged();
}

void ProjectController::startProxy(const MediaItem& media)
{
    m_proxyBuilding[media.path] = 0;
    m_proxyQueue.push_back(media);
    ++m_proxyRevision;
    emit proxiesChanged();
    runNextProxy();
}

void ProjectController::runNextProxy()
{
    // De uno en uno: cada proxy ya usa todos los núcleos.
    if (m_proxyRunning || m_proxyQueue.empty())
        return;
    m_proxyRunning = true;
    const MediaItem media = m_proxyQueue.front();
    m_proxyQueue.erase(m_proxyQueue.begin());
    const std::string out = engine::proxyPathFor(proxyFolder().toStdString(), media);
    QPointer<ProjectController> self(this);
    auto cancel = m_proxyCancel;
    QThreadPool::globalInstance()->start([self, media, out, cancel] {
        int last = 0;
        std::string error;
        const bool ok = engine::buildProxy(media, out, &error, [&](double f) {
            const int percent = int(f * 100);
            if (percent >= last + 2) {
                last = percent;
                QMetaObject::invokeMethod(self, [self, path = media.path, percent] {
                    if (self && self->m_proxyBuilding.count(path)) {
                        self->m_proxyBuilding[path] = percent;
                        ++self->m_proxyRevision;
                        emit self->proxiesChanged();
                    }
                }, Qt::QueuedConnection);
            }
        }, [cancel] { return cancel->load(); });
        QMetaObject::invokeMethod(self, [self, media, out, ok, error] {
            if (!self)
                return;
            self->m_proxyBuilding.erase(media.path);
            self->m_proxyRunning = false;
            if (ok) {
                std::lock_guard lock(self->m_proxies->mutex);
                self->m_proxies->ready[media.path] = out;
            } else if (!self->m_proxyCancel->load()) {
                emit self->errorOccurred(tr("No se pudo crear el proxy de «%1»: %2")
                                             .arg(QString::fromStdString(media.name), QString::fromStdString(error)));
            }
            ++self->m_proxyRevision;
            emit self->proxiesChanged();
            if (ok)
                self->refresh();
            self->runNextProxy();
        }, Qt::QueuedConnection);
    });
}

// --- Scripts ---

QString ProjectController::scriptsFolder() const
{
    return qEnvironmentVariableIsSet("MOVIX_SCRIPTS_DIR") ? qEnvironmentVariable("MOVIX_SCRIPTS_DIR")
                                                         : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/scripts");
}

void ProjectController::reloadScripts()
{
    m_scripts.clear();
    for (const movix::app::ScriptInfo& s : movix::app::listScripts(scriptsFolder()))
        m_scripts.append(QVariantMap{{"name", s.name}, {"description", s.description}, {"path", s.path}, {"builtin", s.builtin}});
    emit scriptsChanged();
}

bool ProjectController::runScript(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        emit errorOccurred(tr("No se pudo abrir el script: %1").arg(file.errorString()));
        return false;
    }
    const QString code = QString::fromUtf8(file.readAll());
    const QString name = movix::app::scriptInfo(path, code).name;
    std::vector<Id> selection(m_selection.begin(), m_selection.end());
    movix::app::ScriptResult result;
    apply(tr("Script «%1»").arg(name), [&](Project& p) {
        result = movix::app::runScript(code, p, m_player->positionFrame(), selection);
        return result.ok && result.changed; // si falla, el proyecto queda como estaba
    });
    if (!result.ok) {
        emit errorOccurred(tr("El script «%1» falló. %2").arg(name, result.error));
        return false;
    }
    const QString log = result.log.join(QStringLiteral(" · "));
    emit notice(result.changed ? (log.isEmpty() ? tr("«%1» terminado.").arg(name) : QStringLiteral("%1: %2").arg(name, log))
                               : tr("«%1» no cambió nada.").arg(name) + (log.isEmpty() ? QString() : QStringLiteral(" ") + log));
    return true;
}

void ProjectController::openLogsFolder()
{
    const QString folder = dataFolder(QStringLiteral("registros"));
    QDir().mkpath(folder);
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void ProjectController::openScriptsFolder()
{
    QDir().mkpath(scriptsFolder());
    QDesktopServices::openUrl(QUrl::fromLocalFile(scriptsFolder()));
}

// --- Multicámara ---

namespace {

QVariantMap multicamInfo(const Project& p, const Clip& c)
{
    QVariantList angles, audio;
    if (const auto* v = p.videoTracksOf(c.sequenceId))
        for (const Track& t : *v)
            angles.append(QString::fromStdString(t.name));
    audio = angles;
    if (const auto* a = p.audioTracksOf(c.sequenceId)) // todas: el índice es el de audioAngle
        for (const Track& t : *a)
            audio.append(t.clips.empty() ? ProjectController::tr("%1 (vacía)").arg(QString::fromStdString(t.name))
                                         : QString::fromStdString(t.name));
    // Rectángulo de cada ángulo en la cuadrícula (fracciones del lienzo) para el visor.
    QVariantList cells;
    const MulticamGrid grid = multicamGridFor(int(angles.size()));
    for (int a = 0; a < int(angles.size()); ++a) {
        const auto r = grid.image(a);
        cells.append(QVariant(QVariantList{r.x, r.y, r.width, r.height})); // un elemento, no cuatro
    }
    return {{"clipId", qint64(c.id)}, {"angle", c.angle},   {"audioAngle", c.audioAngle},
            {"angles", angles},       {"audioSources", audio}, {"cells", cells}};
}

const Clip* multicamClipAt(const Project& p, FramePos frame)
{
    for (auto it = p.videoTracks.rbegin(); it != p.videoTracks.rend(); ++it) {
        if (it->hidden)
            continue;
        if (const Clip* c = edit::clipAt(*it, frame); c && c->isMulticam())
            return c;
    }
    return nullptr;
}

} // namespace

void ProjectController::setMulticamView(bool on)
{
    if (m_multicamView == on)
        return;
    m_multicamView = on;
    refresh();
    emit multicamViewChanged();
}

QVariantMap ProjectController::multicamAt(qint64 frame) const
{
    const Clip* c = multicamClipAt(project(), FramePos(frame));
    return c ? multicamInfo(project(), *c) : QVariantMap();
}

bool ProjectController::switchAngle(int angle)
{
    const FramePos frame = m_player->positionFrame();
    const Clip* c = multicamClipAt(project(), frame);
    if (!c)
        return false;
    const Id clipId = c->id;
    const int before = c->angle;
    Id result = kNoId;
    apply(tr("Cambiar de ángulo"), [&](Project& p) {
        result = edit::switchAngle(p, clipId, frame, angle);
        return result != kNoId && (result != clipId || before != angle);
    });
    return result != kNoId;
}

void ProjectController::setMulticamAngle(qint64 clipId, int angle)
{
    apply(tr("Ángulo de la multicámara"), [&](Project& p) { return edit::setMulticamAngle(p, Id(clipId), angle); });
}

void ProjectController::setMulticamAudio(qint64 clipId, int audioAngle)
{
    apply(tr("Audio de la multicámara"), [&](Project& p) { return edit::setMulticamAudio(p, Id(clipId), audioAngle); });
}

void ProjectController::createMulticam(const QVariantList& mediaIds, bool syncByAudio)
{
    std::vector<Id> ids;
    std::vector<std::string> paths;
    for (const QVariant& v : mediaIds) {
        const MediaItem* m = project().findMedia(Id(v.toLongLong()));
        if (!m || m->isStill || std::find(ids.begin(), ids.end(), m->id) != ids.end())
            continue;
        ids.push_back(m->id);
        paths.push_back(m->path);
    }
    const bool anyVideo = std::any_of(ids.begin(), ids.end(), [&](Id id) { return project().findMedia(id)->hasVideo; });
    if (ids.size() < 2 || !anyVideo) {
        emit errorOccurred(tr("Para una multicámara hacen falta al menos dos grabaciones (de video o audio, no imágenes) y una de ellas con video."));
        return;
    }
    ++m_importing;
    emit importingChanged();
    QThreadPool::globalInstance()->start([this, ids, paths, syncByAudio] {
        ai::SyncResult sync;
        if (syncByAudio)
            sync = ai::syncFilesByAudio(paths);
        QMetaObject::invokeMethod(this, [this, ids, syncByAudio, sync] {
            if (--m_importing == 0)
                finishImport();
            emit importingChanged();
            // Los medios pudieron quitarse mientras se sincronizaba.
            std::vector<edit::MulticamSource> sources;
            QStringList unsynced;
            for (size_t i = 0; i < ids.size(); ++i) {
                const MediaItem* m = project().findMedia(ids[i]);
                if (!m)
                    continue;
                const bool ok = syncByAudio && i < sync.synced.size() && sync.synced[i];
                sources.push_back({ids[i], ok ? sync.offsets[i] : 0, ok && i < sync.speed.size() ? sync.speed[i] : 1.0});
                if (syncByAudio && !ok)
                    unsynced.append(QString::fromStdString(m->name));
            }
            int count = 1;
            for (const Sequence& seq : project().sequences)
                count += QString::fromStdString(seq.name).startsWith(tr("Multicámara")) ? 1 : 0;
            const std::string name = tr("Multicámara %1").arg(count).toStdString();
            Id clip = kNoId;
            const bool ok = apply(tr("Crear multicámara"), [&](Project& p) {
                for (const auto& src : sources)
                    if (const MediaItem* m = p.findMedia(src.mediaId); m && m->hasVideo) {
                        edit::matchSettingsToMedia(p, *m); // solo si la línea de tiempo está vacía
                        break;
                    }
                const Track* track = firstUnlocked(p.videoTracks);
                if (!track)
                    return false;
                clip = edit::createMulticam(p, sources, name, track->id, p.duration());
                return clip != kNoId;
            });
            if (!ok) {
                emit errorOccurred(tr("No se pudo crear la multicámara."));
                return;
            }
            m_selection = {clip};
            m_clips.sync(project(), m_selection);
            emit selectionChanged();
            m_player->seekFrame(project().findClip(clip)->start);
            setMulticamView(true);
            const int angles = edit::multicamAngles(project(), *project().findClip(clip));
            QString text = tr("Multicámara con %n ángulos. Reproduce y presiona 1–%1 (o haz clic en un ángulo) para cortar a él.", nullptr, angles)
                               .arg(std::min(angles, 9));
            if (!unsynced.isEmpty())
                emit errorOccurred(text + QLatin1Char('\n') + tr("No se pudo sincronizar por el audio: %1 (se alineó al inicio).").arg(unsynced.join(QStringLiteral(", "))));
            else
                emit notice(text);
        }, Qt::QueuedConnection);
    });
}

void ProjectController::shutdown()
{
    m_voiceover.interrupt(); // lo grabado se conserva
    m_recording.interrupt();
    cancelAnalysis();
    *m_locateCancel = true;
    *m_proxyCancel = true; // un proxy a medias no debe retrasar el cierre
    m_player->pause();
    m_sourcePlayer->pause();
    m_exporter.cancel();
    m_autosaves.discard();
}

// --- Medios ---

void ProjectController::importFiles(const QList<QUrl>& urls)
{
    for (const QUrl& url : urls) {
        const QString path = QDir::toNativeSeparators(url.toLocalFile());
        if (path.isEmpty())
            continue;
        if (QFileInfo(path).suffix().compare(QLatin1String(kProjectExtension), Qt::CaseInsensitive) == 0) {
            openProject(url);
            continue;
        }
        if (QFileInfo(path).suffix().compare(QLatin1String(otio::kOtioExtension), Qt::CaseInsensitive) == 0) {
            importOtio(url);
            continue;
        }
        const bool already = std::any_of(project().media.begin(), project().media.end(),
                                          [&](const MediaItem& m) { return QString::fromStdString(m.path) == path; });
        if (already)
            continue;
        ++m_importing;
        const int order = m_importOrder++;
        // Sondear en segundo plano: un archivo en red o dañado no debe congelar la interfaz.
        QThreadPool::globalInstance()->start([this, path, order] {
            std::string err;
            auto item = engine::probeMediaItem(path.toStdString(), &err);
            QMetaObject::invokeMethod(this, [this, path, order, item, err] {
                if (item)
                    m_imported.emplace_back(order, *item);
                else
                    m_importErrors.append(QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), QString::fromStdString(err)));
                if (--m_importing == 0)
                    finishImport();
                emit importingChanged();
            }, Qt::QueuedConnection);
        });
    }
    emit importingChanged();
}

void ProjectController::finishImport()
{
    std::sort(m_imported.begin(), m_imported.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    auto items = std::move(m_imported);
    m_imported.clear();
    if (!items.empty()) {
        apply(tr("Importar medios"), [&](Project& p) {
            for (auto& [order, item] : items)
                edit::addMedia(p, item);
            return true;
        });
        queueProxies();
    }
    if (!m_importErrors.isEmpty()) {
        emit errorOccurred(tr("No se pudieron importar algunos archivos:\n%1").arg(m_importErrors.join(QLatin1Char('\n'))));
        m_importErrors.clear();
    }
}

void ProjectController::removeMedia(qint64 mediaId)
{
    apply(tr("Quitar medio"), [&](Project& p) { return edit::removeMedia(p, Id(mediaId)); });
}

void ProjectController::previewMedia(qint64 mediaId)
{
    const MediaItem* m = project().findMedia(Id(mediaId));
    if (!m)
        return;
    // La vista previa de un medio es un proyecto de un solo clip con sus propios ajustes.
    Project preview = Project::createDefault();
    const Id id = edit::addMedia(preview, *m);
    edit::matchSettingsToMedia(preview, *preview.findMedia(id));
    edit::placeClip(preview, m->hasVideo ? preview.videoTracks[0].id : preview.audioTracks[0].id, id, 0);
    m_sourcePlayer->pause();
    m_sourcePlayer->setProject(std::make_shared<const Project>(std::move(preview)));
    m_sourcePlayer->seek(0);
    m_sourceName = QString::fromStdString(m->name);
    emit sourceChanged();
}

QVariantMap ProjectController::mediaInfo(qint64 mediaId) const
{
    const MediaItem* m = project().findMedia(Id(mediaId));
    if (!m)
        return {};
    QVariantMap map{
        {"name", QString::fromStdString(m->name)},
        {"path", QString::fromStdString(m->path)},
        {"duration", toSeconds(m->duration)},
        {"hasVideo", m->hasVideo},
        {"hasAudio", m->hasAudio},
        {"width", m->width},
        {"height", m->height},
        {"frameRate", m->frameRate},
    };
    if (auto info = media::probe(m->path)) {
        map["container"] = QString::fromStdString(info->container);
        if (info->video) {
            map["videoCodec"] = QString::fromStdString(info->video->codec);
            map["pixelFormat"] = QString::fromStdString(info->video->pixelFormat);
        }
        if (info->audio) {
            map["audioCodec"] = QString::fromStdString(info->audio->codec);
            map["sampleRate"] = info->audio->sampleRate;
            map["channels"] = info->audio->channels;
        }
    }
    return map;
}

// --- Línea de tiempo ---

bool ProjectController::appendToTimeline(qint64 mediaId)
{
    const MediaItem* m = project().findMedia(Id(mediaId));
    if (!m)
        return false;
    const Track* track = m->hasVideo ? firstUnlocked(project().videoTracks) : firstUnlocked(project().audioTracks);
    if (!track)
        return false;
    const FramePos start = track->clips.empty() ? 0 : track->clips.back().end();
    return placeMedia(mediaId, qint64(track->id), start);
}

bool ProjectController::placeMedia(qint64 mediaId, qint64 trackId, qint64 frame)
{
    const MediaItem* m = project().findMedia(Id(mediaId));
    const Track* t = project().findTrack(Id(trackId));
    if (!m || !t)
        return false;
    // Un medio que no encaja en la pista se lleva a la primera pista compatible.
    Id target = t->id;
    if (t->kind == TrackKind::Video && !m->hasVideo)
        target = firstUnlocked(project().audioTracks) ? firstUnlocked(project().audioTracks)->id : kNoId;
    if (target == kNoId)
        return false;

    const Rational before = project().settings.frameRate;
    const int beforeW = project().settings.width, beforeH = project().settings.height;
    Id clip = kNoId;
    const bool ok = apply(tr("Añadir clip"), [&](Project& p) {
        // La posición llega en fotogramas de los ajustes actuales; si el proyecto se ajusta al
        // medio (otra velocidad), se convierte conservando el instante.
        const TimeUs at = p.settings.frameToTime(std::max<qint64>(0, frame));
        edit::matchSettingsToMedia(p, *p.findMedia(Id(mediaId)));
        clip = edit::placeClip(p, target, Id(mediaId), p.settings.timeToFrame(at), 0, 0,
                               m_insertMode ? edit::PlaceMode::Insert : edit::PlaceMode::Overwrite);
        return clip != kNoId;
    });
    if (ok) {
        m_selection = {clip};
        m_clips.sync(project(), m_selection);
        emit selectionChanged();
        const auto& s = project().settings;
        if (!(s.frameRate == before) || s.width != beforeW || s.height != beforeH)
            emit notice(tr("El proyecto se ajustó al clip: %1×%2 a %3 fps.").arg(s.width).arg(s.height).arg(frameRateText()));
    }
    return ok;
}

bool ProjectController::moveClips(const QVariantList& clipIds, qint64 delta, int trackOffset, const QString& offsetKind)
{
    const auto ids = toIds(clipIds);
    std::optional<TrackKind> kind;
    if (!offsetKind.isEmpty())
        kind = offsetKind == QLatin1String("audio") ? TrackKind::Audio : TrackKind::Video;
    return apply(tr("Mover clips"), [&](Project& p) { return edit::moveClips(p, ids, delta, trackOffset, kind); });
}

namespace {

edit::TrimMode trimMode(const QString& name)
{
    return name == QLatin1String("ripple") ? edit::TrimMode::Ripple : name == QLatin1String("roll") ? edit::TrimMode::Roll : edit::TrimMode::Normal;
}

// Clips que cambian de sitio, duración o contenido entre dos versiones del proyecto.
QVariantMap changedClips(const Project& before, const Project& after)
{
    std::map<Id, const Clip*> old;
    for (const auto* list : {&before.videoTracks, &before.audioTracks})
        for (const Track& t : *list)
            for (const Clip& c : t.clips)
                old[c.id] = &c;
    QVariantMap out;
    for (const auto* list : {&after.videoTracks, &after.audioTracks})
        for (const Track& t : *list)
            for (const Clip& c : t.clips)
                if (auto it = old.find(c.id); it != old.end()
                                              && (it->second->start != c.start || it->second->duration != c.duration || it->second->sourceIn != c.sourceIn))
                    out[QString::number(c.id)] =
                        QVariantMap{{"start", qint64(c.start)}, {"duration", qint64(c.duration)}, {"sourceIn", toSeconds(c.sourceIn)}};
    return out;
}

} // namespace

qint64 ProjectController::trimClip(qint64 clipId, bool startEdge, qint64 frame, const QString& mode, bool alone)
{
    std::optional<FramePos> applied;
    const auto edge = startEdge ? edit::Edge::Start : edit::Edge::End;
    const edit::TrimMode m = trimMode(mode);
    apply(m == edit::TrimMode::Ripple ? tr("Recortar sin dejar hueco") : m == edit::TrimMode::Roll ? tr("Mover el corte") : tr("Recortar clip"),
          [&](Project& p) {
              applied = edit::trimClips(p, Id(clipId), edge, frame, m, m_linkedEditing && !alone);
              return applied.has_value();
          });
    return applied.value_or(-1);
}

bool ProjectController::slipClip(qint64 clipId, qint64 delta, bool alone)
{
    return apply(tr("Deslizar el contenido"),
                 [&](Project& p) { return edit::slipClip(p, Id(clipId), delta, m_linkedEditing && !alone).value_or(0) != 0; });
}

QVariantMap ProjectController::trimPreview(qint64 clipId, bool startEdge, qint64 frame, const QString& mode, bool alone) const
{
    Project p = project();
    if (!edit::trimClips(p, Id(clipId), startEdge ? edit::Edge::Start : edit::Edge::End, frame, trimMode(mode), m_linkedEditing && !alone))
        return {};
    return changedClips(project(), p);
}

QVariantMap ProjectController::slipPreview(qint64 clipId, qint64 delta, bool alone) const
{
    Project p = project();
    if (!edit::slipClip(p, Id(clipId), delta, m_linkedEditing && !alone))
        return {};
    return changedClips(project(), p);
}

// --- Clips vinculados ---

void ProjectController::setLinkedEditing(bool on)
{
    if (on == m_linkedEditing)
        return;
    m_linkedEditing = on;
    QSettings().setValue(QStringLiteral("edicion/vinculo"), on);
    emit linkedEditingChanged();
}

std::vector<Id> ProjectController::editTargets() const
{
    const std::vector<Id> ids(m_selection.begin(), m_selection.end());
    return m_linkedEditing ? edit::withLinked(project(), ids) : ids;
}

QVariantList ProjectController::linkedSelection() const
{
    QVariantList out;
    for (Id id : editTargets())
        out.append(qint64(id));
    return out;
}

bool ProjectController::selectionLinked() const
{
    return std::any_of(m_selection.begin(), m_selection.end(), [&](Id id) {
        const Clip* c = project().findClip(id);
        return c && c->link != kNoId;
    });
}

void ProjectController::toggleLink()
{
    const std::vector<Id> ids(m_selection.begin(), m_selection.end());
    if (selectionLinked()) {
        // Con clips sueltos en la selección se amplía el vínculo; si no, se quita.
        if (apply(tr("Vincular clips"), [&](Project& p) { return edit::linkClips(p, ids); }))
            return;
        apply(tr("Desvincular clips"), [&](Project& p) { return edit::unlinkClips(p, ids); });
    } else if (!apply(tr("Vincular clips"), [&](Project& p) { return edit::linkClips(p, ids); })) {
        emit notice(tr("Para vincular, selecciona al menos dos clips (Ctrl y clic)."));
    }
}

// --- Tramo marcado ---

QVariantMap ProjectController::markedRange() const
{
    return {{"in", qint64(project().range.in)}, {"out", qint64(project().range.out)}};
}

void ProjectController::markRange(bool start)
{
    const FramePos at = m_player->positionFrame();
    apply(start ? tr("Marcar el principio del tramo") : tr("Marcar el final del tramo"), [&](Project& p) {
        WorkRange r = p.range;
        if (start) {
            r.in = at;
            if (r.out >= 0 && r.out <= at)
                r.out = -1; // el final quedaría antes: se marca de nuevo
        } else {
            // El fotograma que se ve entra en el tramo.
            r.out = std::min(at + 1, std::max<FramePos>(1, p.duration()));
            if (r.in >= r.out)
                r.in = -1;
        }
        return edit::setWorkRange(p, r);
    });
}

void ProjectController::clearRange()
{
    apply(tr("Quitar el tramo marcado"), [&](Project& p) { return edit::setWorkRange(p, {}); });
}

void ProjectController::jumpToRange(bool start)
{
    const WorkRange r = project().range;
    if (start && r.in >= 0)
        m_player->seekFrame(r.in);
    else if (!start && r.out > 0)
        m_player->seekFrame(r.out - 1);
}

QVariantMap ProjectController::exportRanges() const
{
    const Project& p = project();
    QVariantMap out{{"duration", qint64(p.sequenceDuration(p.mainSequence))}};
    if (const FrameRange r = edit::markedRange(p, p.mainSequence); r.end > r.start) {
        out["markedStart"] = qint64(r.start);
        out["markedEnd"] = qint64(r.end);
    }
    // La selección solo vale si se está editando la secuencia que se exporta.
    FramePos from = INT64_MAX, to = 0;
    if (p.activeSequence == p.mainSequence)
        for (Id id : m_selection)
            if (const Clip* c = p.findClip(id)) {
                from = std::min(from, c->start);
                to = std::max(to, c->end());
            }
    if (to > from) {
        out["selectionStart"] = qint64(from);
        out["selectionEnd"] = qint64(to);
    }
    return out;
}

void ProjectController::splitAtPlayhead()
{
    const FramePos at = m_player->positionFrame();
    const std::vector<Id> targets = editTargets();
    apply(tr("Dividir"), [&](Project& p) { return !edit::splitAt(p, at, targets).empty(); });
}

void ProjectController::deleteSelection(bool ripple)
{
    if (m_selection.isEmpty())
        return;
    const std::vector<Id> ids = editTargets();
    apply(ripple ? tr("Eliminar y cerrar hueco") : tr("Eliminar"), [&](Project& p) { return edit::deleteClips(p, ids, ripple); });
}

namespace {

// Propiedad animable por nombre de QML: "x", "opacity", "cropLeft"... o "mask.<índice>.<campo>"
// (campo: x, y, width, height, rotation, feather).
struct NamedProperty {
    edit::Property prop;
    int maskIndex = 0;
};


std::optional<NamedProperty> propertyFromName(const QString& name)
{
    static const QHash<QString, edit::Property> kMap{
        {"x", edit::Property::PositionX}, {"y", edit::Property::PositionY}, {"scale", edit::Property::Scale},
        {"rotation", edit::Property::Rotation}, {"opacity", edit::Property::Opacity}, {"volume", edit::Property::Volume},
        {"cropLeft", edit::Property::CropLeft}, {"cropTop", edit::Property::CropTop}, {"cropRight", edit::Property::CropRight},
        {"cropBottom", edit::Property::CropBottom}, {"speed", edit::Property::Speed},
        {"anchorX", edit::Property::AnchorX}, {"anchorY", edit::Property::AnchorY},
    };
    static const QHash<QString, edit::Property> kMask{
        {"x", edit::Property::MaskX}, {"y", edit::Property::MaskY}, {"width", edit::Property::MaskWidth},
        {"height", edit::Property::MaskHeight}, {"rotation", edit::Property::MaskRotation}, {"feather", edit::Property::MaskFeather},
    };
    if (auto it = kMap.find(name); it != kMap.end())
        return NamedProperty{it.value(), 0};
    const QStringList parts = name.split(QLatin1Char('.'));
    bool ok = false;
    if (parts.size() == 3 && parts[0] == QLatin1String("mask")) {
        const int index = parts[1].toInt(&ok);
        if (auto it = kMask.find(parts[2]); ok && index >= 0 && it != kMask.end())
            return NamedProperty{it.value(), index};
    }
    return std::nullopt;
}

// "mask.<índice>.path": los keyframes de la forma de una máscara de forma libre.
std::optional<int> maskPathFromName(const QString& name)
{
    const QStringList parts = name.split(QLatin1Char('.'));
    bool ok = false;
    const int index = parts.size() == 3 && parts[0] == QLatin1String("mask") && parts[2] == QLatin1String("path") ? parts[1].toInt(&ok) : -1;
    return ok && index >= 0 ? std::optional<int>(index) : std::nullopt;
}

const char* const kTransitionNames[] = {"none", "dissolve", "dipToBlack", "wipeLeft", "wipeRight", "pushLeft", "pushRight", "slideLeft", "ofx", "shader"};

TransitionType transitionFromName(const QString& name)
{
    for (int i = 0; i < int(std::size(kTransitionNames)); ++i)
        if (name == QLatin1String(kTransitionNames[i]))
            return TransitionType(i);
    return TransitionType::None;
}

using movix::app::colorName;
using movix::app::colorValue;

} // namespace

FramePos ProjectController::playheadRel(const Clip& c) const
{
    return m_player->positionFrame() - c.start;
}

void ProjectController::setClipProperty(qint64 clipId, const QString& prop, double value)
{
    const auto property = propertyFromName(prop);
    const Clip* c = project().findClip(Id(clipId));
    if (!property || !c)
        return;
    const FramePos rel = playheadRel(*c);
    // Arrastrar un control agrupa todos los cambios en un único paso de deshacer.
    apply(tr("Cambiar propiedad del clip"),
          [&](Project& p) { return edit::setProperty(p, Id(clipId), property->prop, rel, value, property->maskIndex); },
          QStringLiteral("prop:%1:%2").arg(clipId).arg(prop));
}

void ProjectController::setClipPosition(qint64 clipId, double x, double y, const QString& prefix)
{
    const auto px = propertyFromName(prefix + QStringLiteral("x"));
    const auto py = propertyFromName(prefix + QStringLiteral("y"));
    const Clip* c = project().findClip(Id(clipId));
    if (!px || !py || !c)
        return;
    const FramePos rel = playheadRel(*c);
    apply(tr("Mover"),
          [&](Project& p) {
              const bool movedX = edit::setProperty(p, Id(clipId), px->prop, rel, x, px->maskIndex);
              const bool movedY = edit::setProperty(p, Id(clipId), py->prop, rel, y, py->maskIndex);
              return movedX || movedY;
          },
          QStringLiteral("position:%1:%2").arg(clipId).arg(prefix));
}

void ProjectController::toggleKeyframe(qint64 clipId, const QString& prop)
{
    const auto property = propertyFromName(prop);
    const Clip* c = project().findClip(Id(clipId));
    if (const auto mask = maskPathFromName(prop); mask && c) {
        const FramePos rel = std::clamp<FramePos>(playheadRel(*c), 0, c->duration - 1);
        apply(tr("Keyframe"), [&](Project& p) { return edit::toggleMaskPathKey(p, Id(clipId), *mask, rel); });
        return;
    }
    if (!property || !c)
        return;
    const FramePos rel = playheadRel(*c);
    apply(tr("Keyframe"), [&](Project& p) { return edit::toggleKeyframe(p, Id(clipId), property->prop, rel, property->maskIndex); });
}

void ProjectController::resetClipProperty(qint64 clipId, const QString& prop)
{
    if (const auto property = propertyFromName(prop))
        apply(tr("Restablecer propiedad"),
              [&](Project& p) { return edit::resetProperty(p, Id(clipId), property->prop, property->maskIndex); });
}

QVariantMap ProjectController::propertyState(qint64 clipId, const QString& prop) const
{
    const auto property = propertyFromName(prop);
    const Clip* c = project().findClip(Id(clipId));
    if (const auto mask = maskPathFromName(prop); mask && c && size_t(*mask) < c->masks.size()) {
        const Mask& m = c->masks[size_t(*mask)];
        const FramePos rel = std::clamp<FramePos>(playheadRel(*c), 0, c->duration - 1);
        bool prev = false, next = false;
        for (const PathKey& k : m.pathKeys) {
            prev = prev || k.frame < rel;
            next = next || k.frame > rel;
        }
        const PathKey* here = m.pathKeyAt(rel);
        return {{"animated", !m.pathKeys.empty()}, {"keyHere", here != nullptr},
                {"interp", here ? movix::app::easingName(here->interp, here->bezier) : QString()},
                {"hasPrev", prev}, {"hasNext", next}};
    }
    if (!property || !c)
        return {};
    const Animated* animated = edit::property(*c, property->prop, property->maskIndex);
    if (!animated)
        return {};
    const Animated& a = *animated;
    const FramePos rel = playheadRel(*c);
    bool prev = false, next = false;
    for (const Keyframe& k : a.keys) {
        prev = prev || k.frame < rel;
        next = next || k.frame > rel;
    }
    const Keyframe* here = a.keyAt(rel);
    return {{"value", a.at(rel)},           {"animated", a.isAnimated()}, {"keyHere", here != nullptr},
            {"interp", here ? movix::app::easingName(here->interp, here->bezier) : QString()},
            {"hasPrev", prev}, {"hasNext", next}};
}

void ProjectController::setKeyInterpolation(qint64 clipId, const QString& prop, const QString& interp)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c)
        return;
    const auto easing = movix::app::easingFromName(interp);
    const FramePos rel = playheadRel(*c);
    // Arrastrar un tirador de la curva es un solo paso de deshacer.
    const QString merge = easing.bezier ? QStringLiteral("ease:%1:%2:%3").arg(clipId).arg(prop).arg(rel) : QString();
    if (const auto mask = maskPathFromName(prop)) {
        const FramePos r = std::clamp<FramePos>(rel, 0, c->duration - 1);
        apply(tr("Interpolación del keyframe"), [&](Project& p) {
            return edit::setMaskPathKeyInterpolation(p, Id(clipId), *mask, r, easing.interp, easing.bezier);
        }, merge);
        return;
    }
    if (prop == QLatin1String("color")) {
        const FramePos r = std::clamp<FramePos>(rel, 0, c->duration - 1);
        apply(tr("Interpolación del keyframe"), [&](Project& p) {
            return edit::setColorKeyInterpolation(p, Id(clipId), r, easing.interp, easing.bezier);
        }, merge);
        return;
    }
    const auto property = propertyFromName(prop);
    if (!property)
        return;
    apply(tr("Interpolación del keyframe"), [&](Project& p) {
        return edit::setKeyframeInterpolation(p, Id(clipId), property->prop, rel, easing.interp, property->maskIndex,
                                              easing.bezier);
    }, merge);
}

void ProjectController::requestKeyCurve(const QVariantMap& target)
{
    emit keyCurveRequested(target);
}

void ProjectController::setMotionBlur(qint64 clipId, double angle)
{
    apply(tr("Desenfoque de movimiento"), [&](Project& p) { return edit::setMotionBlur(p, Id(clipId), angle); },
          QStringLiteral("motionBlur:%1").arg(clipId));
}

QVariantList ProjectController::keyframeFrames(qint64 clipId) const
{
    const Clip* c = project().findClip(Id(clipId));
    QSet<qint64> frames;
    if (c) {
        // Las propiedades del clip (las de máscara van aparte, una vez por máscara).
        for (int prop = 0; prop <= int(edit::Property::AnchorY); ++prop) {
            if (prop >= int(edit::Property::MaskX) && prop <= int(edit::Property::MaskFeather))
                continue;
            for (const Keyframe& k : edit::property(*c, edit::Property(prop))->keys)
                frames.insert(c->start + k.frame);
        }
        for (int mask = 0; mask < int(c->masks.size()); ++mask)
            for (int prop = int(edit::Property::MaskX); prop <= int(edit::Property::MaskFeather); ++prop)
                for (const Keyframe& k : edit::property(*c, edit::Property(prop), mask)->keys)
                    frames.insert(c->start + k.frame);
        for (const GradeKey& k : c->color.keys)
            frames.insert(c->start + k.frame);
        for (const Mask& m : c->masks)
            for (const PathKey& k : m.pathKeys)
                frames.insert(c->start + k.frame);
        const auto addOfx = [&](const OfxEffect& e, FramePos origin) {
            for (const auto& [name, components] : e.params)
                for (const Animated& a : components)
                    for (const Keyframe& k : a.keys)
                        frames.insert(origin + k.frame);
        };
        for (const OfxEffect& e : c->ofx)
            addOfx(e, c->start);
        for (const ClipEffect& e : c->effects)
            for (const auto& [name, value] : e.params)
                for (const Keyframe& k : value.keys)
                    frames.insert(c->start + k.frame);
        if (c->generator)
            addOfx(*c->generator, c->start);
        if (c->transitionIn.type == TransitionType::Ofx)
            addOfx(c->transitionIn.ofx, transitionStart(*c));
    }
    QVariantList out;
    for (qint64 f : frames)
        out.append(f);
    return out;
}

void ProjectController::jumpToKeyframe(qint64 clipId, bool forward)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c)
        return;
    const qint64 now = m_player->positionFrame();
    qint64 best = -1;
    for (const QVariant& v : keyframeFrames(clipId)) {
        const qint64 f = v.toLongLong();
        if (forward ? (f > now && (best < 0 || f < best)) : (f < now && (best < 0 || f > best)))
            best = f;
    }
    if (best >= 0) {
        m_player->pause();
        m_player->seekFrame(best);
    }
}

QVariantMap ProjectController::clipGeometry(qint64 clipId) const
{
    const Clip* c = project().findClip(Id(clipId));
    const Track* t = project().trackOfClip(Id(clipId));
    if (!c || !t || t->kind != TrackKind::Video)
        return {};
    const auto& s = project().settings;
    // Relación de aspecto propia de la capa: la del medio o, en títulos, la del lienzo.
    double aspect = double(s.width) / s.height;
    if (const MediaItem* m = c->title ? nullptr : project().findMedia(c->mediaId); m && m->width > 0 && m->height > 0)
        aspect = double(m->width) / m->height;
    const double canvasAspect = double(s.width) / s.height;
    const double fitW = aspect > canvasAspect ? 1.0 : aspect / canvasAspect; // fracción del ancho del lienzo
    const double fitH = aspect > canvasAspect ? canvasAspect / aspect : 1.0;
    const FramePos rel = std::clamp<FramePos>(playheadRel(*c), 0, c->duration - 1);
    const LayerTransform layer = c->adjustment ? LayerTransform{} // siempre todo el cuadro
                                               : layerTransformAt(*c, rel, sourceTimeAt(s, *c, c->start + rel), aspect);
    const LayerPlacement place = placeLayer(layer, s.width, s.height, fitW * s.width, fitH * s.height);
    QVariantList masks;
    for (const Mask& m : c->masks) {
        QVariantList points;
        for (const PathPoint& pt : m.pathAt(rel))
            points.append(QVariant(QVariantList{pt.x, pt.y, pt.inX, pt.inY, pt.outX, pt.outY}));
        masks.append(QVariantMap{{"shape", QLatin1String(movix::app::kMaskShapeNames[int(m.shape)])},
                                 {"x", m.x.at(rel)},
                                 {"y", m.y.at(rel)},
                                 {"width", m.width.at(rel)},
                                 {"height", m.height.at(rel)},
                                 {"rotation", m.rotation.at(rel)},
                                 {"points", points}});
    }
    // Formas y stickers se dibujan sobre un lienzo entero: el recuadro rodea solo lo que ocupan.
    QSizeF content(1.0, 1.0);
    QVariantMap shapePath;
    if (c->shape) {
        const double w = c->shape->width * s.height / s.width, h = c->shape->height;
        content = QSizeF(std::max(w, 0.03), std::max(h, 0.03));
        if (c->shape->kind == ShapeKind::Path) { // como una máscara de forma libre, para editar sus puntos
            QVariantList points;
            for (const PathPoint& pt : c->shape->points)
                points.append(QVariant(QVariantList{pt.x, pt.y, pt.inX, pt.inY, pt.outX, pt.outY}));
            shapePath = {{"shape", QStringLiteral("path")}, {"x", 0.5},         {"y", 0.5},       {"width", w},
                         {"height", h},                     {"rotation", 0.0}, {"points", points},
                         {"closed", c->shape->closed}};
        }
    } else if (c->sticker) {
        auto it = m_stickerSizes.find(c->sticker->source);
        if (it == m_stickerSizes.end()) {
            const auto drawing = render::stickerInfo(c->sticker->source);
            it = m_stickerSizes.emplace(c->sticker->source, drawing ? QSizeF(drawing->width, drawing->height) : QSizeF(1, 1)).first;
        }
        const double side = c->sticker->size * s.height / std::max(it->second.width(), it->second.height());
        content = QSizeF(side * it->second.width() / s.width, side * it->second.height() / s.height);
    }
    return {{"cx", place.centerX / s.width},
            {"cy", place.centerY / s.height},
            {"contentWidth", content.width()},
            {"contentHeight", content.height()},
            {"shapePath", shapePath},
            {"hw", place.halfWidth / s.width},
            {"hh", place.halfHeight / s.height},
            {"rotation", place.rotation},
            // Posición (sin el desplazamiento del punto de anclaje) y espejo, para arrastrar la capa.
            {"x", layer.x},
            {"y", layer.y},
            {"flipX", layer.flipX},
            {"flipY", layer.flipY},
            {"visible", playheadRel(*c) >= 0 && playheadRel(*c) < c->duration},
            // Máscaras en coordenadas de la capa (0..1), para dibujarlas y moverlas sobre el visor.
            {"masks", masks}};
}

void ProjectController::setClipSpeed(qint64 clipId, double speed)
{
    apply(tr("Velocidad del clip"), [&](Project& p) {
        bool changed = false;
        for (Id id : m_linkedEditing ? edit::withLinked(p, {Id(clipId)}) : std::vector<Id>{Id(clipId)})
            changed = edit::setClipSpeed(p, id, speed) || changed;
        return changed;
    });
}

void ProjectController::setReverse(qint64 clipId, bool reverse)
{
    apply(reverse ? tr("Reproducir al revés") : tr("Reproducir hacia delante"),
          [&](Project& p) {
              bool changed = false;
              for (Id id : m_linkedEditing ? edit::withLinked(p, {Id(clipId)}) : std::vector<Id>{Id(clipId)})
                  changed = edit::setReverse(p, id, reverse) || changed;
              return changed;
          });
}

void ProjectController::setFades(qint64 clipId, double inSeconds, double outSeconds, bool audio)
{
    const auto& s = project().settings;
    const FramePos in = s.framesIn(fromSeconds(std::max(0.0, inSeconds)));
    const FramePos out = s.framesIn(fromSeconds(std::max(0.0, outSeconds)));
    apply(audio ? tr("Fundidos de audio") : tr("Fundidos"),
          [&](Project& p) { return audio ? edit::setAudioFades(p, Id(clipId), in, out) : edit::setFades(p, Id(clipId), in, out); },
          QStringLiteral("fade:%1:%2").arg(clipId).arg(audio));
}

QVariantList ProjectController::markers() const
{
    QVariantList list;
    for (const Marker& m : project().markers)
        list.append(QVariantMap{{"frame", qint64(m.frame)},
                                {"label", QString::fromStdString(m.label)},
                                {"color", QColor::fromRgba(QRgb(m.color))}});
    return list;
}

void ProjectController::addMarker()
{
    const FramePos frame = m_player->positionFrame();
    apply(tr("Añadir marcador"), [&](Project& p) { return edit::addMarkers(p, {frame}, {}) > 0; });
}

void ProjectController::removeMarker(qint64 frame)
{
    apply(tr("Quitar marcador"), [&](Project& p) { return edit::removeMarker(p, frame); });
}

void ProjectController::clearMarkers()
{
    apply(tr("Quitar los marcadores"), [&](Project& p) { return edit::clearMarkers(p); });
}

void ProjectController::jumpToMarker(bool forward)
{
    const FramePos now = m_player->positionFrame();
    std::optional<FramePos> target;
    for (const Marker& m : project().markers) {
        if (forward && m.frame > now) {
            target = m.frame;
            break;
        }
        if (!forward && m.frame < now)
            target = m.frame;
    }
    if (target)
        m_player->seekFrame(*target);
}

void ProjectController::setMatteInvert(qint64 clipId, bool invert)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c || !c->matte.active())
        return;
    AiMatte m = c->matte;
    m.invert = invert;
    apply(tr("Invertir el recorte"), [&](Project& p) { return edit::setMatte(p, Id(clipId), m); });
}

void ProjectController::removeMatte(qint64 clipId)
{
    apply(tr("Quitar el recorte"), [&](Project& p) { return edit::setMatte(p, Id(clipId), AiMatte{}); });
}

void ProjectController::setDenoise(qint64 clipId, double amount)
{
    apply(tr("Reducción de ruido"), [&](Project& p) { return edit::setDenoise(p, Id(clipId), amount); },
          QStringLiteral("denoise:%1").arg(clipId));
}

QVariantList ProjectController::transitionCatalog() const
{
    QVariantList out;
    auto add = [&](const QString& type, const QString& name, const QString& category) {
        out.append(QVariantMap{{"type", type}, {"name", name}, {"category", category}});
    };
    const QString basic = tr("Básicas");
    add(QStringLiteral("dissolve"), tr("Disolver"), basic);
    add(QStringLiteral("dipToBlack"), tr("Fundido a negro"), basic);
    add(QStringLiteral("wipeLeft"), tr("Barrido a la izquierda"), basic);
    add(QStringLiteral("wipeRight"), tr("Barrido a la derecha"), basic);
    add(QStringLiteral("pushLeft"), tr("Empujar a la izquierda"), basic);
    add(QStringLiteral("pushRight"), tr("Empujar a la derecha"), basic);
    add(QStringLiteral("slideLeft"), tr("Deslizar"), basic);
    for (const TransitionDef& d : core::transitionCatalog())
        add(QStringLiteral("gl:") + QString::fromStdString(d.id), QString::fromStdString(d.name), QString::fromStdString(d.category));
    return out;
}

bool ProjectController::setTransition(qint64 clipId, const QString& type, double seconds)
{
    const FramePos frames = project().settings.framesIn(fromSeconds(std::max(0.0, seconds)));
    // "gl:<nombre>": transición de la GPU; "ofx:<plugin>": OpenFX; "ofx" a secas, la que ya tiene el clip.
    TransitionType kind = transitionFromName(type);
    std::string plugin;
    if (type.startsWith(QLatin1String("ofx:"))) {
        kind = TransitionType::Ofx;
        plugin = type.mid(4).toStdString();
    } else if (type.startsWith(QLatin1String("gl:"))) {
        kind = TransitionType::Shader;
        plugin = type.mid(3).toStdString();
    } else if (const Clip* c = project().findClip(Id(clipId)); c && kind == TransitionType::Ofx) {
        plugin = c->transitionIn.ofx.pluginId;
    }
    return apply(tr("Transición"), [&](Project& p) { return edit::setTransition(p, Id(clipId), kind, frames, plugin); },
                 QStringLiteral("transition:%1").arg(clipId));
}

QStringList ProjectController::favorites() const
{
    return QSettings().value(QStringLiteral("biblioteca/favoritas")).toStringList();
}

void ProjectController::toggleFavorite(const QString& key)
{
    QStringList list = favorites();
    if (!list.removeOne(key))
        list.append(key);
    QSettings().setValue(QStringLiteral("biblioteca/favoritas"), list);
    emit favoritesChanged();
}

bool ProjectController::addEffectToSelection(const QString& type)
{
    std::vector<Id> clips;
    for (const Id id : m_selection) {
        const Track* t = project().trackOfClip(id);
        if (t && t->kind == TrackKind::Video && !t->locked)
            clips.push_back(id);
    }
    if (clips.empty()) {
        emit notice(tr("Selecciona un clip de video o arrastra el efecto sobre él."));
        return false;
    }
    const core::FxDef* def = core::findEffect(type.toStdString());
    const QString name = def ? QString::fromStdString(def->name) : type;
    return apply(tr("Añadir efecto «%1»").arg(name), [&](Project& p) {
        bool any = false;
        for (const Id id : clips)
            any = edit::addEffect(p, id, type.toStdString()) >= 0 || any;
        return any;
    });
}

bool ProjectController::dropEffect(const QString& type, qint64 trackId, qint64 frame)
{
    const Track* t = project().findTrack(Id(trackId));
    const Clip* c = t && t->kind == TrackKind::Video ? edit::clipAt(*t, frame) : nullptr;
    if (!c) {
        emit notice(tr("Suelta el efecto sobre un clip de video."));
        return false;
    }
    if (std::find(m_selection.begin(), m_selection.end(), c->id) == m_selection.end()) {
        m_selection = {c->id};
        m_clips.sync(project(), m_selection);
        emit selectionChanged();
    }
    return addEffectToSelection(type);
}

bool ProjectController::dropTransition(const QString& type, qint64 trackId, qint64 frame)
{
    const Track* t = project().findTrack(Id(trackId));
    if (!t)
        return false;
    // Corte (inicio de un clip pegado al anterior) más cercano al punto de soltado.
    const Clip* best = nullptr;
    for (size_t i = 1; i < t->clips.size(); ++i) {
        const Clip& c = t->clips[i];
        if (t->clips[i - 1].end() != c.start)
            continue;
        if (!best || std::llabs(c.start - frame) < std::llabs(best->start - frame))
            best = &c;
    }
    if (!best) {
        emit notice(tr("Las transiciones se colocan en el corte entre dos clips contiguos de la misma pista."));
        return false;
    }
    const Id id = best->id;
    const bool ok = setTransition(qint64(id), type, 1.0);
    if (ok) {
        m_selection = {id};
        m_clips.sync(project(), m_selection);
        emit selectionChanged();
    }
    return ok;
}

std::optional<TemplateStore::Title> ProjectController::titlePreset(int preset) const
{
    if (preset >= builtinTitles()) { // plantilla del usuario
        const auto& titles = m_templates.titles();
        if (preset - builtinTitles() >= int(titles.size()))
            return std::nullopt;
        return titles[size_t(preset - builtinTitles())];
    }
    if (preset < 0)
        return std::nullopt;
    const TitleTemplate& source = titleTemplates()[size_t(preset)];
    TemplateStore::Title t;
    t.name = QString::fromStdString(source.name);
    t.style = source.style;
    t.x = source.x;
    t.y = source.y;
    t.scale = source.scale;
    t.rotation = source.rotation;
    t.seconds = source.seconds;
    t.animations = source.animations;
    return t;
}

QVariantList ProjectController::titlePresets() const
{
    QVariantList list;
    const int count = builtinTitles() + int(m_templates.titles().size());
    for (int i = 0; i < count; ++i) {
        const TemplateStore::Title t = *titlePreset(i);
        // Miniatura: el título sobre un lienzo pequeño, dos segundos con sus animaciones.
        Project preview = Project::createDefault();
        preview.settings.width = 2 * app::kPreviewWidth;
        preview.settings.height = 2 * app::kPreviewHeight;
        TitleStyle style = t.style; // las letras pequeñas se agrandan para que se lean
        style.size *= std::clamp(0.12 / std::max(0.01, style.size), 1.0, 1.7);
        const Id clip = edit::placeTitle(preview, preview.videoTracks[0].id, 0, 60, style);
        if (Clip* c = preview.findClip(clip)) {
            c->transform.x = t.x;
            c->transform.y = t.y;
            c->transform.scale = t.scale;
            c->transform.rotation = t.rotation;
            c->transform.opacity = t.opacity;
            applyTemplateAnimations(preview, clip, t);
        }
        const bool user = i >= builtinTitles();
        list.append(QVariantMap{{"name", t.name},
                                {"text", QString::fromStdString(t.style.text)},
                                {"user", user},
                                // Para las favoritas: estable aunque cambie su posición.
                                {"id", user ? QStringLiteral("propia:") + t.name
                                            : QString::fromStdString(titleTemplates()[size_t(i)].id)},
                                {"category", user ? tr("Propias") : QString::fromStdString(titleTemplates()[size_t(i)].category)},
                                {"preview", QStringLiteral("title/") + app::titlePreviewData(preview)}});
    }
    return list;
}

bool ProjectController::addTitle(int preset, qint64 trackId, qint64 frame)
{
    const auto found = titlePreset(preset);
    if (!found)
        return false;
    const auto& s = project().settings;
    TitleStyle style = found->style;
    double x = found->x;
    // Las incluidas están pensadas para 16:9: en un lienzo más estrecho (vertical, cuadrado), el
    // texto se reduce para que quepa y se acerca al centro.
    const double narrow = std::clamp((double(s.width) / double(s.height)) / (16.0 / 9.0), 0.3, 1.0);
    if (preset < builtinTitles() && narrow < 1.0) {
        style.size *= std::pow(narrow, 0.7);
        x *= narrow;
    }
    Transform transform;
    transform.x = x;
    transform.y = found->y;
    transform.scale = found->scale;
    transform.rotation = found->rotation;
    transform.opacity = found->opacity;
    const FramePos duration = std::max<FramePos>(1, s.framesIn(TimeUs(found->seconds * kUsPerSecond)));
    const FramePos fadeIn = std::min(duration, s.timeToFrame(TimeUs(found->fadeIn * kUsPerSecond)));
    const FramePos fadeOut = std::min(duration - fadeIn, s.timeToFrame(TimeUs(found->fadeOut * kUsPerSecond)));
    const FramePos at = frame >= 0 ? frame : m_player->positionFrame();
    // Pista: la indicada o la superior si está libre en ese tramo; si no, una nueva encima de
    // todo (un título debajo de otro video quedaría tapado).
    Id target = trackId > 0 ? Id(trackId) : kNoId;
    Id clip = kNoId;
    const bool ok = apply(tr("Añadir título"), [&](Project& p) {
        if (target == kNoId) {
            const Track& top = p.videoTracks.back();
            const bool free = std::none_of(top.clips.begin(), top.clips.end(),
                                           [&](const Clip& c) { return c.start < at + duration && c.end() > at; });
            target = free && !top.locked ? top.id : edit::addTrack(p, TrackKind::Video);
        }
        clip = edit::placeTitle(p, target, at, duration, style, m_insertMode ? edit::PlaceMode::Insert : edit::PlaceMode::Overwrite);
        if (clip == kNoId)
            return false;
        p.findClip(clip)->transform = transform;
        if (fadeIn > 0 || fadeOut > 0)
            edit::setFades(p, clip, fadeIn, fadeOut);
        applyTemplateAnimations(p, clip, *found);
        return true;
    });
    if (ok) {
        m_selection = {clip};
        m_clips.sync(project(), m_selection);
        emit selectionChanged();
    }
    return ok;
}

bool ProjectController::addAdjustmentLayer(qint64 trackId, qint64 frame)
{
    const auto& s = project().settings;
    const FramePos duration = std::max<FramePos>(1, s.framesIn(5 * kUsPerSecond));
    const FramePos at = frame >= 0 ? frame : m_player->positionFrame();
    Id target = trackId > 0 ? Id(trackId) : kNoId;
    Id clip = kNoId;
    const bool ok = apply(tr("Añadir capa de ajuste"), [&](Project& p) {
        // Solo afecta a lo de debajo: por defecto va encima de todo.
        if (target == kNoId) {
            const Track& top = p.videoTracks.back();
            const bool free = std::none_of(top.clips.begin(), top.clips.end(),
                                           [&](const Clip& c) { return c.start < at + duration && c.end() > at; });
            target = free && !top.locked ? top.id : edit::addTrack(p, TrackKind::Video);
        }
        clip = edit::placeAdjustment(p, target, at, duration, m_insertMode ? edit::PlaceMode::Insert : edit::PlaceMode::Overwrite);
        return clip != kNoId;
    });
    if (ok) {
        m_selection = {clip};
        m_clips.sync(project(), m_selection);
        emit selectionChanged();
    }
    return ok;
}

void ProjectController::setTrackMatte(qint64 clipId, int matte)
{
    apply(tr("Mate de pista"), [&](Project& p) { return edit::setTrackMatte(p, Id(clipId), TrackMatte(matte)); });
}

void ProjectController::setTitleStyle(qint64 clipId, const QVariantMap& v)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c || !c->title)
        return;
    TitleStyle s = *c->title;
    if (v.contains("text")) s.text = v["text"].toString().toStdString();
    if (v.contains("font")) s.font = v["font"].toString().toStdString();
    if (v.contains("size")) s.size = std::clamp(v["size"].toDouble(), 0.01, 0.5);
    if (v.contains("color")) s.color = colorValue(v["color"], s.color);
    if (v.contains("bold")) s.bold = v["bold"].toBool();
    if (v.contains("italic")) s.italic = v["italic"].toBool();
    if (v.contains("align")) s.align = std::clamp(v["align"].toInt(), 0, 2);
    if (v.contains("outline")) s.outline = std::clamp(v["outline"].toDouble(), 0.0, 0.3);
    if (v.contains("outlineColor")) s.outlineColor = colorValue(v["outlineColor"], s.outlineColor);
    if (v.contains("shadow")) s.shadow = v["shadow"].toBool();
    if (v.contains("background")) s.background = v["background"].toString().isEmpty() ? 0 : colorValue(v["background"], s.background);
    if (v.contains("animIn")) s.animIn = TextAnimation(std::clamp(v["animIn"].toInt(), 0, int(TextAnimation::Typewriter)));
    if (v.contains("animOut")) s.animOut = TextAnimation(std::clamp(v["animOut"].toInt(), 0, int(TextAnimation::Typewriter)));
    if (v.contains("animSeconds")) s.animSeconds = std::clamp(v["animSeconds"].toDouble(), 0.05, 10.0);
    if (v.contains("color2")) s.color2 = v["color2"].toString().isEmpty() ? 0 : colorValue(v["color2"], s.color2);
    if (v.contains("gradientAngle")) s.gradientAngle = std::clamp(v["gradientAngle"].toDouble(), 0.0, 360.0);
    if (v.contains("glow")) s.glow = std::clamp(v["glow"].toDouble(), 0.0, 1.0);
    if (v.contains("glowColor")) s.glowColor = colorValue(v["glowColor"], s.glowColor);
    if (v.contains("curve")) s.curve = std::clamp(v["curve"].toDouble(), -360.0, 360.0);
    if (v.contains("spacing")) s.spacing = std::clamp(v["spacing"].toDouble(), -0.1, 1.0);
    if (v.contains("wordEffect")) s.wordEffect = WordEffect(std::clamp(v["wordEffect"].toInt(), 0, kWordEffectCount - 1));
    if (v.contains("highlightColor")) s.highlightColor = colorValue(v["highlightColor"], s.highlightColor);
    apply(tr("Editar título"), [&](Project& p) { return edit::setTitleStyle(p, Id(clipId), s); }, QStringLiteral("title:%1").arg(clipId));
}

void ProjectController::detachAudio(qint64 clipId)
{
    apply(tr("Separar audio"), [&](Project& p) { return edit::detachAudio(p, Id(clipId)) != kNoId; });
}

void ProjectController::setTrackVolume(qint64 trackId, double volume)
{
    apply(tr("Volumen de la pista"), [&](Project& p) { return edit::setTrackVolume(p, Id(trackId), volume); },
          QStringLiteral("trackvol:%1").arg(trackId));
}

// --- Reparar video ---

void ProjectController::repairVideo(qint64 clipId, const QVariantMap& settings)
{
    const Id id = Id(clipId);
    const Clip* c = project().findClip(id);
    if (!c || !edit::acceptsVideoRepair(project(), id))
        return;
    VideoFix fix = c->fix;
    fix.denoise = settings.value("denoise", fix.denoise).toDouble();
    fix.lens = settings.value("lens", fix.lens).toDouble();
    fix.stabilize = settings.value("stabilize", fix.stabilize).toDouble();
    fix.deflicker = settings.value("deflicker", fix.deflicker).toDouble();

    // ¿Hace falta analizar el material? El tramo del medio que usa el clip.
    const auto& s = project().settings;
    const TimeUs from = c->sourceIn;
    const TimeUs to = c->freeze ? c->sourceIn : c->sourceIn + clipSourceSpan(s, *c);
    const MediaItem* m = project().findMedia(c->mediaId);
    const bool needs = (fix.stabilize > 0 || fix.deflicker > 0) && m && !m->isStill && !(fix.motion && fix.motion->covers(from, to));
    if (!needs) {
        apply(tr("Reparar video"), [&](Project& p) { return edit::setVideoFix(p, id, fix); },
              QStringLiteral("fix:%1").arg(clipId));
        return;
    }
    if (m_analysisProgress >= 0) {
        emit notice(tr("Espera a que termine el análisis en curso."));
        return;
    }
    m_analysisProgress = 0;
    m_analysisCancel = std::make_shared<std::atomic<bool>>(false);
    emit analysisChanged();
    const std::string path = m->path;
    const Id media = m->id;
    QPointer<ProjectController> self(this);
    auto cancel = m_analysisCancel;
    QThreadPool::globalInstance()->start([self, cancel, path, media, from, to, id, settings] {
        int shown = 0;
        const auto motion = engine::analyzeMotion(
            path, from, to,
            [&](double progress) {
                if (int(progress * 100) == shown || cancel->load() || !self)
                    return;
                shown = int(progress * 100);
                QMetaObject::invokeMethod(self.data(), [self, cancel, progress] {
                    if (self && !cancel->load()) {
                        self->m_analysisProgress = progress;
                        emit self->analysisChanged();
                    }
                }, Qt::QueuedConnection);
            },
            [cancel] { return cancel->load(); });
        if (cancel->load() || !self)
            return;
        QMetaObject::invokeMethod(self.data(), [self, cancel, motion, media, from, to, id, settings] {
            if (self && !cancel->load())
                self->finishAnalysis(id, media, from, to, settings, motion);
        }, Qt::QueuedConnection);
    });
}

void ProjectController::finishAnalysis(Id clipId, Id mediaId, TimeUs from, TimeUs to, const QVariantMap& settings,
                                       const std::shared_ptr<const MotionTrack>& motion)
{
    m_analysisProgress = -1;
    emit analysisChanged();
    const Clip* c = project().findClip(clipId);
    if (!c || c->mediaId != mediaId) {
        emit notice(tr("El clip cambió durante el análisis. Vuelve a intentarlo."));
        return;
    }
    if (!motion) {
        emit errorOccurred(tr("No se pudo analizar el video del clip."));
        return;
    }
    VideoFix fix = c->fix;
    fix.motion = MotionRef(motion);
    fix.denoise = settings.value("denoise", fix.denoise).toDouble();
    fix.lens = settings.value("lens", fix.lens).toDouble();
    fix.stabilize = settings.value("stabilize", fix.stabilize).toDouble();
    fix.deflicker = settings.value("deflicker", fix.deflicker).toDouble();
    apply(tr("Reparar video"), [&](Project& p) { return edit::setVideoFix(p, clipId, fix); });
    // Si mientras tanto se alargó el clip, parte queda sin analizar.
    const Clip* now = project().findClip(clipId);
    if (now && (now->sourceIn < from - kUsPerSecond / 2
                || (!now->freeze && now->sourceIn + clipSourceSpan(project().settings, *now) > to + kUsPerSecond / 2)))
        emit notice(tr("El clip se alargó durante el análisis: vuelve a aplicar la reparación para incluir todo."));
}

void ProjectController::cancelAnalysis()
{
    if (m_analysisProgress < 0)
        return;
    *m_analysisCancel = true;
    m_analysisProgress = -1;
    emit analysisChanged();
}

// --- Mezclador y efectos de audio ---

void ProjectController::setTrackPan(qint64 trackId, double pan)
{
    apply(tr("Balance de la pista"), [&](Project& p) { return edit::setTrackPan(p, Id(trackId), pan); },
          QStringLiteral("trackpan:%1").arg(trackId));
}

void ProjectController::setMasterVolume(double volume)
{
    apply(tr("Volumen general"), [&](Project& p) { return edit::setMasterVolume(p, volume); }, QStringLiteral("mastervol"));
}

double ProjectController::masterVolume() const
{
    return project().masterVolume;
}

QVariantList ProjectController::mixerTracks() const
{
    const Project& p = project();
    QVariantList list;
    for (const auto* tracks : {&p.videoTracks, &p.audioTracks}) {
        for (const Track& t : *tracks) {
            // De las pistas de video, solo las que tienen algo que suena.
            const bool sounds = t.kind == TrackKind::Audio || std::any_of(t.clips.begin(), t.clips.end(), [&](const Clip& c) {
                const MediaItem* m = c.isGenerated() ? nullptr : p.findMedia(c.mediaId);
                return c.isCompound() || (m && m->hasAudio && !c.audioDetached);
            });
            if (sounds)
                list.append(QVariantMap{{"id", qint64(t.id)}, {"name", QString::fromStdString(t.name)}, {"volume", t.volume},
                                        {"pan", t.pan}, {"muted", t.muted}});
        }
    }
    return list;
}

QVariantMap ProjectController::audioLevels() const
{
    const engine::MixLevels levels = m_player->audioLevels();
    auto pair = [](const std::array<float, 2>& v) { return QVariantList{double(v[0]), double(v[1])}; };
    QVariantMap map{{"master", pair(levels.master)}};
    for (const auto& [track, peaks] : levels.tracks)
        map.insert(QString::number(qint64(track)), pair(peaks));
    return map;
}

void ProjectController::setAudioEffects(qint64 clipId, const QVariantMap& settings)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c)
        return;
    AudioEffectParams fx = c->audioFx;
    if (settings.contains("eq")) {
        const QVariantList eq = settings.value("eq").toList();
        for (int i = 0; i < kEqBands && i < eq.size(); ++i)
            fx.eq[size_t(i)] = eq[i].toDouble();
    }
    fx.threshold = settings.value("threshold", fx.threshold).toDouble();
    fx.ratio = settings.value("ratio", fx.ratio).toDouble();
    fx.gainDb = settings.value("gainDb", fx.gainDb).toDouble();
    apply(tr("Efectos de audio"), [&](Project& p) { return edit::setAudioEffects(p, Id(clipId), fx); },
          QStringLiteral("audiofx:%1").arg(clipId));
}

void ProjectController::enhanceVoice(qint64 clipId, double targetLufs)
{
    const Clip* c = project().findClip(Id(clipId));
    if (m_normalizing || !c || !edit::acceptsAudioEffects(project(), Id(clipId)))
        return;
    AudioEffectParams fx = c->audioFx;
    fx.eq = {-6.0, -2.0, 0.0, 3.0, 1.5}; // quita retumbos y resalta la dicción
    fx.threshold = -22.0;
    fx.ratio = 3.0;
    fx.gainDb = 0.0; // se vuelve a medir
    const double denoise = std::max(c->denoise, 0.5);
    apply(tr("Mejorar la voz"), [&](Project& p) {
        const bool a = edit::setDenoise(p, Id(clipId), denoise);
        const bool b = edit::setAudioEffects(p, Id(clipId), fx);
        return a || b;
    });
    normalizeLoudness(clipId, targetLufs);
}

void ProjectController::normalizeLoudness(qint64 clipId, double targetLufs)
{
    if (m_normalizing || !edit::acceptsAudioEffects(project(), Id(clipId)))
        return;
    m_normalizing = true;
    emit normalizingChanged();
    // Se mide una copia del proyecto en segundo plano.
    auto snapshot = std::make_shared<const Project>(project());
    QPointer<ProjectController> self(this);
    auto cancel = m_proxyCancel; // se activa al cerrar la aplicación
    QThreadPool::globalInstance()->start([self, snapshot, clipId, targetLufs, cancel] {
        const auto measured = engine::measureClipLoudness(*snapshot, Id(clipId), [cancel] { return cancel->load(); });
        if (cancel->load() || !self)
            return;
        QMetaObject::invokeMethod(self.data(), [self, snapshot, clipId, targetLufs, measured] {
            if (self)
                self->finishNormalization(*snapshot, Id(clipId), targetLufs, measured);
        }, Qt::QueuedConnection);
    });
}

void ProjectController::finishNormalization(const Project& measuredOn, Id clipId, double targetLufs,
                                            const std::optional<engine::ClipLoudness>& measured)
{
    m_normalizing = false;
    emit normalizingChanged();
    const Clip* before = measuredOn.findClip(clipId);
    const Clip* now = project().findClip(clipId);
    // Si mientras tanto cambió lo que suena, la medida ya no vale.
    auto sound = [](Clip c) {
        c.audioFx.gainDb = 0;
        return std::tuple{c.mediaId, c.sourceIn, c.duration, c.speed, c.speedRamp, c.reverse, c.denoise, c.audioFx};
    };
    if (!before || !now || sound(*before) != sound(*now)) {
        emit notice(tr("El clip cambió mientras se medía. Vuelve a normalizarlo."));
        return;
    }
    if (!measured) {
        emit errorOccurred(tr("El clip está en silencio: no hay nada que normalizar."));
        return;
    }
    // Sin que el pico pase de −1 dBFS.
    const double wanted = targetLufs - measured->lufs;
    const double room = measured->peak > 0 ? -1.0 - 20 * std::log10(measured->peak) : wanted;
    AudioEffectParams fx = now->audioFx;
    fx.gainDb = std::min(wanted, room);
    apply(tr("Normalizar sonoridad"), [&](Project& p) { return edit::setAudioEffects(p, clipId, fx); });
    const QString text = tr("Sonoridad medida: %1 LUFS. Ganancia aplicada: %2 dB.")
                             .arg(QLocale().toString(measured->lufs, 'f', 1), QLocale().toString(fx.gainDb, 'f', 1));
    emit notice(wanted > room ? text + " " + tr("Se limitó para que los picos no saturen.") : text);
}

void ProjectController::removeDucking(const QVariantList& clipIds)
{
    std::vector<Id> ids;
    for (const QVariant& v : clipIds)
        ids.push_back(Id(v.toLongLong()));
    apply(tr("Quitar la atenuación"), [&](Project& p) { return edit::clearDucking(p, ids); });
}

void ProjectController::copySelection()
{
    m_clipboard = edit::copyClips(project(), editTargets());
    emit clipboardChanged();
}

void ProjectController::cutSelection()
{
    copySelection();
    deleteSelection(false);
}

void ProjectController::paste()
{
    if (m_clipboard.empty())
        return;
    const FramePos at = m_player->positionFrame();
    std::vector<Id> created;
    apply(tr("Pegar"), [&](Project& p) {
        created = edit::pasteClips(p, m_clipboard, at);
        return !created.empty();
    });
    m_selection = QSet<Id>(created.begin(), created.end());
    m_clips.sync(project(), m_selection);
    emit selectionChanged();
}

void ProjectController::setInsertMode(bool on)
{
    if (on == m_insertMode)
        return;
    m_insertMode = on;
    emit insertModeChanged();
}

void ProjectController::setClipEnabled(qint64 clipId, bool enabled)
{
    apply(enabled ? tr("Activar clip") : tr("Desactivar clip"), [&](Project& p) { return edit::setClipEnabled(p, Id(clipId), enabled); });
}

void ProjectController::addTrack(const QString& kind)
{
    const TrackKind k = kind == QLatin1String("audio") ? TrackKind::Audio : TrackKind::Video;
    apply(tr("Añadir pista"), [&](Project& p) { return edit::addTrack(p, k) != kNoId; });
}

void ProjectController::removeTrack(qint64 trackId)
{
    apply(tr("Eliminar pista"), [&](Project& p) { return edit::removeTrack(p, Id(trackId)); });
}

void ProjectController::renameTrack(qint64 trackId, const QString& name)
{
    apply(tr("Renombrar pista"), [&](Project& p) { return edit::renameTrack(p, Id(trackId), name.toStdString()); });
}

void ProjectController::moveTrack(qint64 trackId, bool up)
{
    apply(tr("Mover pista"), [&](Project& p) {
        const Track* t = p.findTrack(Id(trackId));
        if (!t)
            return false;
        const int index = int(t - p.tracksOf(t->kind).data());
        // En video, la fila de arriba es la pista siguiente (se ve encima); en audio, la anterior.
        return edit::moveTrack(p, t->id, up == (t->kind == TrackKind::Video) ? index + 1 : index - 1);
    });
}

void ProjectController::setTrackFlag(qint64 trackId, const QString& flag, bool value)
{
    if (flag == QLatin1String("muted"))
        apply(value ? tr("Silenciar pista") : tr("Activar sonido de pista"), [&](Project& p) { return edit::setTrackMuted(p, Id(trackId), value); });
    else if (flag == QLatin1String("hidden"))
        apply(value ? tr("Ocultar pista") : tr("Mostrar pista"), [&](Project& p) { return edit::setTrackHidden(p, Id(trackId), value); });
    else if (flag == QLatin1String("locked"))
        apply(value ? tr("Bloquear pista") : tr("Desbloquear pista"), [&](Project& p) { return edit::setTrackLocked(p, Id(trackId), value); });
}

QVariantMap ProjectController::clipInfo(qint64 clipId) const
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c)
        return {};
    const MediaItem* m = c->isGenerated() ? nullptr : project().findMedia(c->mediaId);
    const Track* t = project().trackOfClip(c->id);
    const auto& s = project().settings;
    const auto& clips = t->clips;
    auto pluginLabel = [](const std::string& id, ofx::Role role) {
        const auto info = ofx::Registry::instance().find(id, role);
        return info ? QString::fromStdString(info->label) : QString::fromStdString(id);
    };
    const auto idx = size_t(c - clips.data());
    const bool hasCut = idx > 0 && clips[idx - 1].end() == c->start;
    QVariantMap info{
        {"clipId", qint64(c->id)},
        {"mediaId", qint64(c->mediaId)},
        {"name", c->title          ? tr("Título")
                 : c->adjustment   ? tr("Capa de ajuste")
                 : c->shape        ? tr("Forma: %1").arg(QString::fromStdString(shapeKindName(c->shape->kind)))
                 : c->sticker      ? QString::fromStdString(stickerName(c->sticker->source))
                 : c->generator    ? pluginLabel(c->generator->pluginId, ofx::Role::Generator)
                 : c->isCompound() ? QString::fromStdString(project().sequenceName(c->sequenceId))
                 : m               ? QString::fromStdString(m->name)
                                   : QString()},
        {"isGenerator", c->generator.has_value()},
        {"isAdjustment", c->adjustment},
        {"isShape", c->shape.has_value()},
        {"isSticker", c->sticker.has_value()},
        {"trackMatte", int(c->trackMatte)},
        {"motionBlur", c->motionBlur},
        {"matteTrack", [&] { // la pista de video de encima, la que hace de mate
             const auto& video = project().videoTracks;
             for (size_t i = 0; i + 1 < video.size(); ++i)
                 if (video[i].id == t->id)
                     return QString::fromStdString(video[i + 1].name);
             return QString();
         }()},
        {"isCompound", c->isCompound()},
        {"isMulticam", c->isMulticam()},
        {"track", t ? QString::fromStdString(t->name) : QString()},
        {"trackId", qint64(t->id)},
        {"trackVolume", t->volume},
        {"isVideoTrack", t->kind == TrackKind::Video},
        {"start", qint64(c->start)},
        {"duration", qint64(c->duration)},
        {"sourceIn", toSeconds(c->sourceIn)},
        {"speed", c->speed},
        {"reverse", c->reverse},
        {"speedRamp", c->hasRamp()},
        {"canRamp", m && !m->isStill && !c->isGenerated() && !c->freeze},
        {"freeze", c->freeze},
        {"flipX", c->transform.flipX},
        {"flipY", c->transform.flipY},
        {"enabled", c->enabled},
        {"hasAudio", m && m->hasAudio && !(t->kind == TrackKind::Video && c->audioDetached)},
        {"canDetachAudio", m && m->hasAudio && t->kind == TrackKind::Video && !c->audioDetached},
        {"isStill", m && m->isStill},
        {"isTitle", c->title.has_value()},
        {"fadeIn", toSeconds(s.frameToTime(c->fadeIn))},
        {"fadeOut", toSeconds(s.frameToTime(c->fadeOut))},
        {"audioFadeIn", toSeconds(s.frameToTime(c->audioFadeIn))},
        {"denoise", c->denoise},
        {"canAudioFx", edit::acceptsAudioEffects(project(), c->id)},
        {"audioFx", [&] {
             QVariantList eq;
             for (double gain : c->audioFx.eq)
                 eq.append(gain);
             return QVariantMap{{"eq", eq}, {"threshold", c->audioFx.threshold}, {"ratio", c->audioFx.ratio},
                                {"gainDb", c->audioFx.gainDb}};
         }()},
        {"ducked", c->ducking != Animated(1.0)},
        {"canRepair", edit::acceptsVideoRepair(project(), c->id)},
        {"fix", QVariantMap{{"denoise", c->fix.denoise}, {"lens", c->fix.lens}, {"stabilize", c->fix.stabilize},
                            {"deflicker", c->fix.deflicker}, {"zoom", c->fix.zoom},
                            // ¿Falta analizar parte del tramo que usa el clip?
                            {"outdated", (c->fix.stabilize > 0 || c->fix.deflicker > 0)
                                             && !(c->fix.motion && c->fix.motion->covers(c->sourceIn, c->freeze
                                                                                              ? c->sourceIn
                                                                                              : c->sourceIn + clipSourceSpan(s, *c)))}}},
        {"audioFadeOut", toSeconds(s.frameToTime(c->audioFadeOut))},
        {"hasCut", hasCut},
        {"transition", c->transitionIn.type == TransitionType::Shader
                           ? QStringLiteral("gl:") + QString::fromStdString(c->transitionIn.shader)
                           : QString(QLatin1String(kTransitionNames[int(c->transitionIn.type)]))},
        {"effectCount", int(c->effects.size())},
        {"animated", std::any_of(c->animations.begin(), c->animations.end(),
                                 [](const ClipAnimation& a) { return a.active(); })},
        {"transitionPlugin", QString::fromStdString(c->transitionIn.ofx.pluginId)},
        {"transitionLabel", c->transitionIn.type == TransitionType::Ofx ? pluginLabel(c->transitionIn.ofx.pluginId, ofx::Role::Transition)
                            : c->transitionIn.type == TransitionType::Shader ? QString::fromStdString(c->transitionIn.shader)
                                                                             : QString()},
        {"transitionSeconds", toSeconds(s.frameToTime(c->transitionIn.duration))},
        {"durationSeconds", toSeconds(s.frameToTime(c->duration))},
        {"blend", QLatin1String(movix::app::kBlendModeNames[int(c->blend)])},
        {"masks", [&] {
             QVariantList list;
             for (const Mask& m : c->masks)
                 list.append(QVariantMap{{"shape", QLatin1String(movix::app::kMaskShapeNames[int(m.shape)])},
                                         {"mode", QLatin1String(movix::app::kMaskModeNames[int(m.mode)])},
                                         {"invert", m.invert}});
             return list;
         }()},
        {"colorActive", !c->color.isIdentity()},
        {"hasMatte", c->matte.active()},
        {"pin", QVariantMap{{"tracked", !c->pin.keys.empty()}, {"enabled", c->pin.enabled}, {"frames", qint64(c->pin.keys.size())}}},
        {"relight", QVariantMap{{"analyzed", !c->relight.path.empty()},
                                {"enabled", c->relight.enabled},
                                {"azimuth", c->relight.azimuth},
                                {"elevation", c->relight.elevation},
                                {"intensity", c->relight.intensity},
                                {"relief", c->relight.relief},
                                {"color", colorName(c->relight.color)}}},
        {"matteInvert", c->matte.invert},
        {"chromaKey", QVariantMap{{"enabled", c->chromaKey.enabled},
                                  {"color", colorName(c->chromaKey.color)},
                                  {"tolerance", c->chromaKey.tolerance},
                                  {"softness", c->chromaKey.softness},
                                  {"spill", c->chromaKey.spill}}},
    };
    if (c->shape) {
        const ShapeStyle& sh = *c->shape;
        auto optional = [](std::uint32_t color) { return color >> 24 ? app::colorName(color) : QString(); };
        info["shape"] = QVariantMap{
            {"kind", int(sh.kind)},       {"width", sh.width},
            {"height", sh.height},        {"fill", optional(sh.fill)},
            {"fill2", optional(sh.fill2)}, {"gradientAngle", sh.gradientAngle},
            {"stroke", app::colorName(sh.stroke)}, {"strokeWidth", sh.strokeWidth},
            {"dash", sh.dash},            {"radius", sh.radius},
            {"sides", sh.sides},          {"inner", sh.inner},
            {"shadow", sh.shadow},        {"glow", sh.glow},
            {"glowColor", app::colorName(sh.glowColor)}, {"drawSeconds", sh.drawSeconds},
            {"closed", sh.closed},
        };
    }
    if (c->sticker)
        info["sticker"] = QVariantMap{{"size", c->sticker->size}, {"speed", c->sticker->speed}, {"loop", c->sticker->loop},
                                      {"source", QString::fromStdString(c->sticker->source)}};
    if (c->faces) {
        const FaceBlur& f = *c->faces;
        QVariantList tracks;
        if (f.data)
            for (size_t i = 0; i < f.data->tracks.size(); ++i) {
                const auto& keys = f.data->tracks[i].keys;
                if (keys.empty())
                    continue;
                // Segundos desde el inicio del clip (aproximados con velocidad variable o al revés).
                const double from = toSeconds(keys.front().time - c->sourceIn) / c->speed;
                const double to = toSeconds(keys.back().time - c->sourceIn) / c->speed;
                if (to < -0.5 || from > toSeconds(s.frameToTime(c->duration)) + 0.5)
                    continue; // no sale en este clip
                tracks.append(QVariantMap{{"index", int(i)},
                                          {"from", std::max(0.0, from)},
                                          {"to", std::max(0.0, to)},
                                          {"hidden", std::find(f.excluded.begin(), f.excluded.end(), int(i)) == f.excluded.end()}});
            }
        const Track* track = project().trackOfClip(c->id);
        info["faces"] = QVariantMap{{"enabled", f.enabled}, {"blocks", f.blocks}, {"margin", f.margin}, {"tracks", tracks},
                                    {"retouch", f.mode == FaceMode::Retouch}, {"smooth", f.smooth}, {"shine", f.shine},
                                    {"still", m && m->isStill},
                                    {"outdated", track && facesNeedAnalysis(project(), *track, *c)}};
    }
    if (c->title) {
        const TitleStyle& ts = *c->title;
        info["title"] = QVariantMap{
            {"text", QString::fromStdString(ts.text)}, {"font", QString::fromStdString(ts.font)}, {"size", ts.size},
            {"color", colorName(ts.color)}, {"bold", ts.bold}, {"italic", ts.italic}, {"align", ts.align},
            {"outline", ts.outline}, {"outlineColor", colorName(ts.outlineColor)}, {"shadow", ts.shadow},
            {"background", ts.background ? colorName(ts.background) : QString()},
            {"animIn", int(ts.animIn)}, {"animOut", int(ts.animOut)}, {"animSeconds", ts.animSeconds},
            {"color2", ts.color2 ? colorName(ts.color2) : QString()}, {"gradientAngle", ts.gradientAngle},
            {"glow", ts.glow}, {"glowColor", colorName(ts.glowColor)}, {"curve", ts.curve}, {"spacing", ts.spacing},
            {"wordEffect", int(ts.wordEffect)}, {"highlightColor", colorName(ts.highlightColor)},
        };
    }
    if (c->isMulticam())
        info["multicam"] = multicamInfo(project(), *c);
    return info;
}

QVariantList ProjectController::snapPoints(const QVariantList& excludeClipIds) const
{
    QSet<Id> exclude;
    for (const QVariant& v : excludeClipIds)
        exclude.insert(Id(v.toLongLong()));
    QSet<qint64> points{0, m_player->positionFrame()};
    for (const Marker& m : project().markers)
        points.insert(m.frame);
    for (const auto* list : {&project().videoTracks, &project().audioTracks})
        for (const auto& t : *list)
            for (const auto& c : t.clips)
                if (!exclude.contains(c.id)) {
                    points.insert(c.start);
                    points.insert(c.end());
                }
    QVariantList out;
    for (qint64 p : points)
        out.append(p);
    return out;
}

// --- Selección ---

void ProjectController::select(qint64 clipId, bool additive)
{
    const Id id = Id(clipId);
    if (additive) {
        if (!m_selection.remove(id))
            m_selection.insert(id);
    } else {
        m_selection = {id};
    }
    m_clips.sync(project(), m_selection);
    emit selectionChanged();
}

void ProjectController::selectRange(qint64 fromFrame, qint64 toFrame, int firstRow, int lastRow, bool additive)
{
    const auto& p = project();
    if (!additive)
        m_selection.clear();
    const FramePos a = std::min(fromFrame, toFrame), b = std::max(fromFrame, toFrame);
    for (TrackKind kind : {TrackKind::Video, TrackKind::Audio}) {
        const auto& tracks = p.tracksOf(kind);
        for (int i = 0; i < int(tracks.size()); ++i) {
            const int row = TrackListModel::displayRow(p, kind, i);
            if (row < std::min(firstRow, lastRow) || row > std::max(firstRow, lastRow) || tracks[size_t(i)].locked)
                continue;
            for (const Clip& c : tracks[size_t(i)].clips)
                if (c.start < b && c.end() > a)
                    m_selection.insert(c.id);
        }
    }
    m_clips.sync(project(), m_selection);
    emit selectionChanged();
}

QVariantMap ProjectController::selectionSummary() const
{
    const auto& p = project();
    const auto& s = p.settings;
    int video = 0, audio = 0, animatable = 0;
    FramePos longest = 0; // del clip más largo que admite animaciones
    const Clip* first = nullptr;
    for (Id id : m_selection) {
        const Clip* c = p.findClip(id);
        const Track* t = p.trackOfClip(id);
        if (!c || !t)
            continue;
        (t->kind == TrackKind::Video ? video : audio) += 1;
        if (t->kind == TrackKind::Video && !t->locked && !c->adjustment) {
            ++animatable;
            longest = std::max(longest, c->duration);
        }
        if (!first || c->start < first->start)
            first = c;
    }
    if (!first)
        return {{"count", 0}};
    const FramePos rel = std::clamp<FramePos>(playheadRel(*first), 0, first->duration - 1);
    return {{"count", video + audio},
            {"video", video},
            {"audio", audio},
            {"animatable", animatable},
            {"animationDuration", qint64(longest)},
            {"opacity", first->transform.opacity.at(rel)},
            {"volume", first->volume.at(rel)},
            {"scale", first->transform.scale.at(rel)},
            {"speed", first->speed},
            {"enabled", first->enabled},
            {"reverse", first->reverse},
            {"fadeIn", toSeconds(s.frameToTime(first->fadeIn))},
            {"fadeOut", toSeconds(s.frameToTime(first->fadeOut))},
            {"audioFadeIn", toSeconds(s.frameToTime(first->audioFadeIn))},
            {"audioFadeOut", toSeconds(s.frameToTime(first->audioFadeOut))}};
}

void ProjectController::editSelection(const QString& what, const QVariant& value)
{
    const std::vector<Id> ids(m_selection.begin(), m_selection.end());
    if (ids.empty())
        return;
    const FramePos playhead = m_player->positionFrame();
    apply(tr("Editar %n clips", nullptr, int(ids.size())), [&](Project& p) {
        bool changed = false;
        const auto& s = p.settings;
        for (Id id : ids) {
            const Clip* c = p.findClip(id);
            const Track* t = p.trackOfClip(id);
            if (!c || !t || t->locked)
                continue;
            const bool videoTrack = t->kind == TrackKind::Video;
            const FramePos rel = std::clamp<FramePos>(playhead - c->start, 0, c->duration - 1);
            const double v = value.toDouble();
            const FramePos frames = s.timeToFrame(TimeUs(std::max(0.0, v) * kUsPerSecond));
            if (what == QLatin1String("opacity") && videoTrack)
                changed |= edit::setProperty(p, id, edit::Property::Opacity, rel, v);
            else if (what == QLatin1String("scale") && videoTrack)
                changed |= edit::setProperty(p, id, edit::Property::Scale, rel, v);
            else if (what == QLatin1String("volume"))
                changed |= edit::setProperty(p, id, edit::Property::Volume, rel, v);
            else if (what == QLatin1String("speed"))
                changed |= edit::setClipSpeed(p, id, v);
            else if (what == QLatin1String("enabled"))
                changed |= edit::setClipEnabled(p, id, value.toBool());
            else if (what == QLatin1String("reverse"))
                changed |= edit::setReverse(p, id, value.toBool());
            else if (what == QLatin1String("fadeIn") && videoTrack)
                changed |= edit::setFades(p, id, frames, c->fadeOut);
            else if (what == QLatin1String("fadeOut") && videoTrack)
                changed |= edit::setFades(p, id, c->fadeIn, frames);
            else if (what == QLatin1String("audioFadeIn"))
                changed |= edit::setAudioFades(p, id, frames, c->audioFadeOut);
            else if (what == QLatin1String("audioFadeOut"))
                changed |= edit::setAudioFades(p, id, c->audioFadeIn, frames);
        }
        return changed;
    }, QStringLiteral("sel:%1").arg(what));
}

void ProjectController::clearSelection()
{
    if (m_selection.isEmpty())
        return;
    m_selection.clear();
    m_clips.sync(project(), m_selection);
    emit selectionChanged();
}

QString ProjectController::selectionKind() const
{
    bool video = false, audio = false;
    for (Id id : m_selection) {
        if (const Track* t = project().trackOfClip(id))
            (t->kind == TrackKind::Video ? video : audio) = true;
    }
    return video && audio ? QStringLiteral("mixed") : video ? QStringLiteral("video") : audio ? QStringLiteral("audio") : QString();
}

void ProjectController::selectAll()
{
    for (const auto* list : {&project().videoTracks, &project().audioTracks})
        for (const auto& t : *list)
            for (const auto& c : t.clips)
                m_selection.insert(c.id);
    m_clips.sync(project(), m_selection);
    emit selectionChanged();
}

// --- Clips compuestos ---

QStringList ProjectController::sequencePath() const
{
    const Project& p = project();
    auto name = [&](Id seq) {
        return seq == p.mainSequence ? tr("Principal") : QString::fromStdString(p.sequenceName(seq));
    };
    QStringList out;
    for (Id seq : p.sequencePath)
        out.append(name(seq));
    out.append(name(p.activeSequence));
    return out;
}

void ProjectController::createCompound()
{
    if (m_selection.isEmpty())
        return;
    const std::vector<Id> ids = editTargets();
    const std::string name = tr("Compuesto %1").arg(project().sequences.size() + 1).toStdString();
    Id created = kNoId;
    if (apply(tr("Crear clip compuesto"), [&](Project& p) { return (created = edit::createCompound(p, ids, name)) != kNoId; })) {
        m_selection = {created};
        emit selectionChanged();
        refresh();
    }
}

void ProjectController::openCompound(qint64 clipId)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c || !c->isCompound())
        return;
    const Id seq = c->sequenceId;
    m_player->pause();
    if (apply(tr("Abrir clip compuesto"), [&](Project& p) { return edit::openSequence(p, seq); })) {
        clearSelection();
        m_player->seekFrame(0);
    }
}

void ProjectController::openSequenceLevel(int level)
{
    const auto& path = project().sequencePath;
    if (level < 0 || size_t(level) >= path.size())
        return;
    const Id seq = path[size_t(level)];
    m_player->pause();
    if (apply(tr("Volver a la secuencia"), [&](Project& p) { return edit::openSequence(p, seq); }))
        clearSelection();
}

void ProjectController::breakCompound(qint64 clipId)
{
    std::vector<Id> created;
    if (apply(tr("Deshacer clip compuesto"), [&](Project& p) { return !(created = edit::breakCompound(p, Id(clipId))).empty(); })) {
        m_selection = QSet<Id>(created.begin(), created.end());
        emit selectionChanged();
        refresh();
    } else if (const Clip* c = project().findClip(Id(clipId)); c && c->isCompound() && c->speed != 1.0) {
        emit notice(tr("Para deshacer un clip compuesto, su velocidad debe ser 1×."));
    }
}
