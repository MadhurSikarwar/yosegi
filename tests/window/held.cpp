#include "Held.h"
#include "../Machine.h"
#include "../Watched.h"
#if defined (_WIN32)
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <vector>
#include <cstdlib>

namespace yosegi::test
{
static double seconds (FILETIME f)
{
    return (double) ((std::uint64_t) f.dwHighDateTime << 32 | f.dwLowDateTime) / 1e7;
}

static std::array<bool, 1024> notOurs {};
/** How many pieces of each small size there are. */
static std::array<int, 1024> sizes()
{
    std::array<int, 1024> r {}; const auto heap = GetProcessHeap(); HeapLock (heap); PROCESS_HEAP_ENTRY p {}; while (HeapWalk (heap, &p)) if (p.wFlags & PROCESS_HEAP_ENTRY_BUSY && p.cbData < r.size()) ++r[p.cbData]; HeapUnlock (heap); return r;
}
std::string learnWhatThreadsLeave()
{
    constexpr int many = 200; auto start = [] (int n) { for (int i = 0; i < n; ++i) { const auto t = CreateThread (nullptr, 0, [] (void*) -> DWORD { return 0; }, nullptr, 0, nullptr); WaitForSingleObject (t, INFINITE); CloseHandle (t); } Sleep (50); };
    std::string said; start (50); const auto a = sizes(); start (many); const auto b = sizes(); start (many); const auto c = sizes();
    // Each of the threads has to leave one, both times. Whatever else goes on in the program does not hit that number twice.
    for (size_t n = 1; n < a.size(); ++n) if (std::abs (b[n] - a[n] - many) <= many / 20 && std::abs (c[n] - b[n] - many) <= many / 20) { notOurs[n] = true; said += (said.empty() ? "" : ", ") + std::to_string (n) + " bytes"; }
    return said + (said.empty() ? "" : GetModuleHandleW (L"nvwgf2umx.dll") ? ", with the driver of NVIDIA in the program" : "");
}

/** Every piece with its size. The list has a place of its own, because what it takes must not be on the heap that it walks. */
struct Pieces { std::pair<void*, size_t>* all = static_cast<std::pair<void*, size_t>*> (VirtualAlloc (nullptr, most * sizeof (std::pair<void*, size_t>), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)); size_t count = 0; static constexpr size_t most = 1 << 22;
    void look() { const auto heap = GetProcessHeap(); count = 0; HeapLock (heap); PROCESS_HEAP_ENTRY p {}; while (HeapWalk (heap, &p)) if (p.wFlags & PROCESS_HEAP_ENTRY_BUSY && count < most && ! (p.cbData < notOurs.size() && notOurs[p.cbData])) all[count++] = { p.lpData, p.cbData }; HeapUnlock (heap); std::sort (all, all + count); } };
static Pieces& before() { static Pieces p; return p; }
/** How many handles there are of each kind: files, events, threads. */
static std::map<std::string, int> kinds()
{
    using Ask = LONG (NTAPI*) (HANDLE, int, void*, ULONG, ULONG*); static const auto ask = reinterpret_cast<Ask> (GetProcAddress (GetModuleHandleW (L"ntdll.dll"), "NtQueryObject")); std::map<std::string, int> r;
    for (std::uintptr_t h = 4; h < 0x8000; h += 4) { DWORD flags = 0; if (! GetHandleInformation (reinterpret_cast<HANDLE> (h), &flags)) continue; alignas (8) unsigned char b[1024] {}; ULONG n = 0; if (ask == nullptr || ask (reinterpret_cast<HANDLE> (h), 2 /* its kind */, b, sizeof (b), &n) != 0) continue; const auto length = *reinterpret_cast<const USHORT*> (b) / 2; const auto* name = *reinterpret_cast<const wchar_t* const*> (b + 8); std::string s; for (int i = 0; i < length; ++i) s += (char) name[i]; ++r[s]; }
    return r;
}
static std::map<std::string, int> kindsBefore;
void rememberPieces() { before().look(); kindsBefore = kinds(); }
void tellPieces()
{
    static Pieces now; now.look(); std::map<size_t, std::vector<void*>> fresh; for (size_t i = 0; i < now.count; ++i) if (! std::binary_search (before().all, before().all + before().count, now.all[i])) fresh[now.all[i].second].push_back (now.all[i].first);
    std::vector<std::pair<size_t, std::vector<void*>>> v (fresh.begin(), fresh.end()); std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.second.size() > b.second.size(); });
    for (size_t i = 0; i < v.size() && i < 16; ++i)
    {
        std::printf ("       %5d of %5d bytes:", (int) v[i].second.size(), (int) v[i].first);
        for (size_t k = 0; k < 3 && k < v[i].second.size(); ++k)
        {
            // It may be gone by now, so it is asked for like the memory of another program.
            unsigned char b[88] {}; SIZE_T n = 0; ReadProcessMemory (GetCurrentProcess(), v[i].second[k * v[i].second.size() / 3], b, std::min<size_t> (sizeof (b), v[i].first), &n); std::printf ("%s ", k ? "\n                              " : ""); for (size_t j = 0; j < n; ++j) std::printf ("%c", b[j] >= 32 && b[j] < 127 ? b[j] : '.');
        }
        std::printf ("\n");
    }
    for (auto& [k, n] : kinds()) if (n != kindsBefore[k]) std::printf ("       %+d handles of the kind %s\n", n - kindsBefore[k], k.c_str());
    std::fflush (stdout);
}

Held held()
{
    Held h; const auto me = GetCurrentProcess(); const auto id = GetCurrentProcessId();

    PROCESS_MEMORY_COUNTERS_EX memory {}; memory.cb = sizeof (memory);
    if (GetProcessMemoryInfo (me, reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&memory), sizeof (memory))) h.memory = (std::int64_t) memory.PrivateUsage;
    DWORD handles = 0; if (GetProcessHandleCount (me, &handles)) h.handles = (int) handles;
    h.drawing = (int) GetGuiResources (me, GR_GDIOBJECTS); h.windows = (int) GetGuiResources (me, GR_USEROBJECTS);
    FILETIME begun, ended, kernel, user; if (GetProcessTimes (me, &begun, &ended, &kernel, &user)) h.cpu = seconds (kernel) + seconds (user);

    // What malloc and new have given out, piece by piece. One that is lost in each round shows as exactly that.
    if constexpr (! watchedBuild)
    {
        const auto heap = GetProcessHeap(); HeapLock (heap); PROCESS_HEAP_ENTRY p {};
        while (HeapWalk (heap, &p)) if (p.wFlags & PROCESS_HEAP_ENTRY_BUSY && ! (p.cbData < notOurs.size() && notOurs[p.cbData])) { ++h.pieces; h.taken += p.cbData; }
        HeapUnlock (heap);
    }

    const auto all = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0); if (all == INVALID_HANDLE_VALUE) return h;
    PROCESSENTRY32W e {}; e.dwSize = sizeof (e);
    for (BOOL more = Process32FirstW (all, &e); more; more = Process32NextW (all, &e))
    {
        if (e.th32ParentProcessID == id) ++h.programs;
    }
    CloseHandle (all); for (auto& [where, n] : threadsByOrigin()) (where == "ntdll.dll" ? h.pool : h.threads) += n; return h;
}

std::map<std::string, int> threadsByOrigin()
{
    using Ask = LONG (NTAPI*) (HANDLE, int, void*, ULONG, ULONG*); static const auto ask = reinterpret_cast<Ask> (GetProcAddress (GetModuleHandleW (L"ntdll.dll"), "NtQueryInformationThread")); std::map<std::string, int> r;
    const auto all = CreateToolhelp32Snapshot (TH32CS_SNAPTHREAD, 0); if (all == INVALID_HANDLE_VALUE || ask == nullptr) return r; const auto id = GetCurrentProcessId(); THREADENTRY32 e {}; e.dwSize = sizeof (e);
    for (BOOL more = Thread32First (all, &e); more; more = Thread32Next (all, &e))
    {
        if (e.th32OwnerProcessID != id) continue; const auto t = OpenThread (THREAD_QUERY_INFORMATION, FALSE, e.th32ThreadID); if (t == nullptr) continue; void* begin = nullptr; std::string where = "?"; HMODULE m = nullptr; char name[MAX_PATH] {};
        if (ask (t, 9 /* where it began */, &begin, sizeof (begin), nullptr) == 0 && GetModuleHandleExA (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<const char*> (begin), &m)) { if (m == GetModuleHandleW (nullptr)) where = "Yosegi"; else if (GetModuleFileNameA (m, name, sizeof (name)) > 0) { where = name; where = where.substr (where.find_last_of ('\\') + 1); } }
        CloseHandle (t); ++r[where];
    }
    CloseHandle (all); return r;
}
std::string childrenList()
{
    std::string r; const auto id = GetCurrentProcessId(); const auto all = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0); PROCESSENTRY32W e {}; e.dwSize = sizeof (e);
    for (BOOL more = Process32FirstW (all, &e); more; more = Process32NextW (all, &e)) if (e.th32ParentProcessID == id) { r += std::to_string (e.th32ProcessID) + " "; for (const auto* c = e.szExeFile; *c; ++c) r += (char) *c; r += ", "; }
    CloseHandle (all); return r;
}

#else
#include <cstdio>
#include <cstdlib>
#include <cstring>
#if defined (__GLIBC__)
 #include <malloc.h>
#endif
namespace yosegi::test
{
/** What malloc and new have given out and not got back. The C library writes it down as XML, and the sums of all its heaps come last. */
static std::int64_t takenNow()
{
   #if defined (__GLIBC__)
    if constexpr (watchedBuild) return 0;
    char* text = nullptr; size_t size = 0; auto* f = open_memstream (&text, &size); if (f == nullptr) return 0; malloc_info (0, f); std::fclose (f);
    const char* end = text; for (const char* p = text; (p = std::strstr (p, "</heap>")) != nullptr;) end = p += 7;
    auto number = [end] (const char* kind) { const auto* p = std::strstr (end, kind); if (p) p = std::strstr (p, "size=\""); return p ? (std::int64_t) std::strtoll (p + 6, nullptr, 10) : 0; };
    const auto n = number ("<system type=\"current\"") - number ("<total type=\"fast\"") - number ("<total type=\"rest\"") + number ("<total type=\"mmap\""); std::free (text); return n;
   #else
    return 0;
   #endif
}
std::string learnWhatThreadsLeave() { return {}; } void rememberPieces() {} void tellPieces() {} std::string childrenList() { return "see ps"; } std::map<std::string, int> threadsByOrigin() { return {}; }
Held held() { Held h; h.taken = takenNow(); h.memory = memoryTaken(); h.handles = openThings(); h.threads = threadsNow(); h.cpu = workOfProgram(); h.programs = childrenNamed ({}); return h; }
#endif
bool endProgram (int id) { return endHard (id); }
} // namespace yosegi::test
