#pragma once

#include "core/Project.h"

#include <QDateTime>
#include <QLockFile>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <memory>
#include <optional>
#include <vector>

// Copias automáticas de los cambios sin guardar. Cada ventana abierta tiene su propia carpeta
// («sesion-<id>») con un bloqueo mientras vive: así ninguna ofrece ni borra las copias de otra.
// Una carpeta con copias y sin bloqueo es de un cierre inesperado y se puede recuperar.
class AutosaveStore {
public:
    static constexpr int kCopiesPerSession = 5;

    // Copias de una sesión que no se cerró bien, de la más nueva a la más antigua.
    struct Recovery {
        QStringList files;
        QUrl origin; // archivo del proyecto; vacío si nunca se guardó
        QDateTime when;
    };

    explicit AutosaveStore(QString root);

    // Guarda una copia más y quita las que sobran. La sesión se crea con la primera.
    bool write(const movix::core::Project& project, const QUrl& origin);
    // Quita las copias de esta sesión (proyecto guardado, descartado o cierre ordenado).
    void discard();

    // Busca el cierre inesperado más reciente y lo reserva para esta ventana.
    const std::optional<Recovery>& findRecovery();
    const std::optional<Recovery>& recovery() const { return m_recovery; }
    // Borra las copias reservadas (recuperadas o descartadas).
    void discardRecovery();

private:
    bool openSession();

    QString m_root;
    QString m_session; // carpeta de esta ventana; vacía hasta la primera copia
    std::unique_ptr<QLockFile> m_sessionLock;
    std::optional<Recovery> m_recovery;
    QString m_recoveryFolder; // vacía si es la copia única de las versiones hasta la 0.9.0
    std::unique_ptr<QLockFile> m_recoveryLock;
};

// Versiones anteriores de cada proyecto: antes de sobrescribir un archivo al guardar se conserva
// una copia de lo que contenía.
class ProjectVersions {
public:
    static constexpr int kRecent = 10; // las últimas, todas
    static constexpr int kMax = 30;    // y de las anteriores, la última de cada día

    struct Version {
        QString file;
        QDateTime when; // cuándo se guardó
    };

    explicit ProjectVersions(QString root);

    // Conserva el contenido actual de `projectPath` (nada si no existe o si ya está conservado).
    bool keep(const QString& projectPath);
    // De la más nueva a la más antigua.
    std::vector<Version> list(const QString& projectPath) const;

private:
    QString folderFor(const QString& projectPath) const;

    QString m_root;
};
