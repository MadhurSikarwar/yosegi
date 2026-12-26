#pragma once
#include "Dsp.h"
#include <deque>

namespace yosegi
{
/** Gives a stretched sound the level back that it loses by being taken apart.

    Before it is stretched, a sound is split into a sustained part and one with the attacks. That is no clean cut: a tone goes to both, for example four fifths to one and one fifth to the other, and only together are they the whole tone. The sustained part gets new phases on its way, and the other one does not. After that the two do not add up any more: four fifths and one fifth make 0.82 and not 1. Dense partials, as those of a tanpura, are split nearly in half and lose the most. Where time runs as in the recording, as around every attack, the phases stay and nothing is lost.

    So the sum of both parts is compared with the recording at the same moment, band by band, over about 0.4 seconds, and with how far the two still agree. The sustained part is raised until the sum is as strong as it was, by 4.8 dB at most, which is what a tone needs that was split in half. Both channels get the same, so balance and phase stay as they are. The attacks are not touched.
    Where the result would be louder than the loudest moment of the recording, it is raised by less.

    Works from beginning to end and keeps only the last pieces. Everything comes out later than it goes in, and `finish` gives the rest. Positions count from the first sample of the result, and may lie before it. */
class Leveller
{
public:
    using Bins = std::vector<std::complex<double>>;
    /** Gets both channels of a finished stretch that begins at this position. */
    using Out = std::function<void (juce::int64 at, const double* left, const double* right, size_t n)>;

    /** `size` and `hop` are those of the pieces, whose window is a Hann window used twice. `ceiling` is the highest sample of the recording. */
    Leveller (int rate, int size, int hop, double ceiling, Out);

    /** Notes how loud the recording is in each band, piece after piece, beginning with the one in the middle of position -hop. */
    void expect (const Bins& left, const Bins& right);
    /** Takes the next finished stretch: the sustained sound, and the attacks that belong to the same time. */
    void add (juce::int64 at, const double* const* sustained, const double* const* attacks, size_t n);
    /** Nothing comes any more. */
    void finish();

private:
    static constexpr int around = 8;                 // pieces on each side that a comparison takes in
    static constexpr double most = 1.7321;           // the highest gain, 4.8 dB
    static constexpr int cell = 64;                  // samples that share one limit
    /** The sustained part of one piece, and for each band the power of that part, of the attacks, and how far the two agree. */
    struct Piece { std::vector<float> re, im; std::vector<double> sustained, attacks, both; };

    std::vector<double> inBands (const std::function<double (size_t)>& bin) const; void look (const std::array<std::vector<double>, 2>& sound, size_t from, std::vector<float>& re, std::vector<float>& im) const;
    void analyse(); void level(); void emit (juce::int64 to);

    const int N, hop; const double ceiling; const Out out; const FFT fft; std::vector<double> window;
    std::vector<int> lower; std::vector<float> share; size_t bands = 0; // which band each bin belongs to, and how much of it to the next
    std::deque<std::vector<double>> wanted; std::deque<Piece> pieces; juce::int64 firstWanted = -1, firstPiece = -1, nextPiece = -1, raisedPieces = 0; // numbers of pieces. The middle of piece k is at k * hop
    std::array<std::vector<double>, 2> plain, attack, raised; juce::int64 begin, end, done; // what has come in from `begin` to `end`, and what is levelled so far
    std::vector<double> limits; // for the cells from `begin` on
};
} // namespace yosegi
