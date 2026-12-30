#pragma once

#include "core/Project.h"
#include "export/Exporter.h"

#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

// Exportación desde la interfaz: ofrece las salidas que funcionan en este equipo, lanza la
// exportación en un hilo con una instantánea del proyecto e informa del progreso. Además de
// exportar al momento, mantiene una cola de trabajos que se hacen uno tras otro.
class ExportController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Lo crea ProjectController")
    Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(double speed READ speed NOTIFY progressChanged)          // fotogramas por segundo
    Q_PROPERTY(double remaining READ remaining NOTIFY progressChanged)  // segundos estimados
    Q_PROPERTY(QString bottleneck READ bottleneck NOTIFY progressChanged)
    // [{file, name, kind, state, message}]; state es "pending", "running", "done" o "failed".
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(int pending READ pending NOTIFY queueChanged)
    Q_PROPERTY(bool queueRunning READ isQueueRunning NOTIFY runningChanged)

public:
    using SnapshotSource = std::function<std::shared_ptr<const movix::core::Project>()>;
    explicit ExportController(SnapshotSource source, QObject* parent = nullptr);
    ~ExportController() override;

    bool isRunning() const { return m_running; }
    bool isQueueRunning() const { return m_current >= 0; }
    double progress() const { return m_progress; }
    double speed() const { return m_speed; }
    double remaining() const { return m_remaining; }
    QString bottleneck() const { return m_bottleneck; }
    QVariantList queue() const;
    int pending() const;

    // Lista de {name, label, hardware, extension, audioCodec, kind, audioBitRate} de las salidas
    // utilizables: primero los códecs de video; kind es "video", "gif", "images" o "audio".
    Q_INVOKABLE QVariantList videoCodecs() const;
    // Archivo libre en la carpeta de videos: ni existe ni está ya en la cola.
    Q_INVOKABLE QUrl suggestedFile(const QString& projectName, const QString& extension) const;
    // settings: path (url), width, height, fpsNum, fpsDen, codec, quality ("alta"/"media"/"baja"),
    // bitRateKbps (0 = calidad constante), audioCodec, audioKbps, includeAudio, tenBit,
    // rangeStart y rangeEnd (fotogramas de la secuencia principal, sin incluir el último; −1 = hasta el final).
    // Exporta ahora; no hace nada si ya hay una exportación en curso.
    Q_INVOKABLE void start(const QVariantMap& settings);
    // Añade a la cola el proyecto tal como está ahora. false si otro trabajo pendiente ya escribe
    // en ese archivo.
    Q_INVOKABLE bool enqueue(const QVariantMap& settings);
    // Hace los trabajos pendientes, en orden.
    Q_INVOKABLE void startQueue();
    // Quita un trabajo que no esté en curso.
    Q_INVOKABLE void removeJob(int index);
    Q_INVOKABLE void clearFinishedJobs();
    // Cancela lo que esté en curso; los trabajos que faltan quedan pendientes.
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void revealInExplorer(const QUrl& file) const;

signals:
    void runningChanged();
    void progressChanged();
    void queueChanged();
    // Fin de una exportación hecha con start().
    void finished(bool ok, const QString& message, const QUrl& file);
    // Fin de startQueue(): trabajos terminados bien y mal, y si se canceló.
    void queueFinished(int done, int failed, bool cancelled);

private:
    enum class State { Pending, Running, Done, Failed };
    struct Job {
        std::shared_ptr<const movix::core::Project> project;
        movix::exporting::ExportSettings settings;
        State state = State::Pending;
        QString message;
    };

    movix::exporting::ExportSettings settingsFrom(const QVariantMap& s) const;
    bool queued(const QString& path) const; // un trabajo sin terminar escribe ahí
    void launch(const Job& job);
    void jobEnded(bool ok, bool cancelled, const QString& error, const QUrl& file);
    bool launchNext();

    SnapshotSource m_source;
    std::thread m_thread;
    std::atomic<bool> m_cancel{false};
    bool m_running = false;
    double m_progress = 0;
    double m_speed = 0;
    double m_remaining = 0;
    QString m_bottleneck;
    std::vector<Job> m_jobs;
    int m_current = -1; // trabajo de la cola en curso (-1: ninguno)
    int m_done = 0, m_failed = 0; // de la pasada actual de la cola
};
