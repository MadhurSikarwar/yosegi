#include "SongTime.h"

namespace yosegi
{
SongTime songTime (const TempoMap& tempo, juce::int64 frame, double rate)
{
    SongTime t; t.frame = frame; t.rate = rate;
    if (tempo.empty())
    {
        t.beat = (double) frame * t.bpm / (60 * rate); const double whole = std::floor (t.beat / t.perBar);
        t.bar = whole * t.perBar; t.bars = (juce::int64) whole; return t;
    }
    const auto& part = tempo.at ((double) frame); t.bpm = part.bpm; t.perBar = part.perBar; t.beat = tempo.score ((double) frame);
    const double whole = std::floor ((t.beat - part.firstBeat) / part.perBar + 1e-9);
    t.bar = part.firstBeat + whole * part.perBar; t.bars = part.firstBar + (juce::int64) whole; return t;
}

void SongPast::go (juce::int64 frame, int n, bool moves)
{
    clock = next; next += n;
    if (count > 0) { const auto& j = jumps[newest]; if (j.moves == moves && frame == (moves ? j.frame + (clock - j.at) : j.frame)) return; }
    newest = count == 0 ? 0 : (newest + 1) % most; jumps[newest] = { clock, frame, moves }; count = std::min (count + 1, most);
}
SongPast::Moment SongPast::before (juce::int64 late) const
{
    const auto at = clock - late; const Jump* after = nullptr;
    for (size_t i = 0; i < count; ++i)
    {
        const auto& j = jumps[(newest + most - i) % most];
        // Before the song began to move, nothing of it went in. So what comes out of the effects then counts as what lies before the place where it began.
        if (j.at <= at && (j.moves || after == nullptr)) return { j.moves ? j.frame + (at - j.at) : j.frame, after ? after->at - at : std::numeric_limits<int>::max() };
        if (j.at <= at) break;
        after = &j;
    }
    return after ? Moment { after->frame - (after->at - at), after->at - at } : Moment { at, std::numeric_limits<int>::max() };
}
} // namespace yosegi
