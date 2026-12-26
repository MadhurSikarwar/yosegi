#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <atomic>

namespace yosegi
{
/** How long a block of the sound card lasts, in seconds. */
inline std::atomic<double> deviceBlock { 0.01 };

/** How long the thread that plays may still wait for plugins in other processes. All waiting in one block of the sound card ends at one moment, which is settled when the block begins. One plugin gets half of a block at most, and never what the others usually need. Without the second, several that hang at once would each take their share of the same block.
    Each thread has its own. Nothing here waits, locks or takes memory. */
class Patience
{
public:
    static double now() { return juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks()); }
    static Patience& mine() { static thread_local Patience p; return p; }

    /** The sound card asks for a block that lasts so many seconds. On its thread, before anything else. */
    void begin (double seconds) { begin (seconds, now()); }
    void begin (double seconds, double at)
    {
        usual += 0.1 * (spent - usual); spent = lost = 0; length = seconds;
        end = at + seconds * share; within = true;
    }
    /** The block is done. What is asked for until the next one, by tests for example, has no moment at which it has to be ready. */
    void finish() { within = false; }

    /** Until when a plugin may be waited for that is asked at `t`. That lies before `t` when there is no time left. Then nobody waits, not even for a moment. */
    double until (double t) const
    {
        if (! within) return t + deviceBlock * 0.5;
        const double reserve = std::max (0.0, std::min (usual, length * 0.5) - spent);
        return std::min (t + length * 0.5, end - reserve);
    }
    /** Somebody was waited for that long. */
    void waited (double seconds, bool answered) { (answered ? spent : lost) += seconds; }

    /** In this block: seconds spent on those that answered, and lost on those that did not. */
    double onAnswers() const { return spent; } double onSilence() const { return lost; }

private:
    static constexpr double share = 0.85; // the engine has work of its own
    double end = 0, length = 0, spent = 0, lost = 0, usual = 0; /* spent on answers in the blocks before, on average */ bool within = false;
};

/** One block of the sound card, from the moment it is asked for until it is done. */
struct PatienceBlock
{
    explicit PatienceBlock (double seconds) { Patience::mine().begin (seconds); }
    ~PatienceBlock() { Patience::mine().finish(); }
    PatienceBlock (const PatienceBlock&) = delete; PatienceBlock& operator= (const PatienceBlock&) = delete;
};
} // namespace yosegi
