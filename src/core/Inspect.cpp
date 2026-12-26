#include "Inspect.h"
#include "Fx.h"
#include "System.h"
#include <numeric>

namespace yosegi
{
static constexpr double quietDb = -60; // below this nobody hears anything at a normal volume

/** Joins places that are close together, so that they can be listened to one by one. */
static std::vector<Stretch> joined (std::vector<Stretch> v, int64 gap) { std::sort (v.begin(), v.end()); std::vector<Stretch> r; for (auto& s : v) if (! r.empty() && s.first - r.back().second <= gap) r.back().second = std::max (r.back().second, s.second); else r.push_back (s); return r; }

/** Fills in everything that can be told from the sound itself. */
static void measure (Inspection& r, const Job& job)
{
    const int ch = r.info.channels, sr = r.info.sampleRate; const auto pcm = r.frames > 0 ? PcmFile::open (r.sound) : nullptr; if (! pcm) throw std::runtime_error ((r.file.getFileName() + " contains no audio").toStdString());
    // Tops that were cut off are flat: three samples or more at one level, which the wave reaches and leaves with a corner. The round top of a low note can be as flat, but has no corner.
    struct Run { int64 at; int length; float level; int channel; }; std::vector<Run> runs; struct State { std::vector<double> sums; float high = 0, low = 0, value = 0, last = 0, before = 0; int run = 0; }; std::vector<State> st ((size_t) ch); constexpr float same = 4e-5f, corner = 12 * same;
    const int block = std::max (1, juce::roundToInt (Inspection::blockSeconds * sr)); r.peak.reserve ((size_t) (r.frames / block + 1)); LoudnessMeter meter (sr); std::vector<float> L ((size_t) block), R ((size_t) block); double lr = 0, ll = 0, rr = 0; r.twins = ch == 2; const float* x = pcm->data();
    for (int64 at = 0; at < r.frames; at += block)
    {
        const int n = (int) std::min<int64> (block, r.frames - at); float top = 0; for (auto& s : st) s.sums.push_back (0);
        for (int i = 0; i < n; ++i) for (int c = 0; c < ch; ++c)
        {
            const float v = x[(at + i) * ch + c]; auto& s = st[(size_t) c]; s.sums.back() += v; s.high = std::max (s.high, v); s.low = std::min (s.low, v); top = std::max (top, std::abs (v));
            if (s.run > 0 && std::abs (v - s.value) <= same) ++s.run; else { if (s.run >= 3 && std::abs (s.value) > 0.1f && std::max (s.before, std::abs (v - s.value)) > corner) runs.push_back ({ at + i - s.run, s.run, s.value, c }); s.before = std::abs (v - s.last); s.value = v; s.run = 1; } s.last = v;
        }
        r.peak.push_back (top); if (ch <= 2) { for (int i = 0; i < n; ++i) { L[(size_t) i] = x[(at + i) * ch]; R[(size_t) i] = ch == 2 ? x[(at + i) * 2 + 1] : 0; } meter.process (L.data(), R.data(), n); if (ch == 2) for (size_t i = 0; i < (size_t) n; ++i) { lr += (double) L[i] * R[i]; ll += (double) L[i] * L[i]; rr += (double) R[i] * R[i]; r.twins &= std::abs (L[i] - R[i]) < 1e-6f; } }
        if ((r.peak.size() & 255) == 0) job.update ((double) at / (double) r.frames, "Measuring");
    }
    // A top that lasts until the end has nothing after it that would tell where it stops.
    for (int c = 0; c < ch; ++c) if (const auto& s = st[(size_t) c]; s.run >= 3 && std::abs (s.value) > 0.1f && s.before > corner) runs.push_back ({ r.frames - s.run, s.run, s.value, c });
    // The level where it was cut off is the one most flat tops share. A click can stand above it, so the loudest sample does not tell.
    auto rail = [&] (int c, bool up) { const float most = up ? st[(size_t) c].high : -st[(size_t) c].low; std::vector<std::pair<float, int>> v; for (auto& q : runs) if (q.channel == c && (q.level > 0) == up && std::abs (q.level) > 0.7f * most) v.emplace_back (std::abs (q.level), q.length); std::sort (v.begin(), v.end()); float best = 0; int64 weight = 0, now = 0; for (size_t a = 0, b = 0; b < v.size(); ++b) { now += v[b].second; while (v[a].first < v[b].first * 0.99f) now -= v[a++].second; if (now > weight) { weight = now; best = v[b].first; } } return best; };
    std::vector<std::array<float, 2>> rails; for (int c = 0; c < ch; ++c) { const auto& s = st[(size_t) c]; rails.push_back ({ rail (c, true), rail (c, false) }); const auto& q = rails.back(); r.top.push_back (std::max (s.high, -s.low)); r.middle.push_back (((q[0] > 0 ? q[0] : s.high) - (q[1] > 0 ? q[1] : -s.low)) / 2); }
    int longest = 0; std::vector<Stretch> cut; for (auto& q : runs) { if (std::abs (std::abs (q.level) / std::max (1e-6f, rails[(size_t) q.channel][q.level > 0 ? 0 : 1]) - 1) > 0.02f) continue; cut.push_back ({ q.at, q.at + q.length }); r.clipped += q.length; longest = std::max (longest, q.length); } if (cut.size() < 2 && longest < 5) { cut.clear(); r.clipped = 0; } r.flat = joined (std::move (cut), sr / 4);
    const double limit = dbToGain (quietDb); size_t a = 0, b = r.peak.size(); while (a < b && r.peak[a] <= limit) ++a; while (b > a && r.peak[b - 1] <= limit) --b; r.start = std::min (r.frames, (int64) a * block); r.end = std::min (r.frames, (int64) b * block); for (auto& s : st) r.offset.push_back (r.end > r.start ? std::accumulate (s.sums.begin() + (std::ptrdiff_t) a, s.sums.begin() + (std::ptrdiff_t) b, 0.0) / (double) (r.end - r.start) : 0.0);
    if (ch == 2) { const double n = (double) std::max<int64> (1, r.end - r.start), l = r.offset[0], m = r.offset[1], e = std::sqrt (std::max (0.0, ll / n - l * l) * std::max (0.0, rr / n - m * m)); r.correlation = e > 1e-12 ? (lr / n - l * m) / e : 1; }
    if (ch <= 2) { r.loudness = meter.report(); if (r.frames > 0) r.loudness.truePeakDb = truePeakOf (r.sound, {}); }
}

Inspection inspect (const juce::File& f, const Job& job)
{
    if (! f.existsAsFile()) throw std::runtime_error (notFound (f).toStdString()); job.update (0, "Reading"); Inspection r; r.file = f; r.hash = contentHash (f, job); r.info = probe (f, job).info; r.bytes = f.getSize(); r.files = std::make_shared<Temps>(); const int ch = r.info.channels; const auto raw = (*r.files) (".f32"); const auto show = job.part (0.02, 0.55, "Reading"); needRoom (raw.getParentDirectory(), (int64) (r.info.duration * r.info.sampleRate) * 4 * ch);
    juce::StringArray a { toolPath ("ffmpeg"), "-v", "error", "-nostdin", "-y", "-progress", "pipe:1", "-stats_period", "0.2" }; a.addArray (onlyFile (f)); a.addArray ({ "-map", "0:a:0", "-vn", "-f", "f32le", "-c:a", "pcm_f32le", raw.getFullPathName() }); runMedia (a, show, [&] (const String& l) { if (l.startsWith ("out_time_us=") && r.info.duration > 0) show.update (l.substring (12).getDoubleValue() / 1e6 / r.info.duration); });
    r.frames = raw.getSize() / (4 * ch); r.sound = { raw.getFullPathName(), r.frames, ch };
    measure (r, job.part (0.55, 0.9)); if (ch > 2) r.loudness = measureFile (f, job.part (0.9, 1, "Measuring")); return r;
}

/** Runs sound through effects and hands on what comes out, with their delay removed. */
template <typename Out> static void through (const Source& src, std::vector<std::unique_ptr<Processor>>& fx, const Job& job, const std::function<void (float* L, float* R, int n)>& before, Out&& out)
{
    const auto in = PcmFile::open (src); if (! in) throw std::runtime_error ("The sound is missing"); int64 skip = 0; for (auto& p : fx) skip += p->latency(); float L[kBlock], R[kBlock]; const juce::ScopedNoDenormals fast;
    for (int64 at = 0, done = 0; done < in->frames; at += kBlock)
    {
        in->read (at, kBlock, L, R); if (in->channels == 1) std::fill (R, R + kBlock, 0.f); if (before) before (L, R, kBlock); for (auto& p : fx) p->process (L, R, kBlock, L, R);
        const int from = (int) std::clamp<int64> (skip - at, 0, kBlock), n = (int) std::min<int64> (kBlock - from, in->frames - done); if (n > 0) { out (L + from, R + from, done, n); done += n; } if ((at & 0xffff) == 0) job.update ((double) done / (double) in->frames);
    }
}
static std::unique_ptr<Processor> effect (FxType t, int rate, std::initializer_list<std::pair<const char*, double>> set) { auto p = makeProcessor (t, rate); p->update (FxParams (makeEffect (t, set), rate)); p->reset(); return p; }

std::vector<Stretch> findClicks (const Source& s, int rate, const Job& job)
{
    // The click remover can play what it takes out. Only what stands out against the loudest sound counts, so that sharp strokes do not raise an alarm.
    std::vector<std::unique_ptr<Processor>> fx; fx.push_back (effect (FxType::declick, rate, { { "sensitivity", 40 }, { "listen", 1 } })); std::vector<Stretch> r; std::vector<std::pair<Stretch, float>> all; float top = 0; const auto in = PcmFile::open (s); if (! in) throw std::runtime_error ("The sound is missing"); for (int64 i = 0; i < in->frames * in->channels; ++i) top = std::max (top, std::abs (in->data()[i]));
    through (s, fx, job, {}, [&] (float* L, float* R, int64 at, int n) { for (int i = 0; i < n; ++i) { const float v = std::max (std::abs (L[i]), std::abs (R[i])); if (v < 1e-4f) continue; const int64 f = at + i; if (! all.empty() && f - all.back().first.second < rate / 500) { all.back().first.second = f + 1; all.back().second = std::max (all.back().second, v); } else all.push_back ({ { f, f + 1 }, v }); } });
    for (auto& [p, v] : all) if (v > 0.06f * top) r.push_back (p); return r;
}

String grouped (int64 n) { auto s = String (n); for (int k = s.length() - 3; k > (n < 0 ? 1 : 0); k -= 3) s = s.substring (0, k) + "," + s.substring (k); return s; }
String decibels (double v) { const auto s = String (v, 1); return s == "-0.0" ? String ("0.0") : s; }
static String times (size_t n, const char* one, const char* many) { return grouped ((int64) n) + " " + (n == 1 ? one : many); }
static String clock (double s) { return s < 60 ? String (s, 1) + " s" : String ((int) s / 60) + ":" + String ((int) s % 60).paddedLeft ('0', 2) + " min"; }
std::vector<Finding> judge (const Inspection& i, double ceiling)
{
    std::vector<Finding> r; const int ch = i.info.channels; const bool can = ch <= 2; if (i.end <= i.start) { r.push_back ({ Finding::silent, true, "There is no sound in it", "Nothing rises above " + String ((int) quietDb) + " dB.", {}, {} }); return r; }
    if (i.clipped > 0) r.push_back ({ Finding::clipping, true, "Peaks are cut off", times ((size_t) i.clipped, "sample is", "samples are") + " flat, in " + times (i.flat.size(), "place", "places") + ". Rebuilt peaks need room, so the file gets quieter.", can ? "Rebuild the peaks" : "", i.flat });
    if (const double tp = i.loudness.truePeakDb; std::isfinite (tp) && tp > ceiling + 0.05)
    {
        const float limit = (float) dbToGain (ceiling); const int block = std::max (1, juce::roundToInt (Inspection::blockSeconds * i.rate())); std::vector<Stretch> at; for (size_t k = 0; k < i.peak.size(); ++k) if (i.peak[k] > limit) at.push_back ({ (int64) k * block, std::min (i.frames, (int64) (k + 1) * block) }); if (at.empty()) { const auto k = (int64) (std::max_element (i.peak.begin(), i.peak.end()) - i.peak.begin()); at.push_back ({ k * block, std::min (i.frames, (k + 1) * block) }); }
        r.push_back ({ Finding::peaks, tp > 0, tp > 0 ? "Peaks go beyond full scale" : "Peaks are above your ceiling", "The highest reaches " + decibels (tp) + " dBTP, and your ceiling is " + decibels (ceiling) + ". " + (tp > 0 ? "Players may distort it." : "Compressed copies may distort."), can ? "Turn it down to fit" : "", joined (std::move (at), i.rate() / 4) });
    }
    if (i.clicks && ! i.clicks->empty()) r.push_back ({ Finding::clicks, i.clicks->size() > 2, "Clicks or crackle", times (i.clicks->size(), "short disturbance that does", "short disturbances that do") + " not belong to the sound around " + (i.clicks->size() == 1 ? "it." : "them."), "Remove the clicks", joined (*i.clicks, i.rate() / 4) });
    double most = 0; for (double o : i.offset) most = std::max (most, std::abs (o)); if (most > 0.003) r.push_back ({ Finding::offset, most > 0.02, "The wave is off centre", "By " + String (most * 100, 1) + " %. That wastes loudness and can click where the sound is cut.", can ? "Centre it" : "", {} });
    int dead = 0; for (double t : i.top) dead += t < dbToGain (quietDb); if (dead > 0 && ch > 1) r.push_back ({ Finding::deadChannel, ch == 2, ch == 2 ? String (i.top[0] < i.top[1] ? "The left" : "The right") + " channel is silent" : times ((size_t) dead, "channel is", "channels are") + " silent", ch == 2 ? "Everything comes from one side." : "Out of " + String (ch) + ". That can be intended.", ch == 2 ? "Play it on both sides" : "", {} });
    if (ch == 2 && dead == 0 && i.correlation < -0.3) r.push_back ({ Finding::opposed, true, "Left and right work against each other", "Much of it disappears on a phone or any single speaker.", "Turn one side over", {} });
    if (const double s = i.seconds (i.start); s > 0.5) r.push_back ({ Finding::emptyStart, false, clock (s) + " of silence at the start", "Nothing can be heard before that.", can ? "Cut it" : "", { { 0, i.start } } });
    if (const double s = i.seconds (i.frames - i.end); s > 2) r.push_back ({ Finding::emptyEnd, false, clock (s) + " of silence at the end", "Nothing can be heard after " + clock (i.seconds (i.end)) + ".", can ? "Cut it" : "", { { i.end, i.frames } } });
    if (i.twins) r.push_back ({ Finding::twins, false, "Both channels are the same", "It is mono in a stereo file. A mono file would sound the same and be smaller.", {}, {} }); std::stable_sort (r.begin(), r.end(), [] (auto& a, auto& b) { return a.serious > b.serious; }); return r;
}

Treatment treatmentFor (const Inspection& i, double ceiling) { Treatment t; t.ceiling = ceiling; t.before = i.loudness.truePeakDb; t.from = i.start; t.to = i.end; for (size_t c = 0; c < std::min<size_t> (2, i.offset.size()); ++c) { t.shift[c] = i.offset[c]; t.middle[c] = i.middle[c]; } t.good = i.top.size() == 2 && i.top[1] > i.top[0] ? 1 : 0; return t; }
static bool* switchOf (Treatment& t, Finding::Kind k) { switch (k) { case Finding::clipping: return &t.clipping; case Finding::peaks: return &t.peaks; case Finding::clicks: return &t.clicks; case Finding::offset: return &t.offset; case Finding::deadChannel: return &t.fill; case Finding::opposed: return &t.flip; case Finding::emptyStart: return &t.start; case Finding::emptyEnd: return &t.end; case Finding::silent: case Finding::twins: break; } return nullptr; }
void choose (Treatment& t, Finding::Kind k, bool on) { if (auto* b = switchOf (t, k)) *b = on; }
bool chosen (const Treatment& t, Finding::Kind k) { auto copy = t; const auto* b = switchOf (copy, k); return b && *b; }

Source treat (const Source& s, int rate, const Treatment& t, bool cut, Temps& temp, const Job& job)
{
    if (s.channels > 2) throw std::runtime_error ("Repairing works on mono and stereo files"); const bool mono = s.channels == 1; std::vector<std::unique_ptr<Processor>> fx; if (t.clipping) fx.push_back (effect (FxType::declip, rate, { { "output", 0 } })); if (t.clicks) fx.push_back (effect (FxType::declick, rate, {}));
    // A little of the silence stays, so that the first sound does not start with a jump.
    const int64 keep = rate / 20, a = cut && t.start ? std::max<int64> (0, t.from - keep) : 0, b = cut && t.end ? std::min (s.frames, t.to + keep * 4) : s.frames, fade = rate / 200; const auto id = newId().substring (0, 8); const auto first = temp (("." + id + ".f32").toRawUTF8()); std::vector<float> y (kBlock * 2);
    // The peaks of a wave that is off centre were cut off at two different levels. The repair looks for one, so both are brought to the same while it works.
    { PcmWriter w (first); const float ml = t.clipping ? (float) t.middle[0] : 0, mr = t.clipping ? (float) t.middle[1] : 0, sl = t.offset ? (float) t.shift[0] : 0, sr = t.offset ? (float) t.shift[1] : 0;
      through (s, fx, job.part (0, 0.8), [&] (float* L, float* R, int n) { for (int i = 0; i < n; ++i) { L[i] -= ml; if (! mono) R[i] -= mr; } }, [&] (float* L, float* R, int64 at, int n)
      {
          for (int i = 0; i < n; ++i) { const bool heard = at + i >= t.from && at + i < t.to; /* silence is where it belongs already */ L[i] += ml - (heard ? sl : 0); R[i] += mr - (heard ? sr : 0); } if (! mono && t.fill) std::copy_n (t.good ? R : L, n, t.good ? L : R); if (! mono && t.flip) for (int i = 0; i < n; ++i) R[i] = -R[i];
          const int from = (int) std::clamp<int64> (a - at, 0, n), to = (int) std::clamp<int64> (b - at, 0, n); if (to <= from) return; size_t k = 0;
          for (int i = from; i < to; ++i) { float g = 1; if (a > 0) g = std::min (g, (float) (at + i - a) / (float) fade); if (b < s.frames) g = std::min (g, (float) (b - 1 - at - i) / (float) fade); L[i] *= g; R[i] *= g; y[k++] = L[i]; if (! mono) y[k++] = R[i]; } w.write (y.data(), (int64) k);
      }); w.finish(); }
    Source r { first.getFullPathName(), b - a, s.channels }; const double tp = r.frames > 0 ? truePeakOf (r, job.part (0.8, 0.85)) : -INFINITY, most = t.peaks || t.clipping ? t.ceiling : std::max (t.ceiling, t.before);
    // Rebuilt peaks are higher than what was left of them, and centring can raise a peak as well. Neither may be cut off in the new file.
    return tp <= most + 0.01 ? r : turned (r, most - tp - 0.02, temp, job.part (0.85, 1));
}

Inspection treated (const Inspection& i, const Treatment& t, const Job& job)
{
    Inspection r; r.file = i.file; r.hash = i.hash; r.info = i.info; r.bytes = i.bytes; r.files = std::make_shared<Temps>(); r.sound = treat (i.sound, i.rate(), t, false, *r.files, job.part (0, 0.8, "Repairing")); r.frames = r.sound.frames; measure (r, job.part (0.8, 1)); return r;
}

Source playable (const Inspection& i, int rate, const Job& job)
{
    auto& temp = *i.files; if (i.info.channels > 2) return decode (i.file, i.info, rate, temp (".heard.f32"), job, true); const auto& s = i.sound; if (i.rate() == rate) return s;
    const auto to = temp (".heard.f32"); runMedia ({ toolPath ("ffmpeg"), "-v", "error", "-nostdin", "-y", "-progress", "pipe:1", "-f", "f32le", "-ar", String (i.rate()), "-ac", String (s.channels), "-i", s.path, "-af", "aresample=" + String (rate) + ":resampler=soxr:precision=28", "-f", "f32le", to.getFullPathName() }, job); return { to.getFullPathName(), to.getSize() / (4 * s.channels), s.channels };
}

Converted repair (const Inspection& i, const Treatment& t, const juce::File& to, bool replace, const Job& job)
{
    // The window and another repair may use the same inspection. Asking Windows about a file changes the text inside it, so that is done with a copy.
    const juce::File file (i.file); if (file.existsAsFile() && contentHash (file, job) != i.hash) throw std::runtime_error ((file.getFileName() + " has changed since it was inspected. Open it here again to look at it as it is now.").toStdString());
    // The sound comes from the inspection itself, so what was judged is what is repaired. The file only adds its tags and artwork.
    ConvertSettings c; c.sound.format = to.hasFileExtension ("wav") ? "wav" : "flac"; c.sound.sampleRate = c.sound.channels = 0; c.sound.bitDepth = 24; c.copy = false; c.treat = [t, sound = i.sound, was = i.rate(), held = i.files] (const Source&, int rate, Temps& temp, const Job& j) { if (rate != was) throw std::runtime_error ("The file has changed since it was inspected"); return treat (sound, rate, t, true, temp, j); }; return convert (file, c, to, replace, job);
}
} // namespace yosegi
