#include "Helpers.h"
#include "core/Convert.h"
#include "core/Inspect.h"

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** Peaks as they are in the finished file, not as they were on the way there. */
namespace
{
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
File folder() { auto d = tempDir().getChildFile ("peaks"); d.createDirectory(); return d; }
File wavOf (const String& name, const Source& s, int rate = SR) { const auto f = folder().getChildFile (name); runTool ({ toolPath ("ffmpeg"), "-v", "error", "-y", "-f", "f32le", "-ar", String (rate), "-ac", String (s.channels), "-i", s.path, "-c:a", "pcm_f32le", f.getFullPathName() }, {}); return f; }
/** Integrated loudness and true peak, from a meter that is not ours. */
std::pair<double, double> heard (const File& f) { const auto t = runTool ({ toolPath ("ffmpeg"), "-hide_banner", "-nostdin", "-nostats", "-i", f.getFullPathName(), "-map", "0:a:0", "-af", "ebur128=peak=true:framelog=quiet", "-f", "null", "-" }, {}).fromLastOccurrenceOf ("Summary:", false, false); auto v = [&t] (const char* n) { return t.fromFirstOccurrenceOf (n, false, false).trimStart().getDoubleValue(); }; return { v ("I:"), v ("Peak:") }; }
/** A loud mix: a drum, a bass and a chord, pushed into each other as much as is usual. */
Source loud (double push) { juce::Random r (5); std::array<double, 2> low {}; return makeSource (SR * 12, 2, [=] (int64 i, int c) mutable { const double t = (double) i / SR, beat = std::fmod (t * 2, 1.0) / 2, n = r.nextDouble() * 2 - 1; auto& l = low[(size_t) c]; l += (n - l) * 0.25; double x = 0.8 * std::exp (-beat * 14) * std::sin (2 * pi * (55 * beat + 8 * (1 - std::exp (-beat * 40)))) + 0.7 * l * std::exp (-std::fmod (t * 4 + 0.5, 1.0) * 6); for (int k = 1; k <= 12; ++k) x += 0.16 / k * (std::sin (2 * pi * 110 * k * t) + std::sin (2 * pi * (c ? 164.9 : 164.7) * k * t + 1) + std::sin (2 * pi * 220.5 * k * t + 2)); return (float) std::tanh (push * x) * 0.9f; }); }
}

TEST ("peaks: a finished file keeps to its ceiling")
{
    const auto from = wavOf ("loud.wav", loud (1.2)), hard = wavOf ("hard.wav", makeSource (SR * 8, 2, [n = noise (0.9, 7)] (int64 i, int c) { return n (i, c) > 0 ? 0.8f : -0.8f; })); struct Way { const char* format; int kbps, rate; }; int lowered = 0; std::vector<Way> ways { { "wav", 0, 44100 }, { "mp3", 96, 48000 }, { "mp3", 320, 44100 }, { "aac", 96, 48000 }, { "opus", 96, 48000 } }; std::vector<std::thread> all; std::vector<Converted> got (ways.size());
    for (size_t i = 0; i < ways.size(); ++i) all.emplace_back ([&, i, from = File (from)] { ConvertSettings c; c.sound.format = ways[i].format; c.sound.bitrate = ways[i].kbps; c.sound.sampleRate = ways[i].rate; c.sound.bitDepth = 24; c.sound.normalise = true; c.sound.lufs = -9; c.sound.ceiling = -1; try { got[i] = convert (from, c, folder().getChildFile ("out" + String ((int) i) + "." + format (ways[i].format).ext), true, {}); } catch (const std::exception& e) { got[i].note = e.what(); } }); for (auto& t : all) t.join();
    for (size_t i = 0; i < ways.size(); ++i) { const auto& g = got[i]; const auto info = String (ways[i].format) + " " + String (ways[i].kbps) + ", " + g.note; if (! g.loudness) { that (false, "converted", info, __LINE__); continue; } const auto [l, p] = heard (g.file); lowered += g.note.contains ("limiter") || g.note.contains ("quieter"); that (g.loudness->truePeakDb <= -0.94 && p <= -0.85, "the ceiling", info + ": " + String (g.loudness->truePeakDb, 2) + " and " + String (p, 1) + " dBTP", __LINE__); const double want = -9 - (g.note.contains ("quieter") ? g.note.fromFirstOccurrenceOf ("It is ", false, false).getDoubleValue() : 0); that (want > -10 && std::abs (l - want) < 0.7 && std::abs (g.loudness->integrated - want) < 0.7 /* encoders leave out the highest tones, which count for something */, "the loudness", info + ": " + String (l, 1), __LINE__); }
    printf ("     %d of 5 had to be made again\n", lowered); that (lowered >= 2, "encoders do bring peaks back", String (lowered) + " of 5", __LINE__); CHECK (folder().findChildFiles (File::findFiles, false, "*.new.*").isEmpty());
    // Nothing but edges: a limiter cannot win here, so the ceiling is kept by turning down, and that is said.
    { ConvertSettings c; c.sound.format = "opus"; c.sound.bitrate = 64; c.sound.normalise = true; c.sound.lufs = -8; c.sound.ceiling = -1; const auto g = convert (hard, c, folder().getChildFile ("hard.opus"), true, {}); that (g.loudness && g.loudness->truePeakDb < -0.8 && g.note.contains ("quieter"), "edges", g.note + " " + String (g.loudness ? g.loudness->truePeakDb : 0, 2), __LINE__); }
    // Nobody asked for a loudness here, so nothing is changed.
    ConvertSettings c; c.sound.format = "mp3"; c.sound.bitrate = 128; const auto g = convert (from, c, folder().getChildFile ("plain.mp3"), true, {}); const double was = heard (from).first; that (g.loudness && std::abs (g.loudness->integrated - was) < 0.7 && g.note.isEmpty(), "left as it was", String (was, 1) + " and " + String (g.loudness ? g.loudness->integrated : 0, 1) + " LUFS, " + g.note, __LINE__);
}
TEST ("peaks: it is tried a few times and then said")
{
    const auto f = wavOf ("over.wav", makeSource (SR * 2, 2, tone (997, 0.99))); std::vector<double> asked; std::vector<double> downs; auto r = underCeiling ({ -3 }, [&] (double c, double, const Job&) { asked.push_back (c); Encoded e; e.file = f; return e; }, {}); CHECK (asked.size() == 4 && asked[0] == -3 && asked[1] < -5.5 && asked[3] < asked[2]); CHECK (r.over && r.note ({ -3 }).contains ("above the ceiling")); asked.clear(); r = underCeiling ({ 0 }, [&] (double c, double, const Job&) { asked.push_back (c); Encoded e; e.file = f; return e; }, {}); CHECK (asked.size() == 1 && ! r.over && ! r.lowered && r.note ({ 0 }).isEmpty() && r.loudness);
    bool stopped = false; try { underCeiling ({ -3 }, [&] (double, double, const Job& j) { j.check(); Encoded e; e.file = f; return e; }, { {}, [] { return true; } }); } catch (const Cancelled&) { stopped = true; } CHECK (stopped);
}
TEST ("peaks: between the samples")
{
    // A pulse of one sample is a sinc, and two of them in a row are higher between than on them: 4 / pi.
    auto peak = [] (int64 n, int ch, auto f) { return truePeakOf (makeSource (n, ch, f), {}); }; CHECK_NEAR (peak (4000, 1, [] (int64 i, int) { return i == 2000 ? 0.5f : 0.f; }), gainToDb (0.5), 0.001); CHECK_NEAR (peak (4000, 1, [] (int64 i, int) { return i == 2000 || i == 2001 ? 0.5f : 0.f; }), gainToDb (2 / pi), 0.02);
    CHECK_NEAR (peak (SR, 2, [] (int64 i, int c) { const double e = std::min (1.0, (double) std::min (i, SR - 1 - i) / 4800); return c ? (float) (e * 0.7 * std::sin (pi / 2 * (double) i + pi / 4)) : 0.1f * (float) e; }), gainToDb (0.7), 0.01); CHECK_NEAR (peak (SR, 1, [] (int64 i, int) { return (float) (std::min (1.0, (double) std::min (i, SR - 1 - i) / 4800) * 0.5 * std::sin (2 * pi * 21000 * (double) i / SR)); }), gainToDb (0.5), 0.03);
    // The first and the last sample count, and so does the last of many channels.
    for (int64 at : { 0, 1, 3998, 3999 }) CHECK_NEAR (peak (4000, 6, [at] (int64 i, int c) { return c == 5 && i == at ? -0.8f : 0.01f; }), gainToDb (0.8), 0.15); CHECK (peak (100, 2, [] (int64, int) { return 0.f; }) < -100); CHECK_NEAR (peak (300, 1, [] (int64 i, int) { return i == 100 ? NAN : i == 200 ? 0.25f : 0.f; }), gainToDb (0.25), 0.001);
}
TEST ("peaks: a strict ceiling holds in every format, or there is no file")
{
    struct Sound { const char* name; Source s; }; struct Way { const char* name; const char* format; int kbps, rate, bits, channels; }; juce::Random dice (3); const int64 n = SR * 4;
    const std::vector<Sound> sounds { { "between the samples", makeSource (n, 2, [n] (int64 i, int) { const double edge = std::min (1.0, (double) std::min (i, n - 1 - i) / 2400); /* FFmpeg takes what lies outside of a file for a mirror image */ return (float) (0.99 * edge * (std::sin (pi / 2 * (double) i + pi / 4) * std::sqrt (2.0))); }) } /* the wave is 3 dB higher than any sample */, { "strokes", makeSource (n, 2, [n, dice] (int64 i, int c) mutable { const double edge = std::min (1.0, (double) std::min (i, n - 1 - i) / 2400), t = std::fmod ((double) i / SR, 0.21), hit = (dice.nextDouble() * 2 - 1) * std::exp (-t * 1400); double x = 1.2 * hit; for (int k = 1; k < 6; ++k) x += 0.35 / k * std::sin (2 * pi * 294 * k * t) * std::exp (-t * 9 * k); return (float) (edge * std::tanh (x * (c ? 1.6 : 2.0))); }) },
        { "bass", makeSource (n, 2, [] (int64 i, int) { const double t = std::fmod ((double) i / SR, 1.0); return (float) std::tanh (3 * std::sin (2 * pi * (60 * t + 25 * t * t)) * std::exp (-t * 2)); }) }, { "a quiet one", makeSource (n, 2, [x = noise (0.002, 9)] (int64 i, int c) { return x (i, c); }) }, { "silence", makeSource (n, 2, [] (int64, int) { return 0.f; }) }, { "a loud mix", loud (1.2) }, { "one channel", makeSource (n, 1, [n, x = noise (1, 4)] (int64 i, int c) { const float edge = (float) std::min (1.0, (double) std::min (i, n - 1 - i) / 2400); return x (i, c) > 0 ? 0.99f * edge : -0.99f * edge; }) } };
    const std::vector<Way> ways { { "WAV 16", "wav", 0, 48000, 16, 2 }, { "WAV float at 44.1", "wav", 0, 44100, 32, 2 }, { "FLAC at 96", "flac", 0, 96000, 24, 2 }, { "MP3 128 at 44.1", "mp3", 128, 44100, 0, 2 }, { "AAC 96", "aac", 96, 48000, 0, 2 }, { "Opus 64", "opus", 64, 48000, 0, 2 }, { "MP3 in one channel", "mp3", 64, 48000, 0, 1 } };
    struct Case { const Sound* s; const Way* w; bool level; File from; Converted got; String why; }; std::vector<Case> all; for (size_t i = 0; i < sounds.size(); ++i) { const auto from = wavOf ("given" + String ((int) i) + ".wav", sounds[i].s); for (auto& w : ways) for (bool level : { false, true }) all.push_back ({ &sounds[i], &w, level, from, {}, {} }); }
    std::atomic<size_t> next { 0 }; std::vector<std::thread> crew; for (int k = 0; k < 8; ++k) crew.emplace_back ([&] { for (size_t i; (i = next++) < all.size();) { auto& a = all[i]; ConvertSettings c; auto& s = c.sound; s.format = a.w->format; s.bitrate = a.w->kbps; s.sampleRate = a.w->rate; s.bitDepth = a.w->bits ? a.w->bits : 24; s.channels = a.w->channels; s.normalise = a.level; s.lufs = -9; s.ceiling = -1; s.strict = true; try { a.got = convert (a.from, c, folder().getChildFile ("strict" + String ((int) i) + "." + format (a.w->format).ext), true, {}); } catch (const std::exception& e) { a.why = String::fromUTF8 (e.what()); } } }); for (auto& t : crew) t.join();
    int turned = 0, same = 0; double worst = -INFINITY; for (auto& a : all)
    {
        const auto info = String (a.s->name) + ", " + a.w->name + (a.level ? ", with a loudness" : "") + ": " + a.why + a.got.note; if (a.level && String (a.s->name) == "silence") { that (a.why.contains ("silent"), "silence has no loudness", info, __LINE__); continue; } if (a.why.isNotEmpty() || ! a.got.loudness) { that (false, "written", info, __LINE__); continue; }
        const double ours = a.got.loudness->truePeakDb, theirs = heard (a.got.file).second; worst = std::max (worst, ours); that (ours <= -1 + ceilingTolerance && theirs <= -0.9, "under the ceiling", info + " " + String (ours, 2) + " and " + String (theirs, 1) + " dBTP", __LINE__); turned += a.got.note.contains ("turned down"); that (! a.got.note.contains ("Warning"), "no warning", info, __LINE__);
        // What was low enough stays as it is: nothing is made quieter without a reason.
        if (! a.level && (String (a.s->name) == "a quiet one" || String (a.s->name) == "silence")) { ++same; that (a.got.note.isEmpty(), "left alone", info, __LINE__); }
    }
    printf ("     %d files, the highest at %.2f dBTP, %d turned down, %d left alone\n", (int) all.size(), worst, turned, same); CHECK (turned > 10 && same == 14); CHECK (folder().findChildFiles (File::findFiles, false, "*.new.*").isEmpty());
    // Without it the same file is written, with a warning.
    { ConvertSettings c; c.sound.format = "opus"; c.sound.bitrate = 64; c.sound.normalise = false; const auto g = convert (all[0].from, c, folder().getChildFile ("free.opus"), true, {}); CHECK (g.loudness && g.loudness->truePeakDb > 1); }
}
TEST ("peaks: a strict ceiling with copies and more channels")
{
    const auto high = wavOf ("high.wav", makeSource (SR * 2, 2, tone (997, 0.99))), low = wavOf ("low.wav", makeSource (SR * 2, 2, tone (997, 0.5))); ConvertSettings c; c.sound.format = "wav"; c.sound.bitDepth = 32; c.sound.ceiling = -1; c.sound.strict = true;
    { const auto a = convert (low, c, folder().getChildFile ("low copy.wav"), true, {}); that (a.copied && a.note.isEmpty(), "a low one is copied", a.note, __LINE__); const auto b = convert (high, c, folder().getChildFile ("high copy.wav"), true, {}); that (! b.copied && b.note.contains ("turned down") && b.loudness->truePeakDb <= -0.95 && b.loudness->truePeakDb > -1.2, "a high one is not", b.note + String (b.loudness->truePeakDb, 2), __LINE__); }
    const auto six = folder().getChildFile ("given six.wav"); runTool ({ toolPath ("ffmpeg"), "-v", "error", "-y", "-i", high.getFullPathName(), "-af", "pan=5.1|FL=c0|FR=0.3*c1|FC=0.9*c0|LFE=0.5*c0|BL=0.2*c0|BR=c1", "-c:a", "pcm_f32le", six.getFullPathName() }, {});
    for (auto* f : { "flac", "aac", "opus", "wav" }) { auto k = c; k.sound.format = f; k.sound.bitDepth = 24; k.sound.channels = 0; k.sound.bitrate = 384; const auto g = convert (six, k, folder().getChildFile (String ("six.") + format (f).ext), true, {}); const double p = heard (g.file).second; that (g.info.channels == 6 && p <= -0.9 && p > -2.5 && g.note.contains ("turned down"), "six channels", String (f) + ": " + String (p, 1) + " " + g.note, __LINE__); }
    { auto k = c; k.sound.format = "mp3"; k.sound.bitrate = 192; const auto g = convert (six, k, folder().getChildFile ("six.mp3"), true, {}); that (g.info.channels == 2 && g.loudness->truePeakDb <= -0.95, "six in two", g.note, __LINE__); }
}
TEST ("peaks: nothing is better than a file above a strict ceiling")
{
    const auto f = wavOf ("over.wav", makeSource (SR, 2, tone (997, 0.99))); auto why = [] (const std::function<void()>& g) { try { g(); } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } return String(); }; for (bool limited : { true, false }) { int tries = 0; double lowest = 0; const auto w = why ([&] { underCeiling ({ -3, true, limited }, [&] (double, double down, const Job&) { ++tries; that (down >= lowest, "ever quieter", String (down), __LINE__); lowest = down; Encoded e; e.file = f; return e; }, {}); }); that (tries == 8 && lowest > 5 && w.contains ("Nothing was written") && w.contains ("-3.0"), "said", w + " " + String (tries), __LINE__); }
    // A file that cannot be read back cannot be promised either.
    const auto bad = folder().getChildFile ("bad.wav"); bad.replaceWithText ("no sound at all"); auto make = [&] (double, double, const Job&) { Encoded e; e.file = bad; return e; }; for (bool strict : { true, false }) CHECK (why ([&] { underCeiling ({ -1, strict }, make, {}); }).contains ("cannot be read back"));
    ExportSettings s; CHECK (! s.strict && ! exportFrom (toVar (s)).strict); s.strict = true; CHECK (exportFrom (toVar (s)).strict);
}
TEST ("peaks: a recording that ends while it is cut off")
{
    auto quiet = [] (int64 i) { return 0.3f * (float) std::sin ((double) i * 0.05); }; auto look = [] (const char* n, const Source& s) { return inspect (wavOf (n, s), {}); }; const int64 n = SR;
    { const auto r = look ("end.wav", makeSource (n, 1, [=] (int64 i, int) { return i >= n - 10 ? 1.f : quiet (i); })); that (r.flat.size() == 1 && r.flat[0] == Stretch { n - 10, n } && r.clipped == 10, "at the end", String ((int) r.flat.size()) + ", " + String (r.clipped), __LINE__); }
    { const auto r = look ("right.wav", makeSource (n, 2, [=] (int64 i, int c) { return c && i >= n - 6 ? -0.9f : quiet (i); })); CHECK (r.flat.size() == 1 && r.clipped == 6); } { const auto r = look ("whole.wav", makeSource (n, 1, [] (int64, int) { return 0.8f; })); CHECK (r.frames == n); }
    // One that ends on the round top of a low note was not cut off.
    { const double w = 2 * pi * 20 / SR; const auto r = look ("round.wav", makeSource (n, 1, [=] (int64 i, int) { return (float) (0.8 * std::cos ((double) (n - 1 - i) * w)); })); that (r.flat.empty() && r.clipped == 0, "a round top", String (r.clipped), __LINE__); }
}
