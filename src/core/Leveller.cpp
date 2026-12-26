#include "Leveller.h"
#include "Spectral.h"

namespace yosegi
{
Leveller::Leveller (int rate, int size, int step, double top, Out o) : N (size), hop (step), ceiling (top * 0.93 /* the wave can be 0.6 dB higher between two samples */), out (std::move (o)), fft (size), begin (-(juce::int64) step - size / 2), end (begin), done (begin)
{
    const auto w = makeWindow (Window::hann, N); window.assign (w.begin(), w.end());
    // Two bands for each octave from 50 Hz up. Every bin lies between two of them, so gains change smoothly from one to the next.
    const double low = 50, per = 2, high = std::min (18000.0, rate * 0.45); bands = (size_t) std::ceil (std::log2 (high / low) * per) + 1; lower.resize ((size_t) N / 2 + 1); share.resize (lower.size());
    for (size_t k = 0; k < lower.size(); ++k)
    {
        const double at = juce::jlimit (0.0, (double) bands - 1.001, std::log2 (std::max (low, (double) k * rate / N) / low) * per);
        lower[k] = (int) at; share[k] = (float) (at - std::floor (at));
    }
}

std::vector<double> Leveller::inBands (const std::function<double (size_t)>& bin) const
{
    std::vector<double> p (bands + 1); for (size_t k = 1; k + 1 < lower.size(); ++k) { const double v = bin (k); const auto b = (size_t) lower[k]; p[b] += v * (1 - share[k]); p[b + 1] += v * share[k]; } return p;
}
void Leveller::expect (const Bins& l, const Bins& r) { wanted.push_back (inBands ([&] (size_t k) { return std::norm (l[k]) + std::norm (r[k]); })); }

void Leveller::add (juce::int64 at, const double* const* sustained, const double* const* attacks, size_t n)
{
    // What lies before the first piece is not needed, and where nothing comes there is silence.
    const auto skip = std::min (n, (size_t) std::max<juce::int64> (0, end - at)), gap = (size_t) std::max<juce::int64> (0, at - end);
    for (size_t c = 0; c < 2; ++c)
    {
        plain[c].resize (plain[c].size() + gap); plain[c].insert (plain[c].end(), sustained[c] + skip, sustained[c] + n);
        attack[c].resize (attack[c].size() + gap); attack[c].insert (attack[c].end(), attacks[c] + skip, attacks[c] + n); raised[c].resize (plain[c].size() + (size_t) N);
    }
    end = std::max (end, at + (juce::int64) n); analyse(); level();
}
void Leveller::finish()
{
    // Silence after the end lets the last pieces out.
    const std::vector<double> none ((size_t) hop); const double* two[] { none.data(), none.data() }; const auto last = end; const std::vector<double> nothing (bands + 1);
    while (done < last + cell) { if (firstWanted + (juce::int64) wanted.size() <= nextPiece + around) wanted.push_back (nothing); add (end, two, two, none.size()); }
}

/** The spectrum of both channels of a piece, which go in as one complex sound. */
void Leveller::look (const std::array<std::vector<double>, 2>& sound, size_t from, std::vector<float>& re, std::vector<float>& im) const
{
    re.resize ((size_t) N); im.resize ((size_t) N);
    for (size_t i = 0; i < (size_t) N; ++i) { re[i] = (float) (sound[0][from + i] * window[i]); im[i] = (float) (sound[1][from + i] * window[i]); }
    fft.forward (re.data(), im.data());
}
/** Looks at the result as at the recording, piece after piece, as far as it is there. */
void Leveller::analyse()
{
    std::vector<float> re, im; for (; nextPiece * hop + N / 2 <= end; ++nextPiece)
    {
        Piece p; const auto from = (size_t) (nextPiece * hop - N / 2 - begin); look (plain, from, p.re, p.im); look (attack, from, re, im);
        // A bin and its mirror image together hold both channels, each of them twice.
        auto with = [&] (const std::vector<float>& ar, const std::vector<float>& ai, const std::vector<float>& br, const std::vector<float>& bi) { return inBands ([&] (size_t k) { const auto j = (size_t) N - k; return 0.5 * ((double) ar[k] * br[k] + (double) ai[k] * bi[k] + (double) ar[j] * br[j] + (double) ai[j] * bi[j]); }); };
        p.sustained = with (p.re, p.im, p.re, p.im); p.attacks = with (re, im, re, im); p.both = with (p.re, p.im, re, im); pieces.push_back (std::move (p));
    }
}

/** Raises every piece for which all that it is compared with is known. */
void Leveller::level()
{
    // Of the pieces behind the current one only what is known of their bands is still needed.
    auto now = [this] { return firstPiece + raisedPieces; };
    for (auto k = now(); k + around < nextPiece && k + around < firstWanted + (juce::int64) wanted.size(); k = now())
    {
        std::vector<double> gain (bands + 1, 1.0);
        for (size_t b = 0; b <= bands; ++b)
        {
            double a = 0, b2 = 0, c = 0, should = 0;
            for (auto q = std::max<juce::int64> (-1, k - around); q <= k + around; ++q) { const double w = 0.5 + 0.5 * std::cos (pi * (double) (q - k) / (around + 1)); const auto& x = pieces[(size_t) (q - firstPiece)]; a += w * x.sustained[b]; b2 += w * x.both[b]; c += w * x.attacks[b]; should += w * wanted[(size_t) (q - firstWanted)][b]; }
            // With the gain g the sum has the power a g^2 + 2 b2 g + c. Next to silence there is nothing to compare.
            if (const double under = b2 * b2 - a * (c - should); a > 1e-9 * N && under > 0) gain[b] = juce::jlimit (1.0, most, (std::sqrt (under) - b2) / a);
        }
        auto& p = pieces[(size_t) (k - firstPiece)];
        for (size_t i = 0; i < lower.size(); ++i) { const auto b = (size_t) lower[i]; const auto g = (float) (gain[b] + (gain[b + 1] - gain[b]) * share[i]); p.re[i] *= g; p.im[i] *= g; if (i > 0 && i + 1 < lower.size()) { p.re[(size_t) N - i] *= g; p.im[(size_t) N - i] *= g; } }
        fft.inverse (p.re.data(), p.im.data()); const auto from = (size_t) (k * hop - N / 2 - begin);
        for (size_t i = 0; i < (size_t) N; ++i) { raised[0][from + i] += p.re[i] * window[i] / 1.5; raised[1][from + i] += p.im[i] * window[i] / 1.5; }
        p.re = {}; p.im = {}; ++raisedPieces; emit ((k + 1) * hop - N / 2);
    }
}

/** Gives out everything up to this position, where nothing more is added. */
void Leveller::emit (juce::int64 to)
{
    // One cell stays back, because the limit of each takes in its neighbours.
    const auto cells = (size_t) std::max<juce::int64> (0, (to - begin) / cell); if (limits.empty()) limits.push_back (1);
    for (size_t c = limits.size() - 1; c < cells; ++c)
    {
        double k = 1; for (size_t i = c * cell; i < (c + 1) * cell; ++i) for (size_t ch = 0; ch < 2; ++ch)
        {
            const double was = plain[ch][i] + attack[ch][i], more = raised[ch][i] - plain[ch][i], top = std::max (ceiling, std::abs (was)); const double is = was + more;
            if (std::abs (is) > top && std::abs (more) > 1e-12) k = std::min (k, juce::jlimit (0.0, 1.0, ((is > 0 ? top : -top) - was) / more));
        }
        limits.push_back (k);
    }
    if (cells < 3) return;
    const auto first = (size_t) ((done - begin) / cell), last = cells - 2; std::vector<double> l, r;
    auto least = [this] (size_t c) { double k = limits[c + 1]; if (c > 0) k = std::min (k, limits[c]); if (c + 2 < limits.size()) k = std::min (k, limits[c + 2]); return k; }; // limits[c + 1] belongs to cell c
    for (size_t c = first; c < last; ++c) { const double a = c > 0 ? std::min (least (c - 1), least (c)) : least (c), b = std::min (least (c), least (c + 1)); for (size_t i = 0; i < (size_t) cell; ++i) { const double k = a + (b - a) * ((double) i / cell); const auto at = c * cell + i; l.push_back (plain[0][at] + attack[0][at] + (raised[0][at] - plain[0][at]) * k); r.push_back (plain[1][at] + attack[1][at] + (raised[1][at] - plain[1][at]) * k); } }
    if (last > first) { out (begin + (juce::int64) first * cell, l.data(), r.data(), l.size()); done = begin + (juce::int64) last * cell; }
    // What nobody asks for any more goes, in large parts, because all the rest is moved for it.
    const auto needed = std::min (done - cell * 2, (firstPiece + raisedPieces) * hop - N / 2); const auto old = (size_t) std::max<juce::int64> (0, (needed - begin) / cell) * cell;
    if (old > (size_t) N * 8) { for (size_t c = 0; c < 2; ++c) for (auto* v : { &plain[c], &attack[c], &raised[c] }) v->erase (v->begin(), v->begin() + (std::ptrdiff_t) old); limits.erase (limits.begin(), limits.begin() + (std::ptrdiff_t) (old / cell)); begin += (juce::int64) old; }
    while (raisedPieces > around) { pieces.pop_front(); ++firstPiece; --raisedPieces; } while (firstWanted < firstPiece) { wanted.pop_front(); ++firstWanted; }
}
} // namespace yosegi
