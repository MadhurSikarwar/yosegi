#pragma once
#include "core/Crossing.h"
#include <chrono>
#include <thread>

/** Both ends of a crossing on two threads, as fast as they can, with an answer that is late now and then, and a delay that changes. The engine tests run it, and tests/race does under ThreadSanitizer. */
namespace yosegi::test
{
/** An amplifier by a half on the left and a quarter on the right. */
struct Halver : Processor { void update (const FxParams&) override {} void reset() override { ++resets; } void automate (int i, double v) override { changes += i == 3 ? v : 0; } void midi (const MidiBlock& b) override { notes += b.count; } void process (float* L, float* R, int n, const float*, const float*) override { for (int i = 0; i < n; ++i) { L[i] *= 0.5f; R[i] *= 0.25f; } } double changes = 0; int64 notes = 0, resets = 0; };
struct Trips { int64 blocks = 0, late = 0, wrong = 0, notes = 0, heard = 0; };
/** With `ahead` blocks of delay nobody has to wait. */
inline Trips trips (double seconds, int ahead)
{
    auto shared = std::make_unique<Crossing>(); std::atomic<bool> stop { false }; Halver plugin; Trips t; std::thread host ([&] { juce::uint32 last = 0; int64 k = 0; while (! stop) { if (answer (*shared, last, plugin) == Answer::nothing) std::this_thread::yield(); else if (++k % 200 == 0) std::this_thread::sleep_for (std::chrono::milliseconds (3)); } });
    Asking line (*shared, 8); Ferry ferry (48000, 1000, true); Ferry::Lines lines (ahead * kBlock), other (ahead * kBlock); ferry.use (&lines); ferry.begin (0); int64 at = 0; int since = 0; const auto value = [] (int64 i) { return i < 0 ? 0.f : (float) (i % 5000); }; using Clock = std::chrono::steady_clock; const auto end = Clock::now() + std::chrono::duration<double> (seconds); while (Clock::now() < end)
    {
        const int n = 1 + (int) (t.blocks * 37 % kBlock); float L[kBlock], R[kBlock]; for (int i = 0; i < n; ++i) { L[i] = value (at + i); R[i] = -L[i]; } MidiBlock m; m.add (0, 0x90, 60, 100); line.midi (m); ++t.notes; line.automate (3, 1); if (t.blocks % 700 == 699) ferry.use (t.blocks / 700 % 2 ? &lines : &other); if (t.blocks % 1500 == 1499) { ferry.reset (&line); at = 0; since = 0; for (int i = 0; i < n; ++i) { L[i] = value (i); R[i] = -L[i]; } }
        const auto until = Clock::now() + std::chrono::microseconds (500); const bool here = ferry.process (L, R, n, &line, ahead > 0 ? 12 : 1, [] {}, [&] { std::this_thread::yield(); return Clock::now() < until; }); since = here ? since + n : 0; if (! here) { ++t.late; std::this_thread::sleep_for (std::chrono::microseconds (100)); }
        // Once it has been there for a while, it is the sound of the plugin and nothing else, in its place. A step of 10000 needs 2200 samples to fade.
        if (since == at + n || since - n > 2400) for (int i = 0; i < n; ++i) { const float v = value (at + i - ahead * kBlock); t.wrong += L[i] != v * 0.5f || R[i] != -v * 0.25f; } for (int i = 0; i < n; ++i) t.wrong += ! std::isfinite (L[i]) || ! std::isfinite (R[i]); at += n; ++t.blocks;
    }
    while (line.out() != line.ready()) std::this_thread::yield(); stop = true; host.join(); t.heard = plugin.notes; return t;
}
} // namespace yosegi::test
