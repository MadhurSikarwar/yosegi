// Every way that sound takes through Yosegi, measured with the same ruler: when a stroke comes, how loud each part of the spectrum is, what the
// two sides have to do with each other, how loud it all is, and how much is there that was not there before. docs/FIDELITY.md explains the limits.
// The material imitates tabla, because short strokes and gliding bass show faults first. YOSEGI_FIXTURES names files of your own, or folders
// with them, separated by semicolons. They are only read, and nothing of them is kept.
#include "Helpers.h"
#include "core/Analysis.h"
#include "core/Cache.h"
#include "core/Encode.h"
#include "core/Player.h"
#include "core/Spectral.h"
#include <random>

using namespace yosegi; using namespace yosegi::test; using juce::File;

namespace
{
using Sound = std::vector<float>; // stereo, one frame after the other
void that (bool ok, const char* what, const String& info, int line) { yosegi::test::check (ok, what, __FILE__, line, info.toStdString()); }
Source keep (const Sound& x) { static int n = 0; const auto f = tempDir().getChildFile ("fidelity" + String (n++) + ".f32"); PcmWriter w (f); w.write (x.data(), (int64) x.size()); w.finish(); return { f.getFullPathName(), (int64) x.size() / 2, 2 }; }
Sound load (const Source& s) { const auto f = PcmFile::open (s); if (! f) throw std::runtime_error ("a sound is missing"); Sound x ((size_t) s.frames * 2); std::vector<float> L (4096), R (4096); for (int64 at = 0; at < s.frames; at += 4096) { const int n = (int) std::min<int64> (4096, s.frames - at); f->read (at, n, L.data(), R.data()); for (int i = 0; i < n; ++i) { x[(size_t) (at + i) * 2] = L[(size_t) i]; x[(size_t) (at + i) * 2 + 1] = R[(size_t) i]; } } return x; }
Sound rendered (const Project& p, int64 frames) { return bounce (p, 0, frames).x; }
Project with (const Source& s) { Project p; p.add (trackOf (s)); return p; }

/* ---------- material ---------- */
struct Material { String name; Sound x; };
constexpr int seconds = 8;
Sound dayan() { Sound x (SR * seconds * 2); std::minstd_rand r (5); std::uniform_real_distribution<double> u (-1, 1); for (int k = 0; k < seconds * 5; ++k) { const auto at = (int64) (k * 0.2 * SR) + 3000 + (int64) (r() % 700); const double side = 0.2 * std::sin (k * 1.3), loud = 0.25 + 0.2 * std::abs (std::sin (k * 0.7)), f0 = k % 3 ? 311.13 : 293.66; for (int64 i = 0; i < SR / 3 && at + i < SR * seconds; ++i) { const double t = (double) i / SR; double v = 0.6 * u (r) * std::exp (-t * 900); for (int h = 1; h <= 5; ++h) v += std::sin (2 * pi * f0 * h * t) * std::exp (-t * (9 + 5 * h)) / (h == 1 ? 1.4 : h); x[(size_t) (at + i) * 2] += (float) (loud * v * (1 - side)); x[(size_t) (at + i) * 2 + 1] += (float) (loud * v * (1 + side)); } } return x; }
Sound bayan() { Sound x (SR * seconds * 2); for (int k = 0; k < seconds; ++k) { const auto at = (int64) k * SR + 4000; double ph = 0; for (int64 i = 0; i < (int64) (0.95 * SR) && at + i < SR * seconds; ++i) { const double t = (double) i / SR, f = 72 + 60 * juce::jlimit (0.0, 1.0, (t - 0.1) / 0.35) * (k % 2 ? 1 : 0.5); ph += 2 * pi * f / SR; const double v = 0.55 * (1 - std::exp (-t * 1500)) * std::exp (-t * 3.2) * (std::sin (ph) + 0.35 * std::sin (2 * ph) + 0.12 * std::sin (3 * ph)); x[(size_t) (at + i) * 2] += (float) v; x[(size_t) (at + i) * 2 + 1] += (float) (v * 0.93); } } return x; }
Sound tanpura() { Sound x (SR * seconds * 2); const double notes[] { 103.83, 138.59, 138.59, 69.3 }; for (int k = 0; k < seconds * 2; ++k) { const auto at = (int64) (k * 0.5 * SR); for (int64 i = 0; i < SR * 3 && at + i < SR * seconds; ++i) { const double t = (double) i / SR; double l = 0, r = 0; for (int h = 1; h <= 28; ++h) { const double a = std::exp (-t * (0.5 + 0.05 * h)) / std::pow (h, 0.7) * (0.6 + 0.4 * std::sin (2 * pi * 0.3 * h * t)); l += a * std::sin (2 * pi * notes[k % 4] * h * t); r += a * std::sin (2 * pi * notes[k % 4] * h * 1.0004 * t + 0.4); } const double on = std::min (1.0, t * 400) * 0.028; x[(size_t) (at + i) * 2] += (float) (l * on); x[(size_t) (at + i) * 2 + 1] += (float) (r * on); } } return x; }
Sound sweep() { Sound x (SR * seconds * 2); const double T = seconds - 0.2, k = std::log (21000.0 / 20); for (int64 i = 0; i < (int64) (T * SR); ++i) { const double t = (double) i / SR, on = std::min ({ 1.0, t * 50, (T - t) * 50 }), v = 0.4 * on * std::sin (2 * pi * 20 * T / k * (std::exp (t / T * k) - 1)); x[(size_t) i * 2] = (float) v; x[(size_t) i * 2 + 1] = (float) (v * 0.5); } return x; }
const std::vector<Material>& materials()
{
    static const auto all = [] { std::vector<Material> r { { "dayan", dayan() }, { "bayan", bayan() }, { "tanpura", tanpura() } }; Sound mix (r[0].x.size()); for (auto& m : r) for (size_t i = 0; i < mix.size(); ++i) mix[i] += m.x[i] * 0.8f; r.push_back ({ "all three", std::move (mix) }); r.push_back ({ "sweep", sweep() }); return r; }(); return all;
}
/** Recordings of whoever runs this, from the middle of each, at 48 kHz. Lossy files often go above full scale, which formats with whole numbers have to cut off. Yosegi counts and says that. It is no question of fidelity, so they are turned down first. */
std::vector<Material> own()
{
    std::vector<Material> r; juce::StringArray places; places.addTokens (juce::SystemStats::getEnvironmentVariable ("YOSEGI_FIXTURES", {}), ";", {}); std::vector<File> files; for (auto& p : places) if (const File f (p.trim()); File::isAbsolutePath (p.trim())) { if (f.isDirectory()) { for (auto& x : f.findChildFiles (File::findFiles, false)) if (isMediaFile (x)) files.push_back (x); } else if (isMediaFile (f)) files.push_back (f); } int n = 0;
    for (auto& f : files) try { const auto p = probe (f, {}); const auto to = tempDir().getChildFile ("own" + String (n++) + ".f32"); const auto s = decode (f, p.info, SR, to, {}, true); const auto part = std::min<int64> (s.frames, SR * 20), from = (s.frames - part) / 2; const auto in = PcmFile::open (s); Sound x ((size_t) part * 2); std::vector<float> L ((size_t) part), R ((size_t) part); in->read (from, (int) part, L.data(), R.data()); for (size_t i = 0; i < L.size(); ++i) { x[i * 2] = L[i]; x[i * 2 + 1] = R[i]; } float top = 1e-9f; for (auto v : x) top = std::max (top, std::abs (v)); for (auto& v : x) v *= 0.8f / top; r.push_back ({ "own " + String (n) + " (" + p.info.codec + ")", std::move (x) }); to.deleteFile(); } catch (const std::exception& e) { printf ("     one file could not be read: %s\n", String::fromUTF8 (e.what()).replace (f.getFileNameWithoutExtension(), "...").toRawUTF8()); } return r;
}

/* ---------- the ruler ---------- */
struct Likeness
{
    int64 shift = 0; /* samples it comes late */ double gain = 0; /* dB */ double noise = -INFINITY; /* what is there besides, in dBFS */ double snr = INFINITY; /* the same against the sound, below `to` */ double band = 0, bandAt = 0; /* the third of an octave that differs most, in dB and Hz */ double balance = 0, width = 0; /* dB between left and right, and between sides and middle */ double late = 0; /* ms, the stroke that moved most */ double hit = 0; /* dB, the stroke whose peak changed most */ int strokes = 0; double lufs = 0, peak = 0;
    String text() const { return "shift " + String (shift) + ", gain " + String (gain, 3) + " dB, noise " + String (noise, 1) + " dBFS, SNR " + String (snr, 1) + " dB, band " + String (band, 3) + " dB at " + String (bandAt, 0) + " Hz, balance " + String (balance, 3) + ", width " + String (width, 3) + ", strokes " + String (strokes) + ": " + String (late, 3) + " ms, " + String (hit, 2) + " dB, loudness " + String (lufs, 3) + " LU, peak " + String (peak, 2) + " dB"; }
};
/** Powers of 1/3 octaves for left, right, middle and sides, and of everything below `to`. */
struct Bands { std::map<int, double> of; double low = 0, L = 0, R = 0, M = 0, S = 0; };
Bands bandsOf (const Sound& x, double to)
{
    constexpr int N = 8192; const FFT fft (N); Bands r; std::vector<double> w ((size_t) N), l ((size_t) N), q ((size_t) N); for (int i = 0; i < N; ++i) w[(size_t) i] = 0.5 - 0.5 * std::cos (2 * pi * i / N);
    // Both sides at once, as the two parts of one complex signal.
    for (size_t at = 0; at + N <= x.size() / 2; at += N / 2) { for (size_t i = 0; i < N; ++i) { l[i] = x[(at + i) * 2] * w[i]; q[i] = x[(at + i) * 2 + 1] * w[i]; } fft.forward (l.data(), q.data()); for (int k = 2; k < N / 2; ++k) { const auto i = (size_t) k, o = (size_t) (N - k); const double hz = (double) k * SR / N, a = (l[i] + l[o]) / 2, b = (q[i] - q[o]) / 2, c = (q[i] + q[o]) / 2, d = (l[o] - l[i]) / 2, p = a * a + b * b + c * c + d * d; if (hz <= to) { r.low += p; r.L += a * a + b * b; r.R += c * c + d * d; r.M += (juce::square (a + c) + juce::square (b + d)) / 2; r.S += (juce::square (a - c) + juce::square (b - d)) / 2; } r.of[(int) std::lround (3 * std::log2 (hz / 1000))] += p; } } return r;
}
double db (double power) { return 10 * std::log10 (std::max (1e-30, power)); }
Likeness compare (const Sound& a, const Sound& b, double to = 20000, double floor = 60 /* dB under the loudest band, where bands are too quiet to matter */, bool moved = false /* the strokes come at other times on purpose */)
{
    Likeness r; const auto n = (int64) std::min (a.size(), b.size()) / 2; auto at = [n] (const Sound& x, int64 i) { return i < 0 || i >= n ? std::pair (0.0, 0.0) : std::pair ((double) x[(size_t) i * 2], (double) x[(size_t) i * 2 + 1]); };
    // Where the steepest second is, both are moved against each other until they fit best. That is done with their slopes, because the highs tell the time better than the lows, and a filter against DC moves only those.
    auto fit = [&] (int64 i, int64 d) { const auto [l, q] = at (a, i); const auto [l0, q0] = at (a, i - 1); const auto [m, o] = at (b, i + d); const auto [m0, o0] = at (b, i + d - 1); return (l - l0) * (m - m0) + (q - q0) * (o - o0) - (juce::square (m - m0) + juce::square (o - o0)) / 2; /* the most where the difference is least */ };
    int64 loud = 0; double most = -1; for (int64 s = 0; s + SR <= n; s += SR / 2) { double e = 0; for (int64 i = s; i < s + SR; ++i) { const auto [l, q] = at (a, i); const auto [l0, q0] = at (a, i - 1); e += juce::square (l - l0) + juce::square (q - q0); } if (e > most) { most = e; loud = s; } } double best = -INFINITY; if (! moved) for (int64 d = -1500; d <= 1500; ++d) { double c = 0; const int step = std::abs (d) < 8 ? 1 : 3; for (int64 i = loud; i < loud + SR; i += step) c += fit (i, d) * step; if (c > best) { best = c; r.shift = d; } }
    double aa = 0, ab = 0, ee = 0; for (int64 i = 0; i < n; ++i) { const auto [l, q] = at (a, i); const auto [m, o] = at (b, i + r.shift); aa += l * l + q * q; ab += l * m + q * o; } const double g = ab / std::max (1e-30, aa); r.gain = moved ? 0 : gainToDb (std::abs (g));
    if (! moved) { Sound d ((size_t) n * 2); for (int64 i = 0; i < n; ++i) { const auto [l, q] = at (a, i); const auto [m, o] = at (b, i + r.shift); d[(size_t) i * 2] = (float) (m - l); d[(size_t) i * 2 + 1] = (float) (o - q); ee += juce::square (m - l) + juce::square (o - q); } r.noise = db (ee / (2.0 * (double) n)); r.snr = db (bandsOf (a, to).low) - db (bandsOf (d, to).low); }
    const auto p = bandsOf (a, to), q = bandsOf (b, to); double top = 0; for (auto& [k, v] : p.of) top = std::max (top, v); for (auto& [k, v] : p.of) { const double hz = 1000 * std::pow (2.0, k / 3.0); if (hz < 30 || hz * 1.13 > to || v < top * std::pow (10, -floor / 10)) continue; const double d = db (q.of.count (k) ? q.of.at (k) : 0) - db (v); if (std::abs (d) > std::abs (r.band)) { r.band = d; r.bandAt = hz; } } r.balance = (db (q.L) - db (q.R)) - (db (p.L) - db (p.R)); if (p.S > p.M * 1e-5) r.width = (db (q.S) - db (q.M)) - (db (p.S) - db (p.M));
    // Each stroke is moved for itself until it fits best, to a part of a sample.
    if (! moved)
    {
        const auto map = mapSound ({ keep (a), 0, n }, SR, {}); auto peakOf = [&] (const Sound& x, int64 s) { double m = 0; for (int64 i = s - 240; i < s + 960; ++i) { const auto [l, w] = at (x, i); m = std::max ({ m, std::abs (l), std::abs (w) }); } return m; };
        for (const auto s : strokesIn (map, 30, 0.08)) { const double m = peakOf (a, s); if (m < 0.02) continue; ++r.strokes; std::array<double, 121> c {}; for (int d = -60; d <= 60; ++d) for (int64 i = s - 240; i < s + 720; ++i) c[(size_t) (d + 60)] += fit (i, r.shift + d); const auto k = (size_t) (std::max_element (c.begin(), c.end()) - c.begin()); double part = 0; if (k > 0 && k + 1 < c.size()) { const double u = c[k - 1], v = c[k], w = c[k + 1]; if (const double bend = u - 2 * v + w; bend < 0) part = 0.5 * (u - w) / bend; } const double ms = 1000 * ((double) k - 60 + part) / SR; if (std::abs (ms) > std::abs (r.late)) r.late = ms; const double e = gainToDb (peakOf (b, s + r.shift) / m); if (std::abs (e) > std::abs (r.hit)) r.hit = e; }
    }
    auto loudness = [] (const Sound& x) { LoudnessMeter m (SR); std::vector<float> L (4096), R (4096); for (size_t i = 0; i < x.size() / 2; i += 4096) { const auto k = std::min<size_t> (4096, x.size() / 2 - i); for (size_t j = 0; j < k; ++j) { L[j] = x[(i + j) * 2]; R[j] = x[(i + j) * 2 + 1]; } m.process (L.data(), R.data(), (int) k); } return m.integrated(); }; r.lufs = loudness (b) - loudness (a); r.peak = truePeakOf (keep (b), {}) - truePeakOf (keep (a), {}); return r;
}
void show (const char* way, const String& what, const Likeness& l) { printf ("     %-22s %-18s %s\n", way, what.toRawUTF8(), l.text().toRawUTF8()); }

Sound through (const Sound& x, const ExportSettings& s) { const auto out = tempDir().getChildFile ("way").withFileExtension (yosegi::format (s.format).ext); encode (keep (x), SR, s, out, {}, true); const auto p = probe (out, {}); const auto f = tempDir().getChildFile ("way.f32"); return load (decode (out, p.info, SR, f, {})); }
ExportSettings as (const char* format, int rate, int bits, int kbit = 320) { ExportSettings s; s.format = format; s.sampleRate = rate; s.bitDepth = bits; s.bitrate = kbit; s.channels = 2; s.dither = bits < 32; return s; }

struct Limits { double noise, snr, band, late, hit, lufs, balance; double floor = 60; };
/** One way with all material. Numbers beside it say what is allowed. */
void way (const char* name, const std::vector<Material>& all, const std::function<Sound (const Sound&)>& f, const Limits& l, double to = 20000)
{
    for (auto& m : all) { const auto r = compare (m.x, f (m.x), to, l.floor); show (name, m.name, r); const bool ok = r.shift == 0 && std::abs (r.gain) <= std::max (0.01, l.lufs) && r.noise <= l.noise && r.snr >= l.snr && std::abs (r.band) <= l.band && std::abs (r.late) <= std::max (0.001, l.late) && std::abs (r.hit) <= l.hit && std::abs (r.lufs) <= l.lufs && std::abs (r.balance) <= l.balance; that (ok, name, m.name + ": " + r.text(), __LINE__); }
}
std::vector<Material> everything() { auto r = materials(); for (auto& m : own()) r.push_back (std::move (m)); return r; }
}

TEST ("fidelity: a mix without changes, played and exported")
{
    const auto all = everything(); for (auto& m : all) { const auto r = rendered (with (keep (m.x)), (int64) m.x.size() / 2); int64 other = 0; for (size_t i = 0; i < m.x.size(); ++i) other += r[i] != m.x[i]; that (other == 0, "the same to the last bit", m.name + ": " + String (other) + " samples differ", __LINE__); }
    // What is left is only what rounding with dither has to leave: a quarter of the square of one step. That is -96.3 dB for 16 bits, and for 24 bits what 32-bit floating point can still hold.
    way ("WAV, 24 bits", all, [] (const Sound& x) { return through (x, as ("wav", SR, 24)); }, { -140, 100, 0.01, 0.0, 0.01, 0.01, 0.01 }); way ("FLAC, 24 bits", all, [] (const Sound& x) { return through (x, as ("flac", SR, 24)); }, { -140, 100, 0.01, 0.0, 0.01, 0.01, 0.01 }); way ("WAV, 16 bits", all, [] (const Sound& x) { return through (x, as ("wav", SR, 16)); }, { -96, 40, 1.0, 0.03, 0.1, 0.02, 0.02 }); way ("WAV, 32 bits", all, [] (const Sound& x) { return through (x, as ("wav", SR, 32)); }, { -200, 150, 0.0001, 0, 0.0001, 0.0001, 0.0001 });
}
TEST ("fidelity: changing the rate and coming back")
{
    // The filter for 44.1 kHz lets everything pass up to 20.1 kHz, so it is compared up to 19 kHz. A stroke whose attack reaches higher loses that part of it. The sweep passes the edge while it is being looked at, which is why 80 dB have to do. Everything else keeps more than 100.
    const auto all = everything(); way ("44.1 kHz and back", all, [] (const Sound& x) { return through (x, as ("wav", 44100, 32)); }, { -30, 80, 0.02, 0.01, 1.5, 0.05, 0.01 }, 19000); way ("96 kHz and back", all, [] (const Sound& x) { return through (x, as ("wav", 96000, 32)); }, { -40, 90, 0.02, 0.01, 1.0, 0.02, 0.01 }, 19000);
}
TEST ("fidelity: lossy formats keep time, level and balance")
{
    // An encoder adds noise where nobody should hear it, so there is no useful limit for it here, and bands far below the loudest are left to it. This does not say how it sounds. It says that nothing comes early or late, gets louder, or moves to the side.
    const auto all = everything(); way ("MP3, 320 kbit/s", all, [] (const Sound& x) { return through (x, as ("mp3", SR, 32, 320)); }, { 0, 15, 0.5, 0.1, 3, 0.1, 0.1, 30 }, 16000); way ("AAC, 256 kbit/s", all, [] (const Sound& x) { return through (x, as ("aac", SR, 32, 256)); }, { 0, 15, 0.5, 0.1, 3, 0.1, 0.1, 30 }, 16000); way ("Opus, 256 kbit/s", all, [] (const Sound& x) { return through (x, as ("opus", SR, 32, 256)); }, { 0, 15, 0.5, 0.1, 3, 0.1, 0.1, 30 }, 16000);
}
TEST ("fidelity: what is heard while it plays is what is exported")
{
    // Blocks of any size, as sound cards ask for them, against the renderer, with everything in between that has a memory.
    const auto a = keep (materials()[3].x), b = keep (materials()[1].x); Project p; auto t = trackOf (a), u = trackOf (b); t.id = "t"; u.id = "u"; t.effects = { makeEffect (FxType::eq), makeEffect (FxType::compressor), makeEffect (FxType::limiter) }; t.volumeDb = -3; t.pan = 0.2; u.effects = { makeEffect (FxType::delay), makeEffect (FxType::reverb) }; p.add (std::move (t)); p.add (std::move (u)); const int64 n = SR * 7; const auto offline = rendered (p, n);
    for (int kind = 0; kind < 4; ++kind)
    {
        Engine e (SR); e.setProject (p); Player play (e); play.play(); play.seek (0); std::minstd_rand r (3); Sound live; std::vector<float> L (4096), R (4096); int64 at = play.outputFrame(); while ((int64) live.size() / 2 < n) { const int m = kind == 0 ? 480 : kind == 1 ? 64 : kind == 2 ? 2048 : 1 + (int) (r() % 1500); play.render (L.data(), R.data(), m); for (int i = 0; i < m && (int64) live.size() / 2 < n; ++i, ++at) if (at >= 0) { live.push_back (L[(size_t) i]); live.push_back (R[(size_t) i]); } }
        // The start fades in over some samples, so that it does not click.
        double worst = 0; int64 where = 0; for (int64 i = 2400; i < n; ++i) for (int c = 0; c < 2; ++c) if (const double d = std::abs ((double) live[(size_t) (i * 2 + c)] - offline[(size_t) (i * 2 + c)]); d > worst) { worst = d; where = i; } const char* names[] { "480", "64", "2048", "any size" }; printf ("     blocks of %-9s differ by at most %.1f dBFS (at %.2f s)\n", names[kind], gainToDb (worst), (double) where / SR); that (gainToDb (worst) < -110, "played and exported", String (names[kind]) + ": " + String (gainToDb (worst), 1) + " dBFS at " + String ((double) where / SR, 3), __LINE__);
    }
}
TEST ("fidelity: a painted edit ends where it was painted")
{
    for (auto& m : everything())
    {
        auto x = m.x; const auto n = (int64) x.size() / 2; if (n < SR * 5) continue; SpectralEdit e; e.start = SR * 2; e.end = SR * 3; e.low = 1000; e.high = 2000; e.gainDb = -40; e.fftSize = 2048; applyEdit (x.data(), 2, n, SR, e); int64 outside = 0; for (int64 i = 0; i < n; ++i) if (i < e.start || i >= e.end) outside += x[(size_t) i * 2] != m.x[(size_t) i * 2] || x[(size_t) i * 2 + 1] != m.x[(size_t) i * 2 + 1];
        auto cut = [] (const Sound& s) { return Sound (s.begin() + SR * 4 + SR / 5, s.begin() + SR * 6 - SR / 5); }; const auto was = bandsOf (cut (m.x), 20000), now = bandsOf (cut (x), 20000); auto change = [&] (int k) { return db (now.of.count (k) ? now.of.at (k) : 0) - db (was.of.count (k) ? was.of.at (k) : 0); }; double top = 0; for (auto& [k, v] : was.of) top = std::max (top, v); double far = 0; for (int k = -12; k <= 12; ++k) if ((k <= -3 || k >= 6) && was.of.count (k) && was.of.at (k) > top * 1e-6) far = std::max (far, std::abs (change (k))); double step = 0; for (const int64 i : { e.start, e.end }) for (int c = 0; c < 2; ++c) step = std::max (step, std::abs ((double) (x[(size_t) (i * 2 + c)] - x[(size_t) (i * 2 + c - 2)]) - (m.x[(size_t) (i * 2 + c)] - m.x[(size_t) (i * 2 + c - 2)])));
        printf ("     %-18s %lld samples changed outside, %.1f dB inside, %.2f dB an octave away, a step of %.1f dBFS at the ends\n", m.name.toRawUTF8(), (long long) outside, change (2), far, gainToDb (step)); that (outside == 0 && far < 0.3 && gainToDb (step) < -50 && (was.of.at (2) < top * 1e-5 || change (2) < -15), "a painted edit", m.name + ", outside " + String (outside) + ", inside " + String (change (2), 1) + ", away " + String (far, 2) + ", step " + String (gainToDb (step), 1), __LINE__);
    }
}
TEST ("fidelity: slower, faster and higher, with every stroke in its place")
{
    for (auto& m : everything())
    {
        if (m.name == "sweep") continue; /* it is somewhere else before a window of the vocoder is over */ const auto src = keep (m.x); const auto map = mapSound ({ src, 0, src.frames }, SR, {}); std::vector<int64> first = strokesIn (map, 30, 0.08); const auto was = bandsOf (m.x, 16000);
        for (const auto& [speed, semi] : std::initializer_list<std::pair<double, double>> { { 0.8, 0 }, { 1.25, 0 }, { 1, 2 }, { 1, -3 } })
        {
            Recipe r; r.speed = speed; r.semitones = semi; const auto y = load (renderRecipe (src, SR, r, {}).first); const auto out = keep (y); const auto after = strokesIn (mapSound ({ out, 0, out.frames }, SR, {}), 30, 0.08); int hit = 0; double worst = 0, sum = 0; for (auto s : first) { const double want = (double) s / speed; double near_ = 1e9; for (auto k : after) near_ = std::min (near_, std::abs ((double) k - want)); if (near_ < SR * 0.02) { ++hit; worst = std::max (worst, near_); sum += near_; } } const auto l = compare (m.x, y, 16000, 60, true);
            printf ("     %-18s %.2f x, %+.0f semitones: %d of %d strokes found, on average %.2f ms off, at most %.1f ms, loudness %+.2f LU, balance %+.3f dB, width %+.2f dB\n", m.name.toRawUTF8(), speed, semi, hit, (int) first.size(), hit ? 1000 * sum / hit / SR : 0, 1000 * worst / SR, l.lufs, l.balance, l.width); // Overlapping pieces whose phases do not agree lose some level, sustained sound the most. That is known, and docs/FIDELITY.md says what could be done. It must not get worse.
            const bool drone = m.name == "tanpura", glide = m.name == "bayan"; that (std::llabs (out.frames - (int64) std::llround ((double) src.frames / speed)) <= 1 && std::abs (l.balance) < 0.3 && l.lufs < 0.5 && l.lufs > (drone ? -2.5 : -1.5) && l.width > -1.5 && l.width < 0.5 && (drone || m.name.startsWith ("own") || (hit >= (int) first.size() * (glide ? 5 : 9) / 10 && 1000 * sum / std::max (1, hit) / SR < 1.5)), "stretched", m.name + " " + String (speed) + "x " + String (semi) + ": " + String (hit) + " of " + String ((int) first.size()) + ", " + l.text(), __LINE__);
        }
    }
}
namespace
{
/** What the others do not have: a voice with vibrato and breath, hits of a drum kit, and the same music very quiet. */
std::vector<Material> forStretching()
{
    auto r = everything(); std::erase_if (r, [] (auto& m) { return m.name == "sweep"; }); std::minstd_rand g (11); std::uniform_real_distribution<double> u (-1, 1);
    Sound voice (SR * seconds * 2); double ph = 0, low = 0; for (int64 i = 0; i < SR * seconds; ++i) { const double t = (double) i / SR, f = 220 * std::pow (2.0, (std::floor (t) - 3) / 12 + 0.03 * std::sin (2 * pi * 5.5 * t)), word = std::pow (std::abs (std::sin (pi * t * 1.5)), 0.5); ph += 2 * pi * f / SR; double v = 0; for (int h = 1; h <= 24; ++h) { const double at = h * f; v += std::sin (h * ph) / h * (std::exp (-std::pow ((at - 600) / 350, 2)) + 0.6 * std::exp (-std::pow ((at - 1700) / 500, 2)) + 0.25 * std::exp (-std::pow ((at - 2900) / 700, 2)) + 0.05); } low += 0.2 * (u (g) - low); v = 0.55 * word * v + 0.01 * low; voice[(size_t) i * 2] = (float) v; voice[(size_t) i * 2 + 1] = (float) (v * 0.98 + 0.004 * u (g)); } r.push_back ({ "voice", std::move (voice) });
    Sound kit (SR * seconds * 2); for (int k = 0; k < seconds * 4; ++k) { const auto at = (int64) (k * 0.25 * SR) + 2000; const bool kick = k % 4 == 0, snare = k % 4 == 2; double p2 = 0; for (int64 i = 0; i < SR / 5 && at + i < SR * seconds; ++i) { const double t = (double) i / SR; p2 += 2 * pi * (50 + 120 * std::exp (-t * 40)) / SR; const double v = kick ? 0.8 * std::sin (p2) * std::exp (-t * 14) : snare ? (0.5 * u (g) + 0.3 * std::sin (2 * pi * 190 * t)) * std::exp (-t * 22) : 0.15 * u (g) * std::exp (-t * 70); kit[(size_t) (at + i) * 2] += (float) (v * (kick ? 1 : 0.8)); kit[(size_t) (at + i) * 2 + 1] += (float) v; } } r.push_back ({ "drum kit", std::move (kit) });
    for (auto& m : r) if (m.name == "all three") { auto q = m.x; for (auto& v : q) v *= 0.003f; r.push_back ({ "all three, -50 dB", std::move (q) }); break; } return r;
}
double loudnessOf (const Sound& x) { LoudnessMeter m (SR); std::vector<float> L (4096), R (4096); for (size_t i = 0; i < x.size() / 2; i += 4096) { const auto k = std::min<size_t> (4096, x.size() / 2 - i); for (size_t j = 0; j < k; ++j) { L[j] = x[(i + j) * 2]; R[j] = x[(i + j) * 2 + 1]; } m.process (L.data(), R.data(), (int) k); } return m.integrated(); }
}
TEST ("fidelity: stretching that keeps the level")
{
    // Against the recording, without and with the correction.
    for (auto& m : forStretching())
    {
        const auto src = keep (m.x); const double was = loudnessOf (m.x), top = truePeakOf (src, {}); const auto first = strokesIn (mapSound ({ src, 0, src.frames }, SR, {}), 30, 0.08);
        for (const auto& [speed, semi] : std::initializer_list<std::pair<double, double>> { { 0.5, 0 }, { 0.8, 0 }, { 1.25, 0 }, { 2, 0 }, { 1, 2 }, { 1, -3 } })
        {
            std::array<double, 2> level {}, peak {}, hit {}, side {}; std::array<int64, 2> frames {}; for (bool even : { false, true })
            {
                Recipe r; r.speed = speed; r.semitones = semi; r.even = even; const auto out = renderRecipe (src, SR, r, {}).first; const auto y = load (out); const auto e = (size_t) even; level[e] = loudnessOf (y) - was; peak[e] = truePeakOf (out, {}); frames[e] = out.frames;
                /* the highs of the first milliseconds, taken from the slope: the peak itself depends on where a bass happens to be in its wave */ auto attack = [] (const Sound& x, double at) { double v = 0; for (auto i = (int64) at - SR / 500; i < (int64) at + SR / 150; ++i) if (i >= 1 && (size_t) i * 2 + 1 < x.size()) for (size_t c = 0; c < 2; ++c) { const double d = x[(size_t) i * 2 + c] - x[(size_t) i * 2 + c - 2]; v += d * d; } return std::sqrt (v); }; double change = 0; int n = 0; for (auto s : first) if (const double a = attack (m.x, (double) s), b = attack (y, (double) s / speed); a > 1e-5 && b > 0) { change += gainToDb (b / a); ++n; } hit[e] = n ? change / n : 0;
                double l = 0, rr = 0, l0 = 0, r0 = 0; for (size_t i = 0; i + 1 < y.size(); i += 2) { l += y[i] * y[i]; rr += y[i + 1] * y[i + 1]; } for (size_t i = 0; i + 1 < m.x.size(); i += 2) { l0 += m.x[i] * m.x[i]; r0 += m.x[i + 1] * m.x[i + 1]; } side[e] = gainToDb (std::sqrt (l / rr)) - gainToDb (std::sqrt (l0 / r0));
            }
            printf ("     %-18s %.2f x, %+.0f semitones: loudness %+.2f and %+.2f LU, true peak %+.2f and %+.2f dB, attacks %+.2f and %+.2f dB, balance %+.3f and %+.3f dB\n", m.name.toRawUTF8(), speed, semi, level[0], level[1], peak[0] - top, peak[1] - top, hit[0], hit[1], side[0], side[1]);
            const auto where = m.name + " " + String (speed) + "x " + String (semi) + ": " + String (level[0], 2) + " and " + String (level[1], 2) + " LU, peak " + String (peak[1] - top, 2) + ", before " + String (peak[0] - top, 2);
            that (frames[0] == frames[1] && frames[1] == (int64) std::llround ((double) src.frames / speed), "as long as it should be", where, __LINE__);
            // Strokes that follow each other faster are louder all together, and slower ones quieter, because each of them stays as it is. Only what is sustained has to be as loud as it was.
            const bool strokes = m.name == "dayan" || m.name == "bayan" || m.name == "drum kit" || m.name.startsWith ("own"); that (strokes ? level[1] > level[0] - 0.1 && level[1] < std::max (level[0], 0.0) + 0.7 : std::abs (level[1]) < 0.9 /* 0.75 for a voice at twice the speed, 0.55 at most for everything else */, "as loud as the recording", where, __LINE__);
            that (peak[1] < std::max (top, peak[0]) + 0.45 /* between two samples, for hits of noise. No sample is higher */, "no peak is higher for it", where, __LINE__); that (m.name == "tanpura" /* it has none */ || std::abs (hit[1]) < std::abs (hit[0]) + 0.35, "attacks stay as they are", where + ", attacks " + String (hit[0], 2) + " and " + String (hit[1], 2), __LINE__); that (std::abs (side[1]) < std::abs (side[0]) + 0.05, "the balance too", where + ", balance " + String (side[1], 3), __LINE__);
        }
    }
    // Silence stays silence, and what is as short as a click is no trouble.
    for (int64 n : { (int64) SR * 2, (int64) 3000, (int64) 10 }) { const auto quiet = makeSource (n, 2, [] (int64, int) { return 0.f; }), click = makeSource (n, 1, [] (int64 i, int) { return i == 5 ? 0.9f : 0.f; }); Recipe r; r.speed = 0.7; r.even = true; for (auto& x : { quiet, click }) { const auto y = load (renderRecipe (x, SR, r, {}).first); float top = 0; bool fine = true; for (auto v : y) { fine &= std::isfinite (v); top = std::max (top, std::abs (v)); } that (fine && (x == quiet ? top == 0 : top > 0.3f && top < 1), "short and silent", String (n) + ": " + String (top, 3), __LINE__); } }
    // Clips from before keep their sound: without the word, nothing is different, and a project that does not know it does not say it.
    CHECK (! Clip().evenLevel && ! Recipe().even); { Project p; auto t = trackOf (makeSource (100, 1, [] (int64, int) { return 0.1f; })); t.clips[0].speed = 0.5; t.clips[0].evenLevel = true; p.add (t); auto v = toVar (p); CHECK (projectFrom (v).tracks[0]->clips[0].evenLevel); v["tracks"][0]["clips"][0].getDynamicObject()->removeProperty ("evenLevel"); CHECK (! projectFrom (v).tracks[0]->clips[0].evenLevel && projectFrom (v).tracks[0]->clips[0].speed == 0.5); }
}
TEST ("fidelity: two meters for the true peak, and why they disagree")
{
    // The strict ceiling is judged by a filter of 128 taps at eight points between two samples. FFmpeg looks at four with a shorter filter, and never sees more than ours by more than its own ripple.
    double most = -100, least = 100; for (auto& m : everything()) { const auto s = keep (m.x); const double ours = truePeakOf (s, {}); const auto t = runTool ({ toolPath ("ffmpeg"), "-hide_banner", "-nostdin", "-nostats", "-f", "f32le", "-ar", String (SR), "-ac", "2", "-i", s.path, "-af", "ebur128=peak=true:framelog=quiet", "-f", "null", "-" }, {}).fromLastOccurrenceOf ("True peak:", false, false).fromFirstOccurrenceOf ("Peak:", false, false).trimStart().getDoubleValue(); most = std::max (most, ours - t); least = std::min (least, ours - t); printf ("     %-18s ours %.2f dBTP, FFmpeg %.1f dBTP\n", m.name.toRawUTF8(), ours, t); } that (least > -0.15 && most < 1.0, "the difference", String (least, 2) + " to " + String (most, 2) + " dB", __LINE__);
    for (auto& m : everything()) { Project p = with (keep (m.x)); Render r (p); const auto to = tempDir().getChildFile ("loud.f32"); const auto n = (int64) m.x.size() / 2; bounceToFile (r, 0, n, to, std::pair (-12.0, -1.0)); const Source s { to.getFullPathName(), n, 2 }; Ceiling c; c.db = -1; c.strict = true; auto e = as ("wav", 44100, 16); const auto out = tempDir().getChildFile ("strict.wav"); const auto k = underCeiling (c, [&] (double limiter, double down, const Job& j) { Render q (p); bounceToFile (q, 0, n, to, std::pair (-12.0 - down, limiter)); return encode (s, SR, e, out, j, true); }, {}); const auto info = probe (out, {}); const auto f = tempDir().getChildFile ("strict.f32"); const double peak = truePeakOf (decode (out, info.info, info.info.sampleRate, f, {}), {}); printf ("     %-18s at -12 LUFS and 44.1 kHz with a strict ceiling: %.3f dBTP\n", m.name.toRawUTF8(), peak); that (peak <= -1 + ceilingTolerance + 0.001, "a strict ceiling", m.name + ": " + String (peak, 3), __LINE__); (void) k; }
}
