#pragma once
#include "Dsp.h"

namespace yosegi
{
struct LoudnessReport { double integrated = -INFINITY, range = 0, truePeakDb = -INFINITY, samplePeakDb = -INFINITY; int64 clipped = 0; double seconds = 0; /* of sound that were measured, where that is known */ };

/** ITU-R BS.1770-4 / EBU R128 meter: momentary, short-term, gated integrated loudness, range and true peak. */
class LoudnessMeter
{
public:
    explicit LoudnessMeter (double sr);
    void reset();
    void process (const float* L, const float* R, int n);
    LoudnessReport report() const;
    double integrated() const;
    double range() const;

    /** Safe to read from another thread while processing. */
    std::atomic<double> momentary { -INFINITY }, shortTerm { -INFINITY }, truePeak { 0 }, samplePeak { 0 };
    std::atomic<int64> clipped { 0 };
    /** Set by another thread: the next block begins with a reset. */
    std::atomic<bool> restart { false };

private:
    static constexpr int bins = 1000; // 0.1 LU from -70 to +30, so memory stays fixed however long it runs
    struct Histogram
    {
        std::array<std::atomic<uint32_t>, bins> n {};
        void add (double lufs) { if (lufs > -70) n[(size_t) juce::jlimit (0, bins - 1, (int) ((lufs + 70) * 10))].fetch_add (1, std::memory_order_relaxed); }
        void clear() { for (auto& v : n) v = 0; }
        static double level (int i) { return -70 + (i + 0.5) / 10; }
        double mean (double above) const;
    };
    Biquad shelf, highpass;
    int hop, count = 0; int64 hops = 0; double acc = 0;
    std::array<double, 30> ring {};
    Histogram blocks, shorts;
    TruePeak tl, tr;
    void endHop();
};
} // namespace yosegi
