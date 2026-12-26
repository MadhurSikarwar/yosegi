#pragma once
#include "Model.h"

namespace yosegi
{
/** Thrown out of long work when the user stops it. */
struct Cancelled : std::runtime_error { Cancelled() : std::runtime_error ("Cancelled") {} };

/** Bytes that a source takes in its file, or nothing when its numbers make no sense. */
std::optional<int64> pcmBytes (const Source&);

/** Keeps a file of the cache from being deleted or replaced for as long as somebody has this. In Cache.cpp. */
std::shared_ptr<void> keepInPlace (const juce::File&);

/** A cached PCM file mapped into memory, so reading it is a copy and seeking costs nothing. */
class PcmFile
{
public:
    /** Shares one mapping per file. Null when the file is missing or shorter than the source claims. */
    static std::shared_ptr<const PcmFile> open (const Source&);
    /** Copies frames, giving silence outside the file and in place of samples that are no numbers. Mono fills both channels. */
    void read (int64 start, int n, float* L, float* R) const;
    /** Pulls a range into memory ahead of the audio thread. */
    void touch (int64 start, int64 n) const;
    const float* data() const { return samples; }
    const int64 frames;
    const int channels;

private:
    PcmFile (std::unique_ptr<juce::MemoryMappedFile> m, int64 f, int ch, std::shared_ptr<void> k) : frames (f), channels (ch), kept (std::move (k)), map (std::move (m)), samples (static_cast<const float*> (map->getData())) {}
    std::shared_ptr<void> kept;
    std::unique_ptr<juce::MemoryMappedFile> map;
    const float* samples;
};

/** Writes interleaved float PCM, then moves it into place, so a cancelled job never leaves half a file. */
class PcmWriter
{
public:
    explicit PcmWriter (const juce::File& target);
    ~PcmWriter();
    void write (const float* interleaved, int64 values);
    void finish();

private:
    juce::File target, temp;
    std::unique_ptr<juce::FileOutputStream> out;
};

/** Minimum and maximum per block at several zoom levels. */
class Peaks
{
public:
    static constexpr std::array<int, 4> factors { 64, 512, 4096, 32768 };
    struct Level { int factor; std::vector<float> v; }; // [frame block][channel][min, max]
    std::vector<Level> levels;
    int channels = 2;
    size_t bytes() const { size_t n = 0; for (auto& l : levels) n += l.v.capacity() * sizeof (float); return n; }
    static std::shared_ptr<const Peaks> build (const PcmFile&, const std::function<bool()>& cancelled = {});
    /** Extremes of [a, b) for one channel, from the finest level that is cheap at this width. */
    std::pair<float, float> range (int channel, double a, double b) const;
    /** The same, but read from the recording itself where even the finest level would be too coarse. The first sample after the stretch is included, so neighbours meet. */
    std::pair<float, float> exact (const PcmFile*, int channel, double a, double b) const;
};
} // namespace yosegi
