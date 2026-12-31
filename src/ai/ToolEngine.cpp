#include "ai/ToolEngine.h"

#include "ai/ChildProcess.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace movix::ai {

ToolEngine::ToolEngine(const QString& program, const QString& prefix, QObject* parent)
    : QObject(parent), m_program(program), m_prefix(prefix)
{
}

ToolEngine::~ToolEngine()
{
    cancel();
}

QTemporaryDir& ToolEngine::prepare(const QString& folder)
{
    m_work = std::make_unique<QTemporaryDir>();
    m_folder = folder;
    m_log.clear();
    m_line.clear();
    return *m_work;
}

void ToolEngine::start(const QStringList& arguments, const QProcessEnvironment& environment, bool ready)
{
    m_process = new QProcess(this);
#ifdef Q_OS_WIN
    const QString file = m_program + QStringLiteral(".exe");
#else
    const QString file = m_program;
#endif
    m_process->setProgram(QDir(QCoreApplication::applicationDirPath()).filePath(file));
    m_process->setArguments(arguments);
    m_process->setProcessEnvironment(environment);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::started, this, [this] {
        if (!endWithApplication(m_process->processId()))
            qWarning("%s: seguiría abierto si la aplicación se cierra de golpe", qUtf8Printable(m_program));
    });
    connect(m_process, &QProcess::readyRead, this, &ToolEngine::onOutput);
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        onEnded(status == QProcess::NormalExit && code == 0);
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            onEnded(false);
    }, Qt::QueuedConnection); // quien hace el encargo ya ha vuelto
    if (ready)
        m_process->start(QIODevice::ReadOnly);
    else
        QMetaObject::invokeMethod(this, [this] { onEnded(false); }, Qt::QueuedConnection);
}

void ToolEngine::onOutput()
{
    m_line += m_process->readAll();
    qsizetype end;
    while ((end = m_line.indexOf('\n')) >= 0) {
        const QString line = QString::fromUtf8(m_line.first(end)).trimmed();
        m_line.remove(0, end + 1);
        m_log = (m_log + line + QLatin1Char('\n')).right(2000);
        emit progress(read(line));
    }
}

bool ToolEngine::save(const QString& from, const QString& to) const
{
    return QFile::rename(from, to) || QFile::copy(from, to);
}

void ToolEngine::onEnded(bool ok)
{
    if (!m_process)
        return;
    const bool started = m_process->error() != QProcess::FailedToStart;
    QStringList files;
    if (ok) {
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        QDir().mkpath(m_folder);
        for (const QString& from : results(*m_work)) {
            const QString to = m_folder + QStringLiteral("/%1-%2-%3.wav").arg(m_prefix, stamp).arg(files.size() + 1);
            if (save(from, to))
                files << to;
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
        qWarning("%s: %s", qUtf8Printable(m_program), qUtf8Printable(m_log));
    clear();
    emit failed(message(started, noMemory));
}

void ToolEngine::cancel()
{
    if (!m_process)
        return;
    m_process->disconnect(this);
    m_process->kill();
    m_process->waitForFinished(5000); // para poder borrar su carpeta
    clear();
}

void ToolEngine::clear()
{
    m_process->deleteLater();
    m_process = nullptr;
    m_work.reset();
}

} // namespace movix::ai
