#pragma once
#include "Model.h"

namespace yosegi
{
/** Bars and beats of a project. Without a tempo it is empty. A tempo change always begins a bar. */
class TempoMap
{
public:
    struct Part { int64 start; double beat; int perBar; int64 firstBar; double bpm, firstBeat; }; // beat is in frames. firstBeat counts the beats of all bars before, whole ones
    TempoMap() = default;
    explicit TempoMap (const Project&);
    bool empty() const { return parts.empty(); }
    const std::vector<Part>& all() const { return parts; }
    /** The part a frame lies in. The first one reaches back to the beginning. */
    const Part& at (double frame) const;

    struct Position { int64 bar; int beat; double phase; }; // counted from 0; phase runs from 0 to 1 inside the beat
    Position position (double frame) const;
    double frameOf (int64 bar, int beat = 0) const;
    /** Beats since the first bar, running evenly through tempo changes, and back. */
    double beats (double frame) const; double frame (double beats) const;
    /** Beats as they stand in the score: every bar has all of its beats, so each line of the grid is a whole number, also after a tempo change in the middle of a bar. There this jumps, as the bars do. Plugins count like that. */
    double score (double frame) const;
    /** Calls back for each line of a grid whose lines are at least `apart` frames from each other. */
    void grid (double from, double to, double apart, const std::function<void (double frame, bool bar)>&) const;
    /** The nearest line of a grid whose cells are between `least` and `most` frames wide. */
    double nearest (double frame, double least, double most) const;
    bool operator== (const TempoMap& o) const;

private:
    std::vector<Part> parts;
};

/** Changes the tempo that applies at a frame, wherever it was set. */
void setTempo (Project&, int64 frame, double bpm, int beatsPerBar);
/** Tempo changes that keep the bars within a few milliseconds of beats that were played by hand. */
void followBeats (Project&, const std::vector<int64>& beats);

/** Note lengths for effects that follow the tempo, in beats. Index 0 means free. */
const std::vector<const char*>& noteNames();
double noteBeats (int index);
} // namespace yosegi
