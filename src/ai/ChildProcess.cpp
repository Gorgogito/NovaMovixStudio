#include "ai/ChildProcess.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace movix::ai {

#ifdef _WIN32

bool endWithApplication(qint64 pid)
{
    // Un trabajo de Windows que cierra sus procesos al soltarse su último identificador, que es este y nadie
    // lo cierra: lo suelta el sistema cuando la aplicación termina, como sea que termine.
    static const HANDLE job = [] {
        HANDLE h = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (h && !SetInformationJobObject(h, JobObjectExtendedLimitInformation, &info, sizeof(info))) {
            CloseHandle(h);
            h = nullptr;
        }
        return h;
    }();
    if (!job || pid <= 0)
        return false;
    const HANDLE process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(pid));
    if (!process)
        return false;
    const bool ok = AssignProcessToJobObject(job, process);
    CloseHandle(process);
    return ok;
}

#else

bool endWithApplication(qint64)
{
    return false;
}

#endif

} // namespace movix::ai
