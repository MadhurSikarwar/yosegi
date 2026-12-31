#include "System.h"
#if defined (_WIN32)
#include <set>
#include <windows.h>
#include <aclapi.h>
#include <avrt.h>
#include <bcrypt.h>
#include <userenv.h>

namespace yosegi
{
/* ---------- what two processes talk through ---------- */
namespace os
{
/** A copy for the other program, with no more rights than these. */
static HANDLE forOther (HANDLE h, DWORD rights) { HANDLE r = nullptr; auto* me = GetCurrentProcess(); return h && DuplicateHandle (me, h, me, &r, rights, TRUE, 0) ? r : nullptr; }
static Ends both (HANDLE here, DWORD rights) { Ends e { here, forOther (here, rights) }; if (here && ! e.there) { CloseHandle (here); e.here = nullptr; } return e; }
void close (Handle h) { if (h) CloseHandle (h); }
Ends memory (size_t bytes) { return both (CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD) bytes, nullptr), FILE_MAP_READ | FILE_MAP_WRITE); }
void* look (Handle h, size_t bytes) { return h ? MapViewOfFile (h, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, bytes) : nullptr; } void lookAway (void* p, size_t) { if (p) UnmapViewOfFile (p); }
Handle signal() { return CreateEventW (nullptr, FALSE, FALSE, nullptr); } void give (Handle h) { SetEvent (h); }
Ends signalFromHere() { return both (signal(), SYNCHRONIZE); } Ends signalFromThere() { return both (signal(), EVENT_MODIFY_STATE); }
static Ends pipe (int room, bool fromHere)
{
    HANDLE out = nullptr, in = nullptr; if (! CreatePipe (&out, &in, nullptr, (DWORD) room)) return {}; const auto mine = fromHere ? in : out, theirs = fromHere ? out : in;
    const Ends e { mine, forOther (theirs, fromHere ? GENERIC_READ : GENERIC_WRITE) }; CloseHandle (theirs); if (e.there) return e; CloseHandle (mine); return {};
}
Ends pipeFromHere (int room) { return pipe (room, true); } Ends pipeFromThere (int room) { return pipe (room, false); }
bool put (Handle to, const void* data, size_t size) { auto* p = static_cast<const char*> (data); while (size > 0) { DWORD n = 0; if (! WriteFile (to, p, (DWORD) std::min<size_t> (size, 1 << 20), &n, nullptr) || n == 0) return false; p += n; size -= n; } return true; }
int get (Handle from, void* to, int most) { DWORD n = 0; return ReadFile (from, to, (DWORD) most, &n, nullptr) ? (int) n : 0; }
int getNow (Handle from, void* to, int most) { DWORD there = 0; return PeekNamedPipe (from, nullptr, 0, nullptr, &there, nullptr) && there > 0 ? get (from, to, (int) std::min ((DWORD) most, there)) : 0; }
Handle clock() { return CreateWaitableTimerExW (nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); }
bool ring (Handle h, double after) { LARGE_INTEGER due; due.QuadPart = -std::max (1LL, (LONGLONG) (after * 1e7)); return SetWaitableTimer (h, &due, 0, nullptr, nullptr, FALSE) != FALSE; }
int wait (const Handle* all, int count, int ms) { const auto r = WaitForMultipleObjects ((DWORD) count, all, FALSE, ms < 0 ? INFINITE : (DWORD) ms); return r < WAIT_OBJECT_0 + (DWORD) count ? (int) (r - WAIT_OBJECT_0) : -1; }
juce::String nameOf (Handle h) { return juce::String ((juce::int64) reinterpret_cast<uintptr_t> (h)); } Handle named (const juce::String& s) { return reinterpret_cast<Handle> ((uintptr_t) s.getLargeIntValue()); }
int idOf (Handle p) { return p ? (int) GetProcessId (p) : 0; }
void letToFront (Handle p) { AllowSetForegroundWindow (GetProcessId (p)); }
void endNow (int code) { TerminateProcess (GetCurrentProcess(), (UINT) code); std::abort(); }
void crashQuietly() { SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX); }
void forgetCurrentFolder() { SetDllDirectoryW (L""); }
void thisThreadPlays() { DWORD i = 0; if (auto* h = AvSetMmThreadCharacteristicsW (L"Pro Audio", &i)) AvSetMmThreadPriority (h, AVRT_PRIORITY_CRITICAL); }
int thisThread() { return 1; } bool letPlay (int) { return true; }
void breathe() { YieldProcessor(); }
int guard() { return 0; }
static int judge (unsigned long code) { return code == EXCEPTION_STACK_OVERFLOW || code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP ? 0 /* not one to go on after */ : 1; }
bool guarded (void (*f) (void*), void* with) { __try { f (with); return true; } __except (judge (GetExceptionCode())) { ++testFaultsCaught; return false; } }
} // namespace os

const juce::uint32 noSuchFolder = ERROR_PATH_NOT_FOUND;
/** Quotes one argument the way Windows programs take their command line apart again. */
static juce::String quoted (const juce::String& a)
{
    if (a.isNotEmpty() && ! a.containsAnyOf (" \t\"")) return a; juce::String o ("\""); int slashes = 0;
    for (auto p = a.getCharPointer(); ! p.isEmpty();) { const auto c = p.getAndAdvance(); if (c == '\\') { ++slashes; o << '\\'; continue; } if (c == '"') o << juce::String::repeatedString ("\\", slashes + 1); slashes = 0; o << juce::String::charToString (c); }
    return o + juce::String::repeatedString ("\\", slashes) + "\"";
}

static const wchar_t* cageName() { static const std::wstring name = [] { auto s = juce::SystemStats::getEnvironmentVariable ("YOSEGI_CAGE", "Yosegi.Media").substring (0, 60); return std::wstring (s.toWideCharPointer()); }(); return name.c_str(); }
/** What Windows knows the cage by. Null when it cannot be made at the moment. Only one that was made is remembered, so that the next program asks again. */
static std::atomic<bool> cageWasMade { false };
static PSID cageId()
{
    static std::atomic<PSID> known { nullptr }; if (auto* id = known.load()) return id;
    PSID id = nullptr; const auto made = CreateAppContainerProfile (cageName(), L"Yosegi media tools", L"Where Yosegi lets FFmpeg read and write recordings", nullptr, 0, &id); if (SUCCEEDED (made)) cageWasMade = true;
    if (made == HRESULT_FROM_WIN32 (ERROR_ALREADY_EXISTS) && FAILED (DeriveAppContainerSidFromAppContainerName (cageName(), &id))) id = nullptr;
    if (id == nullptr) { SetLastError ((DWORD) made); return nullptr; }
    PSID before = nullptr; if (! known.compare_exchange_strong (before, id)) { FreeSid (id); return before; } return id;
}
bool Cage::remove() { return SUCCEEDED (DeleteAppContainerProfile (cageName())); } bool Cage::madeHere() { return cageWasMade; }
static HANDLE openFor (const juce::File& f, DWORD access, DWORD share, DWORD how) { SECURITY_ATTRIBUTES open { sizeof (SECURITY_ATTRIBUTES), nullptr, TRUE }; return CreateFileW (f.getFullPathName().toWideCharPointer(), access, share, &open, how, FILE_ATTRIBUTE_NORMAL, nullptr); }
int Cage::read (const juce::File& f) { auto* h = openFor (f, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING); if (h == INVALID_HANDLE_VALUE) return 0; files.push_back (h); return (int) files.size() + 2; }
int Cage::write (const juce::File& f, bool onlyNew)
{
    auto* h = openFor (f, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, onlyNew ? CREATE_NEW : CREATE_ALWAYS); if (h == INVALID_HANDLE_VALUE) return 0; files.push_back (h);
    // Where the index of an MP4 file belongs at its beginning, FFmpeg opens what it has written once more to read it. Without a number of its own it takes the standard input for that.
    again = openFor (f, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING); if (again == INVALID_HANDLE_VALUE) { again = nullptr; return 0; } return (int) files.size() + 2;
}
void Cage::close() { for (auto* h : files) CloseHandle (h); files.clear(); if (again) CloseHandle (again); again = nullptr; }

void Process::start (const juce::StringArray& args, const ProcessNeeds& needs, const Cage* cage)
{
    // A name without a folder would be looked for in the current folder too, which may be one that somebody was sent.
    if (args.isEmpty() || ! juce::File::isAbsolutePath (args[0]) || ! juce::File (args[0]).existsAsFile()) { why = Failure::notFound; return; } const auto program = juce::File (args[0]); const int fault = testFaultFor != 0 ? testFault.load() : 0; if (fault != 0 && testFaultFor > 0) --testFaultFor;
    // It belongs to a group from its first moment, and so does what it starts. The group is held together, ends together, and ends with Yosegi, even when that is ended itself. Without a group nothing is started, because nobody could promise that it ever ends.
    group = fault == 1 ? nullptr : CreateJobObjectW (nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION l {}; l.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION; /* a crash is an end, and not a window that waits for somebody */ JOBOBJECT_BASIC_UI_RESTRICTIONS ui { JOB_OBJECT_UILIMIT_ALL }; why = Failure::notContained;
    if (needs.memory > 0) { l.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_PROCESS_MEMORY; l.ProcessMemoryLimit = (SIZE_T) needs.memory; } if (needs.programs > 0) { l.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_ACTIVE_PROCESS; l.BasicLimitInformation.ActiveProcessLimit = (DWORD) needs.programs; }
    auto failed = [this] (const char* what) { code = GetLastError(); step = what; };
    // Windows does not nest groups that keep programs off the clipboard and other windows. So those limits are left out where Yosegi is in a group itself. The cage keeps its programs from most of that anyway.
    BOOL grouped = TRUE; IsProcessInJob (GetCurrentProcess(), nullptr, &grouped); if (! group) { failed ("making a group"); return; } if (cage && (fault == 4 || ! cageId())) { failed ("making the cage"); CloseHandle (group); group = nullptr; return; } if (fault == 2 || ! SetInformationJobObject (group, JobObjectExtendedLimitInformation, &l, sizeof (l)) || (cage && ! grouped && ! SetInformationJobObject (group, JobObjectBasicUIRestrictions, &ui, sizeof (ui)))) { failed ("setting up the group"); CloseHandle (group); group = nullptr; return; }
    SECURITY_ATTRIBUTES open { sizeof (SECURITY_ATTRIBUTES), nullptr, TRUE }; HANDLE in = nullptr, out = nullptr; const bool silent = ! needs.handles.empty(); if (! silent) { if (! CreatePipe (&in, &out, &open, 0)) { failed ("making a pipe"); why = Failure::notStarted; return; } SetHandleInformation (in, HANDLE_FLAG_INHERIT, 0); } HANDLE none = CreateFileW (L"NUL", GENERIC_READ | (silent ? GENERIC_WRITE : 0u), FILE_SHARE_READ | FILE_SHARE_WRITE, &open, OPEN_EXISTING, 0, nullptr);
    juce::StringArray q; for (auto& a : args) q.add (quoted (a)); const auto line = q.joinIntoString (" "); std::vector<wchar_t> text (line.toWideCharPointer(), line.toWideCharPointer() + wcslen (line.toWideCharPointer()) + 1);
    // The program gets these handles and no others, so it cannot hold on to files or pipes that belong to something else.
    std::vector<HANDLE> given { none }; if (! silent) given.push_back (out); given.insert (given.end(), needs.handles.begin(), needs.handles.end()); if (cage) { given.insert (given.end(), cage->files.begin(), cage->files.end()); if (cage->again) given.push_back (cage->again); } HANDLE groups[] { group }; SIZE_T size = 0; InitializeProcThreadAttributeList (nullptr, 5, 0, &size); std::vector<char> room (size); auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST> (room.data()); bool ok = none != INVALID_HANDLE_VALUE && list != nullptr && InitializeProcThreadAttributeList (list, 5, 0, &size) != FALSE; const bool made = ok;
    ok = ok && UpdateProcThreadAttribute (list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, given.data(), given.size() * sizeof (HANDLE), nullptr, nullptr) && UpdateProcThreadAttribute (list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, groups, sizeof (groups), nullptr, nullptr);
    // In the cage it has no rights of its own, may start nothing, and loads nothing that others put in its way. It learns nothing of the settings and secrets that programs hand on to each other, and has no console, because that would be a second program.
    SECURITY_CAPABILITIES nobody { cage ? cageId() : nullptr, nullptr, 0, 0 }; DWORD alone = PROCESS_CREATION_CHILD_PROCESS_RESTRICTED; DWORD64 strict = PROCESS_CREATION_MITIGATION_POLICY_EXTENSION_POINT_DISABLE_ALWAYS_ON | PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_REMOTE_ALWAYS_ON | PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_LOW_LABEL_ALWAYS_ON | PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_PREFER_SYSTEM32_ALWAYS_ON;
    if (cage) ok = ok && UpdateProcThreadAttribute (list, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &nobody, sizeof (nobody), nullptr, nullptr) && UpdateProcThreadAttribute (list, 0, PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY, &alone, sizeof (alone), nullptr, nullptr) && UpdateProcThreadAttribute (list, 0, PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY, &strict, sizeof (strict), nullptr, nullptr);
    std::vector<wchar_t> settings; if (cage) { for (auto* n : { "LOCALAPPDATA" /* Windows asks for it, and puts the folder of the cage in its place */, "SystemDrive", "SystemRoot", "windir" }) { const auto x = juce::String (n) + "=" + juce::SystemStats::getEnvironmentVariable (n, {}); const auto* w = x.toWideCharPointer(); settings.insert (settings.end(), w, w + wcslen (w) + 1); } settings.push_back (0); }
    // Programs written in C find open files after the first three in a block that their own library reads: how many there are, what each is, and the handles.
    std::vector<BYTE> numbers; if (cage && ! cage->files.empty()) { const auto talks = silent ? none : out; HANDLE first[] { cage->again ? cage->again : none, talks, talks }; const int n = (int) cage->files.size() + 3; numbers.resize (4 + (size_t) n * (1 + sizeof (HANDLE))); std::memcpy (numbers.data(), &n, 4); for (int i = 0; i < n; ++i) { const auto h = i < 3 ? first[i] : cage->files[(size_t) i - 3]; const auto kind = GetFileType (h); numbers[4 + (size_t) i] = (BYTE) (0x01 | (kind == FILE_TYPE_PIPE ? 0x08 : kind == FILE_TYPE_CHAR ? 0x40 : 0)); std::memcpy (numbers.data() + 4 + n + (size_t) i * sizeof (HANDLE), &h, sizeof (HANDLE)); } }
    STARTUPINFOEXW s {}; s.StartupInfo.cb = sizeof (s); s.StartupInfo.dwFlags = STARTF_USESTDHANDLES; s.StartupInfo.hStdInput = cage && cage->again ? cage->again : none; s.StartupInfo.cbReserved2 = (WORD) numbers.size(); s.StartupInfo.lpReserved2 = numbers.empty() ? nullptr : numbers.data(); s.StartupInfo.hStdOutput = s.StartupInfo.hStdError = silent ? none : out; s.lpAttributeList = list; PROCESS_INFORMATION p {};
    ok = ok && CreateProcessW (program.getFullPathName().toWideCharPointer(), text.data(), nullptr, nullptr, TRUE, (cage ? DETACHED_PROCESS : CREATE_NO_WINDOW) | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, cage ? settings.data() : nullptr, (cage ? juce::File::getSpecialLocation (juce::File::windowsSystemDirectory) /* the cage cannot enter others */ : program.getParentDirectory()).getFullPathName().toWideCharPointer(), &s.StartupInfo, &p) != FALSE; if (! ok) failed ("starting the program");
    auto shut = [] (HANDLE h) { if (h) CloseHandle (h); }; if (made) DeleteProcThreadAttributeList (list); shut (out); if (none != INVALID_HANDLE_VALUE) CloseHandle (none); if (! ok) { shut (in); why = Failure::notStarted; return; }
    // It stands still until it is certain that it is where it belongs.
    BOOL inside = FALSE; const bool held_ = fault != 3 && IsProcessInJob (p.hProcess, group, &inside) && inside; if (! held_) failed ("putting the program into the group"); if (! held_ || ResumeThread (p.hThread) == (DWORD) -1) { TerminateProcess (p.hProcess, 1); WaitForSingleObject (p.hProcess, 5000); CloseHandle (p.hThread); CloseHandle (p.hProcess); shut (in); if (held_) why = Failure::notStarted; return; }
    CloseHandle (p.hThread); process = p.hProcess; pipe = in; why = Failure::none;
}
Process::~Process() { if (process) { kill(); if (pipe) CloseHandle (pipe); CloseHandle (process); } if (group) CloseHandle (group); }

int Process::read (char* to, int size, int ms)
{
    for (const auto start = juce::Time::getMillisecondCounter();;)
    {
        // Asking first whether it has ended means that what it wrote last is still seen.
        const bool over = WaitForSingleObject (process, 0) == WAIT_OBJECT_0; DWORD there = 0, got = 0; if (! PeekNamedPipe (pipe, nullptr, 0, nullptr, &there, nullptr)) return -1;
        if (there > 0) return ReadFile (pipe, to, std::min (there, (DWORD) size), &got, nullptr) ? (int) got : -1;
        if (over) return -1; if (juce::Time::getMillisecondCounter() - start >= (juce::uint32) ms) return 0; WaitForSingleObject (process, 5);
    }
}
/** The programs in a group, the one that began it first. */
static std::vector<DWORD> membersOf (HANDLE group)
{
    std::vector<ULONG_PTR> room (2 + 1024); auto* l = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST*> (room.data()); std::vector<DWORD> r; if (QueryInformationJobObject (group, JobObjectBasicProcessIdList, l, (DWORD) (room.size() * sizeof (ULONG_PTR)), nullptr)) for (DWORD i = 0; i < l->NumberOfProcessIdsInList; ++i) r.push_back ((DWORD) l->ProcessIdList[i]); return r;
}
void Process::hold (bool on)
{
    // Windows has no documented call that holds a whole program. This one has been there since XP, and debuggers rely on it.
    using Call = LONG (NTAPI*) (HANDLE); static const auto find = [] (const char* n) { const auto dll = GetModuleHandleW (L"ntdll.dll"); return dll ? reinterpret_cast<Call> (reinterpret_cast<void*> (GetProcAddress (dll, n))) : nullptr; }; static const Call stop = find ("NtSuspendProcess"), go = find ("NtResumeProcess");
    if (on == ! held.empty() || ! process || ! stop || ! go) return; if (! on) { for (auto* h : held) { go (h); CloseHandle (h); } held.clear(); return; }
    // Python for one is started by a small program that only waits for the real one. While some are being held, another may still have started one more, so this looks again until there is nobody new.
    std::set<DWORD> done; for (bool more = true; more;) { more = false; for (DWORD id : membersOf (group)) if (done.insert (id).second) if (HANDLE h = OpenProcess (PROCESS_SUSPEND_RESUME, FALSE, id)) { stop (h); held.push_back (h); more = true; } }
}
int Process::members() const { return group ? (int) membersOf (group).size() : 0; }
std::vector<int> Process::ids() const { std::vector<int> r; if (group) for (const auto id : membersOf (group)) r.push_back ((int) id); return r; }
void Process::kill()
{
    if (! process) return; TerminateJobObject (group, 1); for (auto* h : held) CloseHandle (h); held.clear(); WaitForSingleObject (process, 5000);
    for (int i = 0; i < 1000 && ! membersOf (group).empty(); ++i) Sleep (5);
}
juce::uint32 Process::exitCode (int ms) { DWORD code = 1; if (WaitForSingleObject (process, (DWORD) ms) != WAIT_OBJECT_0) return 1; GetExitCodeProcess (process, &code); return code; }

FileState stateOf (const juce::File& f)
{
    FileState r; auto* h = CreateFileW (f.getFullPathName().toWideCharPointer(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return r; FILE_BASIC_INFO b {}; BY_HANDLE_FILE_INFORMATION i {};
    if (GetFileInformationByHandle (h, &i)) { r.size = ((juce::int64) i.nFileSizeHigh << 32) | i.nFileSizeLow; r.id = ((juce::uint64) i.nFileIndexHigh << 32) | i.nFileIndexLow; r.written = ((juce::int64) i.ftLastWriteTime.dwHighDateTime << 32) | i.ftLastWriteTime.dwLowDateTime; } if (GetFileInformationByHandleEx (h, FileBasicInfo, &b, sizeof (b))) r.changed = b.ChangeTime.QuadPart; CloseHandle (h); return r;
}
juce::int64 freeRoom (const juce::File& folder) { if (testFree >= 0) return testFree; auto d = folder; while (! d.isDirectory() && d.getParentDirectory() != d) d = d.getParentDirectory(); ULARGE_INTEGER free {}; return GetDiskFreeSpaceExW (d.getFullPathName().toWideCharPointer(), &free, nullptr, nullptr) ? (juce::int64) free.QuadPart : -1; }
void needRoom (const juce::File& folder, juce::int64 bytes)
{
    const auto free = freeRoom (folder); if (free < 0 || free >= bytes) return; const auto p = folder.getFullPathName(); throw std::runtime_error (("There is not enough room on " + (p.startsWith ("\\\\") ? p : "drive " + p.substring (0, 2)) + ". This needs about " + juce::File::descriptionOfSizeInBytes (bytes) + ", and " + juce::File::descriptionOfSizeInBytes (free) + " are free").toStdString());
}

juce::uint32 readWhole (const juce::File& f, juce::MemoryBlock& to, juce::int64 most)
{
    auto* h = CreateFileW (f.getFullPathName().toWideCharPointer(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr); if (h == INVALID_HANDLE_VALUE) return std::max (1u, (juce::uint32) GetLastError());
    LARGE_INTEGER size {}; juce::uint32 e = GetFileSizeEx (h, &size) ? 0u : std::max (1u, (juce::uint32) GetLastError()); if (e == 0 && size.QuadPart > most) e = ERROR_FILE_TOO_LARGE; if (e == 0) to.setSize ((size_t) size.QuadPart);
    for (juce::int64 at = 0; e == 0 && at < size.QuadPart;) { DWORD got = 0; if (! ReadFile (h, static_cast<char*> (to.getData()) + at, (DWORD) std::min<juce::int64> (size.QuadPart - at, 1 << 24), &got, nullptr)) e = std::max (1u, (juce::uint32) GetLastError()); else if (got == 0) { to.setSize ((size_t) at); break; } at += got; }
    CloseHandle (h); return e;
}
static void sound (NTSTATUS s) { if (s < 0) throw std::runtime_error ("Windows cannot calculate a checksum"); }
Sha256::Sha256() { BCRYPT_HASH_HANDLE h = nullptr; sound (BCryptCreateHash (BCRYPT_SHA256_ALG_HANDLE, &h, nullptr, 0, nullptr, 0, 0)); hash = h; }
Sha256::~Sha256() { if (hash) BCryptDestroyHash (hash); }
void Sha256::add (const void* d, size_t n) { auto* p = static_cast<UCHAR*> (const_cast<void*> (d)); while (n > 0) { const auto k = (ULONG) std::min<size_t> (n, 1 << 30); sound (BCryptHashData (hash, p, k, 0)); p += k; n -= k; } }
juce::String Sha256::text() { std::array<UCHAR, 32> d {}; sound (BCryptFinishHash (hash, d.data(), (ULONG) d.size(), 0)); return juce::String::toHexString (d.data(), (int) d.size(), 0); }

FileGuard::FileGuard (const juce::File& f, bool mayBeReplaced) { auto* h = CreateFileW (f.getFullPathName().toWideCharPointer(), GENERIC_READ, FILE_SHARE_READ | (mayBeReplaced ? FILE_SHARE_DELETE : 0u), nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) error = std::max (1u, (juce::uint32) GetLastError()); else handle = h; }
FileGuard::~FileGuard() { if (handle) CloseHandle (handle); }
bool removeUnused (const juce::File& f) { return f.deleteFile(); } bool unused (const juce::File&) { return true; }
struct NamedLock::Inside { juce::InterProcessLock lock; explicit Inside (const juce::String& n) : lock (n) {} };
NamedLock::NamedLock (const juce::String& n) : in (std::make_unique<Inside> (n)) {} NamedLock::~NamedLock() = default; bool NamedLock::enter (int ms) { return in->lock.enter (ms); }
SaveLock::SaveLock (const juce::File& target, int ms)
{
    // Nobody else can open it while it is open here. That is also true on a network drive, and it goes away with the program, so one that was left behind keeps nobody out.
    name = target.getSiblingFile ("~" + target.getFileName() + ".lock"); const auto f = name.getFullPathName(); for (const auto start = juce::Time::getMillisecondCounter();;)
    {
        auto* h = CreateFileW (f.toWideCharPointer(), GENERIC_WRITE | DELETE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr); if (h != INVALID_HANDLE_VALUE) { handle = h; error = 0; return; }
        error = std::max (1u, (juce::uint32) GetLastError()); if (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED /* also while the last one is being removed */) return; if (juce::Time::getMillisecondCounter() - start >= (juce::uint32) ms) return; Sleep (10);
    }
}
SaveLock::~SaveLock() { if (handle) CloseHandle (handle); }

bool onlyMine (const juce::File& folder, bool) { return folder.createDirectory().wasOk(); }
bool moveToNew (const juce::File& from, const juce::File& to) { return MoveFileExW (from.getFullPathName().toWideCharPointer(), to.getFullPathName().toWideCharPointer(), MOVEFILE_WRITE_THROUGH) != FALSE; }
juce::uint32 lastFileError() { return GetLastError(); }
/** Gives a new file what the one before had besides its content: when it was made, and who may do what with it, where that does not come from the folder. */
static void takeAfter (const juce::String& from, const juce::String& to)
{
    PACL list = nullptr; PSECURITY_DESCRIPTOR d = nullptr; if (GetNamedSecurityInfoW (from.toWideCharPointer(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &list, nullptr, &d) == ERROR_SUCCESS)
    {
        SECURITY_DESCRIPTOR_CONTROL c = 0; DWORD v = 0; GetSecurityDescriptorControl (d, &c, &v); const bool own = (c & SE_DACL_PROTECTED) != 0; bool given = own; for (DWORD i = 0; list && i < list->AceCount; ++i) if (void* e = nullptr; GetAce (list, i, &e)) given |= ! (static_cast<ACE_HEADER*> (e)->AceFlags & INHERITED_ACE);
        if (given) { auto name = std::vector<wchar_t> (to.toWideCharPointer(), to.toWideCharPointer() + wcslen (to.toWideCharPointer()) + 1); SetNamedSecurityInfoW (name.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | (own ? PROTECTED_DACL_SECURITY_INFORMATION : UNPROTECTED_DACL_SECURITY_INFORMATION), nullptr, nullptr, list, nullptr); } LocalFree (d);
    }
    auto open = [] (const juce::String& f, DWORD access) { return CreateFileW (f.toWideCharPointer(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); }; auto *x = open (from, FILE_READ_ATTRIBUTES), *y = open (to, FILE_WRITE_ATTRIBUTES); FILETIME made {}; if (x != INVALID_HANDLE_VALUE && y != INVALID_HANDLE_VALUE && GetFileTime (x, &made, nullptr, nullptr)) SetFileTime (y, &made, nullptr, nullptr); for (auto* h : { x, y }) if (h != INVALID_HANDLE_VALUE) CloseHandle (h);
}
/** Renames over another file in one step, even while somebody reads that. Returns 0, or what Windows says is wrong. */
static juce::uint32 renameOver (const juce::String& from, const juce::String& to)
{
    auto* h = CreateFileW (from.toWideCharPointer(), DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return std::max (1u, (juce::uint32) GetLastError());
    const auto* name = to.toWideCharPointer(); const auto bytes = wcslen (name) * sizeof (wchar_t); std::vector<juce::uint64> room ((sizeof (FILE_RENAME_INFO) + bytes) / 8 + 1); auto* r = reinterpret_cast<FILE_RENAME_INFO*> (room.data()); r->Flags = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS; r->FileNameLength = (DWORD) bytes; std::memcpy (r->FileName, name, bytes);
    const auto e = SetFileInformationByHandle (h, FileRenameInfoEx, r, (DWORD) (room.size() * 8)) ? 0u : std::max (1u, (juce::uint32) GetLastError()); if (! e) FlushFileBuffers (h); CloseHandle (h); return e;
}
static bool sameFile (HANDLE h, const juce::String& name)
{
    auto* o = CreateFileW (name.toWideCharPointer(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (o == INVALID_HANDLE_VALUE) return false; FILE_ID_INFO a {}, b {}; BY_HANDLE_FILE_INFORMATION x {}, y {};
    const bool same = GetFileInformationByHandleEx (h, FileIdInfo, &a, sizeof (a)) && GetFileInformationByHandleEx (o, FileIdInfo, &b, sizeof (b)) ? a.VolumeSerialNumber == b.VolumeSerialNumber && std::memcmp (&a.FileId, &b.FileId, sizeof (a.FileId)) == 0
                    : GetFileInformationByHandle (h, &x) && GetFileInformationByHandle (o, &y) && x.dwVolumeSerialNumber == y.dwVolumeSerialNumber && x.nFileIndexHigh == y.nFileIndexHigh && x.nFileIndexLow == y.nFileIndexLow; CloseHandle (o); return same;
}
void saveStep (int k) { if (testStopAt == k) TerminateProcess (GetCurrentProcess(), 42); if (testAtStep) testAtStep (k); }
static juce::String asideName (const juce::File& f, const juce::String& id) { return f.getFileName() + "." + id + asideEnding; }
juce::uint32 replaceHeld (const juce::File& part, const juce::File& target, const FileGuard& held, bool surely, juce::File& aside)
{
    const auto a = part.getFullPathName(), b = target.getFullPathName(); if (const auto at = GetFileAttributesW (b.toWideCharPointer()); at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_READONLY)) return ERROR_ACCESS_DENIED; takeAfter (b, a);
    auto rename = [] (HANDLE h, const juce::String& to, FILE_INFO_BY_HANDLE_CLASS how, DWORD flags) { const auto* name = to.toWideCharPointer(); const auto bytes = wcslen (name) * sizeof (wchar_t); std::vector<juce::uint64> room ((sizeof (FILE_RENAME_INFO) + bytes) / 8 + 1); auto* r = reinterpret_cast<FILE_RENAME_INFO*> (room.data()); r->Flags = flags; r->FileNameLength = (DWORD) bytes; std::memcpy (r->FileName, name, bytes); return SetFileInformationByHandle (h, how, r, (DWORD) (room.size() * 8)) != FALSE; };
    if (! surely && ! testOldDrive)
    {
        auto* h = CreateFileW (a.toWideCharPointer(), DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return std::max (1u, (juce::uint32) GetLastError()); if (! sameFile (held.handle, b)) { CloseHandle (h); return replacedMeanwhile; }
        const bool ok = rename (h, b, FileRenameInfoEx, FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS); if (ok) FlushFileBuffers (h); CloseHandle (h); if (ok) return 0;
    }
    auto* old = CreateFileW (b.toWideCharPointer(), DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (old == INVALID_HANDLE_VALUE) return std::max (1u, (juce::uint32) GetLastError()); if (! sameFile (held.handle, b)) { CloseHandle (old); return replacedMeanwhile; }
    const auto away = target.getSiblingFile (asideName (target, juce::Uuid().toString().substring (0, 8))); const bool moved = rename (old, away.getFullPathName(), FileRenameInfo, 0); const auto e = moved ? 0u : std::max (1u, (juce::uint32) GetLastError()); CloseHandle (old); if (! moved) return e; saveStep (5);
    if (moveToNew (part, target)) { aside = away; return 0; } const auto why = std::max (1u, (juce::uint32) GetLastError()); if (moveToNew (away, target)) return why; aside = away; return target.exists() ? nameIsTaken : why;
}
std::vector<juce::File> leftBeside (const juce::File& target, const juce::String& ending)
{
    std::vector<juce::File> r; const auto start = target.getFileName() + "."; for (auto& f : target.getParentDirectory().findChildFiles (juce::File::findFiles, false)) if (const auto n = f.getFileName(); n.length() == start.length() + 8 + ending.length() && n.startsWithIgnoreCase (start) && n.endsWithIgnoreCase (ending) && n.substring (start.length(), start.length() + 8).containsOnly ("0123456789abcdefABCDEF")) r.push_back (f); return r;
}
juce::uint32 moveOver (const juce::File& from, const juce::File& to, int tries)
{
    // ReplaceFile would keep all that by itself. But it moves the old file away first and the new one in after that, and a program that ends in between leaves none. This is one step.
    const auto a = from.getFullPathName(), b = to.getFullPathName(); if (to.existsAsFile()) takeAfter (b, a); juce::uint32 e = 0;
    for (int i = 0; i < std::max (1, tries); ++i)
    {
        // Network drives and memory sticks may not know the first way. The second is one step as well, but nobody may have the file open.
        if (i > 0) Sleep (100); if (renameOver (a, b) == 0) return 0; if (MoveFileExW (a.toWideCharPointer(), b.toWideCharPointer(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 0; e = GetLastError(); if (! from.existsAsFile()) break;
        // It is not allowed either way, but somebody who has the file open is worth saying.
        if (e == ERROR_ACCESS_DENIED) { auto* h = CreateFileW (b.toWideCharPointer(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (h != INVALID_HANDLE_VALUE) CloseHandle (h); else if (GetLastError() == ERROR_SHARING_VIOLATION) e = ERROR_SHARING_VIOLATION; }
    }
    return e ? e : 1;
}
juce::File moveToFree (const juce::File& from, const juce::File& folder, const juce::String& name, const juce::String& ext)
{
    // Looking first and writing then would leave a moment in which somebody else can take the name.
    for (int i = 1; i < 10000; ++i) { const auto to = folder.getChildFile (name + (i > 1 ? " (" + juce::String (i) + ")" : juce::String()) + ext); if (moveToNew (from, to)) return to; const auto e = GetLastError(); if (e != ERROR_ALREADY_EXISTS && e != ERROR_FILE_EXISTS && ! to.exists()) { SetLastError (e); break; } } return {};
}
juce::String fileProblem (juce::uint32 e)
{
    switch (e)
    {
        case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: case ERROR_DISK_QUOTA_EXCEEDED: return "The disk is full"; case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: case ERROR_USER_MAPPED_FILE: return "Another program is using the file";
        case ERROR_ACCESS_DENIED: return "Windows does not allow writing there, or the file is read-only"; case ERROR_WRITE_PROTECT: return "The disk is write-protected"; case ERROR_PATH_NOT_FOUND: case ERROR_FILE_NOT_FOUND: case ERROR_INVALID_DRIVE: case ERROR_NOT_READY: return "The folder is not there"; case ERROR_FILENAME_EXCED_RANGE: return "The name is too long"; case ERROR_FILE_TOO_LARGE: return "The file is too large"; case ERROR_ALREADY_EXISTS: case ERROR_FILE_EXISTS: return "Something else has this name already"; case ERROR_INVALID_NAME: return "Windows does not allow this name";
        case ERROR_BAD_NETPATH: case ERROR_BAD_NET_NAME: case ERROR_NETNAME_DELETED: case ERROR_NETWORK_UNREACHABLE: case ERROR_UNEXP_NET_ERR: return "The network drive does not answer"; default: break;
    }
    if (e >= 358 && e <= 404) return "The cloud folder does not let go of the file"; /* ERROR_CLOUD_FILE_... */ return e > 1 ? "Windows reports error " + juce::String ((int) e) : juce::String ("The file could not be written");
}
} // namespace yosegi
#endif
