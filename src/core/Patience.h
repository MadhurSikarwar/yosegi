#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <atomic>

namespace yosegi
{
/** How long a block of the sound card lasts, in seconds. */
inline std::atomic<double> deviceBlock { 0.01 };

/** How long the thread that plays may still wait for one plugin in another process: half a block of the sound card, and no longer than leaves the others what they usually need. Without the second, several that hang at once would each take their share of the same block. */
struct Patience
{
    double since = -1e9 /* when the sound card asked for this block */, spent = 0 /* on those that have answered in it */, usual = 0;
    static double now() { return juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks()); } static Patience& mine() { static thread_local Patience p; return p; }
    /** The sound card asks for its next block. On its thread, before anything else. */
    static void begin() { auto& p = mine(); p.usual += 0.1 * (p.spent - p.usual); p.since = now(); p.spent = 0; }
    double left (double t, double block) const { const double half = block * 0.5; return t - since > block * 4 ? half /* nobody says when a block begins */ : std::min (half, block * 0.85 /* the engine has work of its own */ - (t - since) - std::max (0.0, std::min (usual, half) - spent)); }
};
} // namespace yosegi
