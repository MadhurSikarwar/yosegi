#pragma once
#include "Media.h"

namespace yosegi
{
enum class Window { hann, hamming, blackman, blackmanHarris, kaiser, rectangular };
std::vector<float> makeWindow (Window, int n);
const char* windowLabel (Window);

/** Levels in dBFS, one row per time column. A full-scale sine reads 0 dB. */
struct Spectrogram
{
    int cols = 0, bins = 0, fft = 0; int64 start = 0; double framesPerCol = 1; // centre of column c is start + c * framesPerCol
    std::vector<float> db;
    const float* col (int c) const { return db.data() + (size_t) c * (size_t) bins; }
};
struct SpectrogramRequest { int64 start = 0, end = 0; int cols = 1000, fft = 2048, hop = 512; Window window = Window::hann; int channel = 0; /* mix, left, right, side */ };
/** With more frames than columns, each column keeps the loudest, so short strokes stay visible at any zoom. */
Spectrogram analyse (const PcmFile&, const SpectrogramRequest&, const std::function<bool()>& cancelled = {});

/** Changes one region of time and frequency and leaves every sample outside its time range as it was. */
void applyEdit (float* data, int channels, int64 frames, double sr, const SpectralEdit&, const std::function<bool()>& cancelled = {});

/** Renders a clip's recipe to cached files: reverse, spectral edits, then speed and pitch. Returns wet and dry sources. */
struct Recipe { double speed = 1, semitones = 0; bool keepPitch = true, reversed = false; std::vector<SpectralEdit> edits; bool even = false; /* stretching keeps the level, see Leveller.h */ bool operator== (const Recipe&) const = default; };
std::pair<Source, Source> renderRecipe (const Source&, int rate, const Recipe&, const Job&);
/** High-quality resampling by any ratio: output frame i reads input at i * step. */
void resample (const PcmFile&, double step, int64 outFrames, const std::function<void (const float*, int64)>& write, const Job&);
} // namespace yosegi
