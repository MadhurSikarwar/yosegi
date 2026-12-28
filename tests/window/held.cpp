#include "Held.h"
#include "../Machine.h"
#if defined (_WIN32)
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

namespace yosegi::test
{
static double seconds (FILETIME f)
{
    return (double) ((std::uint64_t) f.dwHighDateTime << 32 | f.dwLowDateTime) / 1e7;
}

Held held()
{
    Held h; const auto me = GetCurrentProcess(); const auto id = GetCurrentProcessId();

    PROCESS_MEMORY_COUNTERS_EX memory {}; memory.cb = sizeof (memory);
    if (GetProcessMemoryInfo (me, reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&memory), sizeof (memory))) h.memory = (std::int64_t) memory.PrivateUsage;
    DWORD handles = 0; if (GetProcessHandleCount (me, &handles)) h.handles = (int) handles;
    h.drawing = (int) GetGuiResources (me, GR_GDIOBJECTS); h.windows = (int) GetGuiResources (me, GR_USEROBJECTS);
    FILETIME begun, ended, kernel, user; if (GetProcessTimes (me, &begun, &ended, &kernel, &user)) h.cpu = seconds (kernel) + seconds (user);

    const auto all = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0); if (all == INVALID_HANDLE_VALUE) return h;
    PROCESSENTRY32W e {}; e.dwSize = sizeof (e);
    for (BOOL more = Process32FirstW (all, &e); more; more = Process32NextW (all, &e))
    {
        if (e.th32ProcessID == id) h.threads = (int) e.cntThreads;
        if (e.th32ParentProcessID == id) ++h.programs;
    }
    CloseHandle (all); return h;
}

#else
namespace yosegi::test
{
Held held() { Held h; h.memory = memoryTaken(); h.handles = openThings(); h.threads = threadsNow(); h.cpu = workOfProgram(); h.programs = childrenNamed ({}); return h; }
#endif
bool endProgram (int id) { return endHard (id); }
} // namespace yosegi::test
