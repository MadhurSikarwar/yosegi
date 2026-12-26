// Everything that happens at the same time while Yosegi plays, without a window: the sound card asks for blocks, somebody edits and
// moves about and looks at the meters, and a third thread reads ahead. Built with ThreadSanitizer by tests/race/build.sh, on Linux,
// because there is none for Windows. The engine and the player are the same files that the program is made of.
#include "core/Automation.h"
#include "core/Player.h"
#include "../Trips.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>

using namespace yosegi;

static Source sound (const juce::File& f, int64 frames, int channels, double hz)
{
    PcmWriter w (f); std::vector<float> x ((size_t) (frames * channels)); for (int64 i = 0; i < frames; ++i) for (int c = 0; c < channels; ++c) x[(size_t) (i * channels + c)] = 0.3f * (float) std::sin (2 * pi * hz * (double) i / 48000 + c); w.write (x.data(), (int64) x.size()); w.finish(); return { f.getFullPathName(), frames, channels };
}
int main (int argc, char** argv)
{
    const int seconds = argc > 1 ? std::atoi (argv[1]) : 15; const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("yosegi-race-" + newId()); dir.createDirectory(); const auto a = sound (dir.getChildFile ("a.f32"), 48000 * 6, 2, 220), b = sound (dir.getChildFile ("b.f32"), 48000 * 4, 1, 330);
    // The two ends of the way to a plugin in another process. Here they are two threads, so that their use of the shared memory is watched too.
    if (argc > 2 && std::string (argv[2]) == "apart") { dir.deleteRecursively(); int bad = 0; for (int ahead : { 0, 2 }) { const auto t = test::trips (seconds, ahead); std::printf ("apart, %d blocks ahead: %lld blocks, %lld late, %lld values wrong\n", ahead, (long long) t.blocks, (long long) t.late, (long long) t.wrong); bad += t.wrong || t.blocks == 0; } return bad; }
    Project p; p.bpm = 120; auto clipOf = [] (const Source& s, int64 at) { Clip c; c.id = newId(); c.source = c.dry = s; c.start = at; c.length = s.frames; return c; };
    auto t = makeTrack ("one", 0); t.id = "one"; t.clips = { clipOf (a, 0) }; t.clips[0].effects = { makeEffect (FxType::compressor) }; t.effects = { makeEffect (FxType::eq), makeEffect (FxType::reverb), makeEffect (FxType::delay) }; t.sends = { { "bus", -6, false } }; p.add (t); auto u = makeTrack ("two", 1); u.id = "two"; u.clips = { clipOf (b, 9000) }; u.monitor = true; u.volume = { { 0, 0 }, { 96000, -12 } }; p.add (u); auto k = makeTrack ("bus", 2, Track::Kind::bus); k.id = "bus"; k.effects = { makeEffect (FxType::chorus) }; p.add (k); auto n = makeTrack ("notes", 3, Track::Kind::instrument); n.id = "notes"; n.effects = { makeEffect (FxType::synth) }; Clip c; c.id = "c"; c.midi = true; c.length = 48000 * 4; for (int i = 0; i < 16; ++i) c.notes.push_back ({ i * 9000, 8000, 50 + i, 100 }); n.clips = { c }; p.add (n); p.edit ("master")->effects = { makeEffect (FxType::limiter) };
    Engine e (48000); e.setProject (p); Player play (e); StereoMeter stereo; std::atomic<bool> done { false }; std::atomic<int64> blocks { 0 }, outside { 0 }, odd { 0 }, late { 0 }; std::atomic<double> longest { 0 };
    std::thread card ([&]
    {
        std::vector<float> L (480 + 64, 7.f), R (480 + 64, 7.f), in (480, 0.05f); const float* mic[] { in.data(), in.data() }; juce::uint32 seed = 7; while (! done)
        {
            seed = seed * 1664525u + 1013904223u; const int size = 32 + (int) (seed % 449); std::fill (L.begin(), L.end(), 7.f); std::fill (R.begin(), R.end(), 7.f); const auto from = std::chrono::steady_clock::now(); play.render (L.data() + 32, R.data() + 32, size, { mic, 2 }); stereo.add (L.data() + 32, R.data() + 32, size, 48000); const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - from).count(); longest = std::max (longest.load(), ms); late += ms > size / 48.0; ++blocks;
            // Nothing may be written beside the block, and everything in it has to be there.
            for (size_t i = 0; i < L.size(); ++i) if (const bool in = i >= 32 && i < 32 + (size_t) size; ! in) outside += L[i] != 7.f || R[i] != 7.f; else odd += ! (std::abs (L[i]) < 6) || ! (std::abs (R[i]) < 6);
        }
    });
    // Shortens and lengthens the loop as fast as it can, so that the end of it falls behind the playhead in the middle of a block again and again.
    const bool hammer = argc > 2 && std::string (argv[2]) == "loop"; if (hammer) { play.play(); const auto stop = std::chrono::steady_clock::now() + std::chrono::seconds (seconds); juce::uint32 k = 1; while (std::chrono::steady_clock::now() < stop) for (int i = 0; i < 20000; ++i) { k = k * 1664525u + 1013904223u; play.setLoop (true, 0, i & 1 ? 48000 * 5 : 256 + (int64) (k % 4000)); } done = true; card.join(); dir.deleteRecursively(); std::printf ("loop: %lld blocks, %lld samples written outside of a block, %lld missing or no numbers, longest block %.2f ms\n", (long long) blocks, (long long) outside, (long long) odd, longest.load()); return outside || odd ? 1 : 0; }
    std::thread ahead ([&] { while (! done) { e.prefetch (play.rendering(), 48000); std::this_thread::sleep_for (std::chrono::milliseconds (2)); } });
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds (seconds); std::vector<float> seen (4096); double sum = 0; int round = 0; juce::Random r (3); play.play();
    while (std::chrono::steady_clock::now() < end)
    {
        // Loops that become longer and shorter while they play, jumps, an end, stopping and starting.
        ++round; const int64 s = r.nextInt (48000 * 4); play.setLoop (round % 7 != 0, s, s + 256 + r.nextInt (48000)); if (round % 11 == 0) play.seek (r.nextInt (48000 * 5)); if (round % 17 == 0) play.setEnd (r.nextInt (48000 * 5), 100); if (round % 17 == 5) play.setEnd(); if (round % 23 == 0) play.stop(); if (! play.playing() && round % 23 == 4) play.play(); play.level = 0.5f + 0.5f * r.nextFloat();
        if (round % 5 == 0) { auto* q = p.edit ("one"); q->volumeDb = -r.nextFloat() * 12; q->effects[0].bypass = r.nextBool(); if (round % 50 == 0) std::swap (q->effects[0], q->effects[1]); if (round % 60 == 0) q->clips[0].start = r.nextInt (48000); e.setProject (p); }
        // What the interface draws.
        e.tapHash = Engine::hash (r.nextBool() ? "one" : "two"); e.masterTap.latest (seen.data(), (int) seen.size()); sum += seen[5]; e.trackTap.latest (seen.data(), 1024); sum += seen[7]; stereo.latest (seen.data(), seen.data() + 2048, 2048); sum += seen[9]; for (auto* id : { "one", "two", "bus", "master" }) if (auto* m = e.meter (id)) { sum += m->peak[0].exchange (0) + m->rms[1] + (m->clipped ? 1 : 0); } const auto l = e.loudness.report(); sum += std::isfinite (l.integrated) ? l.integrated : 0; sum += stereo.correlation + (stereo.silent ? 1 : 0); sum += (double) (play.heard() + play.outputFrame()); if (auto* x = e.processor (p.track ("one")->effects[0].id)) sum += x->reduction; if (round % 40 == 0) e.original = ! e.original; e.midiHash = Engine::hash ("notes"); std::this_thread::sleep_for (std::chrono::microseconds (300));
    }
    done = true; card.join(); ahead.join(); dir.deleteRecursively(); std::printf ("%lld blocks, %d rounds of changes, %lld samples written outside of a block, %lld missing or no numbers, longest block %.2f ms, %lld late (%d)\n", (long long) blocks, round, (long long) outside, (long long) odd, longest.load(), (long long) late, (int) (sum > 1e300)); return odd || outside ? 1 : 0;
}
