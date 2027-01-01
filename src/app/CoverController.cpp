#include "CoverController.h"

#include "export/Exporter.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QStandardPaths>

using namespace movix;

CoverController::CoverController(QObject* parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(2); // buscar fotogramas y, a la vez, dibujar la vista previa
}

CoverController::~CoverController()
{
    if (m_cancelSearch)
        *m_cancelSearch = true;
    m_pool.waitForDone();
}

void CoverController::setProject(ProjectController* project)
{
    if (m_project == project)
        return;
    m_project = project;
    emit projectChanged();
}

QVariantList CoverController::designs() const
{
    QVariantList list;
    for (const auto& d : exporting::coverDesigns())
        list.append(QVariantMap{{"id", d.id}, {"name", d.name}, {"color", QColor::fromRgba(d.accent).name()}});
    return list;
}

qint64 CoverController::currentFrame() const
{
    return m_project ? m_project->player()->positionFrame() : 0;
}

QVariantList CoverController::images() const
{
    QVariantList list;
    if (m_project)
        for (const core::MediaItem& m : m_project->project().media)
            if (m.isStill)
                list.append(QVariantMap{{"name", QString::fromStdString(m.name)}, {"path", QString::fromStdString(m.path)}});
    return list;
}

void CoverController::findFrames(bool clean)
{
    if (m_cancelSearch)
        *m_cancelSearch = true;
    m_cancelSearch.reset();
    const int search = ++m_search;
    m_frames.clear();
    m_searching = m_project && m_project->durationFrames() > 0;
    emit framesChanged();
    if (!m_searching)
        return;
    auto cancel = m_cancelSearch = std::make_shared<std::atomic<bool>>(false);
    auto snapshot = m_project->snapshot();
    m_pool.start([this, snapshot, cancel, clean, search] {
        QString error;
        const auto picks = exporting::pickFrames(clean ? exporting::withoutTitles(*snapshot) : *snapshot, kFrames, *cancel, &error);
        if (*cancel)
            return;
        QMetaObject::invokeMethod(this, [this, picks, error, search] {
            if (search != m_search)
                return;
            m_searching = false;
            for (const auto& pick : picks) {
                const QString file = m_dir.filePath(QStringLiteral("fotograma-%1-%2.jpg").arg(search).arg(pick.frame));
                if (pick.image.save(file, "JPG", 90))
                    m_frames.append(QVariantMap{{"frame", qint64(pick.frame)}, {"url", QUrl::fromLocalFile(file)},
                                                {"time", m_project ? m_project->timecode(pick.frame) : QString()}, {"score", pick.score}});
            }
            emit framesChanged();
            if (!error.isEmpty())
                emit errorOccurred(error);
        }, Qt::QueuedConnection);
    });
}

CoverController::Job CoverController::jobFor(const QVariantMap& o) const
{
    Job job;
    job.project = m_project ? m_project->snapshot() : nullptr;
    job.path = o.value("path").toString();
    job.frame = o.value("frame").toLongLong();
    job.clean = o.value("clean", true).toBool();
    job.options.text = o.value("text").toString();
    job.options.design = o.value("design").toString();
    const QColor color(o.value("color").toString());
    job.options.accent = color.isValid() ? std::uint32_t(color.rgba()) : 0;
    job.options.size = QSize(std::clamp(o.value("width", 1280).toInt(), 64, 7680), std::clamp(o.value("height", 720).toInt(), 64, 7680));
    job.options.focus = {o.value("focusX", 0.5).toDouble(), o.value("focusY", 0.5).toDouble()};
    return job;
}

QImage CoverController::background(const Job& job, QString* error)
{
    std::lock_guard lock(m_mutex);
    const bool same = !m_cached.isNull() && job.path == m_cachedJob.path
                      && (!job.path.isEmpty() || (job.project == m_cachedJob.project && job.frame == m_cachedJob.frame && job.clean == m_cachedJob.clean));
    if (same)
        return m_cached;
    QImage image;
    if (!job.path.isEmpty()) {
        QImageReader reader(job.path);
        reader.setAutoTransform(true); // las fotos de móvil, derechas
        image = reader.read();
        if (image.isNull())
            *error = tr("No se pudo leer la imagen «%1».").arg(QFileInfo(job.path).fileName());
    } else if (!job.project || job.project->duration() <= 0) {
        *error = tr("La línea de tiempo está vacía. Elige una imagen de la biblioteca.");
    } else {
        const core::Project project = job.clean ? exporting::withoutTitles(*job.project) : *job.project;
        exporting::FrameGrabber grabber(project);
        // Si solo había títulos, sin ellos no queda nada que componer.
        if (grabber.ready(error)) {
            image = grabber.grab(job.frame);
            if (image.isNull())
                *error = tr("En ese momento del video solo hay títulos. Elige otro fotograma o una imagen.");
        }
    }
    m_cachedJob = job;
    m_cached = image;
    return image;
}

void CoverController::update(const QVariantMap& options)
{
    m_next = std::make_unique<Job>(jobFor(options));
    // La vista previa, a la mitad de una pantalla como mucho: se redibuja mientras se escribe.
    QSize& size = m_next->options.size;
    if (std::max(size.width(), size.height()) > 960)
        size = size.scaled(960, 960, Qt::KeepAspectRatio);
    startPreview();
}

void CoverController::startPreview()
{
    if (m_drawing || !m_next)
        return;
    m_drawing = true;
    const Job job = *std::exchange(m_next, nullptr);
    const QString file = m_dir.filePath(QStringLiteral("vista-%1.png").arg(++m_counter));
    m_pool.start([this, job, file] {
        QString error;
        const QImage cover = exporting::renderCover(background(job, &error), job.options);
        const bool ok = !cover.isNull() && cover.save(file, "PNG", 80);
        QMetaObject::invokeMethod(this, [this, ok, error, file] {
            m_drawing = false;
            const QString old = m_preview.toLocalFile();
            m_preview = ok ? QUrl::fromLocalFile(file) : QUrl();
            m_error = ok ? QString() : error;
            emit previewChanged();
            if (!old.isEmpty())
                QFile::remove(old);
            startPreview();
        }, Qt::QueuedConnection);
    });
}

QUrl CoverController::suggestedFile() const
{
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    return QUrl::fromLocalFile(QDir(folder).filePath(tr("%1 - miniatura.jpg").arg(m_project ? m_project->projectName() : tr("Sin título"))));
}

void CoverController::save(const QUrl& file, const QVariantMap& options)
{
    QString path = file.toLocalFile();
    if (path.isEmpty() || m_saving)
        return;
    if (QFileInfo(path).suffix().isEmpty())
        path += QStringLiteral(".jpg");
    m_saving = true;
    emit savingChanged();
    m_pool.start([this, path, job = jobFor(options)] {
        QString error;
        const QImage cover = exporting::renderCover(background(job, &error), job.options);
        const bool ok = !cover.isNull() && exporting::saveCover(cover, path, kMaxJpeg, &error);
        QMetaObject::invokeMethod(this, [this, ok, error, path] {
            m_saving = false;
            emit savingChanged();
            if (ok)
                emit saved(path);
            else
                emit errorOccurred(error);
        }, Qt::QueuedConnection);
    });
}
