#include "Helpers.h"
#include <juce_audio_basics/juce_audio_basics.h>
using namespace yosegi; using namespace yosegi::test;

/** Every effect with every one of its settings, tried with signals whose answer is known: silence, impulses, tones, sweeps and noise. What is special about each effect is in fx.cpp. */
namespace
{
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
using Sound = std::vector<float>; // interleaved
/** All that come with Yosegi and change sound, each as it is when it is added. */
std::vector<Effect> effects()
{
    static const auto room = makeSource (SR / 3, 2, noise (0.1, 3)); std::vector<Effect> r;
    for (auto& f : allSpecs()) if (f.type != FxType::plugin && f.type != FxType::synth && f.type != FxType::sampler) { auto e = makeEffect (f.type); if (f.type == FxType::room) e.impulse = room; r.push_back (e); } return r;
}
String nameOf (const Effect& e) { return spec (e.type).label; }
/** Runs an effect alone over a sound, in blocks of the sizes that are asked for. Before each block `change` may give it new settings. */
Sound run (const Effect& e, const Sound& x, const std::function<int (int)>& sizes = {}, const std::function<void (Processor&, int64)>& change = {}, int rate = SR)
{
    const juce::ScopedNoDenormals fast; auto p = makeProcessor (e.type, rate); p->update (FxParams (e, rate)); p->reset(); Sound y (x.size()); float L[kBlock], R[kBlock]; const auto n = (int64) x.size() / 2;
    for (int64 at = 0, k = 0; at < n; ++k)
    {
        const int m = (int) std::min<int64> (sizes ? sizes ((int) k) : kBlock, n - at); if (change) change (*p, at); for (int i = 0; i < m; ++i) { L[i] = x[(size_t) (at + i) * 2]; R[i] = x[(size_t) (at + i) * 2 + 1]; }
        p->process (L, R, m, L, R); for (int i = 0; i < m; ++i) { y[(size_t) (at + i) * 2] = L[i]; y[(size_t) (at + i) * 2 + 1] = R[i]; } at += m;
    }
    return y;
}
Sound from (int64 frames, const Fn& f) { Sound x; for (int64 i = 0; i < frames; ++i) for (int c = 0; c < 2; ++c) x.push_back (f (i, c)); return x; }
double peak (const Sound& x, size_t a = 0) { double m = 0; for (size_t i = a; i < x.size(); ++i) m = std::max (m, (double) std::abs (x[i])); return m; }
bool finite (const Sound& x) { return std::all_of (x.begin(), x.end(), [] (float v) { return std::isfinite (v); }); }
/** Strokes, a tone and a little noise: something that moves every detector. */
Sound music (int64 frames) { auto n = noise (0.02, 7); return from (frames, [n] (int64 i, int c) { const double t = (double) (i % 12000) / SR; return (float) (0.5 * std::sin (2 * pi * 180 * t) * std::exp (-t * 12) + 0.12 * std::sin (0.031 * (double) i + c)) + n (i, c); }); }
/** Sweeps from 20 Hz to 20 kHz within so many frames. */
Fn sweep (int64 frames, double amp) { return [=] (int64 i, int) { const double T = (double) frames / SR, t = (double) i / SR, k = std::log (1000.0); return (float) (amp * std::sin (2 * pi * 20 * T / k * (std::exp (t / T * k) - 1))); }; }
}

TEST ("signals: every effect sounds the same whatever the size of the blocks")
{
    const auto x = music (SR * 2); for (auto& e : effects())
    {
        const auto whole = run (e, x); double worst = -240; String where; for (int size : { 1, 7, 64 })
        {
            const auto y = run (e, x, [size] (int) { return size; }); double d = 0; for (size_t i = 0; i < x.size(); ++i) d = std::max (d, (double) std::abs (whole[i] - y[i])); if (gainToDb (d) > worst) { worst = gainToDb (d); where = "blocks of " + String (size); }
        }
        const auto mixed = run (e, x, [] (int k) { return 1 + (k * 37) % kBlock; }); double d = 0; for (size_t i = 0; i < x.size(); ++i) d = std::max (d, (double) std::abs (whole[i] - mixed[i])); if (gainToDb (d) > worst) { worst = gainToDb (d); where = "blocks of every size"; }
        printf ("     %-22s %7.1f dBFS at most, %s\n", nameOf (e).toRawUTF8(), worst, where.toRawUTF8()); that (worst < -60, "the same", nameOf (e) + ": " + String (worst, 1) + " dBFS, " + where, __LINE__);
    }
}
TEST ("signals: no setting makes an effect lose its numbers")
{
    // The lowest, the middle and the highest value of each setting, with all signals one after the other, much too loud at the end.
    Sound x; auto add = [&] (const Sound& s) { x.insert (x.end(), s.begin(), s.end()); }; add (from (2000, [] (int64 i, int) { return i == 100 ? 1.f : 0.f; })); add (from (SR / 2, sweep (SR / 2, 0.9))); add (from (SR / 8, noise (0.8, 3))); add (from (SR / 8, [] (int64 i, int c) { return (i / 40 + c) % 2 ? 1.f : -1.f; })); add (from (4000, [] (int64, int) { return 0.f; })); add (from (SR / 8, [] (int64 i, int) { return 8.f * (float) std::sin (0.05 * (double) i); })); add (from (SR / 4, [] (int64, int) { return 0.f; }));
    int tried = 0; for (auto& e : effects()) for (size_t k = 0; k < spec (e.type).params.size(); ++k)
    {
        const auto& q = spec (e.type).params[k]; for (const double v : { q.min, (q.min + q.max) / 2, q.max }) { auto one = e; one.params[k] = v; ++tried; const auto y = run (one, x); that (finite (y) && peak (y) < (e.type == FxType::gain ? 8 * 252 : 200), "numbers, and not too large", nameOf (e) + ", " + q.key + " " + String (v) + ": up to " + String (peak (y), 1), __LINE__); }
    }
    printf ("     %d settings\n", tried);
}
TEST ("signals: silence stays silence, and what rings on comes to an end")
{
    const auto none = from (SR, [] (int64, int) { return 0.f; }); Sound x = music (SR); x.resize ((size_t) SR * 2 * 12); // eleven seconds of nothing after it
    for (auto& e : effects())
    {
        const double quiet = gainToDb (peak (run (e, none))); that (quiet < -90, "nothing out of nothing", nameOf (e) + ": " + String (quiet, 1) + " dBFS", __LINE__);
        const auto y = run (e, x); const double after = gainToDb (peak (y, (size_t) SR * 2 * 11)); that (after < -60, "it ends", nameOf (e) + ": " + String (after, 1) + " dBFS after ten seconds", __LINE__);
        // Numbers so small that a processor needs a hundred times as long for them must not pile up in what remains. Nine of ten blocks have to be quick: an average would also count the moments in which the computer does something else.
        auto p = makeProcessor (e.type, SR); p->update (FxParams (e, SR)); p->reset(); float L[kBlock], R[kBlock]; const juce::ScopedNoDenormals fast; auto time = [&] (const Sound& s, size_t from_, int blocks) { std::vector<double> us; for (int b = 0; b < blocks; ++b) { const auto t = std::chrono::steady_clock::now(); for (size_t i = 0; i < (size_t) kBlock; ++i) { L[i] = s[from_ + ((size_t) b * kBlock + i) * 2]; R[i] = s[from_ + ((size_t) b * kBlock + i) * 2 + 1]; } p->process (L, R, kBlock, L, R); us.push_back (std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t).count()); } std::sort (us.begin(), us.end()); return us[us.size() * 9 / 10]; };
        // Such numbers make it slow each time. A computer that others use as well makes it slow now and then, and all of this takes some hundredths of a second. So it is measured up to three times, and one good time is enough.
        double loud = 0, still = 0; for (int turn = 0; turn < 3; ++turn) { p->reset(); loud = time (x, 0, SR / kBlock); time (x, (size_t) SR * 2, SR * 6 / kBlock); still = time (x, (size_t) SR * 2 * 8, SR * 3 / kBlock); if (still < std::max (loud, 0.1) * 4 + 20) break; } that (still < std::max (loud, 0.1) * 4 + 20 || watchedBuild, "no slower in silence", nameOf (e) + ": " + String (loud, 1) + " and " + String (still, 1) + " us for a block", __LINE__);
    }
}
TEST ("signals: settings change without a click")
{
    // A low tone passes while each setting jumps from one end to the other, which is the worst that a preset, a curve or a click can do. A click is sound far above the tone that was not there before and is not there afterwards.
    const auto x = from (SR, [] (int64 i, int) { return 0.4f * (float) std::sin (2 * pi * 110 * (double) i / SR); }); struct Found { double db; String what; }; std::vector<Found> found; int tried = 0;
    auto look = [&] (const Effect& a, const Effect& b, const String& name)
    {
        ++tried; bool done = false; const auto y = run (a, x, {}, [&] (Processor& p, int64 at) { if (! done && at >= SR / 2) { done = true; p.update (FxParams (b, SR)); } });
        // The second difference grows with the square of the frequency, so the tone itself leaves next to nothing in it. It is taken against how loud the result is.
        auto rough = [&] (int64 from_, int64 to) { double m = 0; for (int64 i = from_; i < to; ++i) for (size_t c = 0; c < 2; ++c) m = std::max (m, std::abs ((double) y[(size_t) i * 2 + c] - 2.0 * y[(size_t) (i - 1) * 2 + c] + y[(size_t) (i - 2) * 2 + c])); return m; };
        const double loud = std::max (0.4, peak (y)), steady = gainToDb (std::max (rough (SR / 4, SR / 2 - 200), rough (SR * 7 / 8, SR)) / loud), jump = gainToDb (rough (SR / 2 - 100, SR * 3 / 4) / loud); if (jump > std::max (-34.0, steady + 6)) found.push_back ({ jump, name + ": " + String (jump, 1) + " dB, steady " + String (steady, 1) });
    };
    for (auto& e : effects()) for (size_t k = 0; k < spec (e.type).params.size(); ++k)
    {
        const auto& q = spec (e.type).params[k]; const String key (q.key); if (! q.options.empty()) continue; if ((e.type == FxType::gate && key == "threshold") || (e.type == FxType::compressor && key == "attack") /* they act at the speed that is set */ || (e.type == FxType::delay && key == "time") /* the tape is wound */) continue; // the others are another kind of something, and not more or less of it
        auto low = e, high = e; low.params[k] = q.min; high.params[k] = q.max; look (low, high, nameOf (e) + ", " + q.key + " up"); look (high, low, nameOf (e) + ", " + q.key + " down");
    }
    for (auto type : { BandType::bell, BandType::lowShelf, BandType::highShelf, BandType::highPass, BandType::lowPass, BandType::notch }) for (int what : { 0, 1, 2 })
    {
        auto low = makeEffect (FxType::eq); low.bands.resize (1); low.bands[0].id = 1; low.bands[0].type = type; low.bands[0].on = true; low.bands[0].freq = 1000; low.bands[0].gain = 6; low.bands[0].q = 1; auto high = low; if (what == 0) { low.bands[0].freq = 50; high.bands[0].freq = 10000; } if (what == 1) { low.bands[0].gain = -12; high.bands[0].gain = 12; } if (what == 2) { low.bands[0].q = 0.3; high.bands[0].q = 8; }
        const String name = "EQ, " + String (bandLabel (type)) + (what == 0 ? ", frequency" : what == 1 ? ", gain" : ", Q"); look (low, high, name + " up"); look (high, low, name + " down");
    }
    std::sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.db > b.db; }); for (auto& f : found) printf ("     %s\n", f.what.toRawUTF8()); printf ("     %d jumps\n", tried); that (found.empty(), "no click", String ((int) found.size()), __LINE__);
}
TEST ("signals: gain, panning and sums are exact")
{
    // An impulse says where and how loud, for each way through a strip.
    const auto hit = makeSource (SR, 2, [] (int64 i, int c) { return i == 1000 ? (c ? -0.25f : 0.5f) : 0.f; }); auto strip = [&] (double db, double pan) { Project p; auto t = trackOf (hit); t.volumeDb = db; t.pan = pan; p.add (t); return bounce (p, 0, 4000); };
    for (double db : { 0.0, -6.0, 12.0, -40.0 }) for (double pan : { 0.0, -1.0, -0.5, 0.5, 1.0 })
    {
        const auto a = strip (db, pan); const double g = dbToGain (db), l = pan > 0 ? std::cos (pan * pi / 2) : 1, r = pan < 0 ? std::cos (pan * pi / 2) : 1; double rest = 0; for (int64 i = 0; i < a.frames(); ++i) if (i != 1000) rest = std::max ({ rest, (double) std::abs (a.at (i)), (double) std::abs (a.at (i, 1)) });
        that (std::abs (a.at (1000) - 0.5 * g * l) < 1e-6 && std::abs (a.at (1000, 1) + 0.25 * g * r) < 1e-6 && rest == 0, "one sample, at its place, with its sign", String (db) + " dB, " + String (pan) + ": " + String (a.at (1000), 7) + " " + String (a.at (1000, 1), 7), __LINE__);
    }
    // Two of the same add up to twice of it, and one against its opposite to nothing, however many strips and buses are in between.
    { Project p; const auto n = makeSource (SR / 2, 2, noise (0.3, 5)), m = makeSource (SR / 2, 2, [f = noise (0.3, 5)] (int64 i, int c) { return -f (i, c); }); auto b = makeTrack ("bus", 2, Track::Kind::bus); b.id = "bus"; auto t = trackOf (n), u = trackOf (m); u.output = "bus"; p.add (t); p.add (u); p.add (b); const auto a = bounce (p, 0, SR / 2); double left = 0; for (auto v : a.x) left = std::max (left, (double) std::abs (v)); that (left == 0, "opposites cancel to the last bit", String (gainToDb (left), 1), __LINE__); }
    // Curves for volume and panning are where they belong, in the middle of a block as well.
    { const auto one = makeSource (SR, 2, [] (int64, int) { return 0.5f; }); Project p; auto t = trackOf (one); t.volume = { { 10000, 0 }, { 30000, -24 } }; p.add (t); const auto a = bounce (p, 0, SR); double worst = 0; for (int64 i = 0; i < SR; ++i) { const double want = 0.5 * dbToGain (i <= 10000 ? 0 : i >= 30000 ? -24 : -24.0 * (double) (i - 10000) / 20000); worst = std::max (worst, std::abs (gainToDb (a.at (i) / want))); } that (worst < 0.05 /* between two blocks the gain goes in a straight line */, "a curve, sample by sample", String (worst, 4) + " dB", __LINE__); }
}
TEST ("signals: a sound card with another rate gets the same sound")
{
    // The way that Audio takes when the card runs at another rate than the project: JUCE's interpolator, block after block. A tone has to come out as the same tone, and nothing else.
    for (auto [project, card] : { std::pair (48000, 44100), std::pair (44100, 48000), std::pair (48000, 96000), std::pair (96000, 48000) }) for (double hz : { 100.0, 1000.0, 10000.0, 18000.0 })
    {
        juce::WindowedSincInterpolator r; const double ratio = (double) project / card; std::vector<float> in ((size_t) project * 2 + 4096), out ((size_t) card); for (size_t i = 0; i < in.size(); ++i) in[i] = 0.5f * (float) std::sin (2 * pi * hz * (double) i / project); size_t at = 0; for (size_t done = 0; done < out.size();) { const int m = (int) std::min<size_t> (480, out.size() - done); at += (size_t) r.process (ratio, in.data() + at, out.data() + done, m); done += (size_t) m; }
        // The best fitting tone is taken out. What is left is noise and distortion.
        const size_t a = 4000, b = out.size(); double ss = 0, cc = 0, sc = 0, xs = 0, xc = 0; for (size_t i = a; i < b; ++i) { const double w = 2 * pi * hz * (double) i / card, s = std::sin (w), c = std::cos (w); ss += s * s; cc += c * c; sc += s * c; xs += out[i] * s; xc += out[i] * c; } const double det = std::max (1e-9, ss * cc - sc * sc), A = (xs * cc - xc * sc) / det, B = (xc * ss - xs * sc) / det; double left = 0; for (size_t i = a; i < b; ++i) { const double w = 2 * pi * hz * (double) i / card; left += juce::square (out[i] - A * std::sin (w) - B * std::cos (w)); }
        const double level = gainToDb (std::hypot (A, B) / 0.5), snr = gainToDb (std::hypot (A, B) / std::sqrt (2.0)) - gainToDb (std::sqrt (left / (double) (b - a))); printf ("     %d to %d Hz, a tone of %5.0f Hz: %+.3f dB, %.1f dB above everything else\n", project, card, hz, level, snr); that (std::abs (level) < 0.1 && snr > 60, "the same tone", String (project) + " to " + String (card) + ", " + String (hz) + " Hz: " + String (level, 3) + " dB, " + String (snr, 1), __LINE__);
    }
}
