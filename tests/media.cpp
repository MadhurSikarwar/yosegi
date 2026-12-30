#include "Helpers.h"
#include "Models.h"
#include "core/Analysis.h"
#include "core/Encode.h"
#include "core/Separate.h"
#include "core/Spectral.h"

using namespace yosegi;
using namespace yosegi::test;

static void ff (juce::StringArray a) { a.insert (0, toolPath ("ffmpeg")); a.insert (1, "-v"); a.insert (2, "error"); a.insert (3, "-y"); runTool (a, {}); }
static juce::File wavOf (const Source& s, const String& name) { const auto f = tempDir().getChildFile (name); ff ({ "-f", "f32le", "-ar", String (SR), "-ac", String (s.channels), "-i", s.path, "-c:a", "pcm_s24le", f.getFullPathName() }); return f; }
static Audio load (const Source& s) { Audio a; const auto f = PcmFile::open (s); std::vector<float> L ((size_t) s.frames), R ((size_t) s.frames); f->read (0, (int) s.frames, L.data(), R.data()); for (size_t i = 0; i < L.size(); ++i) { a.x.push_back (L[i]); a.x.push_back (R[i]); } return a; }
static bool throws (const std::function<void()>& f) { try { f(); } catch (const std::exception&) { return true; } return false; }

TEST ("import: every format decodes to the project rate")
{
    const auto s = makeSource (SR * 2, 2, [] (int64 i, int c) { return (float) (0.4 * std::sin (2 * pi * (c ? 660 : 440) * (double) i / SR)); }); const auto wav = wavOf (s, "in ü.wav"); const auto m = importMedia (wav, SR, {}); CHECK (m.source.frames == SR * 2 && m.source.channels == 2 && m.info.bitDepth == 24); CHECK_NEAR (load (m.source).toneDb (660, 0, SR, 1), gainToDb (0.4), 0.01);
    for (auto* e : { "flac", "mp3", "m4a", "ogg", "opus", "aac" }) { const auto f = tempDir().getChildFile (String ("in.") + e); ff ({ "-i", wav.getFullPathName(), f.getFullPathName() }); const auto x = importMedia (f, SR, {}); yosegi::test::check (std::abs (x.source.frames - SR * 2) < 3000, e, __FILE__, __LINE__, std::to_string (x.source.frames)); CHECK_NEAR (load (x.source).toneDb (440, SR / 2, SR), gainToDb (0.4), 0.5); }
    for (auto* e : { "mp4", "mov", "mkv", "avi", "webm" }) { const auto f = tempDir().getChildFile (String ("vid.") + e); if (String (e) == "webm" && ! ffmpegWrites ("libvpx-vp9")) ff ({ "-t", "2", "-i", madeBefore().getFullPathName(), "-i", wav.getFullPathName(), "-c:v", "copy", f.getFullPathName() }); else ff ({ "-f", "lavfi", "-i", "testsrc=s=64x64:r=5:d=2", "-i", wav.getFullPathName(), f.getFullPathName() }); const auto x = importMedia (f, SR, {}); yosegi::test::check (x.kind == Media::Kind::video && std::abs (x.source.frames - SR * 2) < 5000, e, __FILE__, __LINE__, std::to_string (x.source.frames)); }
    CHECK (importMedia (wav, 44100, {}).source.frames == 88200); const auto bad = tempDir().getChildFile ("bad.mp3"); bad.replaceWithText ("not audio"); CHECK (throws ([&] { importMedia (bad, SR, {}); })); CHECK (throws ([&] { importMedia (wav, 32000, { {}, [] { return true; } }); }));
    const auto o = extractOriginal (tempDir().getChildFile ("vid.mp4"), tempDir(), {}); CHECK (probe (o).info.codec == "aac"); CHECK (! probe (o).video);
}
TEST ("a sound is called what people call it, and not what FFmpeg does")
{
    auto name = [] (const char* codec, const char* container) { MediaInfo i; i.codec = codec; i.container = container; return soundName (i); };
    CHECK (name ("pcm_s24le", "wav") == "WAV"); CHECK (name ("pcm_f32le", "") == "WAV"); CHECK (name ("pcm_s16be", "aiff") == "AIFF"); CHECK (name ("pcm_s16le", "mov,mp4,m4a,3gp,3g2,mj2") == "PCM");
    CHECK (name ("mp3", "mp3") == "MP3"); CHECK (name ("aac", "mov,mp4,m4a,3gp,3g2,mj2") == "AAC"); CHECK (name ("opus", "ogg") == "Opus"); CHECK (name ("wmav2", "asf") == "WMA"); CHECK (name ("alac", "mov") == "Apple Lossless");
}

TEST ("spectrogram: level, frequency and time are where they should be")
{
    const auto s = makeSource (SR * 2, 1, [] (int64 i, int) { return i > SR ? 0.5f * (float) std::sin (2 * pi * 3000 * (double) i / SR) : 0.f; }); const auto f = PcmFile::open (s);
    for (int w = 0; w < 6; ++w) { const auto g = analyse (*f, { 0, s.frames, 200, 2048, 512, (Window) w }); const int c = (int) std::lround ((SR * 1.5 - (double) g.start) / g.framesPerCol); CHECK_NEAR (g.col (c)[128], -6.02, 0.1); CHECK (g.col ((int) (SR * 0.5 / g.framesPerCol))[128] < -140); }
    const auto fine = analyse (*f, { SR - 2000, SR + 2000, 4000, 256, 1 }); CHECK (fine.cols == 4000); int on = 0; while (fine.col (on)[16] < -12) ++on; CHECK (std::abs (on - 2000) < 40);
    const auto n = makeSource (4096, 1, noise()); const auto g = analyse (*PcmFile::open (n), { 0, 4096, 2, 1024, 1024 }), h = analyse (*PcmFile::open (n), { 0, 4096, 4, 1024, 1024 }); for (size_t k = 0; k < 513; ++k) CHECK_NEAR (g.col (0)[k], std::max (h.col (0)[k], h.col (1)[k]), 1e-3);
}
TEST ("spectral edit: changes its region only")
{
    const auto s = makeSource (SR * 3, 2, [] (int64 i, int) { const double t = (double) i / SR; return (float) (0.3 * std::sin (2 * pi * 1000 * t) + 0.2 * std::sin (2 * pi * 3000 * t)); }); const auto before = load (s);
    const auto [wet, dry] = renderRecipe (s, SR, { 1, 0, true, false, { { "a", SR, SR * 2, 2500, 3500, -96, 2048 } } }, {}); const auto a = load (wet); CHECK (dry == s); CHECK (a.toneDb (3000, SR * 5 / 4, SR * 7 / 4) < -70); CHECK_NEAR (a.toneDb (1000, SR * 5 / 4, SR * 7 / 4), gainToDb (0.3), 0.02); bool same = true; for (int64 i = 0; i < SR * 3; ++i) if (i < SR || i >= SR * 2) same &= a.at (i) == before.at (i); CHECK (same);
    CHECK_NEAR (load (renderRecipe (s, SR, { 1, 0, true, false, { { "a", SR, SR * 2, 2500, 3500, 6, 2048 } } }, {}).first).toneDb (3000, SR * 5 / 4, SR * 7 / 4), gainToDb (0.2) + 6, 0.05);
}
TEST ("a painted edit changes what was painted and nothing else")
{
    const auto s = makeSource (SR * 3, 2, [] (int64 i, int) { const double t = (double) i / SR; return (float) (0.2 * std::sin (2 * pi * 500 * t) + 0.2 * std::sin (2 * pi * 2000 * t) + 0.2 * std::sin (2 * pi * 6000 * t)); }); const auto before = load (s); const double full = gainToDb (0.2);
    // A stroke of the brush along 2 kHz from 1 to 2 seconds, a sixth of an octave to each side.
    SpectralEdit e { "a", SR * 9 / 10, SR * 21 / 10, 1700, 2300, -96, 2048, { { SR, 2000, SR * 0.1, 1 / 6.0, true }, { SR * 2, 2000, SR * 0.1, 1 / 6.0, false } } }; const auto a = load (renderRecipe (s, SR, { 1, 0, true, false, { e } }, {}).first); CHECK (a.toneDb (2000, SR * 11 / 10, SR * 19 / 10) < -65); CHECK_NEAR (a.toneDb (500, SR * 11 / 10, SR * 19 / 10), full, 0.02); CHECK_NEAR (a.toneDb (6000, SR * 11 / 10, SR * 19 / 10), full, 0.02); bool same = true; for (int64 i = 0; i < SR * 3; ++i) if (i < e.start || i >= e.end) same &= a.at (i) == before.at (i) && a.at (i, 1) == before.at (i, 1); CHECK (same);
    // Two separate dabs leave what lies between them alone.
    e.path = { { SR, 2000, SR * 0.1, 0.2, true }, { SR * 2, 6000, SR * 0.1, 0.2, true } }; e.high = 7000; const auto b = load (renderRecipe (s, SR, { 1, 0, true, false, { e } }, {}).first); CHECK (b.toneDb (2000, SR * 98 / 100, SR * 102 / 100) < full - 40); CHECK_NEAR (b.toneDb (6000, SR * 98 / 100, SR * 102 / 100), full, 0.1); CHECK (b.toneDb (6000, SR * 198 / 100, SR * 202 / 100) < full - 40); CHECK_NEAR (b.toneDb (2000, SR * 14 / 10, SR * 16 / 10), full, 0.02); CHECK_NEAR (b.toneDb (6000, SR * 14 / 10, SR * 16 / 10), full, 0.02);
    for (bool heal : { false, true }) { e.heal = heal; Project p; const auto id = p.add (trackOf (s)).id; p.edit (id)->clips[0].edits = { e }; const auto back = projectFrom (juce::JSON::parse (juce::JSON::toString (toVar (p)))); CHECK (back.track (id)->clips[0].edits == std::vector<SpectralEdit> { e }); } // saved and read back
}
TEST ("a repair takes a squeak out and leaves the music at its level")
{
    // A held chord over hiss, with a squeak that slides from 2 to 4 kHz, and the same without it.
    for (double crossing : { 0.0, 0.5 })
    {
    auto music = [n = noise (0.004, 9), crossing] (int64 i, int c) { const double t = (double) i / SR; return 0.1f * (float) (std::sin (2 * pi * 300 * t) + std::sin (2 * pi * 450 * t) + crossing * std::sin (2 * pi * 2700 * t)) + n (i, c); }; auto squeak = [] (int64 i) { const double u = (double) i / SR - 1; return u < 0 || u > 0.3 ? 0.f : (float) (0.25 * std::sin (pi * u / 0.3) * std::sin (2 * pi * (2000 * u + 2000 / 0.6 * u * u))); };
    const auto clean = load (makeSource (SR * 3, 2, music)); const auto bad = makeSource (SR * 3, 2, [&] (int64 i, int c) { return music (i, c) + squeak (i); }); const double reach = SR * 0.05; SpectralEdit e { "a", (int64) (SR * 0.93), (int64) (SR * 1.37), 1500, 5200, 0, 2048, { { SR, 2000, reach, 0.3, true }, { SR * 13 / 10, 4000, reach, 0.3, false } }, true };
    const auto was = load (bad), now = load (renderRecipe (bad, SR, { 1, 0, true, false, { e } }, {}).first); auto left = [&] (const Audio& a, int64 from, int64 to) { double s = 0; for (int64 i = from; i < to; ++i) s += std::pow (a.at (i) - clean.at (i), 2); return 10 * std::log10 (s / (double) (to - from) + 1e-20); }; const double squeaks = left (was, SR, SR * 13 / 10), rest = left (now, SR, SR * 13 / 10); yosegi::test::check (crossing > 0 ? rest < squeaks - 15 : rest < gainToDb (0.004 / std::sqrt (3.0)) + 4, "squeak left over", __FILE__, __LINE__, std::to_string (rest) + " dB"); /* no more than hiss, except for the moment when it crosses a held note */
    for (double f : { 300., 450. }) CHECK_NEAR (now.toneDb (f, SR, SR * 13 / 10), clean.toneDb (f, SR, SR * 13 / 10), 0.05); CHECK_NEAR (now.toneDb (2700, SR, SR * 13 / 10), clean.toneDb (2700, SR, SR * 13 / 10), 2.5); // a note that runs through the squeak stays
    }
    const double reach = SR * 0.05; SpectralEdit e { "a", (int64) (SR * 0.93), 0, 1500, 5200, 0, 2048, {}, true };
    // Over hiss alone nothing is louder than its surroundings, so a repair hardly changes it.
    const auto hiss = makeSource (SR * 3, 1, noise (0.05, 3)); e.path = { { SR, 3000, reach, 0.5, true }, { SR * 2, 3000, reach, 0.5, false } }; e.end = (int64) (SR * 2.07); const auto h0 = load (hiss), h1 = load (renderRecipe (hiss, SR, { 1, 0, true, false, { e } }, {}).first); const double drop = h1.level (SR * 11 / 10, SR * 19 / 10) - h0.level (SR * 11 / 10, SR * 19 / 10); yosegi::test::check (drop > -0.6 && drop <= 0.01, "hiss after a repair", __FILE__, __LINE__, std::to_string (drop) + " dB");
    // At the very beginning there is only one side to listen to.
    e.path = { { 0, 2000, reach, 0.3, true }, { SR / 5, 2000, reach, 0.3, false } }; e.start = 0; e.end = SR / 4; CHECK (load (renderRecipe (hiss, SR, { 1, 0, true, false, { e } }, {}).first).level (0, SR / 4) > -40);
}
static Source hits (const std::vector<double>& at, double secs, int seed = 0, double tune = 1)
{
    auto rnd = std::make_shared<juce::Random> (seed); std::vector<float> x ((size_t) (secs * SR)); int n = 0; for (double t : at) { const double f = (n++ % 4 ? 420 : 95) * tune; for (int i = 0; i < SR * 3 / 10; ++i) { const auto p = (size_t) (t * SR) + (size_t) i; if (p >= x.size()) break; const double k = (double) i / SR; x[p] += (float) (0.5 * std::exp (-k * 14) * std::sin (2 * pi * f * k) + 0.3 * std::exp (-k * 400) * (rnd->nextFloat() * 2 - 1)); } } return makeSource ((int64) x.size(), 1, [x] (int64 i, int) { return x[(size_t) i]; });
}
static int64 onset (const Audio& a, int64 near, int reach) { float top = 0; for (int64 i = near - reach; i < near + reach; ++i) top = std::max (top, std::abs (a.at (i))); for (int64 i = near - reach; i < near + reach; ++i) if (std::abs (a.at (i)) > top * 0.25f) return i; return -1; }
TEST ("stretch: length, pitch and stroke timing are right")
{
    const auto t = makeSource (SR * 3, 1, tone (440, 0.4)); auto level = [&] (const Recipe& r, double hz) { const auto a = load (renderRecipe (t, SR, r, {}).first); return a.toneDb (hz, a.frames() / 3, a.frames() * 2 / 3); }; const double want = gainToDb (0.4);
    CHECK_NEAR (level ({ 0.8, 0 }, 440), want, 0.1); CHECK_NEAR (level ({ 1, 3 }, 440 * std::pow (2, 0.25)), want, 0.1); CHECK_NEAR (level ({ 1, -7 }, 440 * std::pow (2, -7 / 12.0)), want, 0.1); CHECK_NEAR (level ({ 1.25, 0, false }, 550), want, 0.02); CHECK (renderRecipe (t, SR, { 0.8, 0 }, {}).first.frames == (int64) std::llround (SR * 3 / 0.8));
    std::vector<double> at; for (double x = 0.5; x < 5.4; x += 0.35) at.push_back (x); const auto h = hits (at, 6); for (double sp : { 0.75, 1.3 }) { const auto a = load (renderRecipe (h, SR, { sp, 0 }, {}).first); double worst = 0; const auto o = load (h); for (double x : at) { const double was = (double) onset (o, (int64) (x * SR), 1500) / SR - x, now = (double) onset (a, (int64) (x * SR / sp), 1500) / SR - x / sp; worst = std::max (worst, std::abs (now - was)); } yosegi::test::check (worst < 0.002, "strokes keep their place", __FILE__, __LINE__, std::to_string (worst * 1000) + " ms at " + std::to_string (sp)); }
    const auto rev = load (renderRecipe (h, SR, { 1, 0, true, true }, {}).first); const auto fwd = load (h); CHECK (rev.at (100) == fwd.at (fwd.frames() - 101));
}
TEST ("speed: stretching a four-minute song")
{
    const auto s = makeSource (SR * 240, 2, [f = noise (0.2)] (int64 i, int c) { return f (i, c) * (float) std::exp (-(double) (i % 24000) / 3000) + 0.2f * (float) std::sin ((double) i * 0.03); }); const auto t = juce::Time::getMillisecondCounterHiRes(); renderRecipe (s, SR, { 0.9, 1 }, {}); const double took = (juce::Time::getMillisecondCounterHiRes() - t) / 1000; std::cout << "    " << took << " s" << std::endl; CHECK (took < 40 || watchedBuild);
}
TEST ("align: shared sound matches to the sample, rhythm to a few milliseconds")
{
    const auto song = makeSource (SR * 8, 1, [f = noise (0.4, 3)] (int64 i, int c) { return f (i, c) * (0.3f + 0.7f * (float) std::pow (std::sin ((double) i / 9000), 2)); }); const auto f = PcmFile::open (song); const auto take = makeSource (SR * 5, 1, [f, n = noise (0.2, 9)] (int64 i, int c) { return f->data()[i + 61234] * 0.3f + n (i, c); });
    const auto a = align ({ song, 0, song.frames }, { take, 0, take.frames }, SR, {}); CHECK (a.byWaveform); yosegi::test::check (std::abs (a.offset - 61234) <= 1, "offset", __FILE__, __LINE__, std::to_string (a.offset));
    std::vector<double> p { 0.3, 0.8, 1.05, 1.9, 2.2, 2.95, 3.1, 3.9, 4.6, 4.75, 5.5 }, q; for (double x : p) if (x > 1) q.push_back (x - 0.9); const auto b = align ({ hits (p, 6, 1), 0, SR * 6 }, { hits (q, 5, 2, 1.37), 0, SR * 5 }, SR, {}); CHECK_NEAR ((double) b.offset / SR, 0.9, 0.012);
}
TEST ("beats: tempo and positions")
{
    for (double bpm : { 84.0, 120.0, 143.0 }) { std::vector<double> at; for (double t = 0.4; t < 15.5; t += 60 / bpm) at.push_back (t); const auto b = findBeats ({ hits (at, 16), 0, SR * 16 }, SR, {}); CHECK_NEAR (b.bpm, bpm, 0.6); int good = 0; for (auto fr : b.frames) for (double t : at) good += std::abs ((double) fr / SR - t) < 0.03; yosegi::test::check (good >= (int) at.size() - 3, "beats found", __FILE__, __LINE__, std::to_string (good) + " of " + std::to_string (at.size())); }
}
TEST ("export: formats, tags, artwork and dither")
{
    const auto s = makeSource (SR * 3, 2, [] (int64 i, int c) { return (float) (0.4 * std::sin (2 * pi * (c ? 660 : 440) * (double) i / SR)); }); const auto png = tempDir().getChildFile ("cover.png"); ff ({ "-f", "lavfi", "-i", "color=c=red:s=300x200", "-frames:v", "1", png.getFullPathName() });
    ExportSettings e; e.tags = { { "title", "A = B; #1 \\ é" }, { "artist", "Me" } }; e.cover = png.getFullPathName();
    auto show = [] (const juce::File& f) { return juce::JSON::parse (runTool ({ toolPath ("ffprobe"), "-v", "error", "-print_format", "json", "-show_format", "-show_streams", f.getFullPathName() }, {})); };
    for (auto& f : formats()) for (int rate : { 44100, 48000, 96000 }) { e.format = f.key; e.sampleRate = rate; if (std::find (f.rates.begin(), f.rates.end(), rate) == f.rates.end()) continue; e = fitted (e, SR); const auto out = tempDir().getChildFile (String ("out") + String (rate) + "." + f.ext); const auto r = encode (s, SR, e, out, {});
        const auto v = show (out); yosegi::test::check (r.info.sampleRate == rate && r.info.channels == 2 && std::abs (v["format"]["duration"].toString().getDoubleValue() - 3) < 0.12, f.key, __FILE__, __LINE__, juce::JSON::toString (v["format"]).toStdString());
        auto tag = v["format"]["tags"]["title"].toString(); if (tag.isEmpty()) tag = v["streams"][0]["tags"]["title"].toString(); yosegi::test::check (tag == e.tags["title"], f.key, __FILE__, __LINE__, tag.toStdString()); bool pic = false; for (auto& st : *v["streams"].getArray()) pic |= st["codec_type"] == "video"; yosegi::test::check (pic == (e.format != "wav"), "artwork", __FILE__, __LINE__, f.key);
        const auto back = load (importMedia (out, SR, {}).source); CHECK_NEAR (back.toneDb (440, SR, SR * 2, 0), gainToDb (0.4), 0.3); CHECK (back.toneDb (440, SR, SR * 2, 1) < -45); }
    e = {}; e.vbr = true; for (auto* f : { "mp3", "aac", "opus" }) { e.format = f; e = fitted (e, SR); CHECK (encode (s, SR, e, tempDir().getChildFile (String ("v.") + format (f).ext), {}).bytes > 5000); } e = {}; e.format = "opus"; e.sampleRate = 44100; CHECK (throws ([&] { encode (s, SR, e, tempDir().getChildFile ("x.opus"), {}); }));
    // Dither turns rounding distortion of a very quiet tone into plain noise.
    const auto quiet = makeSource (SR * 2, 1, tone (1000, 1.2 / 32768)); auto third = [&] (bool d) { ExportSettings q; q.bitDepth = 16; q.dither = d; q.channels = 1; return load (importMedia (encode (quiet, SR, q, tempDir().getChildFile (d ? "d.wav" : "n.wav"), {}).file, SR, {}).source).toneDb (3000, 0, SR * 2); }; CHECK (third (true) < third (false) - 8);
}
TEST ("export: a finished file names no folder of this computer")
{
    // docs/PRIVACY.md promises that. The sound comes from a folder with a name that can be found again, and so does the picture.
    const auto d = tempDir().getChildFile ("private-Zanzibar-7"); d.createDirectory(); const auto from = makeSource (SR * 2, 2, tone (440)); const auto own = d.getChildFile ("in-Zanzibar.f32"); juce::File (from.path).copyFileTo (own); const auto art = d.getChildFile ("cover-Zanzibar.png"); { juce::Image i (juce::Image::RGB, 64, 64, true); juce::FileOutputStream o (art); juce::PNGImageFormat().writeImageToStream (i, o); }
    for (auto* f : { "wav", "flac", "mp3", "aac", "opus" })
    {
        ExportSettings e; e.format = f; e.tags["title"] = "A title"; e.cover = art.getFullPathName(); e = fitted (e, SR); const auto to = d.getChildFile (juce::String ("out.") + format (f).ext); encode ({ own.getFullPathName(), from.frames, 2 }, SR, e, to, {}); juce::MemoryBlock b; to.loadFileAsData (b);
        for (const juce::String what : { juce::String ("Zanzibar"), tempDir().getParentDirectory().getFileName(), juce::SystemStats::getComputerName(), juce::SystemStats::getLogonName() })
        {
            if (what.length() < 5) continue; const auto one = what.toStdString(); std::string two; for (char c : one) { two += c; two += '\0'; } const std::string all (static_cast<const char*> (b.getData()), b.getSize()); yosegi::test::check (all.size() > 1000 && all.find (one) == std::string::npos && all.find (two) == std::string::npos, "names nothing private", __FILE__, __LINE__, std::string (f) + " has a name of this computer in it");
        }
    }
}
TEST ("export: a file that is already there is not replaced unasked")
{
    const auto s = makeSource (SR, 2, tone (440)); const auto dir = tempDir().getChildFile ("replace"); dir.createDirectory(); const auto out = dir.getChildFile ("song.wav"); out.replaceWithText ("mine"); auto mine = [&] { return out.loadFileAsString() == "mine" && dir.getNumberOfChildFiles (juce::File::findFiles) == 1; };
    CHECK (throws ([&] { encode (s, SR, {}, out, {}); })); CHECK (mine());
    // Up to the last moment, what is there stays as it is.
    bool stop = false; Job j; j.progress = [&] (double, const String& m) { stop = stop || m == "Checking"; }; j.cancelled = [&] { return stop; }; CHECK (throws ([&] { encode (s, SR, {}, out, j, true); })); CHECK (stop && mine());
    // One that turns up while the export runs was never asked about.
    const auto late = dir.getChildFile ("late.wav"); Job k; k.progress = [&] (double, const String& m) { if (m == "Checking") late.replaceWithText ("theirs"); }; CHECK (throws ([&] { encode (s, SR, {}, late, k); })); CHECK (late.loadFileAsString() == "theirs"); late.deleteFile(); CHECK (mine());
    CHECK (encode (s, SR, {}, out, {}, true).info.codec == "pcm_s24le" && out.getSize() > SR && dir.getNumberOfChildFiles (juce::File::findFiles) == 1);
}
TEST ("model: Demucs splits a mix into stems that add back up")
{
    const auto sup = separationSupport(); if (! sup.ready) { std::cout << "    skipped: " << sup.problem << std::endl; return; }
    if (! modelsAreHere (Folders::home(), { "955717e8" })) { std::cout << "    skipped: the model is not on this computer. YOSEGI_TEST_DOWNLOADS=1 lets the test fetch it" << std::endl; return; }
    const auto s = makeSource (SR * 6, 2, [n = noise (1)] (int64 i, int c) { const double t = (double) i / SR, u = std::fmod (t, 0.5); return (float) (0.25 * std::sin (2 * pi * 220 * t) + 0.2 * std::sin (2 * pi * 330 * t) + 0.5 * std::exp (-u * 14) * std::sin (2 * pi * 55 * u) + 0.15 * std::exp (-u * 60) * n (i, c)); });
    const auto r = separate (s, SR, "htdemucs", Device::automatic, 1, {}); std::cout << "    ran on " << r.device << (sup.gpu.isEmpty() ? String() : " (" + sup.gpu + ")") << std::endl; CHECK (r.stems.size() == 4); const auto mix = load (s); std::vector<float> sum (mix.x.size()); double drums = 0; for (auto& st : r.stems) { const auto a = load (st.source); for (size_t i = 0; i < sum.size(); ++i) sum[i] += a.x[i]; if (st.name == "drums") drums = a.level (0, a.frames()); }
    double d = 0, m = 0; for (size_t i = 0; i < sum.size(); ++i) { d += juce::square ((double) sum[i] - mix.x[i]); m += juce::square ((double) mix.x[i]); } CHECK (10 * std::log10 (d / m) < -12); CHECK (drums > -40); CHECK (separate (s, SR, "htdemucs", Device::automatic, 1, {}).cached);
}
TEST ("waveforms up close are read from the samples themselves")
{
    const auto s = makeSource (SR, 2, noise (0.9)); const auto f = PcmFile::open (s); const auto p = Peaks::build (*f); juce::Random r (2); for (int k = 0; k < 200; ++k) { const double w = 1 + r.nextDouble() * 120, a = r.nextDouble() * (SR - 400); const int ch = k & 1; float lo = 9, hi = -9; for (int64 i = (int64) a; i <= (int64) std::ceil (a + w); ++i) { lo = std::min (lo, f->data()[i * 2 + ch]); hi = std::max (hi, f->data()[i * 2 + ch]); } const auto got = p->exact (f.get(), ch, a, a + w); CHECK (got.first == lo && got.second == hi); }
}
