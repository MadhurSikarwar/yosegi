#pragma once
#include <chrono>
#if defined (_WIN32)
 #include <process.h>
#else
 #include <unistd.h>
#endif
#include <string>
#include <utility>

namespace yosegi::test
{
/** True in a build that watches every access to memory or every calculation. It is many times slower, so limits on time and memory mean nothing there. */
#if defined (__SANITIZE_ADDRESS__)
constexpr bool watchedBuild = true;
#elif defined (__clang__)
constexpr bool watchedBuild = __has_feature (undefined_behavior_sanitizer) || __has_feature (address_sanitizer);
#else
constexpr bool watchedBuild = false;
#endif

/** Set when the check that comes next has missed a limit in a watched build. */
inline thread_local bool limitMissed = false;
/** Goes around the part of a check that is a limit of time or memory: how long something took, whether sound was ready when the card wanted it, or how much is taken. In a watched build such a limit says nothing about Yosegi: everything is many times slower there, and memory that was given back is kept, to find out who still uses it. So it does not fail there, but it is counted and named. In every other build it is a limit like any other.
    What something does must never stand in here, only how fast it is and how much it needs. */
inline bool limit (bool kept)
{
    if (kept || ! watchedBuild) return kept;
    limitMissed = true; return true;
}

/** A part of a name that no other program has at the same time. The clock alone is not enough: two test programs that were started together have read the same time, worked in the same folder, and the first one to end took it away from the other. */
inline std::string ownName()
{
   #if defined (_WIN32)
    const auto id = _getpid();
   #else
    const auto id = getpid();
   #endif
    return std::to_string (id) + "-" + std::to_string (std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now().time_since_epoch()).count());
}
} // namespace yosegi::test
