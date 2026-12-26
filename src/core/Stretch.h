#pragma once
#include "Media.h"

namespace yosegi
{
/** Runs work over [0, count) on several cores. The first exception is passed on. */
void parallel (int64 count, const std::function<void (int64, int64)>& work);

/** Changes duration without changing pitch, offline.
    Sound is split into sustained and percussive layers. Attacks are copied unchanged to their exact new time; the sustained layer goes
    through a phase-locked vocoder between them. A tone that is split between the two loses some level. With `even` that is made up for (Leveller.h). Without it everything sounds as it did in earlier versions. */
void stretchTime (const PcmFile&, double speed, int rate, int64 outFrames, const juce::File& scratch, const std::function<void (const float*, int64)>& write, const Job&, bool even = false);
} // namespace yosegi
