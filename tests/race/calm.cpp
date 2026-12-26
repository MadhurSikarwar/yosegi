// The functions of the system that a sound card must not be kept waiting by, each with a note that it was called. Programs that are linked like this take these instead of those of the library, and hand everything on to them.
#include "calm.h"
#if YOSEGI_CALM
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <initializer_list>
#include <pthread.h>
#include <semaphore.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

namespace
{
thread_local int inside = 0; std::atomic<long> counts[2][calm::kinds] {}; std::atomic<int> shown { 0 }; thread_local bool trying = false;
/** Counts, and for the first few of ours says where they come from. Whether something is ours shows on the way to it: a function of Yosegi is among those that called it, or only JUCE. */
void note (calm::Kind k, const char* what)
{
    if (inside <= 0) return; const int was = inside; inside = -1000;
    void* at[40]; const int n = backtrace (at, 40); bool ours = false; for (int i = 0; i < n && ! ours; ++i) { Dl_info d {}; ours = dladdr (at[i], &d) && d.dli_sname != nullptr && strstr (d.dli_sname, "6yosegi") != nullptr; }
    ++counts[ours][k]; if (ours && ! trying && shown++ < 6) { fprintf (stderr, "Yosegi on the thread of the sound card: %s\n", what); backtrace_symbols_fd (at, n, 2); }
    inside = was;
}
template <typename F> F next (const char* name) { return reinterpret_cast<F> (dlsym (RTLD_NEXT, name)); }
}

/** One of each kind of thing that is watched for. */
__attribute__ ((noinline)) void asksForAll()
{
    volatile auto* p = static_cast<volatile char*> (malloc (64)); p[0] = 1; free (const_cast<char*> (p)); static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; pthread_mutex_lock (&m); pthread_mutex_unlock (&m);
    timespec t { 0, 1000 }; nanosleep (&t, nullptr); const int f = open ("/dev/null", O_RDONLY); close (f); pthread_t other; pthread_create (&other, nullptr, [] (void*) -> void* { return nullptr; }, nullptr); pthread_join (other, nullptr);
}
namespace yosegi { __attribute__ ((noinline)) void asksForAll() { ::asksForAll(); asm volatile (""); /* so that it stays among the callers */ } }

namespace calm
{
Inside::Inside() { ++inside; } Inside::~Inside() { --inside; }
long count (Kind k, bool ours) { return counts[ours][k]; } const char* name (Kind k) { static const char* n[] { "memory", "locks", "waiting", "files", "threads" }; return n[k]; }
bool works()
{
    // The same calls once from a function of Yosegi and once from one that is not, because both have to be told apart.
    long before[2][kinds]; for (int o : { 0, 1 }) for (int k = 0; k < kinds; ++k) before[o][k] = counts[o][k];
    trying = true; { const Inside in; ::asksForAll(); } bool all = true; for (int k = 0; k < kinds; ++k) all = all && counts[0][k] > before[0][k] && counts[1][k] == before[1][k];
    { const Inside in; yosegi::asksForAll(); } trying = false; for (int k = 0; k < kinds; ++k) all = all && counts[1][k] > before[1][k];
    for (int o : { 0, 1 }) for (int k = 0; k < kinds; ++k) counts[o][k] = before[o][k];
    return all;
}
}

extern "C"
{
// Memory comes before everything else, so these know the library's own names and need no look at them.
void* __libc_malloc (size_t); void __libc_free (void*); void* __libc_calloc (size_t, size_t); void* __libc_realloc (void*, size_t); void* __libc_memalign (size_t, size_t);
void* malloc (size_t n) { note (calm::memory, "malloc"); return __libc_malloc (n); }
void free (void* p) { if (p) note (calm::memory, "free"); __libc_free (p); }
void* calloc (size_t a, size_t b) { note (calm::memory, "calloc"); return __libc_calloc (a, b); }
void* realloc (void* p, size_t n) { note (calm::memory, "realloc"); return __libc_realloc (p, n); }
void* aligned_alloc (size_t a, size_t n) { note (calm::memory, "aligned_alloc"); return __libc_memalign (a, n); }
int posix_memalign (void** p, size_t a, size_t n) { note (calm::memory, "posix_memalign"); *p = __libc_memalign (a, n); return *p ? 0 : 12; }

int pthread_mutex_lock (pthread_mutex_t* m) { static const auto f = next<int (*) (pthread_mutex_t*)> ("pthread_mutex_lock"); note (calm::lock, "pthread_mutex_lock"); return f (m); }
int pthread_cond_wait (pthread_cond_t* c, pthread_mutex_t* m) { static const auto f = next<int (*) (pthread_cond_t*, pthread_mutex_t*)> ("pthread_cond_wait"); note (calm::waiting, "pthread_cond_wait"); return f (c, m); }
int pthread_cond_timedwait (pthread_cond_t* c, pthread_mutex_t* m, const timespec* t) { static const auto f = next<int (*) (pthread_cond_t*, pthread_mutex_t*, const timespec*)> ("pthread_cond_timedwait"); note (calm::waiting, "pthread_cond_timedwait"); return f (c, m, t); }
int sem_wait (sem_t* s) { static const auto f = next<int (*) (sem_t*)> ("sem_wait"); note (calm::waiting, "sem_wait"); return f (s); }
int nanosleep (const timespec* a, timespec* b) { static const auto f = next<int (*) (const timespec*, timespec*)> ("nanosleep"); note (calm::waiting, "nanosleep"); return f (a, b); }
int clock_nanosleep (clockid_t c, int g, const timespec* a, timespec* b) { static const auto f = next<int (*) (clockid_t, int, const timespec*, timespec*)> ("clock_nanosleep"); note (calm::waiting, "clock_nanosleep"); return f (c, g, a, b); }
int usleep (useconds_t n) { static const auto f = next<int (*) (useconds_t)> ("usleep"); note (calm::waiting, "usleep"); return f (n); }
int pthread_create (pthread_t* t, const pthread_attr_t* a, void* (*run) (void*), void* with) { static const auto f = next<int (*) (pthread_t*, const pthread_attr_t*, void* (*) (void*), void*)> ("pthread_create"); note (calm::thread, "pthread_create"); return f (t, a, run, with); }
int pthread_join (pthread_t t, void** r) { static const auto f = next<int (*) (pthread_t, void**)> ("pthread_join"); note (calm::thread, "pthread_join"); return f (t, r); }

int open (const char* n, int how, ...) { static const auto f = next<int (*) (const char*, int, ...)> ("open"); va_list v; va_start (v, how); const int mode = (how & O_CREAT) ? va_arg (v, int) : 0; va_end (v); note (calm::file, "open"); return f (n, how, mode); }
int open64 (const char* n, int how, ...) { static const auto f = next<int (*) (const char*, int, ...)> ("open64"); va_list v; va_start (v, how); const int mode = (how & O_CREAT) ? va_arg (v, int) : 0; va_end (v); note (calm::file, "open64"); return f (n, how, mode); }
int close (int h) { static const auto f = next<int (*) (int)> ("close"); note (calm::file, "close"); return f (h); }
ssize_t read (int h, void* p, size_t n) { static const auto f = next<ssize_t (*) (int, void*, size_t)> ("read"); note (calm::file, "read"); return f (h, p, n); }
ssize_t write (int h, const void* p, size_t n) { static const auto f = next<ssize_t (*) (int, const void*, size_t)> ("write"); note (calm::file, "write"); return f (h, p, n); }
int fsync (int h) { static const auto f = next<int (*) (int)> ("fsync"); note (calm::file, "fsync"); return f (h); }
void* mmap (void* a, size_t n, int p, int g, int h, off_t o) { static const auto f = next<void* (*) (void*, size_t, int, int, int, off_t)> ("mmap"); note (calm::file, "mmap"); return f (a, n, p, g, h, o); }
int munmap (void* a, size_t n) { static const auto f = next<int (*) (void*, size_t)> ("munmap"); note (calm::file, "munmap"); return f (a, n); }
}
#endif
