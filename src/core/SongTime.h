#pragma once
#include "Tempo.h"

namespace yosegi
{
/** Where the song is when the first sample of a block goes into an effect. That is the moment that this sound belongs to on the timeline, and not when it is heard or was asked for: the delays of all effects before this one are taken off.
    Plain numbers, because they also travel to plugins in other processes. */
struct SongTime
{
    enum Flag : juce::uint32 { playing = 1, recording = 2, looping = 4 };
    juce::int64 frame = 0;          // below 0 while the delays of other effects fill up before the song begins
    double rate = 48000;            // frames in a second
    double bpm = 120;
    double beat = 0;                // quarter notes since the first bar. A bar always begins with a whole one
    double bar = 0;                 // the beat that the bar began with
    juce::int64 bars = 0;           // how many there were before it
    juce::int32 perBar = 4;         // quarter notes in a bar
    double loopStart = 0, loopEnd = 0; // in quarter notes, while there is a loop
    juce::uint32 flags = 0;
    bool is (Flag f) const { return (flags & f) != 0; }
};
static_assert (std::is_trivially_copyable_v<SongTime>);

/** What the tempo says about a frame. A project without a tempo counts 120 beats a minute from its beginning, as echoes that follow the beat do. */
SongTime songTime (const TempoMap&, juce::int64 frame, double rate);

/** Remembers which moment of the song went into the engine when. What comes out of a chain of effects went in earlier, and if the song has jumped back to the start of a loop since then, it still comes from the end of that loop. Belongs to the sound thread. */
class SongPast
{
public:
    /** Nothing from before is under way any more. */
    void clear() { count = 0; }
    /** The next `n` samples begin at this frame. When the song does not `move`, all of them belong to it. */
    void go (juce::int64 frame, int n, bool moves);
    struct Moment { juce::int64 frame; juce::int64 left; /* samples until the next jump */ };
    /** The frame of what went in `late` samples before the current block began. For what went in before anything is known, the song counts as having run up to there. */
    Moment before (juce::int64 late) const;

private:
    struct Jump { juce::int64 at, frame; bool moves; };
    static constexpr size_t most = 64; std::array<Jump, most> jumps {}; size_t newest = 0, count = 0; juce::int64 clock = 0, next = 0; // counted in samples that went in
};
} // namespace yosegi
