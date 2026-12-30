#include "AutosaveStore.h"

#include "core/ProjectFile.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <algorithm>

using namespace movix::core;

namespace {

const QString kStamp = QStringLiteral("yyyyMMdd-HHmmss-zzz");
const QString kOrigin = QStringLiteral("origen");
const QString kLock = QStringLiteral("sesion.lock");

QStringList projectFilter()
{
    return {QStringLiteral("*.") + QLatin1String(kProjectExtension)};
}

// Los nombres llevan la fecha delante: el orden alfabético es el de creación.
QStringList newestFirst(const QString& folder)
{
    QStringList files;
    const QDir dir(folder);
    for (const QString& name : dir.entryList(projectFilter(), QDir::Files, QDir::Name | QDir::Reversed))
        files.append(dir.filePath(name));
    return files;
}

QUrl readOrigin(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QUrl(QString::fromUtf8(file.readAll())) : QUrl();
}

// Se reserva sin esperar. Un bloqueo solo caduca si su proceso ya no existe, no por antigüedad.
std::unique_ptr<QLockFile> tryLock(const QString& folder)
{
    auto lock = std::make_unique<QLockFile>(QDir(folder).filePath(kLock));
    lock->setStaleLockTime(0);
    return lock->tryLock(0) ? std::move(lock) : nullptr;
}

} // namespace

// --- Copias de la sesión ---

AutosaveStore::AutosaveStore(QString root) : m_root(std::move(root)) {}

bool AutosaveStore::openSession()
{
    if (!m_session.isEmpty())
        return true;
    const QString folder = QDir(m_root).filePath(QStringLiteral("sesion-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
    if (!QDir().mkpath(folder))
        return false;
    auto lock = tryLock(folder);
    if (!lock)
        return false;
    m_session = folder;
    m_sessionLock = std::move(lock);
    return true;
}

bool AutosaveStore::write(const Project& project, const QUrl& origin)
{
    if (!openSession())
        return false;
    const QDir dir(m_session);
    // Primero a qué archivo pertenece, para que al recuperar se pueda guardar en él.
    QSaveFile originFile(dir.filePath(kOrigin));
    if (!originFile.open(QIODevice::WriteOnly))
        return false;
    originFile.write(origin.toString().toUtf8());
    if (!originFile.commit())
        return false;
    const QString name = QDateTime::currentDateTime().toString(kStamp) + QLatin1Char('.') + QLatin1String(kProjectExtension);
    if (!saveProjectFile(project, dir.filePath(name)))
        return false;
    const QStringList copies = newestFirst(m_session);
    for (qsizetype i = kCopiesPerSession; i < copies.size(); ++i)
        QFile::remove(copies[i]);
    return true;
}

void AutosaveStore::discard()
{
    if (m_session.isEmpty())
        return;
    m_sessionLock.reset(); // Windows no borra un archivo abierto
    QDir(m_session).removeRecursively();
    m_session.clear();
}

// --- Recuperación ---

const std::optional<AutosaveStore::Recovery>& AutosaveStore::findRecovery()
{
    if (m_recovery)
        return m_recovery;
    const QDir root(m_root);
    for (const QString& name : root.entryList({QStringLiteral("sesion-*")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString folder = root.filePath(name);
        if (folder == m_session)
            continue;
        const QStringList files = newestFirst(folder);
        if (files.isEmpty())
            continue;
        const QDateTime when = QFileInfo(files.first()).lastModified();
        if (m_recovery && when <= m_recovery->when)
            continue;
        auto lock = tryLock(folder);
        if (!lock)
            continue; // otra ventana la está usando
        const QStringList current = newestFirst(folder);
        if (current.isEmpty())
            continue;
        m_recovery = Recovery{current, readOrigin(QDir(folder).filePath(kOrigin)), when};
        m_recoveryFolder = folder;
        m_recoveryLock = std::move(lock);
    }
    if (m_recovery)
        return m_recovery;
    // La copia única que dejaban las versiones hasta la 0.9.0.
    const QString legacy = root.filePath(QStringLiteral("recuperacion.") + QLatin1String(kProjectExtension));
    if (QFileInfo::exists(legacy)) {
        m_recovery = Recovery{{legacy}, readOrigin(legacy + QStringLiteral(".origen")), QFileInfo(legacy).lastModified()};
        m_recoveryFolder.clear();
    }
    return m_recovery;
}

void AutosaveStore::discardRecovery()
{
    if (!m_recovery)
        return;
    m_recoveryLock.reset();
    if (!m_recoveryFolder.isEmpty()) {
        QDir(m_recoveryFolder).removeRecursively();
    } else {
        QFile::remove(m_recovery->files.first());
        QFile::remove(m_recovery->files.first() + QStringLiteral(".origen"));
    }
    m_recoveryFolder.clear();
    m_recovery.reset();
}

// --- Versiones anteriores ---

ProjectVersions::ProjectVersions(QString root) : m_root(std::move(root)) {}

QString ProjectVersions::folderFor(const QString& projectPath) const
{
    // En Windows la misma ruta puede llegar con otras mayúsculas.
    const QString key = QDir::cleanPath(QFileInfo(projectPath).absoluteFilePath()).toLower();
    const QByteArray hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex().left(24);
    return QDir(m_root).filePath(QString::fromLatin1(hash));
}

bool ProjectVersions::keep(const QString& projectPath)
{
    QFile file(projectPath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray content = file.readAll();
    const QDateTime when = QFileInfo(projectPath).lastModified();
    const QString folder = folderFor(projectPath);
    const QStringList before = newestFirst(folder);
    if (!before.isEmpty()) {
        QFile last(before.first());
        if (last.open(QIODevice::ReadOnly) && last.readAll() == content)
            return false;
    }
    if (content.isEmpty() || !QDir().mkpath(folder))
        return false;
    QSaveFile out(QDir(folder).filePath(when.toString(kStamp) + QLatin1Char('.') + QLatin1String(kProjectExtension)));
    if (!out.open(QIODevice::WriteOnly) || out.write(content) != content.size() || !out.commit())
        return false;

    int kept = 0;
    QSet<QString> days;
    for (const QString& old : newestFirst(folder)) {
        const QString day = QFileInfo(old).fileName().left(8);
        const bool stays = kept < kRecent || (kept < kMax && !days.contains(day));
        days.insert(day);
        if (stays)
            ++kept;
        else
            QFile::remove(old);
    }
    return true;
}

std::vector<ProjectVersions::Version> ProjectVersions::list(const QString& projectPath) const
{
    std::vector<Version> versions;
    if (projectPath.isEmpty())
        return versions;
    for (const QString& file : newestFirst(folderFor(projectPath)))
        versions.push_back({file, QDateTime::fromString(QFileInfo(file).completeBaseName(), kStamp)});
    return versions;
}
