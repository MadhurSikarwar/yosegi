#pragma once
/** Watches what the thread of the sound card asks of the system while it is in our callback: memory, locks, files, sleep, other threads. Only in the build "calm" (build.sh), because the sanitizers bring functions of the same names. In all others this does nothing. */
namespace calm
{
enum Kind { memory, lock, waiting, file, thread, kinds };
#if YOSEGI_CALM
/** From here to the end of its life everything that the current thread asks for is counted. */
struct Inside { Inside(); ~Inside(); };
/** Those that Yosegi asked for, or those of JUCE around it. */
long count (Kind, bool ours = true); const char* name (Kind);
/** True when the watch works at all: it asks for one of each kind and looks whether that was seen. */
bool works();
#else
struct Inside { Inside() {} ~Inside() {} };
inline long count (Kind, bool = true) { return 0; } inline const char* name (Kind) { return ""; } inline bool works() { return true; }
#endif
} // namespace calm
