// Archivos del proyecto: recientes, copias automáticas y recuperación, versiones anteriores y
// medios que han cambiado de lugar.
#include "ProjectController.h"

#include "core/MediaFiles.h"
#include "core/ProjectFile.h"
#include "engine/MediaImport.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>

#include <algorithm>
#include <limits>

using namespace movix;
using namespace movix::core;

namespace {

const QString kRecentKey = QStringLiteral("proyectos/recientes");
constexpr qsizetype kMaxRecent = 10;
constexpr uint64_t kNeverSaved = std::numeric_limits<uint64_t>::max();

// Carpetas del final que comparten dos rutas: entre varios archivos con el mismo nombre, el que está
// en una carpeta parecida a la original es el más probable.
int sharedFolders(const QString& a, const QString& b)
{
    const QStringList pa = QDir::fromNativeSeparators(a).split(QLatin1Char('/'));
    const QStringList pb = QDir::fromNativeSeparators(b).split(QLatin1Char('/'));
    int n = 0;
    while (n < pa.size() && n < pb.size() && pa[pa.size() - 1 - n].compare(pb[pb.size() - 1 - n], Qt::CaseInsensitive) == 0)
        ++n;
    return n;
}

} // namespace

QString ProjectController::dataFolder(const QString& name)
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QLatin1Char('/') + name;
}

// --- Proyectos recientes ---

QVariantList ProjectController::recentProjects() const
{
    // Sin comprobar si existen: una unidad de red desconectada detendría la interfaz.
    QVariantList list;
    for (const QString& path : QSettings().value(kRecentKey).toStringList()) {
        const QFileInfo info(path);
        list.append(QVariantMap{{"name", info.completeBaseName()},
                                {"folder", QDir::toNativeSeparators(info.path())},
                                {"url", QUrl::fromLocalFile(path)}});
    }
    return list;
}

void ProjectController::rememberProject(const QString& path, bool keep)
{
    QSettings settings;
    QStringList list = settings.value(kRecentKey).toStringList();
    const QString clean = QDir::cleanPath(path);
    list.removeIf([&](const QString& p) { return p.compare(clean, Qt::CaseInsensitive) == 0; });
    if (keep)
        list.prepend(clean);
    settings.setValue(kRecentKey, list.mid(0, kMaxRecent));
    emit recentProjectsChanged();
}

void ProjectController::clearRecentProjects()
{
    QSettings().remove(kRecentKey);
    emit recentProjectsChanged();
}

// --- Copias automáticas y recuperación ---

void ProjectController::autosave()
{
    if (m_history.isClean() || m_history.revision() == m_autosavedRevision)
        return;
    if (m_autosaves.write(project(), m_fileUrl)) {
        m_autosavedRevision = m_history.revision();
        m_autosaveFailed = false;
    } else if (!m_autosaveFailed) { // una vez, no cada 30 segundos
        m_autosaveFailed = true;
        emit errorOccurred(tr("No se pudo hacer la copia automática. Guarde el proyecto y revise el espacio libre en el disco."));
    }
}

bool ProjectController::checkRecovery()
{
    const auto& found = m_autosaves.findRecovery();
    if (!found)
        return false;
    const QString name = found->origin.isEmpty() ? tr("Sin título") : QFileInfo(found->origin.toLocalFile()).completeBaseName();
    emit recoveryAvailable(QLocale().toString(found->when, QLocale::ShortFormat), name);
    return true;
}

void ProjectController::recoverAutosave()
{
    const auto& found = m_autosaves.findRecovery();
    if (!found)
        return;
    // Si la última copia no se puede leer, sirve la anterior.
    LoadResult result;
    for (const QString& file : found->files) {
        result = loadProjectFile(file);
        if (result.project)
            break;
    }
    if (!result.project) {
        emit errorOccurred(result.error);
        return;
    }
    const QStringList reoriented = adoptOrientation(result);
    resetTo(*result.project, found->origin, result.missingMedia);
    m_history.markDirty(); // recuperado pero aún no guardado
    // La copia recuperada solo se borra cuando esta ventana ya tiene la suya.
    m_autosavedRevision = kNeverSaved;
    autosave();
    if (!m_autosaveFailed)
        m_autosaves.discardRecovery();
    emit historyChanged();
    reportLoad(reoriented);
}

void ProjectController::discardRecovery()
{
    m_autosaves.discardRecovery();
}

// --- Versiones anteriores ---

QVariantList ProjectController::projectVersions() const
{
    QVariantList list;
    for (const auto& v : m_versions.list(m_fileUrl.toLocalFile()))
        list.append(QVariantMap{{"file", v.file}, {"when", QLocale().toString(v.when, QStringLiteral("d MMM yyyy, HH:mm:ss"))}});
    return list;
}

bool ProjectController::openVersion(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        emit errorOccurred(tr("No se pudo abrir esa versión: %1").arg(file.errorString()));
        return false;
    }
    // Las rutas relativas de la copia son las del archivo del proyecto, no las de su carpeta.
    LoadResult result = deserializeProject(file.readAll(), m_fileUrl.toLocalFile());
    if (!result.project) {
        emit errorOccurred(result.error);
        return false;
    }
    const QStringList reoriented = adoptOrientation(result);
    m_autosaves.discard();
    resetTo(*result.project, m_fileUrl, result.missingMedia);
    m_history.markDirty();
    m_autosavedRevision = kNeverSaved;
    emit historyChanged();
    emit notice(tr("Versión anterior abierta. El archivo no cambia hasta que guarde; entonces, lo que contiene ahora pasará a las versiones anteriores."));
    reportLoad(reoriented);
    return true;
}

// --- Archivos que faltan ---

void ProjectController::updateMissing()
{
    QVariantList next;
    if (!m_missing.isEmpty()) {
        for (const std::string& path : projectFiles(project())) {
            const QString p = QString::fromStdString(path);
            if (m_missing.contains(p))
                next.append(QVariantMap{{"path", p}, {"name", QFileInfo(p).fileName()}});
        }
    }
    if (next != m_missingFiles) {
        m_missingFiles = next;
        emit missingFilesChanged();
    }
}

void ProjectController::locateMissing(const QString& path, const QUrl& url)
{
    if (!url.isEmpty())
        locate({path}, {url.toLocalFile()}, true);
}

void ProjectController::locateMissingIn(const QUrl& folder)
{
    QStringList paths;
    for (const QVariant& v : m_missingFiles)
        paths.append(v.toMap()["path"].toString());
    if (!folder.isEmpty() && !paths.isEmpty())
        locate(paths, {folder.toLocalFile()}, false);
}

// `chosen`: el usuario señaló el archivo (puede llamarse distinto). Si no, `place` es una carpeta en
// la que se busca por nombre y solo se acepta lo que coincide con el original.
void ProjectController::locate(const QStringList& paths, const QString& place, bool chosen)
{
    if (m_locating)
        return;
    struct Wanted {
        QString path;
        std::vector<MediaItem> media; // los que usan esa ruta; vacío si es un archivo auxiliar
    };
    struct Found {
        QString from, to;
        std::optional<MediaItem> media;
    };
    std::vector<Wanted> wanted;
    for (const QString& path : paths) {
        Wanted w{path, {}};
        for (const MediaItem& m : project().media)
            if (QString::fromStdString(m.path) == path)
                w.media.push_back(m);
        wanted.push_back(std::move(w));
    }
    m_locating = true;
    emit missingFilesChanged();
    QPointer<ProjectController> self(this);
    auto cancel = m_locateCancel;
    // En segundo plano: la carpeta puede ser grande o estar en una unidad lenta.
    QThreadPool::globalInstance()->start([self, wanted, place, chosen, cancel] {
        QHash<QString, QStringList> byName;
        if (!chosen) {
            for (const Wanted& w : wanted)
                byName.insert(QFileInfo(w.path).fileName().toLower(), {});
            QDirIterator it(place, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext() && !cancel->load()) {
                it.next();
                if (auto hit = byName.find(it.fileName().toLower()); hit != byName.end())
                    hit->append(it.filePath());
            }
        }
        std::vector<Found> found;
        int different = 0; // mismo nombre, pero otro contenido
        QString error;
        for (const Wanted& w : wanted) {
            if (cancel->load())
                break;
            QStringList candidates = chosen ? QStringList{place} : byName.value(QFileInfo(w.path).fileName().toLower());
            std::stable_sort(candidates.begin(), candidates.end(),
                             [&](const QString& a, const QString& b) { return sharedFolders(a, w.path) > sharedFolders(b, w.path); });
            bool done = false;
            for (const QString& c : candidates) {
                const QString native = QDir::toNativeSeparators(QDir::cleanPath(c));
                if (w.media.empty()) {
                    found.push_back({w.path, native, std::nullopt});
                    done = true;
                    break;
                }
                std::string why;
                const auto item = engine::probeMediaItem(native.toStdString(), &why);
                if (item && (chosen || sameMedia(w.media.front(), *item))) {
                    found.push_back({w.path, native, item});
                    done = true;
                    break;
                }
                if (!item)
                    error = QString::fromStdString(why);
            }
            if (!done && !candidates.isEmpty())
                ++different;
        }
        QMetaObject::invokeMethod(self, [self, found, different, error, chosen] {
            if (!self)
                return;
            self->m_locating = false;
            int linked = 0;
            QString problem = chosen ? error : QString();
            bool samePlace = false; // el archivo volvió a su sitio (p. ej. se conectó el disco)
            self->apply(tr("Reconectar medios"), [&](Project& p) {
                bool changed = false;
                for (const Found& f : found) {
                    if (f.from.compare(f.to, Qt::CaseInsensitive) == 0) {
                        self->m_missing.remove(f.from);
                        samePlace = true;
                        ++linked;
                        continue;
                    }
                    bool ok = false;
                    if (f.media) {
                        std::vector<Id> ids;
                        for (const MediaItem& m : p.media)
                            if (QString::fromStdString(m.path) == f.from)
                                ids.push_back(m.id);
                        for (Id id : ids) {
                            std::string why;
                            if (edit::relinkMedia(p, id, *f.media, &why))
                                ok = true;
                            else
                                problem = QString::fromStdString(why);
                        }
                    } else {
                        ok = edit::relinkFile(p, f.from.toStdString(), f.to.toStdString());
                    }
                    if (ok)
                        ++linked;
                    changed = changed || ok;
                }
                return changed;
            });
            if (samePlace) {
                self->m_player->reopenFiles();
                self->refresh();
            }
            emit self->missingFilesChanged();
            if (linked > 0)
                self->queueProxies();
            const qsizetype left = self->m_missingFiles.size();
            QStringList text;
            if (linked > 0)
                text.append(left == 0 ? tr("Se reconectaron todos los archivos.") : tr("Archivos reconectados: %1. Todavía faltan %2.").arg(linked).arg(left));
            if (!problem.isEmpty())
                text.append(problem);
            if (different > 0 && !chosen)
                text.append(tr("Archivos con el mismo nombre pero otro contenido, que no se usaron: %1.").arg(different));
            if (text.isEmpty())
                text.append(tr("No se encontró ninguno de los archivos en esa carpeta."));
            if (linked > 0 && problem.isEmpty())
                emit self->notice(text.join(QLatin1Char('\n')));
            else
                emit self->errorOccurred(text.join(QLatin1Char('\n')));
        }, Qt::QueuedConnection);
    });
}
