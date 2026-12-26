#pragma once
#include "core/Crossing.h"
#include <chrono>
#include <thread>

/** Both ends of a crossing on two threads, as fast as they can, with an answer that is late now and then. The engine tests run it, and tests/race does under ThreadSanitizer. */
namespace yosegi::test
{
struct Halver : Processor { void update (const FxParams&) override {} void reset() override { ++resets; } void automate (int i, double v) override { changes += i == 3 ? v : 0; } void midi (const MidiBlock& b) override { notes += b.count; } void process (float* L, float* R, int n, const float*, const float*) override { for (int i = 0; i < n; ++i) { L[i] *= 0.5f; R[i] *= 0.25f; } } double changes = 0; int64 notes = 0, resets = 0; };
struct Trips { int64 blocks = 0, late = 0, wrong = 0, notes = 0, heard = 0; };
inline Trips trips (double seconds)
{
    auto shared = std::make_unique<Crossing>(); std::atomic<bool> stop { false }; Halver plugin; Trips t; std::thread host ([&] { juce::uint32 last = 0; int64 k = 0; while (! stop) { if (answer (*shared, last, plugin) == Answer::nothing) std::this_thread::yield(); else if (++k % 200 == 0) std::this_thread::sleep_for (std::chrono::milliseconds (3)); } });
    Asking line (*shared, 8); Seam seam (48000, 0); const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double> (seconds); while (std::chrono::steady_clock::now() < end)
    {
        const int n = 1 + (int) (t.blocks * 37 % kBlock); float L[kBlock], R[kBlock], x[kBlock], y[kBlock], a[kBlock], b[kBlock]; for (int i = 0; i < n; ++i) { L[i] = (float) (t.blocks % 1000 + i); R[i] = -L[i]; } MidiBlock m; m.add (0, 0x90, 60, 100); line.midi (m); ++t.notes; line.automate (3, 1); bool here = false;
        if (line.answered()) { line.ask (L, R, n); for (const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds (500); ! (here = line.answered()) && std::chrono::steady_clock::now() < until;) std::this_thread::yield(); } else { line.skip(); std::this_thread::sleep_for (std::chrono::microseconds (100)); } if (here) line.take (x, y, n); else ++t.late;
        const float *d[] { L, R }, *w[] { x, y }; float* o[] { a, b }; seam.join (d, here ? w : nullptr, o, n); for (int i = 0; i < n; ++i) t.wrong += here && (x[i] != L[i] * 0.5f || y[i] != R[i] * 0.25f); for (int i = 0; i < n; ++i) t.wrong += ! std::isfinite (a[i]) || ! std::isfinite (b[i]); ++t.blocks;
    }
    while (! line.answered()) std::this_thread::yield(); stop = true; host.join(); t.heard = plugin.notes; return t;
}
} // namespace yosegi::test
