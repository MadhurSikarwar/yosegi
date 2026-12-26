#include "Tempo.h"

namespace yosegi
{
TempoMap::TempoMap (const Project& p)
{
    if (p.bpm <= 0) return; auto add = [&] (int64 start, double bpm, int perBar, int64 bar) { const double before = parts.empty() ? 0 : parts.back().firstBeat + (double) (bar - parts.back().firstBar) * parts.back().perBar; parts.push_back ({ start, 60.0 * p.sampleRate / bpm, std::max (1, perBar), bar, bpm, before }); }; add (p.beatOffset, p.bpm, p.beatsPerBar, 0);
    auto changes = p.tempos; std::stable_sort (changes.begin(), changes.end(), [] (auto& a, auto& b) { return a.frame < b.frame; });
    for (auto& c : changes)
    {
        const auto last = parts.back(); if (c.bpm <= 0) continue; if (c.frame <= last.start) { if (parts.size() > 1) parts.pop_back(); else { parts.clear(); add (c.frame, c.bpm, c.beatsPerBar, 0); continue; } }
        const auto& q = parts.back(); add (c.frame, c.bpm, c.beatsPerBar, q.firstBar + std::max<int64> (1, (int64) std::ceil ((double) (c.frame - q.start) / (q.beat * q.perBar) - 0.02)));
    }
}
const TempoMap::Part& TempoMap::at (double f) const { size_t i = parts.size() - 1; while (i > 0 && f < (double) parts[i].start) --i; return parts[i]; }
TempoMap::Position TempoMap::position (double f) const
{
    if (parts.empty()) return { 0, 0, 0 }; const auto& p = at (f); const double beats = (f - (double) p.start) / p.beat + 1e-7, whole = std::floor (beats), bar = std::floor (whole / p.perBar);
    return { p.firstBar + (int64) bar, (int) (whole - bar * p.perBar), beats - whole };
}
double TempoMap::frameOf (int64 bar, int beat) const { if (parts.empty()) return 0; size_t i = parts.size() - 1; while (i > 0 && bar < parts[i].firstBar) --i; const auto& p = parts[i]; return (double) p.start + ((double) (bar - p.firstBar) * p.perBar + beat) * p.beat; }

double TempoMap::beats (double f) const { double sum = 0; for (size_t i = 0; i < parts.size(); ++i) { const bool last = i + 1 == parts.size() || f < (double) parts[i + 1].start; const double end = last ? f : (double) parts[i + 1].start; sum += (end - (double) parts[i].start) / parts[i].beat; if (last) break; } return sum; }
double TempoMap::score (double f) const
{
    if (parts.empty()) return 0;
    const auto& p = at (f); const double beat = p.firstBeat + (f - (double) p.start) / p.beat;
    // Bars that were played by hand can be a few milliseconds longer than their tempo says. The count waits for the next one then, and never goes back.
    return &p == &parts.back() ? beat : std::min (beat, (&p + 1)->firstBeat);
}
double TempoMap::frame (double b) const { for (size_t i = 0; i < parts.size(); ++i) { const double here = i + 1 == parts.size() ? 1e300 : (double) (parts[i + 1].start - parts[i].start) / parts[i].beat; if (b < here) return (double) parts[i].start + b * parts[i].beat; b -= here; } return 0; }

void TempoMap::grid (double from, double to, double apart, const std::function<void (double, bool)>& line) const
{
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const auto& p = parts[i]; const double a = i ? std::max (from, (double) p.start) : from, b = i + 1 < parts.size() ? std::min (to, (double) parts[i + 1].start) : to; if (a >= b) continue;
        double step = p.beat; int strong = p.perBar; while (step < apart) { step *= strong; strong = 4; }
        for (double k = std::ceil ((a - (double) p.start) / step - 1e-9); (double) p.start + k * step < b; ++k) line ((double) p.start + k * step, std::fmod (std::abs (k), (double) strong) < 0.5);
    }
}
double TempoMap::nearest (double f, double least, double most) const
{
    const auto& p = at (f); double step = p.beat; while (step > most) step /= 2; while (step < least) step *= 2; const double q = (double) p.start + std::round ((f - (double) p.start) / step) * step;
    for (auto& other : parts) if (std::abs ((double) other.start - f) < std::abs (q - f)) return (double) other.start; return q;
}
bool TempoMap::operator== (const TempoMap& o) const { return parts.size() == o.parts.size() && std::equal (parts.begin(), parts.end(), o.parts.begin(), [] (auto& a, auto& b) { return a.start == b.start && a.beat == b.beat && a.perBar == b.perBar; }); }

void setTempo (Project& p, int64 f, double bpm, int perBar)
{
    TempoChange* now = nullptr; for (auto& c : p.tempos) if (c.frame <= f && (now == nullptr || c.frame >= now->frame)) now = &c;
    if (now != nullptr && bpm > 0) { now->bpm = bpm; now->beatsPerBar = perBar; } else { p.bpm = bpm; p.beatsPerBar = perBar; if (bpm <= 0) p.tempos.clear(); }
}

void followBeats (Project& p, const std::vector<int64>& beats)
{
    const int n = p.beatsPerBar; if ((int) beats.size() <= n) return; p.tempos.clear(); const double sr = p.sampleRate, slack = sr * 0.008;
    // The tempo is kept as long as it predicts the bars well, and set anew where it does not.
    auto tempo = [&] (size_t i) { const size_t j = std::min (beats.size() - 1, i + (size_t) n); return 60 * sr * (double) (j - i) / (double) std::max<int64> (1, beats[j] - beats[i]); };
    p.beatOffset = beats[0]; p.bpm = tempo (0); int64 start = beats[0]; double bpm = p.bpm; size_t from = 0;
    for (size_t i = (size_t) n; i + 1 < beats.size(); i += (size_t) n)
    {
        const size_t next = std::min (beats.size() - 1, i + (size_t) n); const double predicted = (double) start + (double) (next - from) * 60 * sr / bpm; if (std::abs (predicted - (double) beats[next]) <= slack) continue;
        start = beats[i]; bpm = tempo (i); from = i; p.tempos.push_back ({ start, bpm, n });
    }
}

const std::vector<const char*>& noteNames() { static const std::vector<const char*> n { "Free", "1/32", "1/16 triplet", "1/16", "1/16 dotted", "1/8 triplet", "1/8", "1/8 dotted", "1/4 triplet", "1/4", "1/4 dotted", "1/2", "1/2 dotted", "One bar of 4" }; return n; }
double noteBeats (int i) { static const double b[] { 0, 0.125, 1 / 6.0, 0.25, 0.375, 1 / 3.0, 0.5, 0.75, 2 / 3.0, 1, 1.5, 2, 3, 4 }; return b[juce::jlimit (0, 13, i)]; }
} // namespace yosegi
