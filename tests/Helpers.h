#pragma once
#include "Test.h"
#include "Machine.h"
#include "Watched.h"
#include "core/Engine.h"
#include "core/Render.h"

namespace yosegi::test
{
constexpr int SR = 48000;
using Fn = std::function<float (int64 i, int channel)>;

/** Threads must not share a juce::File, not even a const one. Asking Windows about it rebuilds the text inside, and whoever reads that at the same moment reads memory that is gone. So each thread gets copies: [f = File (f)].
    A folder for this run, which goes when the program ends. */
inline juce::File tempDir()
{
    static const struct Dir { juce::File f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("yosegi-tests-" + String (ownName())); Dir() { f.createDirectory(); } ~Dir() { f.deleteRecursively(); } } d; return d.f;
}
inline Source makeSource (int64 frames, int channels, const Fn& f)
{
    static int n = 0; const auto file = tempDir().getChildFile ("src" + String (n++) + ".f32"); PcmWriter w (file); std::vector<float> x; x.reserve ((size_t) (frames * channels));
    for (int64 i = 0; i < frames; ++i) for (int c = 0; c < channels; ++c) x.push_back (f (i, c));
    w.write (x.data(), (int64) x.size()); w.finish(); return { file.getFullPathName(), frames, channels };
}
inline Fn tone (double hz, double amp = 0.5) { return [=] (int64 i, int) { return (float) (amp * std::sin (2 * pi * hz * (double) i / SR)); }; }
inline Fn noise (double amp = 0.3, int seed = 1) { auto r = std::make_shared<juce::Random> (seed); return [=] (int64, int) { return (float) (amp * (r->nextFloat() * 2 - 1)); }; }

inline Clip clipOf (const Source& s, int64 start = 0) { Clip c; c.id = newId(); c.source = c.dry = s; c.start = start; c.length = s.frames; return c; }
inline Track trackOf (const Source& s, int64 start = 0) { auto t = makeTrack ("t", 0); t.clips.push_back (clipOf (s, start)); return t; }

struct Audio
{
    std::vector<float> x; LoudnessReport report;
    int64 frames() const { return (int64) x.size() / 2; }
    float at (int64 i, int c = 0) const { return x[(size_t) (i * 2 + c)]; }
    double rms (int64 a, int64 b, int c = 0) const { double s = 0; for (int64 i = a; i < b; ++i) s += (double) at (i, c) * at (i, c); return std::sqrt (s / (double) (b - a)); }
    double level (int64 a, int64 b, int c = 0) const { return gainToDb (rms (a, b, c)); }
    /** Amplitude in dB of one frequency, measured with a Hann window. */
    double toneDb (double hz, int64 a, int64 b, int c = 0) const
    {
        double re = 0, im = 0, w = 0; for (int64 i = a; i < b; ++i) { const double h = 0.5 - 0.5 * std::cos (2 * pi * (double) (i - a) / (double) (b - a)), p = 2 * pi * hz * (double) i / SR; re += h * at (i, c) * std::cos (p); im += h * at (i, c) * std::sin (p); w += h; }
        return gainToDb (2 * std::hypot (re, im) / w);
    }
};
inline Audio bounce (const Project& p, int64 start, int64 end, const String& target = "master", bool original = false)
{
    Audio a; Render r (p, target, nullptr, original); a.report = r.run (start, end, [&] (auto* x, int64 n) { a.x.insert (a.x.end(), x, x + n); }); return a;
}
/** Runs one effect over a source, latency removed. */
inline Audio through (const Effect& e, const Source& s) { Project p; auto t = trackOf (s); t.effects = { e }; p.add (std::move (t)); return bounce (p, 0, s.frames); }
} // namespace yosegi::test
