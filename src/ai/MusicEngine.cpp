#include "ai/MusicEngine.h"

#include "ai/ModelCatalog.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <algorithm>

namespace movix::ai {

double MusicProgress::read(const QString& line)
{
    // Reparto medido con pistas de 30 a 240 s: preparar, componer, sintetizar y pasar a audio.
    constexpr double kPlan = 0.1, kCompose = 0.55, kRender = 0.78;
    static const QRegularExpression step(QStringLiteral("^\\[LM\\] Music step (\\d+)"));
    double value = m_value;
    if (const auto m = step.match(line); m.hasMatch())
        value = kPlan + (kCompose - kPlan) * std::min(1.0, m.captured(1).toDouble() / std::max(1.0, m_steps));
    else if (line.startsWith(QLatin1String("[LM] Plan step")))
        value = kPlan / 2;
    else if (line.startsWith(QLatin1String("[Render] Conditions")))
        value = kCompose;
    else if (line.startsWith(QLatin1String("[Render] Song")))
        value = kCompose + (kRender - kCompose) * std::min(1.0, double(++m_songs) / m_count);
    else if (line.startsWith(QLatin1String("[Render] Audio")))
        value = kRender + (0.99 - kRender) * std::min(1.0, double(++m_audios) / m_count);
    m_value = std::max(m_value, value);
    return m_value;
}

MusicEngine::MusicEngine(QObject* parent)
    : QObject(parent)
{
}

MusicEngine::~MusicEngine()
{
    cancel();
}

void MusicEngine::generate(const MusicRequest& r, const QString& folder)
{
    if (busy())
        return;
    const ModelInfo* model = findModel(musicModel());
    m_work = std::make_unique<QTemporaryDir>();
    m_folder = folder;
    m_log.clear();
    m_line.clear();
    const int count = std::clamp(r.count, 1, 3);
    const double seconds = std::clamp(r.seconds, kMusicMinSeconds, kMusicMaxSeconds);
    m_progress = std::make_unique<MusicProgress>(seconds, count);

    const qint64 seed = r.seed >= 0 ? r.seed : QRandomGenerator::global()->bounded(1, 1'000'000'000);
    const QJsonObject json{{"caption", r.description}, {"lyrics", ""}, // sin letra = instrumental
                           {"duration", seconds}, {"lm_seed", seed}, {"seed", seed}, {"lm_batch_size", count},
                           {"streaming", false}, {"output_format", "wav16"}};
    QFile file(m_work->filePath(QStringLiteral("peticion.json")));
    const bool written = file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(json).toJson()) > 0;
    file.close();

    m_process = new QProcess(this);
#ifdef Q_OS_WIN
    m_process->setProgram(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("movix-music.exe")));
#else
    m_process->setProgram(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("movix-music")));
#endif
    const auto path = [&](qsizetype i) { return QDir::toNativeSeparators(modelFilePath(*model, model->files[size_t(i)].name)); };
    m_process->setArguments({"--lm", path(0), "--dit", path(1), "--decoder", path(2), "--request", QDir::toNativeSeparators(file.fileName()),
                             "--out", QDir::toNativeSeparators(m_work->filePath(QStringLiteral("musica.wav"))), "--low-vram"});
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyRead, this, &MusicEngine::onOutput);
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        onEnded(status == QProcess::NormalExit && code == 0);
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            onEnded(false);
    }, Qt::QueuedConnection); // quien llama a generate() ya ha vuelto
    if (written)
        m_process->start(QIODevice::ReadOnly);
    else
        QMetaObject::invokeMethod(this, [this] { onEnded(false); }, Qt::QueuedConnection);
}

void MusicEngine::onOutput()
{
    m_line += m_process->readAll();
    qsizetype end;
    while ((end = m_line.indexOf('\n')) >= 0) {
        const QString line = QString::fromUtf8(m_line.first(end)).trimmed();
        m_line.remove(0, end + 1);
        m_log = (m_log + line + QLatin1Char('\n')).right(2000);
        emit progress(m_progress->read(line));
    }
}

void MusicEngine::onEnded(bool ok)
{
    if (!m_process)
        return;
    const bool started = m_process->error() != QProcess::FailedToStart;
    QStringList files;
    if (ok) {
        const QDir work(m_work->path());
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        QDir().mkpath(m_folder);
        for (const QString& name : work.entryList({QStringLiteral("*.wav")}, QDir::Files, QDir::Name)) {
            const QString target = m_folder + QStringLiteral("/musica-%1-%2.wav").arg(stamp).arg(files.size() + 1);
            if (QFile::rename(work.filePath(name), target) || QFile::copy(work.filePath(name), target))
                files << target;
        }
    }
    static const QRegularExpression memory(QStringLiteral("out of (device |host )?memory|OutOfDeviceMemory|failed to allocate|allocat\\w+ failed"),
                                           QRegularExpression::CaseInsensitiveOption);
    const bool noMemory = memory.match(m_log).hasMatch();
    if (!files.isEmpty()) {
        clear();
        emit finished(files);
        return;
    }
    if (started)
        qWarning("movix-music: %s", qUtf8Printable(m_log));
    clear();
    emit failed(!started   ? tr("No se pudo iniciar el programa que crea la música (movix-music). Vuelve a instalar Nova MovixStudio.")
                : noMemory ? tr("No hay memoria suficiente en la tarjeta gráfica para crear la música. Cierra otros programas que la usen o pide menos duración.")
                           : tr("No se pudo crear la música. Prueba otra vez o con otra descripción."));
}

void MusicEngine::cancel()
{
    if (!m_process)
        return;
    m_process->disconnect(this);
    m_process->kill();
    m_process->waitForFinished(5000); // para poder borrar su carpeta
    clear();
}

void MusicEngine::clear()
{
    m_process->deleteLater();
    m_process = nullptr;
    m_work.reset();
}

} // namespace movix::ai
