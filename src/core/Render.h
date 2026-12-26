#pragma once
#include "Engine.h"

namespace yosegi
{
/** Runs the mix graph faster than real time. Create it on the message thread, then run it anywhere. */
class Render
{
public:
    Render (const Project&, const String& target = "master", PluginFactory* = nullptr, bool original = false);
    using Writer = std::function<void (const float* interleaved, int64 values)>;
    /** `again` is called when everything that was written so far is to be forgotten, because it starts from the beginning. */
    struct Hooks { std::function<void (double)> progress; std::function<bool()> cancelled; std::function<void()> again; };
    /** Output frame 0 is timeline frame `start`, with all latency removed. A plugin whose delay grows on the way would be late from then on. So with `again` it starts from the beginning, with the longer delay. */
    LoudnessReport run (int64 start, int64 end, const Writer&, const Hooks& = {});
private:
    struct Patient : PluginFactory { explicit Patient (PluginFactory* f) : from (f) {} std::unique_ptr<Processor> create (const Effect& e, double sr) override { return from ? from->createPatient (e, sr) : nullptr; } void expect (const std::vector<const Effect*>& e, double sr) override { if (from) from->expectPatient (e, sr); } PluginFactory* from; } patient; const Project project;
public:
    Engine engine;
    /** Folds the mix into one channel, and measures it as the single channel that a mono file has. */
    bool mono = false;
};

/** Gain followed by the true-peak limiter, used to reach a loudness target after a bounce. */
class Normaliser
{
public:
    Normaliser (double sr, double gainDb, double ceilingDb, bool mono = false);
    /** Processes interleaved stereo in place and returns the first valid value; the start is dropped while latency fills. */
    std::pair<const float*, int64> process (float* interleaved, int64 frames);
    int latency() const { return limiter->latency(); }
    LoudnessMeter meter;

private:
    std::unique_ptr<Processor> limiter; double gain; int64 skip; bool mono;
};

/** Brings a finished stereo recording of this loudness to a target under a peak ceiling. Returns what the new file measures. */
LoudnessReport levelFile (const juce::File& from, int64 frames, double sr, double loudness, const juce::File& out, std::pair<double, double> lufsAndCeiling, bool mono, const Render::Hooks& = {});
/** Bounces to a PCM file, optionally at a loudness target. Returns what the file measures. */
LoudnessReport bounceToFile (Render&, int64 start, int64 end, const juce::File& out, std::optional<std::pair<double, double>> lufsAndCeiling, const Render::Hooks& = {});
} // namespace yosegi
