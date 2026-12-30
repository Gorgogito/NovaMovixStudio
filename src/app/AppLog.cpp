#include "AppLog.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QSysInfo>

#include <atomic>
#include <exception>
#include <string>

#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#endif

extern "C" {
#include <libavutil/log.h>
}

namespace movix::app::log {
namespace {

QMutex g_mutex;
QFile g_file;
QString g_folder;
qint64 g_written = 0;
constexpr qint64 kMaxBytes = 5 * 1024 * 1024; // un aviso repetido sin fin no debe llenar el disco
QtMessageHandler g_previous = nullptr;

void writeLine(const char* level, const QString& text)
{
    const QByteArray line = (QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz ")) + QLatin1String(level)
                             + QLatin1Char(' ') + text + QLatin1Char('\n')).toUtf8();
    QMutexLocker lock(&g_mutex);
    if (!g_file.isOpen() || g_written > kMaxBytes)
        return;
    g_written += line.size();
    g_file.write(g_written > kMaxBytes ? QByteArray("--- registro lleno: no se anota nada más ---\n") : line);
    g_file.flush(); // si el programa se cierra de golpe, lo anotado ya está en el archivo
}

void onQtMessage(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    const char* level = "INFO ";
    switch (type) {
    case QtDebugMsg: level = "DEBUG"; break;
    case QtInfoMsg: level = "INFO "; break;
    case QtWarningMsg: level = "AVISO"; break;
    case QtCriticalMsg: level = "ERROR"; break;
    case QtFatalMsg: level = "FATAL"; break;
    }
    const bool named = context.category && qstrcmp(context.category, "default") != 0;
    writeLine(level, named ? QLatin1String(context.category) + QStringLiteral(": ") + message : message);
    if (g_previous)
        g_previous(type, context, message);
}

void onFfmpegMessage(void* source, int level, const char* format, va_list args)
{
    if (level > av_log_get_level())
        return;
    char text[1024];
    int prefix = 1;
    av_log_format_line2(source, level, format, args, text, int(sizeof text), &prefix);
    const QString line = QString::fromUtf8(text).trimmed();
    if (!line.isEmpty())
        writeLine("AVISO", QStringLiteral("ffmpeg: ") + line);
}

void prune(const QDir& dir, const QString& pattern, int keep)
{
    const QStringList names = dir.entryList({pattern}, QDir::Files, QDir::Name | QDir::Reversed);
    for (qsizetype i = keep; i < names.size(); ++i)
        QFile::remove(dir.filePath(names[i])); // uno abierto por otra ventana se queda
}

#ifdef _WIN32
// Se prepara al empezar: durante un fallo no se puede reservar memoria con seguridad.
std::wstring g_dumpPath;
std::atomic<bool> g_dumping{false};
LPTOP_LEVEL_EXCEPTION_FILTER g_previousFilter = nullptr;
std::terminate_handler g_previousTerminate = nullptr;

void writeDump(EXCEPTION_POINTERS* exception)
{
    if (g_dumping.exchange(true))
        return;
    const HANDLE file = CreateFileW(g_dumpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    MINIDUMP_EXCEPTION_INFORMATION info{GetCurrentThreadId(), exception, FALSE};
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, MINIDUMP_TYPE(MiniDumpNormal | MiniDumpWithThreadInfo),
                      exception ? &info : nullptr, nullptr, nullptr);
    CloseHandle(file);
}

LONG dumpFilter(EXCEPTION_POINTERS* exception)
{
    writeDump(exception);
    return EXCEPTION_EXECUTE_HANDLER;
}

// std::terminate no trae datos de excepción, y sin ellos el volcado del propio proceso sale vacío:
// se lanza una para tenerlos.
void writeTerminateDump()
{
    __try {
        RaiseException(0xE0000001, 0, 0, nullptr);
    } __except (dumpFilter(GetExceptionInformation())) {
    }
}

LONG WINAPI onCrash(EXCEPTION_POINTERS* exception)
{
    writeDump(exception);
    return EXCEPTION_CONTINUE_SEARCH; // Windows sigue con su tratamiento habitual
}
#endif

} // namespace

bool start(const QString& folder, const QString& version)
{
    if (!QDir().mkpath(folder))
        return false;
    const QDir dir(folder);
    prune(dir, QStringLiteral("nova-*.log"), kKeptLogs - 1);
    prune(dir, QStringLiteral("nova-*.dmp"), kKeptDumps);
    const QString base = dir.filePath(QStringLiteral("nova-%1-%2")
                                          .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")))
                                          .arg(QCoreApplication::applicationPid()));
    {
        QMutexLocker lock(&g_mutex);
        g_file.close();
        g_file.setFileName(base + QStringLiteral(".log"));
        if (!g_file.open(QIODevice::WriteOnly | QIODevice::Append))
            return false;
        g_written = 0;
        g_folder = folder;
    }
    writeLine("INFO ", QStringLiteral("Nova MovixStudio %1 · Qt %2 · %3 · %4")
                           .arg(version, QLatin1String(qVersion()), QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture()));
    g_previous = qInstallMessageHandler(onQtMessage);
    av_log_set_callback(onFfmpegMessage);
#ifdef _WIN32
    g_dumpPath = QDir::toNativeSeparators(base + QStringLiteral(".dmp")).toStdWString();
    g_previousFilter = SetUnhandledExceptionFilter(onCrash);
    // Las excepciones de C++ sin capturar terminan el programa sin pasar por el filtro anterior.
    g_previousTerminate = std::set_terminate([] {
        writeTerminateDump();
        std::abort();
    });
#endif
    return true;
}

void stop()
{
    if (g_folder.isEmpty())
        return;
    qInstallMessageHandler(g_previous);
    g_previous = nullptr;
    av_log_set_callback(av_log_default_callback);
#ifdef _WIN32
    SetUnhandledExceptionFilter(g_previousFilter);
    std::set_terminate(g_previousTerminate);
#endif
    writeLine("INFO ", QStringLiteral("Cierre normal"));
    QMutexLocker lock(&g_mutex);
    g_file.close();
    g_folder.clear();
}

QString folder()
{
    return g_folder;
}

} // namespace movix::app::log
