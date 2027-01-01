#pragma once

#include "ProjectController.h"
#include "export/Cover.h"

#include <QObject>
#include <QPointer>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <memory>
#include <mutex>

// Miniatura de portada: propone fotogramas del video, enseña cómo queda con el título y la guarda. Trabaja
// con una copia del proyecto en segundo plano y no cambia nada en él.
//
// Opciones (QVariantMap): path (una imagen; vacío = un fotograma del video), frame, text, design, color
// ("" = el del diseño), width, height, focusX, focusY (0..1) y clean (sin los títulos del video).
class CoverController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ProjectController* project READ project WRITE setProject NOTIFY projectChanged)
    Q_PROPERTY(QVariantList designs READ designs CONSTANT) // [{id, name, color}]
    Q_PROPERTY(QVariantList frames READ frames NOTIFY framesChanged) // [{frame, url, time, score}]
    Q_PROPERTY(bool searching READ searching NOTIFY framesChanged)
    Q_PROPERTY(QUrl preview READ preview NOTIFY previewChanged)
    Q_PROPERTY(bool saving READ saving NOTIFY savingChanged)
    Q_PROPERTY(QString error READ error NOTIFY previewChanged)

public:
    static constexpr int kFrames = 6;
    static constexpr qint64 kMaxJpeg = 2'000'000; // YouTube no acepta miniaturas de más de 2 MB

    explicit CoverController(QObject* parent = nullptr);
    ~CoverController() override;

    ProjectController* project() const { return m_project; }
    void setProject(ProjectController* project);
    QVariantList designs() const;
    QVariantList frames() const { return m_frames; }
    bool searching() const { return m_searching; }
    QUrl preview() const { return m_preview; }
    bool saving() const { return m_saving; }
    QString error() const { return m_error; }

    // Busca fotogramas apropiados en la línea de tiempo → framesChanged().
    Q_INVOKABLE void findFrames(bool clean);
    // Fotograma en el que está el cabezal.
    Q_INVOKABLE qint64 currentFrame() const;
    // Imágenes fijas de la biblioteca: [{name, path}].
    Q_INVOKABLE QVariantList images() const;
    // Dibuja la vista previa; si llegan varias seguidas, solo la última → previewChanged().
    Q_INVOKABLE void update(const QVariantMap& options);
    Q_INVOKABLE QUrl suggestedFile() const;
    Q_INVOKABLE void save(const QUrl& file, const QVariantMap& options); // → saved() o errorOccurred()

signals:
    void projectChanged();
    void framesChanged();
    void previewChanged();
    void savingChanged();
    void saved(const QString& path);
    void errorOccurred(const QString& message);

private:
    struct Job {
        std::shared_ptr<const movix::core::Project> project;
        QString path;
        qint64 frame = 0;
        bool clean = true;
        movix::exporting::CoverOptions options;
    };
    Job jobFor(const QVariantMap& options) const;
    void startPreview();
    QImage background(const Job& job, QString* error); // en el hilo de trabajo

    QPointer<ProjectController> m_project;
    QTemporaryDir m_dir;
    QVariantList m_frames;
    bool m_searching = false;
    std::shared_ptr<std::atomic<bool>> m_cancelSearch;
    int m_search = 0; // la búsqueda vigente
    QUrl m_preview;
    QString m_error;
    int m_counter = 0;
    std::unique_ptr<Job> m_next; // la vista previa pedida mientras se dibuja otra
    bool m_drawing = false;
    bool m_saving = false;

    // Último fondo compuesto: cambiar el título no vuelve a leer el video.
    std::mutex m_mutex;
    Job m_cachedJob;
    QImage m_cached;

    QThreadPool m_pool; // el último: al destruirse espera a los trabajos, que usan lo de arriba
};
