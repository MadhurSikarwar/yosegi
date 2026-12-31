#include "System.h"
#if ! defined (_WIN32)
#include <cerrno>
#include <csetjmp>
#include <csignal>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined (__APPLE__)
 #include <CommonCrypto/CommonDigest.h>
 #include <libproc.h>
 #include <mach/mach.h>
 #include <mach/mach_time.h>
 #include <mach/thread_policy.h>
 #include <sys/event.h>
 #include <sys/time.h>
 #include <TargetConditionals.h>
#else
 #include <dlfcn.h>
 #include <elf.h>
 #include <linux/audit.h>
 #include <linux/filter.h>
 #include <linux/landlock.h>
 #include <linux/seccomp.h>
 #include <sys/eventfd.h>
 #include <sys/prctl.h>
 #include <sys/syscall.h>
 #include <sys/timerfd.h>
#endif

extern char** environ;

/** The same promises as in System.cpp, kept with what Linux and macOS have. */
namespace yosegi
{
namespace
{
/** A handle is the number of an open file, plus one so that none is null, with its kind above that. */
enum class Kind { file, signal, clock, own /* a signal for the threads of this program, on macOS */ };
os::Handle handleOf (int fd, Kind k = Kind::file) { return fd < 0 ? nullptr : reinterpret_cast<os::Handle> (((uintptr_t) k << 32) | (uintptr_t) (unsigned) (fd + 1)); }
int fileOf (os::Handle h) { return (int) (reinterpret_cast<uintptr_t> (h) & 0xffffffffu) - 1; }
Kind kindOf (os::Handle h) { return (Kind) (reinterpret_cast<uintptr_t> (h) >> 32); }
template <typename F> auto again (F&& f) { for (;;) { const auto r = f(); if (r >= 0 || errno != EINTR) return r; } }
int shut (int fd) { const int e = errno; const int r = fd >= 0 ? ::close (fd) : 0; errno = e; return r; }
/** No program gets it that is not meant to. */
int keep (int fd) { if (fd >= 0) fcntl (fd, F_SETFD, FD_CLOEXEC); return fd; }
/** The same with a high number, out of the way of the numbers that a program expects. */
int high (int fd) { if (fd < 0) return fd; const int r = fcntl (fd, F_DUPFD_CLOEXEC, 200); if (r < 0) return keep (fd); shut (fd); return r; }
bool never (int fd) { const int f = fcntl (fd, F_GETFL); return f >= 0 && fcntl (fd, F_SETFL, f | O_NONBLOCK) >= 0; }
juce::uint32 now() { return juce::Time::getMillisecondCounter(); }
const char* raw (const juce::String& s) { return s.toRawUTF8(); }
/** Waits until one of these can be read, or has been closed on the other side. */
int ready (const int* fds, int count, int ms)
{
    std::array<pollfd, 8> p {}; count = std::min (count, (int) p.size()); for (int i = 0; i < count; ++i) p[(size_t) i] = { fds[i], POLLIN, 0 };
    const auto start = now(); for (;;)
    {
        const int left = ms < 0 ? -1 : std::max (0, ms - (int) (now() - start)); const int r = ::poll (p.data(), (nfds_t) count, left);
        if (r > 0) { for (int i = 0; i < count; ++i) if (p[(size_t) i].revents != 0) return i; }
        if (r == 0 || (r < 0 && errno != EINTR)) return -1;
    }
}
} // namespace

/* ---------- what two processes talk through ---------- */
namespace os
{
void close (Handle h) { if (h) shut (fileOf (h)); }
Ends memory (size_t bytes)
{
   #if defined (__APPLE__)
    static std::atomic<int> count { 0 }; const auto name = "/yosegi." + std::to_string (getpid()) + "." + std::to_string (++count); const int fd = shm_open (name.c_str(), O_RDWR | O_CREAT | O_EXCL, 0600); if (fd >= 0) shm_unlink (name.c_str());
   #else
    const int fd = (int) syscall (SYS_memfd_create, "yosegi", 1u /* MFD_CLOEXEC */);
   #endif
    if (fd < 0) return {}; keep (fd); if (ftruncate (fd, (off_t) bytes) != 0) { shut (fd); return {}; }
    const int other = high (::dup (fd)); if (other < 0) { shut (fd); return {}; } return { handleOf (fd), handleOf (other) };
}
void* look (Handle h, size_t bytes) { if (! h) return nullptr; auto* p = mmap (nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fileOf (h), 0); return p == MAP_FAILED ? nullptr : p; }
void lookAway (void* p, size_t bytes) { if (p) munmap (p, bytes); }

static Ends signalBetween()
{
    int s[2]; if (socketpair (AF_UNIX, SOCK_STREAM, 0, s) != 0) return {}; for (int& fd : s) { fd = high (fd); never (fd); }
   #if defined (__APPLE__)
    const int on = 1; for (int fd : s) setsockopt (fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof (on));
   #endif
    return { handleOf (s[0], Kind::signal), handleOf (s[1], Kind::signal) };
}
Ends signalFromHere() { return signalBetween(); } Ends signalFromThere() { return signalBetween(); }
Handle signal()
{
   #if defined (__APPLE__)
    const int q = keep (kqueue()); if (q < 0) return nullptr; struct kevent e; EV_SET (&e, 1, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, nullptr); if (kevent (q, &e, 1, nullptr, 0, nullptr) != 0) { shut (q); return nullptr; } return handleOf (q, Kind::own);
   #else
    return handleOf (eventfd (0, EFD_CLOEXEC | EFD_NONBLOCK), Kind::own);
   #endif
}
void give (Handle h)
{
    if (! h) return;
    if (kindOf (h) == Kind::own)
    {
       #if defined (__APPLE__)
        struct kevent e; EV_SET (&e, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, nullptr); kevent (fileOf (h), &e, 1, nullptr, 0, nullptr);
       #else
        const juce::uint64 one = 1; [[maybe_unused]] const auto r = ::write (fileOf (h), &one, sizeof (one));
       #endif
        return;
    }
    const char c = 1; // when there is no more room, there are signals enough
   #if defined (__APPLE__)
    [[maybe_unused]] const auto r = ::send (fileOf (h), &c, 1, MSG_DONTWAIT);
   #else
    [[maybe_unused]] const auto r = ::send (fileOf (h), &c, 1, MSG_DONTWAIT | MSG_NOSIGNAL);
   #endif
}
static Ends pipe ([[maybe_unused]] int room, bool fromHere)
{
    int p[2]; if (::pipe (p) != 0) return {}; for (int& fd : p) fd = high (fd);
   #if ! defined (__APPLE__)
    fcntl (p[1], F_SETPIPE_SZ, room);
   #endif
    return { handleOf (p[fromHere ? 1 : 0]), handleOf (p[fromHere ? 0 : 1]) };
}
Ends pipeFromHere (int room) { return pipe (room, true); } Ends pipeFromThere (int room) { return pipe (room, false); }
/** Writing to somebody who has gone is an error to look at, and not the end of this program. */
static void withoutPipeSignal() { static const bool once = [] { struct sigaction s {}; if (sigaction (SIGPIPE, nullptr, &s) == 0 && s.sa_handler == SIG_DFL) ::signal (SIGPIPE, SIG_IGN); return true; }(); juce::ignoreUnused (once); }
bool put (Handle to, const void* data, size_t size)
{
    withoutPipeSignal(); auto* p = static_cast<const char*> (data);
    while (size > 0) { const auto n = again ([&] { return ::write (fileOf (to), p, std::min<size_t> (size, 1 << 20)); }); if (n <= 0) return false; p += n; size -= (size_t) n; } return true;
}
int get (Handle from, void* to, int most) { const auto n = again ([&] { return ::read (fileOf (from), to, (size_t) most); }); return n > 0 ? (int) n : 0; }
int getNow (Handle from, void* to, int most) { const int fd = fileOf (from); return ready (&fd, 1, 0) == 0 ? get (from, to, most) : 0; }

Handle clock()
{
   #if defined (__APPLE__)
    return handleOf (keep (kqueue()), Kind::clock);
   #else
    return handleOf (timerfd_create (CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK), Kind::clock);
   #endif
}
bool ring (Handle h, double after)
{
    const auto ns = std::max<juce::int64> (1, (juce::int64) (after * 1e9));
   #if defined (__APPLE__)
    struct kevent e; const timespec none {}; while (kevent (fileOf (h), nullptr, 0, &e, 1, &none) > 0) {}
    EV_SET (&e, 1, EVFILT_TIMER, EV_ADD | EV_ONESHOT, NOTE_NSECONDS | NOTE_CRITICAL, ns, nullptr); return kevent (fileOf (h), &e, 1, nullptr, 0, nullptr) == 0;
   #else
    itimerspec t {}; t.it_value.tv_sec = (time_t) (ns / 1000000000); t.it_value.tv_nsec = (long) (ns % 1000000000); return timerfd_settime (fileOf (h), 0, &t, nullptr) == 0; // this also forgets a ring that nobody has heard
   #endif
}
int wait (const Handle* all, int count, int ms)
{
    std::array<int, 8> fds {}; count = std::min (count, (int) fds.size()); for (int i = 0; i < count; ++i) fds[(size_t) i] = fileOf (all[i]); const int r = ready (fds.data(), count, ms); if (r < 0) return r;
    // A signal and a ring count once. Several signals in a row are one, because whoever wakes looks at everything that there is.
    const int fd = fds[(size_t) r]; char some[64];
    switch (kindOf (all[r]))
    {
        case Kind::file: break;
        case Kind::signal: while (::recv (fd, some, sizeof (some), MSG_DONTWAIT) == (ssize_t) sizeof (some)) {} break;
        case Kind::clock: case Kind::own:
           #if defined (__APPLE__)
            { struct kevent e; const timespec none {}; while (kevent (fd, nullptr, 0, &e, 1, &none) > 0) {} }
           #else
            { [[maybe_unused]] const auto n = ::read (fd, some, 8); }
           #endif
            break;
    }
    return r;
}
juce::String nameOf (Handle h) { return juce::String ((juce::int64) reinterpret_cast<uintptr_t> (h)); }
Handle named (const juce::String& s) { auto* h = reinterpret_cast<Handle> ((uintptr_t) s.getLargeIntValue()); if (h) keep (fileOf (h)); return h; }

/** Which program a handle of a process stands for. */
static std::mutex& processLock() { static std::mutex m; return m; } static std::map<int, int>& processes() { static std::map<int, int> m; return m; }
int idOf (Handle p) { const std::lock_guard g (processLock()); const auto i = processes().find (p ? fileOf (p) : -1); return i == processes().end() ? 0 : i->second; }
void letToFront (Handle) {} // a program may always bring its own window to the front
void endNow (int code) { ::_exit (code); }
void crashQuietly()
{
    const rlimit none {}; setrlimit (RLIMIT_CORE, &none);
   #if defined (__APPLE__)
    task_set_exception_ports (mach_task_self(), EXC_MASK_CRASH | EXC_MASK_BAD_ACCESS | EXC_MASK_BAD_INSTRUCTION | EXC_MASK_ARITHMETIC | EXC_MASK_SOFTWARE | EXC_MASK_BREAKPOINT, MACH_PORT_NULL, EXCEPTION_DEFAULT, THREAD_STATE_NONE);
   #endif
}
void forgetCurrentFolder() {} // only Windows looks there
#if defined (__APPLE__)
int thisThread() { return 1; } bool letPlay (int) { return true; }
#else
int thisThread() { return (int) syscall (SYS_gettid); }
/** Threads that RealtimeKit has put first. It asks for a limit in return: one that calculates for a tenth of a second without a pause is told, and for two tenths the kernel ends the program. That would be a plugin that hangs, and nobody should lose a recording by that. So all of them go back to where the others are, and Yosegi deals with the plugin as it always does. */
static std::array<std::atomic<int>, 64> first {};
static void tooLong (int) { const int e = errno; const sched_param none {}; for (auto& t : first) if (const int id = t.exchange (0)) syscall (SYS_sched_setscheduler, id, SCHED_OTHER | SCHED_RESET_ON_FORK, &none); errno = e; }
/** Asks RealtimeKit, which desktops have for just this. Whoever sits at the computer needs no right and no setting for it. The library for talking to it is only looked for here, so Yosegi starts without it as well. */
static bool askKit (int thread)
{
    struct Error { const char* name; const char* message; unsigned bits; void* more; }; static_assert (sizeof (Error) == 32); // as DBusError is laid out on 64 bit
    static auto* const lib = dlopen ("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL); if (lib == nullptr) return false; bool all = true; auto get = [&all] (auto& f, const char* n) { f = reinterpret_cast<std::remove_reference_t<decltype (f)>> (dlsym (lib, n)); all = all && f != nullptr; };
    int (*threads)(); void (*begin)(Error*); void (*forget)(Error*); void* (*connect)(int, Error*); void (*stay)(void*, unsigned); void* (*call)(const char*, const char*, const char*, const char*); unsigned (*add)(void*, int, ...); void* (*send)(void*, void*, int, Error*); void (*drop)(void*); void (*hangUp)(void*); void (*leave)(void*);
    get (threads, "dbus_threads_init_default"); get (begin, "dbus_error_init"); get (forget, "dbus_error_free"); get (connect, "dbus_bus_get_private"); get (stay, "dbus_connection_set_exit_on_disconnect"); get (call, "dbus_message_new_method_call"); get (add, "dbus_message_append_args"); get (send, "dbus_connection_send_with_reply_and_block"); get (drop, "dbus_message_unref"); get (hangUp, "dbus_connection_close"); get (leave, "dbus_connection_unref"); if (! all) return false;

    // First the limit that it wants, and what happens when it is reached.
    struct sigaction was {}; if (sigaction (SIGXCPU, nullptr, &was) != 0) return false; if (was.sa_handler == SIG_DFL) { struct sigaction s {}; s.sa_handler = tooLong; s.sa_flags = SA_RESTART; sigemptyset (&s.sa_mask); if (sigaction (SIGXCPU, &s, nullptr) != 0) return false; } else if (was.sa_handler != tooLong) return false;
    rlimit most {}; if (getrlimit (RLIMIT_RTTIME, &most) != 0) return false; most.rlim_max = std::min<rlim_t> (most.rlim_max, 200000); most.rlim_cur = std::min<rlim_t> (most.rlim_max / 2, 100000); if (setrlimit (RLIMIT_RTTIME, &most) != 0) return false;

    // It is on the list before it has its rank. Otherwise one that hangs in just that moment would not be found, and the kernel would end the program.
    for (auto& t : first) if (int id = t; id != 0 && syscall (SYS_sched_getscheduler, id) < 0) t.compare_exchange_strong (id, 0); // those that have ended
    std::atomic<int>* mine = nullptr; for (auto& t : first) { int none = 0; if (t.compare_exchange_strong (none, thread)) { mine = &t; break; } } if (mine == nullptr) return false;

    threads(); Error e; begin (&e); auto* bus = connect (1 /* the one of the system */, &e); bool good = false;
    if (bus != nullptr)
    {
        stay (bus, 0); const juce::uint64 id = (juce::uint64) thread; const juce::uint32 rank = 15; // behind the sound server, which has 20 or more
        if (auto* m = call ("org.freedesktop.RealtimeKit1", "/org/freedesktop/RealtimeKit1", "org.freedesktop.RealtimeKit1", "MakeThreadRealtime")) { if (add (m, 't', &id, 'u', &rank, 0)) if (auto* answer = send (bus, m, 1000, &e)) { good = true; drop (answer); } drop (m); }
        hangUp (bus); leave (bus);
    }
    forget (&e); if (! good) { int id = thread; mine->compare_exchange_strong (id, 0); } return good;
}
bool letPlay (int thread)
{
    auto isFirst = [thread] { const int how = (int) syscall (SYS_sched_getscheduler, thread) & ~SCHED_RESET_ON_FORK; return how == SCHED_RR || how == SCHED_FIFO; }; if (isFirst()) return true; // JACK sees to its own
    sched_param p {}; p.sched_priority = 20; if (syscall (SYS_sched_setscheduler, thread, SCHED_RR | SCHED_RESET_ON_FORK, &p) == 0) return true;
    static std::mutex one; const std::lock_guard g (one); static bool never = false, worked = false; if (! never && askKit (thread) && isFirst()) { worked = true; return true; } never = ! worked; /* where it has never worked it will not do so the next time. Where it has, it may only want some time between two requests */
    setpriority (PRIO_PROCESS, (id_t) thread, -11); return false; // this only works where the system allows it to this user
}
#endif
void thisThreadPlays()
{
   #if defined (__APPLE__)
    mach_timebase_info_data_t b {}; mach_timebase_info (&b); auto ticks = [&] (double s) { return (uint32_t) (s * 1e9 * b.denom / b.numer); };
    thread_time_constraint_policy_data_t p { ticks (0.0029), ticks (0.0010), ticks (0.0026), 1 }; thread_policy_set (pthread_mach_thread_np (pthread_self()), THREAD_TIME_CONSTRAINT_POLICY, (thread_policy_t) &p, THREAD_TIME_CONSTRAINT_POLICY_COUNT);
   #else
    letPlay (thisThread());
   #endif
}
static std::atomic<int> guardId { 0 }; int guard() { return guardId; }
void breathe()
{
   #if defined (__x86_64__) || defined (__i386__)
    __builtin_ia32_pause();
   #elif defined (__aarch64__)
    __asm__ __volatile__ ("yield");
   #endif
}

/** Where a thread goes on when something faults that was called with guarded. */
static thread_local sigjmp_buf* wayOut = nullptr;
static struct sigaction before[4]; static constexpr int faults[] { SIGSEGV, SIGBUS, SIGFPE, SIGILL };
static void fault (int kind, siginfo_t* info, void* context)
{
    if (auto* w = wayOut) siglongjmp (*w, 1);
    for (size_t i = 0; i < 4; ++i) if (faults[i] == kind) { auto& b = before[i]; if ((b.sa_flags & SA_SIGINFO) != 0 && b.sa_sigaction) { b.sa_sigaction (kind, info, context); return; } if (b.sa_handler != SIG_DFL && b.sa_handler != SIG_IGN) { b.sa_handler (kind); return; } }
    ::signal (kind, SIG_DFL); raise (kind);
}
bool guarded (void (*f) (void*), void* with)
{
    static const bool once = [] { struct sigaction s {}; s.sa_sigaction = fault; s.sa_flags = SA_SIGINFO | SA_NODEFER; sigemptyset (&s.sa_mask); for (size_t i = 0; i < 4; ++i) sigaction (faults[i], &s, &before[i]); return true; }(); juce::ignoreUnused (once);
    sigjmp_buf here; auto* outer = wayOut; if (sigsetjmp (here, 0) != 0) { wayOut = outer; ++testFaultsCaught; return false; } wayOut = &here; bool ok = true; try { f (with); } catch (...) { ok = false; } wayOut = outer; return ok;
}
} // namespace os

/* ---------- the cage ---------- */
namespace
{
int openFor (const juce::File& f, int how) { return high (again ([&] { return ::open (raw (f.getFullPathName()), how | O_CLOEXEC | O_NOCTTY, 0644); })); }

#if ! defined (__APPLE__)
/** What a program in the cage may ask of Linux. Everything that leads out of it is refused: the network, other programs, and ways around both. Opening files is for Landlock, which knows folders. */
struct Refused { int call; juce::uint32 error; };
const std::vector<sock_filter>& filter()
{
    static const std::vector<sock_filter> f = []
    {
        std::vector<sock_filter> r; auto add = [&r] (sock_filter x) { r.push_back (x); };
       #if defined (__x86_64__)
        constexpr juce::uint32 arch = AUDIT_ARCH_X86_64;
       #elif defined (__aarch64__)
        constexpr juce::uint32 arch = AUDIT_ARCH_AARCH64;
       #else
        constexpr juce::uint32 arch = 0; return r;
       #endif
        add (BPF_STMT (BPF_LD | BPF_W | BPF_ABS, offsetof (seccomp_data, arch))); add (BPF_JUMP (BPF_JMP | BPF_JEQ | BPF_K, arch, 1, 0)); add (BPF_STMT (BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS)); add (BPF_STMT (BPF_LD | BPF_W | BPF_ABS, offsetof (seccomp_data, nr)));
       #if defined (__x86_64__)
        add (BPF_JUMP (BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1)); add (BPF_STMT (BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS));
       #endif
        std::vector<Refused> no { { SYS_socket, EPERM }, { SYS_socketpair, EPERM }, { SYS_connect, EPERM }, { SYS_bind, EPERM }, { SYS_listen, EPERM }, { SYS_ptrace, EPERM }, { SYS_process_vm_readv, EPERM }, { SYS_process_vm_writev, EPERM }, { SYS_kill, EPERM }, { SYS_tkill, EPERM }, { SYS_open_by_handle_at, EPERM }, { SYS_mount, EPERM }, { SYS_unshare, EPERM }, { SYS_setns, EPERM }, { SYS_keyctl, EPERM }, { SYS_add_key, EPERM }, { SYS_request_key, EPERM }, { SYS_bpf, EPERM }, { SYS_perf_event_open, EPERM }, { SYS_userfaultfd, EPERM }, { SYS_memfd_create, EPERM }, { SYS_shmget, EPERM }, { SYS_msgget, EPERM }, { SYS_semget, EPERM },
            { 425 /* io_uring_setup, which would do all of this in another way */, ENOSYS }, { 434 /* pidfd_open */, EPERM }, { 438 /* pidfd_getfd */, EPERM }, { 435 /* clone3, whose flags cannot be seen here. The C library then takes clone */, ENOSYS } };
       #if defined (__x86_64__)
        no.push_back ({ SYS_fork, EPERM }); no.push_back ({ SYS_vfork, EPERM });
       #endif
        for (auto& x : no) { add (BPF_JUMP (BPF_JMP | BPF_JEQ | BPF_K, (juce::uint32) x.call, 0, 1)); add (BPF_STMT (BPF_RET | BPF_K, SECCOMP_RET_ERRNO | x.error)); }
        // Threads are allowed, and other programs are not.
        add (BPF_JUMP (BPF_JMP | BPF_JEQ | BPF_K, SYS_clone, 0, 3)); add (BPF_STMT (BPF_LD | BPF_W | BPF_ABS, offsetof (seccomp_data, args[0]))); add (BPF_JUMP (BPF_JMP | BPF_JSET | BPF_K, 0x00010000 /* CLONE_THREAD */, 1, 0)); add (BPF_STMT (BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM));
        add (BPF_STMT (BPF_RET | BPF_K, SECCOMP_RET_ALLOW)); return r;
    }();
    return f;
}
/** The folders that a program in the cage may read: its own, and those of the system's libraries. -1 when this Linux does not know Landlock. */
int fence (const juce::File& program)
{
    const auto version = syscall (SYS_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION); if (version < 1) return -1;
    constexpr juce::uint64 run = 1u << 0, writeTo = 1u << 1, readFrom = 1u << 2, list = 1u << 3; juce::uint64 all = (1u << 13) - 1; if (version >= 2) all |= 1u << 13; if (version >= 3) all |= 1u << 14; if (version >= 5) all |= 1u << 15; juce::ignoreUnused (writeTo);
    landlock_ruleset_attr a {}; a.handled_access_fs = all; const int rules = high ((int) syscall (SYS_landlock_create_ruleset, &a, sizeof (a.handled_access_fs), 0)); if (rules < 0) return -1; // a low number is given to a file of the program
    auto allow = [&] (const char* path, juce::uint64 what) { const int fd = ::open (path, O_PATH | O_CLOEXEC); if (fd < 0) return; struct stat s {}; if (fstat (fd, &s) == 0 && ! S_ISDIR (s.st_mode)) what &= run | readFrom; landlock_path_beneath_attr p {}; p.allowed_access = what; p.parent_fd = fd; syscall (SYS_landlock_add_rule, rules, LANDLOCK_RULE_PATH_BENEATH, &p, 0); shut (fd); };
    for (auto* d : { "/usr/lib", "/usr/lib64", "/usr/local/lib", "/lib", "/lib64" }) allow (d, run | readFrom | list); for (auto* d : { "/etc/ld.so.cache", "/dev/null", "/dev/urandom", "/sys/devices/system/cpu", "/proc/cpuinfo", "/proc/meminfo", "/usr/share/fonts", "/etc/fonts" }) allow (d, readFrom | list);
    allow (raw (program.getParentDirectory().getFullPathName()), run | readFrom | list); return rules;
}
#endif
} // namespace

bool Cage::remove() { return true; } bool Cage::madeHere() { return false; } // nothing is kept for it
int Cage::read (const juce::File& f) { const int fd = openFor (f, O_RDONLY); if (fd < 0) return 0; files.push_back (handleOf (fd)); return (int) files.size() + 2; }
int Cage::write (const juce::File& f, bool onlyNew)
{
    const int fd = openFor (f, O_RDWR | O_CREAT | (onlyNew ? O_EXCL : O_TRUNC)); if (fd < 0) return 0; files.push_back (handleOf (fd));
    // Where the index of an MP4 file belongs at its beginning, FFmpeg opens what it has written once more to read it. Without a number of its own it takes the standard input for that.
    const int back = openFor (f, O_RDONLY); if (back < 0) return 0; again = handleOf (back); return (int) files.size() + 2;
}
void Cage::close() { for (auto* h : files) os::close (h); files.clear(); os::close (again); again = nullptr; }

/* ---------- programs ---------- */
namespace
{
/** Ends what Yosegi has started when Yosegi itself has been ended and cannot do that any more. A small shell that hears which groups there are, and notices when nobody is there who tells it. */
struct Guard
{
    static Guard& get() { static auto* g = new Guard; return *g; }
    void tell (char what, int group) { const std::lock_guard l (lock); if (to < 0) return; const auto s = std::string (1, what) + " " + std::to_string (group) + "\n"; os::put (handleOf (to), s.data(), s.size()); }

private:
    Guard()
    {
        int p[2]; if (::pipe (p) != 0) return; for (int& fd : p) fd = high (fd);
        static const char* text = "trap '' INT TERM HUP; l=' '; while read -r a p; do case $a in +) l=\"$l$p \";; -) l=\"${l%% $p *} ${l#* $p }\";; esac; done; for p in $l; do kill -9 -- -$p 2>/dev/null; done";
        char* const args[] { const_cast<char*> ("sh"), const_cast<char*> ("-c"), const_cast<char*> (text), nullptr }; char* const none[] { const_cast<char*> ("PATH=/usr/bin:/bin"), nullptr };
        posix_spawnattr_t a; posix_spawnattr_init (&a); posix_spawnattr_setpgroup (&a, 0); posix_spawnattr_setflags (&a, POSIX_SPAWN_SETPGROUP); posix_spawn_file_actions_t f; posix_spawn_file_actions_init (&f); posix_spawn_file_actions_adddup2 (&f, p[0], 0); posix_spawn_file_actions_addopen (&f, 1, "/dev/null", O_WRONLY, 0); posix_spawn_file_actions_addopen (&f, 2, "/dev/null", O_WRONLY, 0);
        pid_t id = 0; if (posix_spawn (&id, "/bin/sh", &f, &a, args, none) == 0) { to = p[1]; os::guardId = id; } else shut (p[1]); shut (p[0]); posix_spawn_file_actions_destroy (&f); posix_spawnattr_destroy (&a);
    }
    std::mutex lock; int to = -1;
};

/** The programs in a group, the one that began it first. Those that have ended and only wait to be asked about do not count. */
std::vector<int> membersOf (int group)
{
    std::vector<int> r; if (group <= 0) return r;
   #if defined (__APPLE__)
    std::vector<pid_t> all (4096); const int n = proc_listpgrppids (group, all.data(), (int) (all.size() * sizeof (pid_t)));
    for (int i = 0; i < n && i < (int) all.size(); ++i) { proc_bsdinfo b {}; if (all[(size_t) i] > 0 && proc_pidinfo (all[(size_t) i], PROC_PIDTBSDINFO, 0, &b, sizeof (b)) == (int) sizeof (b) && b.pbi_status != 5 /* SZOMB */) r.push_back (all[(size_t) i]); }
   #else
    if (::kill (-group, 0) != 0 && errno == ESRCH) return r;
    for (const auto& d : juce::RangedDirectoryIterator (juce::File ("/proc"), false, "*", juce::File::findDirectories)) if (const auto name = d.getFile().getFileName(); name.containsOnly ("0123456789"))
    {
        char text[512]; const int fd = ::open (raw ("/proc/" + name + "/stat"), O_RDONLY | O_CLOEXEC); if (fd < 0) continue; const auto n = ::read (fd, text, sizeof (text) - 1); shut (fd); if (n <= 0) continue; text[n] = 0;
        // The name of the program is in brackets, and may have any letters in it.
        const char* end = std::strrchr (text, ')'); char state = 0; int parent = 0, its = 0; if (end && std::sscanf (end + 1, " %c %d %d", &state, &parent, &its) == 3 && its == group && state != 'Z' && state != 'X') r.push_back (name.getIntValue());
    }
   #endif
    std::sort (r.begin(), r.end()); if (const auto i = std::find (r.begin(), r.end(), group); i != r.end()) std::rotate (r.begin(), i, i + 1); return r;
}

/** A handle that speaks when a program has ended. */
int watching (int id)
{
   #if defined (__APPLE__)
    const int q = keep (kqueue()); if (q < 0) return -1; struct kevent e; EV_SET (&e, id, EVFILT_PROC, EV_ADD, NOTE_EXIT, 0, nullptr); if (kevent (q, &e, 1, nullptr, 0, nullptr) == 0) return q;
    // It may have ended already. Then this rings at once.
    EV_SET (&e, 1, EVFILT_TIMER, EV_ADD, NOTE_NSECONDS, 1, nullptr); kevent (q, &e, 1, nullptr, 0, nullptr); return q;
   #else
    return (int) syscall (SYS_pidfd_open, id, 0);
   #endif
}
/** How a program has ended, as a number like on Windows: what it returned, or 128 and the signal that ended it. */
int meaning (int status) { return WIFEXITED (status) ? WEXITSTATUS (status) : WIFSIGNALED (status) ? 128 + WTERMSIG (status) : 1; }

#if defined (__APPLE__)
juce::String quotedForSandbox (const juce::String& s) { return "\"" + s.replace ("\\", "\\\\").replace ("\"", "\\\"") + "\""; }
/** What macOS lets a program in the cage do. */
juce::String rulesFor (const juce::File& program)
{
    const auto real = [] (const juce::String& p) { char b[PATH_MAX]; return realpath (raw (p), b) ? juce::String::fromUTF8 (b) : p; }; const auto file = real (program.getFullPathName()), folder = real (program.getParentDirectory().getFullPathName());
    juce::String r ("(version 1)(deny default)(allow process-exec (literal " + quotedForSandbox (file) + ") (literal " + quotedForSandbox (program.getFullPathName()) + "))"); r << "(allow file-read* (literal \"/\") (subpath \"/usr/lib\") (subpath \"/usr/share\") (subpath \"/System\") (subpath \"/Library/Apple\") (subpath \"/opt/homebrew/Cellar\") (subpath \"/opt/homebrew/opt\") (subpath \"/opt/homebrew/lib\") (subpath \"/usr/local/Cellar\") (subpath \"/usr/local/opt\") (subpath \"/usr/local/lib\") (subpath \"/private/var/db/dyld\") (literal \"/dev/null\") (literal \"/dev/urandom\") (literal \"/dev/random\") (literal \"/dev/dtracehelper\") (subpath " << quotedForSandbox (folder) << "))";
    r << "(allow file-read-metadata)(allow file-write-data (literal \"/dev/null\"))(allow sysctl-read)(allow process-info* (target self))(allow signal (target self))"; return r;
}
#endif
} // namespace

void Process::start (const juce::StringArray& args, const ProcessNeeds& needs, const Cage* cage)
{
    // A name without a folder would be looked for in the current folder too, which may be one that somebody was sent.
    if (args.isEmpty() || ! juce::File::isAbsolutePath (args[0]) || ! juce::File (args[0]).existsAsFile()) { why = Failure::notFound; return; } const auto program = juce::File (args[0]); const int fault = testFaultFor != 0 ? testFault.load() : 0; if (fault != 0 && testFaultFor > 0) --testFaultFor;
    auto failed = [this] (const char* what, Failure kind, int e) { code = (juce::uint32) e; step = what; why = kind; };
    if (fault == 1) { failed ("making a group", Failure::notContained, EPERM); return; } if (fault == 2) { failed ("setting up the group", Failure::notContained, EPERM); return; } if (cage && fault == 4) { failed ("making the cage", Failure::notContained, EPERM); return; }
    os::put (nullptr, nullptr, 0); // from now on a pipe whose other side has gone is an error, and no signal
    const bool silent = ! needs.handles.empty(); int talk[2] { -1, -1 }; const int none = high (::open ("/dev/null", O_RDWR | O_CLOEXEC)); if (! silent && ::pipe (talk) != 0) { failed ("making a pipe", Failure::notStarted, errno); shut (none); return; } for (int& fd : talk) fd = high (fd); const int out = silent ? none : talk[1], in = cage && cage->again ? fileOf (cage->again) : none;

    // What the program is called with. Everything is made ready here, because between here and there nothing may be asked of the system that could wait.
    std::vector<std::string> words; juce::String way = program.getFullPathName();
   #if defined (__APPLE__)
    if (cage) { way = "/usr/bin/sandbox-exec"; for (auto& w : { juce::String ("sandbox-exec"), juce::String ("-p"), rulesFor (program) }) words.push_back (w.toStdString()); }
   #endif
    for (auto& a : args) words.push_back (a.toStdString()); std::vector<char*> argv; for (auto& w : words) argv.push_back (w.data()); argv.push_back (nullptr); const auto path = way.toStdString(), folder = cage ? std::string ("/") : program.getParentDirectory().getFullPathName().toStdString();
    // In the cage it learns nothing of the settings and secrets that programs hand on to each other.
    char *plain[] { const_cast<char*> ("LC_ALL=C.UTF-8"), const_cast<char*> ("PATH="), nullptr }; char** settings = cage ? plain : environ; std::vector<int> given; for (auto* h : needs.handles) given.push_back (fileOf (h)); std::vector<int> files; if (cage) for (auto* h : cage->files) files.push_back (fileOf (h));

   #if defined (__APPLE__)
    posix_spawnattr_t a; posix_spawnattr_init (&a); posix_spawnattr_setpgroup (&a, 0); sigset_t every, nothing; sigfillset (&every); sigemptyset (&nothing); posix_spawnattr_setsigdefault (&a, &every); posix_spawnattr_setsigmask (&a, &nothing); posix_spawnattr_setflags (&a, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_CLOEXEC_DEFAULT | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK);
    posix_spawn_file_actions_t f; posix_spawn_file_actions_init (&f); posix_spawn_file_actions_adddup2 (&f, in, 0); posix_spawn_file_actions_adddup2 (&f, out, 1); posix_spawn_file_actions_adddup2 (&f, out, 2); for (size_t i = 0; i < files.size(); ++i) posix_spawn_file_actions_adddup2 (&f, files[i], (int) i + 3); for (int fd : given) posix_spawn_file_actions_addinherit_np (&f, fd); posix_spawn_file_actions_addchdir_np (&f, folder.c_str());
    pid_t id = 0; const int e = posix_spawn (&id, path.c_str(), &f, &a, argv.data(), settings); posix_spawn_file_actions_destroy (&f); posix_spawnattr_destroy (&a);
   #else
    // Whether a program can be watched at all is found out with this one. If it cannot, nothing is started, because it could not be ended for sure.
    if (const int me = fault == 3 ? -1 : watching (getpid()); me >= 0) shut (me); else { failed ("watching a program", Failure::notContained, fault == 3 ? EPERM : errno); shut (talk[0]); shut (talk[1]); shut (none); return; }
    const int rules = cage ? fence (program) : -1; const sock_fprog calls { (unsigned short) filter().size(), const_cast<sock_filter*> (filter().data()) };
    if (cage && (rules < 0 || calls.len == 0)) { failed ("making the cage", Failure::notContained, rules < 0 ? ENOSYS : ENOTSUP); shut (talk[0]); shut (talk[1]); shut (none); return; }
    sigset_t every, usual; sigfillset (&every); pthread_sigmask (SIG_BLOCK, &every, &usual); volatile int trouble = 0;
   #if defined (__SANITIZE_ADDRESS__) || defined (__SANITIZE_THREAD__)
    // A build that watches its memory sets terabytes of addresses aside to do so, and those count. So another Yosegi of that kind gets no limit, or it would not even start.
    const juce::int64 memory = args[0] == juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName() ? 0 : needs.memory;
   #else
    const juce::int64 memory = needs.memory;
   #endif
    const bool locked = cage != nullptr;
    const pid_t id = vfork();
    if (id == 0)
    {
        // This still runs in the memory of Yosegi, which stands still meanwhile. So it only asks the system for things, and changes nothing here but `trouble`.
        auto stop = [&] { trouble = errno == 0 ? EINVAL : errno; ::_exit (127); }; struct sigaction usualWay {}; usualWay.sa_handler = SIG_DFL; for (int i = 1; i < 65; ++i) sigaction (i, &usualWay, nullptr);
        if (setpgid (0, 0) != 0) stop(); if (::dup2 (in, 0) < 0 || ::dup2 (out, 1) < 0 || ::dup2 (out, 2) < 0) stop(); int k = 3; for (int fd : files) if (::dup2 (fd, k++) < 0) stop();
        // Whatever else is open belongs to Yosegi alone.
        if (syscall (436 /* close_range */, (unsigned) k, ~0u, 4u /* only when the program starts */) != 0) for (int fd = k; fd < 4096; ++fd) fcntl (fd, F_SETFD, FD_CLOEXEC); for (int fd : given) fcntl (fd, F_SETFD, 0);
        if (::chdir (folder.c_str()) != 0) stop(); const rlimit no {}; setrlimit (RLIMIT_CORE, &no); if (memory > 0) { const rlimit most { (rlim_t) memory, (rlim_t) memory }; setrlimit (RLIMIT_DATA, &most); }
        if (locked) { const rlimit room { (rlim_t) memory + (rlim_t (1) << 30), (rlim_t) memory + (rlim_t (1) << 30) }; if (memory > 0) setrlimit (RLIMIT_AS, &room); if (prctl (PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || syscall (SYS_landlock_restrict_self, rules, 0) != 0 || prctl (PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &calls) != 0) stop(); }
        pthread_sigmask (SIG_SETMASK, &usual, nullptr); ::execve (path.c_str(), argv.data(), settings); stop();
    }
    const int e = id < 0 ? errno : trouble; pthread_sigmask (SIG_SETMASK, &usual, nullptr); shut (rules); if (id > 0 && e != 0) { int s; again ([&] { return waitpid (id, &s, 0); }); }
   #endif
    shut (talk[1]); shut (none); if (e != 0) { failed ("starting the program", Failure::notStarted, e); shut (talk[0]); return; }
    Guard::get().tell ('+', id); leader = id; const int watch = watching (id); if (fault == 3 || watch < 0) { const int w = errno; ::kill (-id, SIGKILL); int s; again ([&] { return waitpid (id, &s, 0); }); Guard::get().tell ('-', id); leader = 0; failed ("putting the program into the group", Failure::notContained, fault == 3 ? EPERM : w); shut (watch); shut (talk[0]); return; }
    { const std::lock_guard g (os::processLock()); os::processes()[watch] = id; } process = handleOf (watch); pipe = talk[0] >= 0 ? handleOf (talk[0]) : nullptr; why = Failure::none;
}
Process::~Process()
{
    if (process) { kill(); os::close (pipe); { const std::lock_guard g (os::processLock()); os::processes().erase (fileOf (process)); } os::close (process); }
}
int Process::read (char* to, int size, int ms)
{
    const int fd = fileOf (pipe); if (! pipe) return -1; never (fd);
    for (const auto start = now();;)
    {
        // Asking first whether it has ended means that what it wrote last is still seen.
        const bool over = os::wait (process, 0); const auto n = again ([&] { return ::read (fd, to, (size_t) size); }); if (n > 0) return (int) n; if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK) || over) return -1;
        const int left = ms - (int) (now() - start); if (left <= 0) return 0; const int both[] { fd, fileOf (process) }; ready (both, 2, left);
    }
}
void Process::hold (bool on) { if (! process || on == ! held.empty()) return; ::kill (-leader, on ? SIGSTOP : SIGCONT); if (on) held.push_back (process); else held.clear(); }
int Process::members() const { return process ? (int) membersOf (leader).size() : 0; }
std::vector<int> Process::ids() const { return process ? membersOf (leader) : std::vector<int>(); }
void Process::kill()
{
    if (! process || leader == 0) return; held.clear(); ::kill (-leader, SIGKILL); if (result < 0) exitCode (5000);
    for (int i = 0; i < 1000 && ! membersOf (leader).empty(); ++i) { ::kill (-leader, SIGKILL); usleep (5000); } Guard::get().tell ('-', leader); leader = 0; // the number may belong to somebody else from now on
}
juce::uint32 Process::exitCode (int ms)
{
    if (result >= 0) return (juce::uint32) result; if (! process || leader == 0 || ! os::wait (process, ms)) return 1; int s = 0; const auto r = again ([&] { return waitpid (leader, &s, 0); }); result = r == leader ? meaning (s) : 1; return (juce::uint32) result;
}

/* ---------- files ---------- */
namespace
{
#if defined (__APPLE__)
juce::int64 nanos (const timespec& t) { return (juce::int64) t.tv_sec * 1000000000 + t.tv_nsec; } juce::int64 changedAt (const struct stat& s) { return nanos (s.st_ctimespec); } juce::int64 writtenAt (const struct stat& s) { return nanos (s.st_mtimespec); }
#else
juce::int64 nanos (const timespec& t) { return (juce::int64) t.tv_sec * 1000000000 + t.tv_nsec; } juce::int64 changedAt (const struct stat& s) { return nanos (s.st_ctim); } juce::int64 writtenAt (const struct stat& s) { return nanos (s.st_mtim); }
#endif
juce::uint32 problem() { return (juce::uint32) std::max (1, errno); }
/** Makes sure that it is on the disk, and not only on its way there. */
void toDisk (int fd)
{
   #if defined (__APPLE__)
    if (fcntl (fd, F_FULLFSYNC) != 0) fsync (fd);
   #else
    fsync (fd);
   #endif
}
void toDisk (const juce::File& f) { const int e = errno; if (const int fd = ::open (raw (f.getFullPathName()), O_RDONLY | O_CLOEXEC); fd >= 0) { toDisk (fd); shut (fd); } errno = e; }
/** Renames in one step, and fails with EEXIST when the name is taken. */
bool renameToNew (const char* from, const char* to)
{
   #if defined (__APPLE__)
    if (renamex_np (from, to, RENAME_EXCL) == 0) return true; if (errno != ENOTSUP && errno != EINVAL) return false;
   #else
    if (syscall (SYS_renameat2, AT_FDCWD, from, AT_FDCWD, to, 1 /* RENAME_NOREPLACE */) == 0) return true; if (errno != EINVAL && errno != ENOSYS && errno != ENOTSUP) return false;
   #endif
    // A drive that does not know that. A second name for the same file is refused as well when it is taken.
    if (::link (from, to) == 0) { ::unlink (from); return true; } if (errno == EEXIST) return false; struct stat s {};
    if (::lstat (to, &s) == 0) { errno = EEXIST; return false; } return ::rename (from, to) == 0; // memory sticks have neither
}
/** Gives a new file what the one before had besides its content: who may do what with it. */
void takeAfter (const char* from, const char* to) { struct stat s {}; if (::stat (from, &s) == 0) { ::chmod (to, s.st_mode & 07777); [[maybe_unused]] const int r = ::chown (to, (uid_t) -1, s.st_gid); } }
bool sameFile (os::Handle h, const char* name) { struct stat a {}, b {}; return h && fstat (fileOf (h), &a) == 0 && ::stat (name, &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino; }
bool readOnly (const char* name) { struct stat s {}; return ::stat (name, &s) == 0 && (s.st_mode & (S_IWUSR | S_IWGRP | S_IWOTH)) == 0; }
juce::String asideName (const juce::File& f, const juce::String& id) { return f.getFileName() + "." + id + asideEnding; }
} // namespace

const juce::uint32 noSuchFolder = ENOENT;
FileState stateOf (const juce::File& f) { FileState r; struct stat s {}; if (::stat (raw (f.getFullPathName()), &s) != 0) return r; r.size = (juce::int64) s.st_size; r.id = (juce::uint64) s.st_ino; r.written = writtenAt (s); r.changed = changedAt (s); return r; }
juce::int64 freeRoom (const juce::File& folder) { if (testFree >= 0) return testFree; auto d = folder; while (! d.isDirectory() && d.getParentDirectory() != d) d = d.getParentDirectory(); struct statvfs s {}; return ::statvfs (raw (d.getFullPathName()), &s) == 0 ? (juce::int64) s.f_bavail * (juce::int64) s.f_frsize : -1; }
void needRoom (const juce::File& folder, juce::int64 bytes)
{
    const auto free = freeRoom (folder); if (free < 0 || free >= bytes) return; throw std::runtime_error (("There is not enough room on the disk of " + folder.getFullPathName() + ". This needs about " + juce::File::descriptionOfSizeInBytes (bytes) + ", and " + juce::File::descriptionOfSizeInBytes (free) + " are free").toStdString());
}
juce::uint32 readWhole (const juce::File& f, juce::MemoryBlock& to, juce::int64 most)
{
    const int fd = again ([&] { return ::open (raw (f.getFullPathName()), O_RDONLY | O_CLOEXEC); }); if (fd < 0) return problem(); struct stat s {}; juce::uint32 e = fstat (fd, &s) == 0 ? S_ISDIR (s.st_mode) ? (juce::uint32) EISDIR : 0u : problem(); if (e == 0 && (juce::int64) s.st_size > most) e = EFBIG; if (e == 0) to.setSize ((size_t) s.st_size);
    for (juce::int64 at = 0; e == 0 && at < (juce::int64) s.st_size;) { const auto n = again ([&] { return ::read (fd, static_cast<char*> (to.getData()) + at, (size_t) std::min<juce::int64> ((juce::int64) s.st_size - at, 1 << 24)); }); if (n < 0) e = problem(); else if (n == 0) { to.setSize ((size_t) at); break; } else at += n; }
    shut (fd); return e;
}

#if defined (__APPLE__)
Sha256::Sha256() { auto* c = new CC_SHA256_CTX; CC_SHA256_Init (c); hash = c; }
Sha256::~Sha256() { delete static_cast<CC_SHA256_CTX*> (hash); }
void Sha256::add (const void* d, size_t n) { auto* p = static_cast<const char*> (d); while (n > 0) { const auto k = std::min<size_t> (n, 1 << 30); CC_SHA256_Update (static_cast<CC_SHA256_CTX*> (hash), p, (CC_LONG) k); p += k; n -= k; } }
juce::String Sha256::text() { std::array<unsigned char, 32> d {}; CC_SHA256_Final (d.data(), static_cast<CC_SHA256_CTX*> (hash)); return juce::String::toHexString (d.data(), (int) d.size(), 0); }
#else
/** As in FIPS 180-4. */
struct Sha
{
    std::array<juce::uint32, 8> h { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 }; std::array<juce::uint8, 64> rest {}; size_t have = 0; juce::uint64 total = 0;
    static juce::uint32 turn (juce::uint32 x, int n) { return (x >> n) | (x << (32 - n)); }
    void block (const juce::uint8* p)
    {
        static constexpr juce::uint32 k[64] { 0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };
        std::array<juce::uint32, 64> w; for (size_t i = 0; i < 16; ++i) w[i] = juce::ByteOrder::bigEndianInt (p + 4 * i); for (size_t i = 16; i < 64; ++i) w[i] = w[i - 16] + (turn (w[i - 15], 7) ^ turn (w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 7] + (turn (w[i - 2], 17) ^ turn (w[i - 2], 19) ^ (w[i - 2] >> 10));
        auto v = h; for (size_t i = 0; i < 64; ++i) { const auto a = v[7] + (turn (v[4], 6) ^ turn (v[4], 11) ^ turn (v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i], b = (turn (v[0], 2) ^ turn (v[0], 13) ^ turn (v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2])); v = { a + b, v[0], v[1], v[2], v[3] + a, v[4], v[5], v[6] }; } for (size_t i = 0; i < 8; ++i) h[i] += v[i];
    }
    void add (const juce::uint8* p, size_t n)
    {
        total += n; if (have > 0) { const auto k = std::min (n, 64 - have); std::memcpy (rest.data() + have, p, k); have += k; p += k; n -= k; if (have < 64) return; block (rest.data()); have = 0; } for (; n >= 64; p += 64, n -= 64) block (p); std::memcpy (rest.data(), p, n); have = n;
    }
    juce::String text() { const auto bits = juce::ByteOrder::swapIfLittleEndian (total * 8); const juce::uint8 one = 0x80, nil = 0; add (&one, 1); while (have != 56) add (&nil, 1); add (reinterpret_cast<const juce::uint8*> (&bits), 8); std::array<juce::uint32, 8> d; for (size_t i = 0; i < 8; ++i) d[i] = juce::ByteOrder::swapIfLittleEndian (h[i]); return juce::String::toHexString (d.data(), 32, 0); }
};
Sha256::Sha256() { hash = new Sha; } Sha256::~Sha256() { delete static_cast<Sha*> (hash); } void Sha256::add (const void* d, size_t n) { static_cast<Sha*> (hash)->add (static_cast<const juce::uint8*> (d), n); } juce::String Sha256::text() { return static_cast<Sha*> (hash)->text(); }
#endif

// Nobody can be kept from writing into a file here, only asked. Yosegi itself asks. Others are noticed, because the content is compared before a file is replaced.
FileGuard::FileGuard (const juce::File& f, bool) { const int fd = again ([&] { return ::open (raw (f.getFullPathName()), O_RDONLY | O_CLOEXEC); }); if (fd < 0) { error = problem(); return; } flock (fd, LOCK_SH | LOCK_NB); handle = handleOf (fd); }
FileGuard::~FileGuard() { os::close (handle); }
/** Whether nobody has it under a guard, and then the open file, which keeps others from beginning with it. */
static int alone (const juce::File& f) { const int fd = again ([&] { return ::open (raw (f.getFullPathName()), O_RDONLY | O_CLOEXEC); }); if (fd >= 0 && flock (fd, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) { shut (fd); return -1; } return fd; }
bool removeUnused (const juce::File& f) { if (! f.exists()) return true; const int fd = alone (f); if (fd < 0) return false; const bool ok = ::unlink (raw (f.getFullPathName())) == 0; shut (fd); return ok; }
bool unused (const juce::File& folder) { for (auto& f : folder.findChildFiles (juce::File::findFiles, true)) { const int fd = alone (f); if (fd < 0 && f.exists()) return false; shut (fd); } return true; }

struct NamedLock::Inside
{
    int fd = -1; juce::String path;
    /** A folder that only this user can write in. */
    static const juce::String& folder()
    {
        static const juce::String d = [] { auto own = [] (const juce::String& p) { ::mkdir (raw (p), 0700); struct stat s {}; return ::lstat (raw (p), &s) == 0 && S_ISDIR (s.st_mode) && s.st_uid == getuid() && (s.st_mode & 022) == 0; }; const auto run = juce::SystemStats::getEnvironmentVariable ("XDG_RUNTIME_DIR", {}); for (auto& p : { run.isEmpty() ? run : run + "/yosegi", "/tmp/yosegi-" + juce::String ((int) getuid()) }) if (p.isNotEmpty() && own (p)) return p; return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName(); }(); return d;
    }
};
NamedLock::NamedLock (const juce::String& n) : in (std::make_unique<Inside>()) { in->path = Inside::folder() + "/" + juce::File::createLegalFileName (n) + ".lock"; }
NamedLock::~NamedLock() { shut (in->fd); }
bool NamedLock::enter (int ms)
{
    if (in->fd >= 0) return true; const int fd = again ([&] { return ::open (raw (in->path), O_RDWR | O_CREAT | O_CLOEXEC, 0600); }); if (fd < 0) return false;
    for (const auto start = now(); flock (fd, LOCK_EX | LOCK_NB) != 0;) { if (ms >= 0 && now() - start >= (juce::uint32) ms) { shut (fd); return false; } usleep (2000); } in->fd = fd; return true;
}
SaveLock::SaveLock (const juce::File& target, int ms)
{
    // It goes away with the program, so one that was left behind keeps nobody out.
    name = target.getSiblingFile (".~" + target.getFileName() + ".lock"); const auto path = name.getFullPathName().toStdString(); for (const auto start = now();;)
    {
        const int fd = again ([&] { return ::open (path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0666); }); if (fd < 0) { error = problem(); return; }
        // Whoever had it before has removed it when done. Then this is a file without a name, and the next one counts.
        if (flock (fd, LOCK_EX | LOCK_NB) == 0) { if (sameFile (handleOf (fd), path.c_str())) { handle = handleOf (fd); error = 0; return; } shut (fd); continue; } error = problem(); shut (fd); if (error != EWOULDBLOCK && error != EAGAIN) return; if (now() - start >= (juce::uint32) ms) return; usleep (10000);
    }
}
SaveLock::~SaveLock() { if (handle) { ::unlink (raw (name.getFullPathName())); os::close (handle); } }

bool onlyMine (const juce::File& folder, bool alsoOld)
{
    const auto path = folder.getFullPathName(); if (! folder.isDirectory()) { folder.getParentDirectory().createDirectory(); ::mkdir (raw (path), 0700); }
    struct stat s {}; if (::stat (raw (path), &s) != 0 || ! S_ISDIR (s.st_mode) || s.st_uid != getuid()) return false; return (s.st_mode & 077) == 0 || (alsoOld && ::chmod (raw (path), s.st_mode & 0700) == 0);
}
bool moveToNew (const juce::File& from, const juce::File& to) { toDisk (from); if (! renameToNew (raw (from.getFullPathName()), raw (to.getFullPathName()))) return false; toDisk (to.getParentDirectory()); return true; }
juce::uint32 lastFileError() { return (juce::uint32) errno; }
void saveStep (int k) { if (testStopAt == k) ::_exit (42); if (testAtStep) testAtStep (k); }
juce::uint32 replaceHeld (const juce::File& part, const juce::File& target, const FileGuard& held, bool surely, juce::File& aside)
{
    const auto a = part.getFullPathName().toStdString(), b = target.getFullPathName().toStdString(); if (readOnly (b.c_str())) return EACCES; takeAfter (b.c_str(), a.c_str()); toDisk (part);
    if (! surely && ! testOldDrive) { if (! sameFile (held.handle, b.c_str())) return replacedMeanwhile; if (::rename (a.c_str(), b.c_str()) != 0) return problem(); toDisk (target.getParentDirectory()); return 0; }
    // What lies aside is looked at once more, because another file may have been put here right before that. Then it goes back.
    if (! sameFile (held.handle, b.c_str())) return replacedMeanwhile; const auto away = target.getSiblingFile (asideName (target, juce::Uuid().toString().substring (0, 8))); const auto c = away.getFullPathName().toStdString(); if (! renameToNew (b.c_str(), c.c_str())) return problem();
    if (! sameFile (held.handle, c.c_str())) { if (! renameToNew (c.c_str(), b.c_str())) aside = away; return replacedMeanwhile; } saveStep (5);
    // Right now the file has no name. The new version is on the disk already, so nothing is waited for before one of the two has it again: a disk may need long for that.
    auto name = [&] (const std::string& from) { if (! renameToNew (from.c_str(), b.c_str())) return false; toDisk (target.getParentDirectory()); return true; }; if (name (a)) { aside = away; return 0; } const auto why = problem(); if (name (c)) return why; aside = away; return target.exists() ? nameIsTaken : why;
}
std::vector<juce::File> leftBeside (const juce::File& target, const juce::String& ending)
{
    std::vector<juce::File> r; const auto start = target.getFileName() + "."; for (auto& f : target.getParentDirectory().findChildFiles (juce::File::findFiles, false)) if (const auto n = f.getFileName(); n.length() == start.length() + 8 + ending.length() && n.startsWith (start) && n.endsWith (ending) && n.substring (start.length(), start.length() + 8).containsOnly ("0123456789abcdefABCDEF")) r.push_back (f); return r;
}
juce::uint32 moveOver (const juce::File& from, const juce::File& to, int tries)
{
    const auto a = from.getFullPathName().toStdString(), b = to.getFullPathName().toStdString(); if (to.existsAsFile()) { if (readOnly (b.c_str())) return EACCES; takeAfter (b.c_str(), a.c_str()); } toDisk (from);
    return patiently (tries, [&] (juce::uint32& e) { if (::rename (a.c_str(), b.c_str()) == 0) { toDisk (to.getParentDirectory()); return true; } e = problem(); return false; });
}
juce::File moveToFree (const juce::File& from, const juce::File& folder, const juce::String& name, const juce::String& ext)
{
    // Looking first and writing then would leave a moment in which somebody else can take the name.
    for (int i = 1; i < 10000; ++i) { const auto to = folder.getChildFile (name + (i > 1 ? " (" + juce::String (i) + ")" : juce::String()) + ext); if (moveToNew (from, to)) return to; if (errno != EEXIST) break; } return {};
}
juce::String fileProblem (juce::uint32 e)
{
    switch (e)
    {
        case nameIsTaken: case EEXIST: return "Something else has this name already"; case replacedMeanwhile: return "Another program has replaced the file"; case ENOSPC: case EDQUOT: return "The disk is full"; case EBUSY: case ETXTBSY: case EWOULDBLOCK: return "Another program is using the file";
        case EACCES: case EPERM: return onMac ? "macOS does not allow Yosegi to write there, or the file is read-only. System Settings, Privacy & Security, Files and Folders shows what is allowed" : "Writing there is not allowed, or the file is read-only";
        case EROFS: return "The disk is write-protected"; case ENOENT: case ENOTDIR: case ENODEV: case ENXIO: return "The folder is not there"; case ENAMETOOLONG: return "The name is too long"; case EFBIG: return "The file is too large"; case EINVAL: case EILSEQ: return "This name is not allowed there"; case EIO: return "The disk reports an error";
        case ENETDOWN: case ENETUNREACH: case EHOSTDOWN: case EHOSTUNREACH: case ETIMEDOUT: case ESTALE: case ENOTCONN: return "The network drive does not answer"; default: break;
    }
    return e > 1 ? juce::String (systemName) + " reports: " + juce::String::fromUTF8 (std::strerror ((int) e)) : juce::String ("The file could not be written");
}
} // namespace yosegi
#endif
