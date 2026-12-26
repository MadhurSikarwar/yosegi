#pragma once
#include "Fx.h"

namespace yosegi
{
/** One block of sound on its way to a plugin in a process of its own and back, in memory that both processes have. docs/PLUGINS.md has the whole picture.
    The counters say whose turn it is. While they are the same, all of it belongs to Yosegi. Raising `asked` hands it over, and it is Yosegi's again once `done` has followed.
    A faulty plugin can write anywhere in its own process, and so in here, at any time. Yosegi therefore reads nothing from here but `done`, which has to be exactly the number that was asked for, and the sound, which is looked at after it has been copied. */
struct Crossing
{
    static constexpr juce::uint32 version = 1; /* goes up with every change to this, or to the messages in Remote.cpp */ static constexpr int maxChanges = 256;
    struct Change { juce::int32 index; float value; };
    juce::uint32 madeBy = version, size = (juce::uint32) sizeof (Crossing);
    char spaceA[56] {}; std::atomic<juce::uint32> asked { 0 }; char spaceB[60] {}; std::atomic<juce::uint32> done { 0 }; char spaceC[60] {}; // the counters are not in one cache line with anything else
    juce::int32 frames = 0, changes = 0, forget = 0; float in[2][kBlock] {}, out[2][kBlock] {}; std::array<Change, maxChanges> change {}; MidiBlock notes;
};
static_assert (std::atomic<juce::uint32>::is_always_lock_free); // a lock would lie in one of the two processes

/** Yosegi's end, for the thread that plays. Once it has been made, nothing here allocates, locks or waits. */
class Asking
{
public:
    Asking (Crossing& x, int params) : c (x), wanted ((size_t) params), waits ((size_t) params) { order.reserve ((size_t) params); }
    /** What the plugin is to get with the next block. While that has to wait, a later value takes the place of an earlier one. */
    void automate (int i, float v) { if (! juce::isPositiveAndBelow (i, (int) wanted.size())) return; wanted[(size_t) i] = v; if (! std::exchange (waits[(size_t) i], (char) 1)) order.push_back (i); }
    void midi (const MidiBlock& b) { for (int i = 0; i < b.count; ++i) { const auto& e = b.events[(size_t) i]; notes.add (e.offset, e.status, e.a, e.b); } }
    void reset() { forget = true; notes.count = 0; }
    /** True once the last block has been answered. */
    bool answered() const { return c.done.load (std::memory_order_acquire) == turn; }
    /** Hands a block over. Only when the one before has been answered. */
    void ask (const float* L, const float* R, int n)
    {
        std::copy_n (L, n, c.in[0]); std::copy_n (R, n, c.in[1]); c.frames = n; c.forget = std::exchange (forget, false); std::copy_n (notes.events.begin(), notes.count, c.notes.events.begin()); c.notes.count = std::exchange (notes.count, 0);
        const auto m = std::min<size_t> (order.size(), Crossing::maxChanges); for (size_t k = 0; k < m; ++k) { const auto i = order[k]; c.change[k] = { i, wanted[(size_t) i] }; waits[(size_t) i] = 0; } order.erase (order.begin(), order.begin() + (std::ptrdiff_t) m); c.changes = (int) m; // what is left goes with the next one
        c.asked.store (++turn, std::memory_order_release);
    }
    /** Time goes on without a block having been handed over. Notes that wait are then due at the start of the next one. */
    void skip() { for (int i = 0; i < notes.count; ++i) notes.events[(size_t) i].offset = 0; }
    /** The sound of the plugin. Only once it has answered. What is no number becomes silence, as in Yosegi's own process. */
    void take (float* L, float* R, int n) const { std::copy_n (c.out[0], n, L); std::copy_n (c.out[1], n, R); for (int i = 0; i < n; ++i) { if (! std::isfinite (L[i])) L[i] = 0; if (! std::isfinite (R[i])) R[i] = 0; } }

private:
    Crossing& c; juce::uint32 turn = 0; std::vector<float> wanted; std::vector<char> waits; std::vector<int> order; MidiBlock notes; bool forget = false;
};

/** The other end: does with the plugin what was asked, if anything was. After `impossible` the two do not understand each other, or the plugin has failed, and there is nothing to go on with. */
enum class Answer { nothing, given, impossible };
inline Answer answer (Crossing& c, juce::uint32& last, Processor& plugin)
{
    const auto turn = c.asked.load (std::memory_order_acquire); if (turn == last) return Answer::nothing; const int n = c.frames, m = c.changes, k = c.notes.count; if (n < 1 || n > kBlock || m < 0 || m > Crossing::maxChanges || k < 0 || k > (int) c.notes.events.size()) return Answer::impossible;
    float L[kBlock], R[kBlock]; std::copy_n (c.in[0], n, L); std::copy_n (c.in[1], n, R); if (c.forget) plugin.reset(); for (int i = 0; i < m; ++i) plugin.automate (c.change[(size_t) i].index, c.change[(size_t) i].value); if (k > 0) plugin.midi (c.notes);
    plugin.process (L, R, n, L, R); if (std::isnan (L[0])) return Answer::impossible; std::copy_n (L, n, c.out[0]); std::copy_n (R, n, c.out[1]); last = turn; c.done.store (turn, std::memory_order_release); return Answer::given;
}

/** Goes from the sound of a plugin to the dry one, and back, without a click. As long as the plugin answers, its sound passes as it is. */
class Seam
{
public:
    Seam (double sr, int delayOfPlugin) : rise (1 / (0.008 * sr)), fall (pole (0.002, sr)), delay (delayOfPlugin) {}
    void reset() { mix = 1; old = 0; gap = off = {}; }
    /** `dry` has the delay of the plugin. Without `wet` there was no answer. */
    void join (const float* const* dry, const float* const* wet, float* const* out, int n)
    {
        // The step between what was heard last and the dry sound fades out by itself, so nothing jumps, whenever the plugin fails.
        if (wet == nullptr) { if (mix > 0) { mix = 0; gap = off; } old = delay; } // when it is back, what it still holds from before comes out of it first
        if (mix == 1 && gap[0] == 0 && gap[1] == 0) for (size_t c = 0; c < 2; ++c) std::copy_n (wet[c], n, out[c]);
        else for (int i = 0; i < n; ++i) { if (wet) { if (old > 0) --old; else mix = std::min (1.0, mix + rise); } for (size_t c = 0; c < 2; ++c) { gap[c] *= fall; const double d = dry[c][i]; out[c][i] = (float) (d + (wet ? (wet[c][i] - d) * mix : 0) + gap[c]); } }
        for (size_t c = 0; c < 2; ++c) { if (std::abs (gap[c]) < 1e-6) gap[c] = 0; off[c] = (double) out[c][n - 1] - dry[c][n - 1]; }
    }

private:
    const double rise, fall; const int delay; int old = 0; double mix = 1; std::array<double, 2> gap {}, off {};
};
} // namespace yosegi
