#include "Helpers.h"
#include "core/Convert.h"
#include "core/Inspect.h"
#include "core/Spectral.h"
#include <atomic>
#include <thread>

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** How long recordings are handled: yosegi_tests stress. YOSEGI_STRESS_MINUTES sets their length, which is an hour otherwise. */
namespace
{
int minutes() { const int m = juce::SystemStats::getEnvironmentVariable ("YOSEGI_STRESS_MINUTES", {}).getIntValue(); return m > 0 ? m : 60; }
double cpu() { return workOfProgram(); }
int64 taken() { return memoryTaken(); }
int64 held() { int64 n = 0; for (auto& f : tempDir().findChildFiles (File::findFiles, true)) n += f.getSize(); return n; }

/** Runs a step, and says what it took. FFmpeg's own memory and time are not in these figures. Returns the most memory it used in MB. */
template <typename F> int step (const char* name, F f)
{
    const auto before = taken(), disk = held(); std::atomic<bool> done { false }; std::atomic<int64> most { 0 }, full { 0 }; std::thread watch ([&] { for (int i = 0; ! done; ++i) { most = std::max (most.load(), taken() - before); if (i % 40 == 0) full = std::max (full.load(), held() - disk); juce::Thread::sleep (5); } }); const auto t = juce::Time::getMillisecondCounter(); const double c = cpu(); String bad; try { f(); } catch (const std::exception& e) { bad = e.what(); } const double s = (juce::Time::getMillisecondCounter() - t) / 1000.0, used = cpu() - c; done = true; watch.join();
    printf ("     %-34s %7.1f s  %6.1f s of CPU  %5d MB of memory  %6d MB of disk at most\n", name, s, used, (int) (most >> 20), (int) (std::max (full.load(), held() - disk) >> 20)); fflush (stdout); yosegi::test::check (bad.isEmpty(), name, __FILE__, __LINE__, bad.toStdString()); return (int) (most >> 20);
}
/** Stops a step after a while, and says how long it went on after that. */
template <typename F> void stopped (const char* name, int after, F f)
{
    const auto start = juce::Time::getMillisecondCounter(); std::atomic<juce::uint32> asked { 0 }; Job j; j.cancelled = [&] { const auto now = juce::Time::getMillisecondCounter(); if (now - start < (juce::uint32) after) return false; if (asked == 0) asked = start + (juce::uint32) after; return true; }; bool gone = false; try { f (j); } catch (const Cancelled&) { gone = true; } const auto late = (int) (juce::Time::getMillisecondCounter() - start) - after; printf ("     %-34s gone after %d ms\n", name, late); fflush (stdout); yosegi::test::check (gone && late < 1000, name, __FILE__, __LINE__, std::to_string (late) + " ms");
}
}

TEST ("stress: a long recording from the first step to the last")
{
    const auto d = tempDir().getChildFile ("stress"); d.createDirectory(); const auto wav = d.getChildFile ("long.wav"), mp3 = d.getChildFile ("long.mp3"); const String secs (minutes() * 60); printf ("     %d minutes of stereo at 48 kHz\n", minutes());
    runTool ({ toolPath ("ffmpeg"), "-v", "error", "-y", "-progress", "pipe:1", "-f", "lavfi", "-i", "anoisesrc=r=48000:a=0.25:c=pink:d=" + secs, "-f", "lavfi", "-i", "sine=f=220:r=48000:d=" + secs, "-filter_complex", "[0][1]amix=2,tremolo=f=2:d=0.9,aformat=channel_layouts=stereo,volume=3", "-c:a", "pcm_s24le", wav.getFullPathName() }, {});
    stopped ("importing, stopped", 700, [&] (const Job& j) { importMedia (wav, SR, j); }); Media m; CHECK (step ("importing", [&] { m = importMedia (wav, SR, {}); }) < 200); if (! present (m.source)) return; CHECK (m.source.frames == (int64) minutes() * 60 * SR);
    CHECK (step ("inspecting", [&] { const auto r = inspect (wav, {}); CHECK (std::isfinite (r.loudness.integrated)); }) < 300); CHECK (step ("drawing its waveform", [&] { const auto f = PcmFile::open (m.source); CHECK (Peaks::build (*f, {}) != nullptr); }) < 400);
    Recipe edit; edit.edits = { { "e", 0, m.source.frames, 100, 400, -40, 2048, {}, false }, { "h", SR * 10, m.source.frames - SR * 10, 1000, 1200, 0, 2048, {}, true } }; stopped ("editing its spectrum, stopped", 3000, [&] (const Job& j) { renderRecipe (m.source, SR, edit, j); }); CHECK (step ("editing its spectrum", [&] { renderRecipe (m.source, SR, edit, {}); }) < 200);
    Recipe slow; slow.speed = 1.1; stopped ("stretching, stopped", 3000, [&] (const Job& j) { renderRecipe (m.source, SR, slow, j); }); CHECK (step ("stretching", [&] { renderRecipe (m.source, SR, slow, {}); }) < 600);
    ConvertSettings c; c.sound.format = "mp3"; c.sound.bitrate = 192; c.sound.normalise = true; c.sound.lufs = -14; c.sound.ceiling = -1; stopped ("converting, stopped", 4000, [&] (const Job& j) { convert (wav, c, mp3, true, j); }); CHECK (! mp3.existsAsFile()); CHECK (step ("converting with a loudness", [&] { const auto r = convert (wav, c, mp3, true, {}); CHECK (r.loudness && std::abs (r.loudness->integrated + 14) < 0.5 && r.loudness->truePeakDb < -0.9); }) < 300);
    // Playing: eight tracks with effects, in blocks of 128 samples that have to be ready every 2.7 ms.
    Project p; for (int i = 0; i < 8; ++i) { auto t = trackOf (m.source, i * 1000); t.effects = { makeEffect (FxType::eq), makeEffect (FxType::compressor), makeEffect (FxType::reverb) }; p.add (t); } p.edit ("master")->effects = { makeEffect (FxType::limiter) }; Engine e (SR); e.setProject (p); std::vector<double> ms; float L[kBlock], R[kBlock]; const int blocks = std::min (minutes(), 10) * 60 * SR / kBlock; ms.reserve ((size_t) blocks);
    // The sound card asks with a high priority, so this does as well.
    goFirst(); CHECK (step ("playing ten minutes of eight tracks", [&] { for (int i = 0; i < blocks; ++i) { if (i % (SR / kBlock) == 0) e.prefetch ((int64) i * kBlock, SR * 3); /* in Yosegi a thread reads ahead like this. Without it the disk is measured, once the conversion has pushed the recording out of memory */ const auto t = std::chrono::steady_clock::now(); e.process ((int64) i * kBlock, kBlock, L, R); ms.push_back (std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t).count()); } }) < 100); goFirst (false); std::sort (ms.begin(), ms.end()); const double block = 1000.0 * kBlock / SR; const auto late = (int) (ms.end() - std::upper_bound (ms.begin(), ms.end(), block)); printf ("     a block takes %.2f ms, 99.9 %% less than %.2f, and %d of %d longer than its %.1f ms\n", ms[ms.size() / 2], ms[(size_t) ((double) ms.size() * 0.999)], late, blocks, block); CHECK (late <= blocks / 10000);
}
