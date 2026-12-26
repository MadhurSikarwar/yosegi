#pragma once
#include "Fx.h"

namespace yosegi
{
/** The memory that Yosegi and the process of one plugin share. docs/PLUGINS.md has the whole picture.
    Blocks go through a ring of places. Yosegi fills the next one and raises `asked`; the plugin's process works through them in order and raises `done` after each. What lies between the two counters belongs to that process, and the rest to Yosegi.
    A faulty plugin can write anywhere in its own process, and so in here, at any time. So Yosegi never uses a number from here to find its way: it counts for itself, and what it reads is only `done`, which has to lie between what was answered and what was asked, the sound, which is looked at after it has been copied, and a few numbers with limits. */
struct Crossing
{
    static constexpr juce::uint32 version = 3; /* goes up with every change to this, or to the messages in Wire.h */ static constexpr juce::uint32 places = 16; static constexpr int maxChanges = 256, maxValues = 4096;
    struct Change { juce::int32 index; float value; };
    struct Place { juce::int32 frames = 0, changes = 0, forget = 0; float in[2][kBlock] {}, out[2][kBlock] {}; std::array<Change, maxChanges> change {}; MidiBlock notes; SongTime song; /* the moment that this very block belongs to, whenever it is worked on */ };
    // What both sides have to agree about. It is written before the other process starts, and not again.
    juce::uint32 madeBy = version, size = (juce::uint32) sizeof (Crossing); double rate = 0; juce::int32 most = kBlock;
    char spaceA[40] {}; std::atomic<juce::uint32> asked { 0 }; char spaceB[60] {}; std::atomic<juce::uint32> done { 0 }; char spaceC[60] {}; // the counters share no cache line with anything else
    // What the other process says about its plugin whenever it likes: its delay in samples, a pulse of its message thread, how often somebody has moved a control or changed a setting, whether its window is open, how many blocks had values that are no sound, and where the controls are.
    std::atomic<juce::int32> delay { 0 }; std::atomic<juce::uint32> beat { 0 }, touched { 0 }, window { 0 }, odd { 0 }; std::array<std::atomic<float>, maxValues> value {};
    std::array<Place, places> place {};
};
static_assert (std::atomic<juce::uint32>::is_always_lock_free && std::atomic<float>::is_always_lock_free); // a lock would lie in one of the two processes

/** More than any plugin has. */
inline int longestDelay (double sr) { return (int) (sr * 20); }
/** Sound that can be. What is no number, or more than a million times too loud, would stay in the filters after it. */
inline float audible (float v) { return std::abs (v) < 1e6f ? v : 0.f; }

/** Yosegi's end of the ring, for the thread that plays. Once it has been made, nothing here allocates, locks or waits. */
class Asking
{
public:
    Asking (Crossing& x, int params) : c (x), wanted ((size_t) params), waits ((size_t) params) { order.reserve ((size_t) params); }
    /** What the plugin is to get with the next block. While that has to wait, a later value takes the place of an earlier one. */
    void automate (int i, float v) { if (! juce::isPositiveAndBelow (i, (int) wanted.size())) return; wanted[(size_t) i] = v; if (! std::exchange (waits[(size_t) i], (char) 1)) order.push_back (i); }
    void midi (const MidiBlock& b) { for (int i = 0; i < b.count; ++i) { const auto& e = b.events[(size_t) i]; notes.add (e.offset, e.status, e.a, e.b); } }
    void reset() { forget = true; notes.count = 0; }
    /** Which moment of the song the next block belongs to. */
    void song (const SongTime& t) { moment = t; }
    /** Blocks that were handed over and have not been taken back. */
    int out() const { return (int) (turn - got); }
    /** Blocks that have been answered and can be taken. A counter that cannot be counts as no answer. */
    int ready() const { const auto n = c.done.load (std::memory_order_acquire) - got; return n <= turn - got ? (int) n : 0; }
    /** Hands a block over and returns its place. Only while fewer than all places are out. */
    size_t ask (const float* L, const float* R, int n)
    {
        const auto at = (size_t) ((turn + 1) % Crossing::places); auto& p = c.place[at]; std::copy_n (L, n, p.in[0]); std::copy_n (R, n, p.in[1]); p.frames = n; p.forget = std::exchange (forget, false); std::copy_n (notes.events.begin(), notes.count, p.notes.events.begin()); p.notes.count = std::exchange (notes.count, 0); p.song = moment;
        const auto m = std::min<size_t> (order.size(), Crossing::maxChanges); for (size_t k = 0; k < m; ++k) { const auto i = order[k]; p.change[k] = { i, wanted[(size_t) i] }; waits[(size_t) i] = 0; } order.erase (order.begin(), order.begin() + (std::ptrdiff_t) m); p.changes = (int) m; // what is left goes with the next one
        c.asked.store (++turn, std::memory_order_release); return at;
    }
    /** Time goes on without a block having been handed over. Notes that wait are then due at the start of the next one. */
    void skip() { for (int i = 0; i < notes.count; ++i) notes.events[(size_t) i].offset = 0; }
    /** The place of the oldest block that is out. */
    size_t oldest() const { return (size_t) ((got + 1) % Crossing::places); }
    /** Its sound, which has as many samples as were handed over. Only while one is ready. */
    void take (float* L, float* R, int n) { const auto& p = c.place[oldest()]; std::copy_n (p.out[0], n, L); std::copy_n (p.out[1], n, R); for (int i = 0; i < n; ++i) { L[i] = audible (L[i]); R[i] = audible (R[i]); } ++got; }
    /** The delay that the plugin says it has, or the one from before when that cannot be. */
    int delay (int before, int most) const { const int d = c.delay.load (std::memory_order_relaxed); return d >= 0 && d <= most ? d : before; }

private:
    Crossing& c; juce::uint32 turn = 0, got = 0; std::vector<float> wanted; std::vector<char> waits; std::vector<int> order; MidiBlock notes; SongTime moment; bool forget = false;
};

/** The other end: does with the plugin what was asked next, if anything was. After `impossible` the two do not understand each other, or the plugin has failed, and there is nothing to go on with. */
enum class Answer { nothing, given, impossible };
inline Answer answer (Crossing& c, juce::uint32& last, Processor& plugin)
{
    const auto turn = c.asked.load (std::memory_order_acquire); if (turn == last) return Answer::nothing; if (turn - last > Crossing::places) return Answer::impossible; auto& p = c.place[(size_t) ((last + 1) % Crossing::places)]; const int n = p.frames, m = p.changes, k = p.notes.count; if (n < 1 || n > kBlock || m < 0 || m > Crossing::maxChanges || k < 0 || k > (int) p.notes.events.size()) return Answer::impossible;
    float L[kBlock], R[kBlock]; std::copy_n (p.in[0], n, L); std::copy_n (p.in[1], n, R); if (p.forget) plugin.reset(); for (int i = 0; i < m; ++i) plugin.automate (p.change[(size_t) i].index, p.change[(size_t) i].value); if (k > 0) plugin.midi (p.notes); plugin.song (p.song);
    plugin.process (L, R, n, L, R); if (std::isnan (L[0])) return Answer::impossible; std::copy_n (L, n, p.out[0]); std::copy_n (R, n, p.out[1]); c.delay.store (plugin.latency(), std::memory_order_relaxed); c.done.store (++last, std::memory_order_release); return Answer::given;
}

/** The latest stretch of a sound, by its place in time. */
class Stretch
{
public:
    /** Holds at least this many samples and thirty blocks more. */
    explicit Stretch (int samples) : mask ((size_t) juce::nextPowerOfTwo (samples + 30 * kBlock) - 1), l (mask + 1), r (mask + 1) {}
    /** Starts anew at a moment, after silence. */
    void begin (int64 now) { std::fill (l.begin(), l.end(), 0.f); std::fill (r.begin(), r.end(), 0.f); to = now; from = now - (int64) mask - 1; }
    /** What comes next does not follow what is there. */
    void cut (int64 next) { from = to = next; }
    int64 end() const { return to; }
    void put (const float* L, const float* R, int n) { for (int i = 0; i < n; ++i) { const auto k = (size_t) (to + i) & mask; l[k] = L[i]; r[k] = R[i]; } to += n; from = std::max (from, to - (int64) mask - 1); }
    /** False for a moment that was cut away or is too long ago. It will not come any more. */
    bool canHave (int64 at) const { return at >= from; }
    bool has (int64 at, int n) const { return at >= from && at + n <= to; }
    void get (int64 at, float* L, float* R, int n) const { for (int i = 0; i < n; ++i) { const auto k = (size_t) (at + i) & mask; const bool there = at + i >= from && at + i < to; L[i] = there ? l[k] : 0.f; R[i] = there ? r[k] : 0.f; } }
    /** Goes on where another one is, with as much of it as fits. */
    void follow (const Stretch& o) { to = o.to; from = std::max (o.from, o.to - (int64) std::min (mask, o.mask) - 1); for (auto t = from; t < to; ++t) { l[(size_t) t & mask] = o.l[(size_t) t & o.mask]; r[(size_t) t & mask] = o.r[(size_t) t & o.mask]; } }

private:
    size_t mask; std::vector<float> l, r; int64 from = 0, to = 0;
};

/** Goes from the sound of a plugin to the dry one, and back, without a click. As long as the plugin answers, its sound passes as it is. */
class Seam
{
public:
    explicit Seam (double sr) : rise (1 / (0.008 * sr)), fall (pole (0.002, sr)) {}
    void reset() { mix = 1; old = 0; jumps = false; gap = {}; last = {}; }
    /** The sound of the plugin jumps here. For `samples` more, what comes out of it is still from before. */
    void cut (int samples) { if (mix > 0) { mix = 0; jumps = true; } old = std::max (old, samples); }
    /** The dry sound jumps as well. */
    void cutBoth() { mix = 0; jumps = true; }
    /** `dry` has the same delay as the plugin. Without `wet` there was no answer. */
    void join (const float* const* dry, const float* const* wet, float* const* out, int n)
    {
        // The step from what was heard last to the dry sound fades out by itself, so there is no click, whenever the plugin fails.
        if (wet == nullptr) cut (0); if (std::exchange (jumps, false)) for (size_t c = 0; c < 2; ++c) gap[c] = (double) last[c] - dry[c][0];
        if (wet != nullptr && mix == 1 && gap[0] == 0 && gap[1] == 0) for (size_t c = 0; c < 2; ++c) std::copy_n (wet[c], n, out[c]);
        else for (int i = 0; i < n; ++i) { if (wet) { if (old > 0) --old; else mix = std::min (1.0, mix + rise); } for (size_t c = 0; c < 2; ++c) { gap[c] *= fall; const double d = dry[c][i]; out[c][i] = (float) (d + (wet ? (wet[c][i] - d) * mix : 0) + gap[c]); } }
        for (size_t c = 0; c < 2; ++c) { if (std::abs (gap[c]) < 1e-6) gap[c] = 0; last[c] = out[c][n - 1]; }
    }

private:
    const double rise, fall; int old = 0; bool jumps = false; double mix = 1; std::array<double, 2> gap {}; std::array<float, 2> last {};
};

/** What the thread that plays does for a plugin in another process, block after block: hands the sound over, puts the answers where they belong in time, and plays the dry sound where one is missing. The delay that the engine was told of is kept all the while, whatever the plugin does. How to call the other process and how to wait for it is left to whoever uses this. */
class Ferry
{
public:
    /** Sound under way, for one delay in all. Made on another thread, because it takes memory. */
    struct Lines { explicit Lines (int t) : total (t), dry (t), wet (t) {} const int total; Stretch dry, wet; };
    /** Exact is for work that nobody listens to: a delay that changes moves the sound at once, without going through the dry one. */
    Ferry (double rate, int longest, bool isExact) : exact (isExact), most (longest), seam (rate) {}
    /** Takes other lines, which go on where the old ones are. */
    void use (Lines* l) { if (lines && l) { l->dry.follow (lines->dry); l->wet.follow (lines->wet); if (! exact) seam.cutBoth(); } else if (l) { l->dry.begin (time); l->wet.begin (time); } lines = l; }
    /** A process has taken over, the first one or another. Whatever the one before still had is lost. */
    void begin (int delayNow) { delay = delayNow; if (time > 0) lines->wet.cut (time); }
    void reset (Asking* a) { if (a) a->reset(); lines->dry.begin (time); lines->wet.begin (time); seam.reset(); }
    /** How many samples of the plugin are held back so that its delay is the one in all. */
    int lead() const { return std::max (0, lines->total - delay); }
    /** One block. Up to `ahead` blocks may be out at a time. `call` says that something was handed over, and `wait` waits a moment for an answer and says whether it is worth asking again. True when the plugin was heard, and not the dry sound for want of an answer. */
    template <typename Call, typename Wait> bool process (float* L, float* R, int n, Asking* a, int ahead, Call&& call, Wait&& wait)
    {
        float d[2][kBlock], w[2][kBlock]; const auto now = time; time += n; lines->dry.put (L, R, n); lines->dry.get (now - lines->total, d[0], d[1], n); bool here = false;
        if (a != nullptr)
        {
            collect (*a); if (a->out() < ahead) { const auto at = a->ask (L, R, n); spans[at] = { now, n }; call(); } else { a->skip(); lines->wet.cut (now + n); seam.cut (delay); }
            // One that hangs is not waited for again: what is missing then was never handed over.
            for (;;) { collect (*a); const auto from = now - lead(); if (lines->wet.has (from, n)) { lines->wet.get (from, w[0], w[1], n); here = true; break; } if (a->out() == 0 || ! lines->wet.canHave (from) || ! wait()) break; }
        }
        else { lines->wet.cut (now + n); seam.cut (delay); }
        const float *dry[] { d[0], d[1] }, *wet[] { w[0], w[1] }; float* out[] { L, R }; seam.join (dry, here ? wet : nullptr, out, n); return here;
    }

private:
    void collect (Asking& a)
    {
        while (a.ready() > 0)
        {
            float x[kBlock], y[kBlock]; const auto s = spans[a.oldest()]; a.take (x, y, s.frames); if (const int d = a.delay (delay, most); d != delay) { const int was = lead(); delay = d; if (lead() != was && ! exact) seam.cut (d); } if (s.at == lines->wet.end()) lines->wet.put (x, y, s.frames); // what comes from before a gap is too late
        }
    }
    struct Span { int64 at = 0; int frames = 0; }; const bool exact; const int most; int delay = 0; int64 time = 0; Lines* lines = nullptr; Seam seam; std::array<Span, Crossing::places> spans {};
};
} // namespace yosegi
