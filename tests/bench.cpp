#include "Helpers.h"
#include "core/Convert.h"
#include "core/Player.h"
#include "core/Spectral.h"
#include <chrono>
#include <thread>
#include <windows.h>

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** What two versions are compared with: yosegi_tests bench. It uses nothing that is new, so that it can be built with an older version as well.
    YOSEGI_BENCH_IN is a recording in stereo at 48 kHz, as scripts/compare_stems.py makes one, and YOSEGI_BENCH_OUT the folder for what becomes of it. */
namespace
{
double now() { return juce::Time::getMillisecondCounterHiRes(); }
File out (const char* name) { const File d (juce::SystemStats::getEnvironmentVariable ("YOSEGI_BENCH_OUT", tempDir().getChildFile ("bench").getFullPathName())); d.createDirectory(); return d.getChildFile (String (name) + ".f32"); }
Source given() { const auto p = juce::SystemStats::getEnvironmentVariable ("YOSEGI_BENCH_IN", {}); if (p.isNotEmpty()) return { p, File (p).getSize() / 8, 2 }; return makeSource (SR * 20, 2, [f = noise (0.3)] (int64 i, int c) { return f (i, c) * (float) std::exp (-(double) (i % 12000) / 1500); }); }
void write (const char* name, const std::vector<float>& x) { PcmWriter w (out (name)); w.write (x.data(), (int64) x.size()); w.finish(); }
void copy (const char* name, const Source& s) { File (s.path).copyFileTo (out (name)); }
void back (const char* name, const File& f) { runTool ({ toolPath ("ffmpeg"), "-v", "error", "-y", "-i", f.getFullPathName(), "-af", "aresample=48000:resampler=soxr:precision=33", "-ac", "2", "-f", "f32le", out (name).getFullPathName() }, {}); }
}

TEST ("bench: what becomes of a recording")
{
    const auto s = given(); auto timed = [] (const char* what, auto f) { const auto t = now(); f(); printf ("     %-28s %8.0f ms\n", what, now() - t); fflush (stdout); }; copy ("source", s);
    timed ("played as it is", [&] { Project p; p.add (trackOf (s)); write ("plain", bounce (p, 0, s.frames).x); });
    // Cut in the middle of whatever is there, every 1.37 seconds, and put together again.
    timed ("cut into pieces", [&] { Project p; auto t = makeTrack ("t", 0); for (int64 at = 0; at < s.frames; at += 65760) { auto c = clipOf (s, at); c.offset = at; c.length = std::min<int64> (65760, s.frames - at); t.clips.push_back (c); } p.add (t); write ("pieces", bounce (p, 0, s.frames).x); });
    timed ("a chain of effects", [&] { Project p; auto t = trackOf (s); t.effects = { makeEffect (FxType::eq), makeEffect (FxType::compressor), makeEffect (FxType::multiband), makeEffect (FxType::reverb) }; p.add (t); p.edit ("master")->effects = { makeEffect (FxType::limiter) }; write ("chain", bounce (p, 0, s.frames).x); });
    timed ("slower, same pitch", [&] { Recipe r; r.speed = 0.9; copy ("slower", renderRecipe (s, SR, r, {}).first); }); timed ("two semitones higher", [&] { Recipe r; r.semitones = 2; copy ("higher", renderRecipe (s, SR, r, {}).first); }); timed ("faster, like a tape", [&] { Recipe r; r.speed = 1.06; r.keepPitch = false; copy ("tape", renderRecipe (s, SR, r, {}).first); });
    timed ("edited in the spectrum", [&] { Recipe r; r.edits = { { "a", 48000, 96000, 300, 900, -30, 2048, {}, false }, { "b", 240000, 24000, 2000, 6000, 0, 2048, {}, true } }; copy ("spectrum", renderRecipe (s, SR, r, {}).first); });
    const auto wav = out ("in").withFileExtension ("wav"); runTool ({ toolPath ("ffmpeg"), "-v", "error", "-y", "-f", "f32le", "-ar", "48000", "-ac", "2", "-i", s.path, "-c:a", "pcm_f32le", wav.getFullPathName() }, {});
    struct Way { const char* name; const char* format; int kbps, rate, bits; bool loud; }; for (auto& w : { Way { "wav24", "wav", 0, 48000, 24, false }, { "flac at 44.1", "flac", 0, 44100, 24, false }, { "mp3 320", "mp3", 320, 48000, 0, false }, { "aac 256", "aac", 256, 48000, 0, false }, { "opus 192", "opus", 192, 48000, 0, false }, { "wav at -14 LUFS", "wav", 0, 48000, 24, true }, { "mp3 at -14 LUFS", "mp3", 320, 48000, 0, true }, { "opus at -14 LUFS", "opus", 192, 48000, 0, true } })
        timed (w.name, [&] { ConvertSettings c; c.sound.format = w.format; c.sound.bitrate = w.kbps; c.sound.sampleRate = w.rate; c.sound.bitDepth = w.bits ? w.bits : 24; c.sound.normalise = w.loud; c.sound.lufs = -14; c.sound.ceiling = -1; const auto r = convert (wav, c, out (w.name).withFileExtension (format (w.format).ext), true, {}); if (r.loudness) printf ("     %-28s %.2f LUFS, %.2f dBTP %s\n", w.name, r.loudness->integrated, r.loudness->truePeakDb, r.note.toRawUTF8()); back (w.name, r.file); });
    wav.deleteFile();
}
TEST ("bench: opening what is in the cache")
{
    const auto f = tempDir().getChildFile ("ten minutes.wav"); runTool ({ toolPath ("ffmpeg"), "-v", "error", "-y", "-f", "lavfi", "-i", "anoisesrc=r=48000:a=0.25:c=pink:d=600", "-ac", "2", "-c:a", "pcm_s24le", f.getFullPathName() }, {}); for (auto* what : { "importing ten minutes", "importing them again" }) { const auto t = now(); const auto m = importMedia (f, SR, {}); printf ("     %-28s %8.0f ms\n", what, now() - t); CHECK (m.source.frames == (int64) SR * 600); }
}
TEST ("bench: the time a block takes while everything changes")
{
    // A sound card asks for 480 frames every 10 ms. Meanwhile somebody edits, seeks, changes the loop and looks at the meters, and another thread reads ahead.
    const auto s = makeSource (SR * 20, 2, noise (0.2)); Project p; p.bpm = 120; auto verb = makeTrack ("verb", 0, Track::Kind::bus); verb.effects = { makeEffect (FxType::reverb) }; const auto bus = p.add (verb); for (int i = 0; i < 12; ++i) { auto t = trackOf (s, i * 900); t.effects = { makeEffect (FxType::eq), makeEffect (FxType::compressor) }; t.sends = { { bus.id, -12, false } }; p.add (t); } p.edit ("master")->effects = { makeEffect (FxType::multiband), makeEffect (FxType::limiter) };
    Engine e (SR); e.setProject (p); Player play (e); std::atomic<bool> done { false }; std::vector<double> ms; const int secs = std::max (5, juce::SystemStats::getEnvironmentVariable ("YOSEGI_BENCH_SECONDS", "20").getIntValue()); ms.reserve ((size_t) secs * 100 + 100); const auto one = p.tracks[1]->id;
    std::thread card ([&] { SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL); std::vector<float> L (480), R (480); auto next = std::chrono::steady_clock::now(); const juce::ScopedNoDenormals fast; while (! done) { next += std::chrono::milliseconds (10); const auto t = now(); play.render (L.data(), R.data(), 480); if (ms.size() < ms.capacity()) ms.push_back (now() - t); std::this_thread::sleep_until (next); } });
    std::thread ahead ([&] { while (! done) { e.prefetch (play.rendering(), SR); juce::Thread::sleep (5); } }); juce::Random r (3); std::vector<float> seen (4096); double sum = 0; int edits = 0; play.play();
    for (const auto end = now() + secs * 1000; now() < end;) { const int64 at = r.nextInt (SR * 8); play.setLoop (edits % 5 != 0, at, at + SR / 4 + r.nextInt (SR * 4)); if (edits % 40 == 0) play.seek (r.nextInt (SR * 8)); auto* q = p.edit (one); q->volumeDb = -r.nextFloat() * 12; q->effects[0].bypass = r.nextBool(); e.setProject (p); ++edits; e.masterTap.latest (seen.data(), (int) seen.size()); sum += seen[9]; for (auto& t : p.tracks) if (auto* m = e.meter (t->id)) sum += m->peak[0].exchange (0); juce::Thread::sleep (15); }
    done = true; card.join(); ahead.join(); std::sort (ms.begin(), ms.end()); auto q = [&] (double x) { return ms[(size_t) (x * (double) (ms.size() - 1))]; }; printf ("     %d blocks of 10 ms, %d edits: median %.3f, 99%% %.3f, 99.9%% %.3f, longest %.3f ms%s\n", (int) ms.size(), edits, q (0.5), q (0.99), q (0.999), ms.back(), sum > 1e300 ? "!" : ""); CHECK (q (0.999) < 10 || watchedBuild);
}
TEST ("bench: blocks as people use them")
{
    // Eight tracks with an EQ, a compressor and a reverb each, a bus, and a multiband compressor and a limiter on the master: 28 effects. A thread asks for blocks at the pace of a sound card, once on a quiet computer and once with every core busy.
    struct Load { std::atomic<bool> done { false }; std::vector<std::thread> all; explicit Load (bool on) { if (on) for (unsigned i = 0; i < std::thread::hardware_concurrency(); ++i) all.emplace_back ([this] { volatile double x = 1; while (! done) x = x * 1.0000001 + 1e-9; }); } ~Load() { done = true; for (auto& t : all) t.join(); } };
    auto cpu = [] { FILETIME a, b, k, u; GetThreadTimes (GetCurrentThread(), &a, &b, &k, &u); auto s = [] (FILETIME f) { return (double) ((juce::uint64) f.dwHighDateTime << 32 | f.dwLowDateTime) / 1e7; }; return s (k) + s (u); };
    printf ("     rate   frames  lasts    p50    p95    p99  longest   late   of one core\n");
    for (const bool busy : { false, true }) { const Load load (busy); for (int rate : { 44100, 48000, 96000 }) for (int frames : { 64, 128, 256, 512 })
    {
        if (busy && rate == 96000) continue; const auto s = makeSource (rate * 8, 2, noise (0.2)); Project p; p.sampleRate = rate; auto verb = makeTrack ("verb", 0, Track::Kind::bus); verb.effects = { makeEffect (FxType::reverb) }; const auto bus = p.add (verb);
        for (int i = 0; i < 8; ++i) { auto t = trackOf (s, i * 900); t.effects = { makeEffect (FxType::eq), makeEffect (FxType::compressor), makeEffect (FxType::reverb) }; t.sends = { { bus.id, -12, false } }; p.add (t); } p.edit ("master")->effects = { makeEffect (FxType::multiband), makeEffect (FxType::limiter) };
        Engine e (rate); e.setProject (p); Player play (e); play.setLoop (true, 0, rate * 6); e.prefetch (0, rate * 8); play.play(); const double block = 1000.0 * frames / rate; const int n = (int) (3000 / block); std::vector<double> ms; ms.reserve ((size_t) n); double used = 0;
        std::thread card ([&]
        {
            SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL); const juce::ScopedNoDenormals fast; std::vector<float> L ((size_t) frames), R ((size_t) frames); for (int i = 0; i < 200; ++i) play.render (L.data(), R.data(), frames); const double c = cpu(); auto next = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i) { next += std::chrono::nanoseconds ((int64) (block * 1e6)); const auto t = now(); play.render (L.data(), R.data(), frames); ms.push_back (now() - t); std::this_thread::sleep_until (next); } used = cpu() - c;
        }); card.join(); std::sort (ms.begin(), ms.end()); auto q = [&] (double x) { return ms[(size_t) (x * (double) (ms.size() - 1))]; }; const auto late = (int) (ms.end() - std::upper_bound (ms.begin(), ms.end(), block));
        printf ("     %5d  %5d  %5.2f  %5.3f  %5.3f  %5.3f  %6.3f  %4d of %d  %4.0f %%%s\n", rate, frames, block, q (0.5), q (0.95), q (0.99), ms.back(), late, n, used / (n * block / 1000) * 100, busy ? ", every core busy" : ""); fflush (stdout); CHECK (q (0.99) < block || watchedBuild);
    } }
}
