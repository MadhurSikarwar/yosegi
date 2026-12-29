#include "Machine.h"
#if defined (_WIN32)
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#else
#include <csignal>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#if defined (__APPLE__)
 #include <libproc.h>
 #include <mach-o/dyld.h>
 #include <mach/mach.h>
#else
 #include <poll.h>
 #include <sys/syscall.h>
#endif
extern char** environ;
#endif
#include "core/Media.h"

namespace yosegi::test
{
using juce::File; using juce::String;

#if defined (_WIN32)
static String system32 (const char* path) { return File::getSpecialLocation (File::windowsSystemDirectory).getChildFile (path).getFullPathName(); }
void setEnv (const char* name, const String& value) { _putenv_s (name, value.toRawUTF8()); }
juce::StringArray shell (const String& w, const String&) { return { system32 ("cmd.exe"), "/c", w }; }
juce::StringArray talker (int s) { return { system32 ("cmd.exe"), "/c", "ping", "-n", String (s), "127.0.0.1" }; }
juce::StringArray sleeper (int s) { return { system32 ("WindowsPowerShell\\v1.0\\powershell.exe"), "-NoProfile", "-Command", "Start-Sleep " + String (s) }; }
File harmless() { return File (system32 ("where.exe")); }

int ownId() { return (int) GetCurrentProcessId(); }

Child::Child (const juce::StringArray& args)
{
    String line ("\"" + File::getSpecialLocation (File::currentExecutableFile).getFullPathName() + "\""); for (auto& a : args) line << " \"" << a << "\""; std::vector<wchar_t> t (line.toWideCharPointer(), line.toWideCharPointer() + wcslen (line.toWideCharPointer()) + 1); STARTUPINFOW s {}; s.cb = sizeof (s); PROCESS_INFORMATION p {};
    if (! CreateProcessW (nullptr, t.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &s, &p)) throw std::runtime_error ("The child was not started"); CloseHandle (p.hThread); process = p.hProcess; id = (int) p.dwProcessId;
}
Child::~Child() { end(); CloseHandle (process); }
int Child::wait (int ms) { if (WaitForSingleObject (process, (DWORD) ms) != WAIT_OBJECT_0) return -1; DWORD c = 0; GetExitCodeProcess (process, &c); return (int) c; }
void Child::end() { TerminateProcess (process, 9); WaitForSingleObject (process, 5000); }
bool alive (int id) { auto* h = OpenProcess (SYNCHRONIZE, FALSE, (DWORD) id); if (! h) return false; const bool on = WaitForSingleObject (h, 0) != WAIT_OBJECT_0; CloseHandle (h); return on; }
int childrenNamed (const String& start) { int n = 0; auto* all = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0); PROCESSENTRY32W e {}; e.dwSize = sizeof (e); for (BOOL ok = Process32FirstW (all, &e); ok; ok = Process32NextW (all, &e)) n += e.th32ParentProcessID == GetCurrentProcessId() && String (e.szExeFile).startsWithIgnoreCase (start); CloseHandle (all); return n; }

static void* open (const File& f, DWORD access, DWORD share) { auto* h = CreateFileW (f.getFullPathName().toWideCharPointer(), access, share, nullptr, OPEN_EXISTING, 0, nullptr); return h == INVALID_HANDLE_VALUE ? nullptr : h; } static void shut (void* h) { if (h) CloseHandle (h); }
HeldFile::HeldFile (const File& f, bool others) : h (open (f, GENERIC_READ, others ? FILE_SHARE_READ : 0u)) {} HeldFile::~HeldFile() { shut (h); }
Writing::Writing (const File& f) : h (open (f, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)) {} Writing::~Writing() { shut (h); }
bool writeInto (const File& f, const String& text) { auto* h = open (f, GENERIC_WRITE, FILE_SHARE_READ); if (! h) return false; DWORD n = 0; const bool ok = WriteFile (h, text.toRawUTF8(), (DWORD) text.getNumBytesAsUTF8(), &n, nullptr) && SetEndOfFile (h); CloseHandle (h); return ok; }

static void rights (const File& d, const char* how, const char* what) { runTool ({ system32 ("icacls.exe"), d.getFullPathName(), how, juce::SystemStats::getEnvironmentVariable ("USERNAME", {}) + what }, {}); }
Locked::Locked (const File& f, What w) : d (f), what (w) { rights (d, "/deny", what == newOnes ? ":(WD,AD)" : ":(OI)(CI)(WD,AD,WEA,WA,DE,DC)"); } void Locked::end() { if (! std::exchange (over, true)) rights (d, "/remove:d", ""); }

int openThings() { DWORD n = 0; GetProcessHandleCount (GetCurrentProcess(), &n); return (int) n; }
juce::int64 memoryTaken() { PROCESS_MEMORY_COUNTERS_EX c {}; c.cb = sizeof (c); GetProcessMemoryInfo (GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&c), sizeof (c)); return (juce::int64) c.PrivateUsage; }
bool moduleLoaded (const String& name) { return GetModuleHandleW (name.toWideCharPointer()) != nullptr; }
bool makeLink (const File& name, const File& to, bool hard) { return (hard ? CreateHardLinkW (name.getFullPathName().toWideCharPointer(), to.getFullPathName().toWideCharPointer(), nullptr) : CreateSymbolicLinkW (name.getFullPathName().toWideCharPointer(), to.getFullPathName().toWideCharPointer(), 2)) != 0; }
bool endHard (int id) { auto* p = id > 0 ? OpenProcess (PROCESS_TERMINATE | SYNCHRONIZE, FALSE, (DWORD) id) : nullptr; if (! p) return false; const bool gone = TerminateProcess (p, 9) && WaitForSingleObject (p, 5000) == WAIT_OBJECT_0; CloseHandle (p); return gone; }
void holdStill (int id, bool on) { using Call = LONG (NTAPI*) (HANDLE); const auto call = reinterpret_cast<Call> (reinterpret_cast<void*> (GetProcAddress (GetModuleHandleW (L"ntdll.dll"), on ? "NtSuspendProcess" : "NtResumeProcess"))); if (auto* p = OpenProcess (PROCESS_ALL_ACCESS, FALSE, (DWORD) id)) { if (call) call (p); CloseHandle (p); } }
void* sharedRoom (const String& name, size_t bytes, bool make) { auto* h = make ? CreateFileMappingA (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD) bytes, name.toRawUTF8()) : OpenFileMappingA (FILE_MAP_READ | FILE_MAP_WRITE, FALSE, name.toRawUTF8()); return h ? MapViewOfFile (h, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, bytes) : nullptr; }
int threadsNow() { int n = 0; const auto id = GetCurrentProcessId(); auto* all = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0); PROCESSENTRY32W e {}; e.dwSize = sizeof (e); for (BOOL ok = Process32FirstW (all, &e); ok; ok = Process32NextW (all, &e)) if (e.th32ProcessID == id) n = (int) e.cntThreads; CloseHandle (all); return n; }
static double sum (FILETIME a, FILETIME b) { auto s = [] (FILETIME f) { return (double) ((juce::uint64) f.dwHighDateTime << 32 | f.dwLowDateTime) / 1e7; }; return s (a) + s (b); }
double workOfProgram() { FILETIME a, b, k, u; GetProcessTimes (GetCurrentProcess(), &a, &b, &k, &u); return sum (k, u); } double workOfThread() { FILETIME a, b, k, u; GetThreadTimes (GetCurrentThread(), &a, &b, &k, &u); return sum (k, u); }
void goFirst (bool on) { SetThreadPriority (GetCurrentThread(), on ? THREAD_PRIORITY_TIME_CRITICAL : THREAD_PRIORITY_NORMAL); }
#else
void setEnv (const char* name, const String& value) { ::setenv (name, value.toRawUTF8(), 1); }
juce::StringArray shell (const String&, const String& e) { return { "/bin/sh", "-c", e }; }
juce::StringArray talker (int s) { return { "/bin/sh", "-c", "(i=0; while [ $i -lt " + String (s) + " ]; do echo line $i; sleep 1; i=$((i+1)); done); true" }; }
juce::StringArray sleeper (int s) { return { "/bin/sleep", String (s) }; }
File harmless() { return File (File ("/usr/bin/true").existsAsFile() ? "/usr/bin/true" : "/bin/true"); }

int ownId() { return (int) getpid(); }

Child::Child (const juce::StringArray& args)
{
    std::vector<std::string> words { File::getSpecialLocation (File::currentExecutableFile).getFullPathName().toStdString() }; for (auto& a : args) words.push_back (a.toStdString()); std::vector<char*> v; for (auto& w : words) v.push_back (w.data()); v.push_back (nullptr);
    pid_t p = 0; if (posix_spawn (&p, words[0].c_str(), nullptr, nullptr, v.data(), environ) != 0) throw std::runtime_error ("The child was not started"); id = p;
}
Child::~Child() { end(); }
int Child::wait (int ms)
{
    if (id == 0) return code; for (const auto start = juce::Time::getMillisecondCounter();;) { int s = 0; if (waitpid (id, &s, WNOHANG) == id) { id = 0; return code = WIFEXITED (s) ? WEXITSTATUS (s) : 128 + WTERMSIG (s); } if (juce::Time::getMillisecondCounter() - start >= (juce::uint32) ms) return -1; juce::Thread::sleep (2); }
}
void Child::end() { if (id == 0) return; ::kill (id, SIGKILL); wait (5000); }
bool alive (int id)
{
    if (id <= 0 || ::kill (id, 0) != 0) return false; // one that has ended and only waits to be asked about is not alive
   #if defined (__APPLE__)
    proc_bsdinfo b {}; return proc_pidinfo (id, PROC_PIDTBSDINFO, 0, &b, sizeof (b)) == (int) sizeof (b) && b.pbi_status != 5;
   #else
    // What /proc says is about its first thread, which can be over a little before the others. The program has ended once all of them have, and that is what this tells, to Yosegi as well.
    const int fd = (int) syscall (SYS_pidfd_open, id, 0); if (fd < 0) return false; pollfd p { fd, POLLIN, 0 }; const bool over = ::poll (&p, 1, 0) != 0; ::close (fd); return ! over;
   #endif
}
int childrenNamed (const String& start)
{
    int n = 0;
   #if defined (__APPLE__)
    std::vector<pid_t> all (4096); const int k = proc_listchildpids (getpid(), all.data(), (int) (all.size() * sizeof (pid_t))); for (int i = 0; i < k && i < (int) all.size(); ++i) { char name[256] {}; proc_name (all[(size_t) i], name, sizeof (name)); n += all[(size_t) i] != os::guard() && alive (all[(size_t) i]) && String (name).startsWith (start); }
   #else
    for (const auto& d : juce::RangedDirectoryIterator (File ("/proc"), false, "*", File::findDirectories)) if (const auto id = d.getFile().getFileName(); id.containsOnly ("0123456789") && id.getIntValue() != os::guard()) { const auto s = d.getFile().getChildFile ("stat").loadFileAsString(), rest = s.fromLastOccurrenceOf (") ", false, false); n += s.fromFirstOccurrenceOf ("(", false, false).startsWith (start) && juce::StringArray::fromTokens (rest, " ", {})[1].getIntValue() == getpid() && alive (id.getIntValue()); }
   #endif
    return n;
}

static void* number (int fd) { return fd < 0 ? nullptr : reinterpret_cast<void*> ((intptr_t) fd + 1); } static void shut (void* h) { if (h) ::close ((int) reinterpret_cast<intptr_t> (h) - 1); }
HeldFile::HeldFile (const File& f, bool) : h (number (::open (f.getFullPathName().toRawUTF8(), O_RDONLY | O_CLOEXEC))) {} HeldFile::~HeldFile() { shut (h); }
Writing::Writing (const File& f) : h (number (::open (f.getFullPathName().toRawUTF8(), O_WRONLY | O_CLOEXEC))) {} Writing::~Writing() { shut (h); }
bool writeInto (const File& f, const String& text) { const int fd = ::open (f.getFullPathName().toRawUTF8(), O_WRONLY | O_CLOEXEC); if (fd < 0) return false; const auto n = (ssize_t) text.getNumBytesAsUTF8(); const bool ok = ::write (fd, text.toRawUTF8(), (size_t) n) == n && ftruncate (fd, n) == 0; ::close (fd); return ok; }

Locked::Locked (const File& f, What w) : d (f), what (w) { struct stat s {}; ::stat (d.getFullPathName().toRawUTF8(), &s); was = s.st_mode & 07777; ::chmod (d.getFullPathName().toRawUTF8(), 0555); } void Locked::end() { if (! std::exchange (over, true)) ::chmod (d.getFullPathName().toRawUTF8(), (mode_t) was); }

int openThings() { int n = 0; for (int fd = 0; fd < 4096; ++fd) n += fcntl (fd, F_GETFD) >= 0; return n; }
juce::int64 memoryTaken()
{
   #if defined (__APPLE__)
    task_vm_info_data_t i {}; auto n = TASK_VM_INFO_COUNT; return task_info (mach_task_self(), TASK_VM_INFO, (task_info_t) &i, &n) == KERN_SUCCESS ? (juce::int64) i.phys_footprint : 0;
   #else
    for (auto& l : juce::StringArray::fromLines (File ("/proc/self/status").loadFileAsString())) if (l.startsWith ("RssAnon:")) return l.fromFirstOccurrenceOf (":", false, false).trim().getLargeIntValue() * 1024; return 0;
   #endif
}
bool moduleLoaded (const String& name)
{
   #if defined (__APPLE__)
    for (uint32_t i = 0; i < _dyld_image_count(); ++i) if (String::fromUTF8 (_dyld_get_image_name (i)).contains (name)) return true; return false;
   #else
    return File ("/proc/self/maps").loadFileAsString().contains (name);
   #endif
}
bool makeLink (const File& name, const File& to, bool hard) { return (hard ? ::link (to.getFullPathName().toRawUTF8(), name.getFullPathName().toRawUTF8()) : ::symlink (to.getFullPathName().toRawUTF8(), name.getFullPathName().toRawUTF8())) == 0; }
bool endHard (int id) { if (id <= 0 || ::kill (id, SIGKILL) != 0) return false; for (int i = 0; i < 500 && alive (id); ++i) juce::Thread::sleep (10); return ! alive (id); }
void holdStill (int id, bool on) { if (id > 0) ::kill (id, on ? SIGSTOP : SIGCONT); }
void* sharedRoom (const String& name, size_t bytes, bool make)
{
    const auto path = "/" + name.substring (0, 29); /* macOS allows no more */ const int fd = make ? shm_open (path.toRawUTF8(), O_RDWR | O_CREAT, 0600) : shm_open (path.toRawUTF8(), O_RDWR, 0600); if (fd < 0) return nullptr; if (make && ftruncate (fd, (off_t) bytes) != 0) { ::close (fd); return nullptr; }
    auto* p = mmap (nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); ::close (fd); return p == MAP_FAILED ? nullptr : p;
}
int threadsNow()
{
   #if defined (__APPLE__)
    thread_act_array_t all = nullptr; mach_msg_type_number_t n = 0; if (task_threads (mach_task_self(), &all, &n) != KERN_SUCCESS) return 0; for (mach_msg_type_number_t i = 0; i < n; ++i) mach_port_deallocate (mach_task_self(), all[i]); vm_deallocate (mach_task_self(), (vm_address_t) all, n * sizeof (thread_act_t)); return (int) n;
   #else
    return File ("/proc/self/task").getNumberOfChildFiles (File::findDirectories);
   #endif
}
static double at (clockid_t c) { timespec t {}; clock_gettime (c, &t); return (double) t.tv_sec + (double) t.tv_nsec * 1e-9; } double workOfProgram() { return at (CLOCK_PROCESS_CPUTIME_ID); } double workOfThread() { return at (CLOCK_THREAD_CPUTIME_ID); }
void goFirst (bool on) { if (on) os::thisThreadPlays(); else { sched_param p {}; pthread_setschedparam (pthread_self(), SCHED_OTHER, &p); } }
#endif
bool Locked::works() const { const auto t = d.getChildFile ("try.txt"); if (! t.replaceWithText ("x")) return true; t.deleteFile(); return false; }
bool ffmpegWrites (const char* encoder) { static const auto all = runTool ({ toolPath ("ffmpeg"), "-hide_banner", "-encoders" }, {}); return all.contains (" " + String (encoder) + " "); }
File madeBefore()
{
    static const File f = []
    {
        const auto to = File::getSpecialLocation (File::tempDirectory).getChildFile ("yosegi-film-" + String (ownId()) + ".ivf"); juce::MemoryOutputStream o;
        juce::Base64::convertFromBase64 (o, "REtJRgAAIABWUDgwIAAgAAIAAAABAAAADgAAAAAAAAAzAAAAAAAAAAAAAADQAgCdASogACAAAEcIhYWIhYSIAgICdaoD+AIIISmecP77aJf/PTNeYP8nP/nYNiXa8AARAAAAAQAAAAAAAACxAQAOEdgAGAAYWC/0AAhwABEAAAACAAAAAAAAALEBAA4R2AAYABhYL/QACHAAEQAAAAMAAAAAAAAAsQEADhHYABgAGFgv9AAIcAARAAAABAAAAAAAAACxAQAOEdgAGAAYWC/0AAhwABEAAAAFAAAAAAAAALEBAA4R2AAYABhYL/QACHAAEQAAAAYAAAAAAAAAsQEADhHYABgAGFgv9AAIcAARAAAABwAAAAAAAACxAQAOEBAUYABhYL/QACHAABEAAAAIAAAAAAAAALEBAA4R2AAYABhYL/QACHAAEQAAAAkAAAAAAAAAsQEADhHYABgAGFgv9AAIcAARAAAACgAAAAAAAACxAQAOEdgAGAAYWC/0AAhwABEAAAALAAAAAAAAALEBAA4R2AAYABhYL/QACHAAEQAAAAwAAAAAAAAAsQEADhHYABgAGFgv9AAIcAARAAAADQAAAAAAAACxAQAOEdgAGAAYWC/0AAhwAA==");
        to.replaceWithData (o.getData(), o.getDataSize()); return to;
    }();
    static const struct Gone { ~Gone() { f.deleteFile(); } } gone; return f;
}
} // namespace yosegi::test
