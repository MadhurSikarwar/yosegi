#include "Helpers.h"
#include "Trips.h"
using namespace yosegi; using namespace yosegi::test;

/** Writes down in which order it is told things. */
struct Diary : Processor { String said; void update (const FxParams&) override {} void reset() override { said << "reset "; } void automate (int i, double v) override { said << i << "=" << v << " "; ++count; } void midi (const MidiBlock& b) override { for (int i = 0; i < b.count; ++i) said << "note@" << b.events[(size_t) i].offset << " "; } void process (float* L, float* R, int n, const float*, const float*) override { said << "play" << n << " "; for (int i = 0; i < n; ++i) { L[i] += 1; R[i] = NAN; } } int count = 0; };

TEST ("apart: what a plugin is told arrives with the block, in its order")
{
    auto c = std::make_unique<Crossing>(); Asking a (*c, 1000); Diary p; juce::uint32 last = 0; float L[kBlock] { 0.25f }, R[kBlock] {}, x[kBlock], y[kBlock]; CHECK (a.answered() && answer (*c, last, p) == Answer::nothing);
    MidiBlock m; m.add (7, 0x90, 60, 100); a.automate (5, 0.5f); a.automate (2, 0.25f); a.automate (5, 0.75f); a.automate (-1, 1); a.automate (1000, 1); a.midi (m); a.ask (L, R, 100); CHECK (! a.answered()); CHECK (answer (*c, last, p) == Answer::given && a.answered()); CHECK (p.said == "5=0.75 2=0.25 note@7 play100 "); a.take (x, y, 100); CHECK (x[0] == 1.25f && y[0] == 0.f && y[99] == 0.f); CHECK (answer (*c, last, p) == Answer::nothing);
    // While it cannot be asked, the last value counts, and notes are due as soon as it can. Starting anew forgets the notes.
    p.said.clear(); a.midi (m); a.skip(); a.automate (1, 0.5f); a.midi (m); a.skip(); a.automate (1, 1.f); a.ask (L, R, 1); answer (*c, last, p); CHECK (p.said == "1=1 note@0 note@0 play1 "); p.said.clear(); a.midi (m); a.reset(); a.automate (1, 0); a.ask (L, R, 128); answer (*c, last, p); CHECK (p.said == "reset 1=0 play128 ");
    // More than there is room for goes with the next block, and nothing is lost.
    p.count = 0; for (int i = 0; i < 600; ++i) a.automate (i, 0.5f); for (int k = 0; k < 3; ++k) { a.ask (L, R, 8); answer (*c, last, p); } CHECK (p.count == 600); a.ask (L, R, 8); answer (*c, last, p); CHECK (p.count == 600);
}
TEST ("apart: numbers from the other process are not believed")
{
    auto fresh = [] { return std::make_unique<Crossing>(); }; Diary p; float L[kBlock] {}, R[kBlock] {}; for (int n : { 0, -1, kBlock + 1, 1 << 30 }) { auto c = fresh(); juce::uint32 last = 0; Asking a (*c, 1); a.ask (L, R, 8); c->frames = n; CHECK (answer (*c, last, p) == Answer::impossible); } for (int n : { -1, Crossing::maxChanges + 1 }) { auto c = fresh(); juce::uint32 last = 0; Asking a (*c, 1); a.ask (L, R, 8); c->changes = n; CHECK (answer (*c, last, p) == Answer::impossible); } for (int n : { -1, 1025 }) { auto c = fresh(); juce::uint32 last = 0; Asking a (*c, 1); a.ask (L, R, 8); c->notes.count = n; CHECK (answer (*c, last, p) == Answer::impossible); } CHECK (p.said.isEmpty());
    auto c = fresh(); Asking a (*c, 1); a.ask (L, R, 8); for (auto n : { 0u, 2u, ~0u }) { c->done = n; CHECK (! a.answered()); } c->done = 1; CHECK (a.answered()); for (auto v : { NAN, INFINITY, -INFINITY }) { c->out[0][3] = v; float x[kBlock], y[kBlock]; a.take (x, y, 8); CHECK (x[3] == 0.f); }
    struct Failed : Halver { void process (float* l, float*, int, const float*, const float*) override { l[0] = NAN; } } f; juce::uint32 last = 1; a.ask (L, R, 8); CHECK (answer (*c, last, f) == Answer::impossible && ! a.answered());
}
TEST ("apart: no click when a plugin fails or comes back, and nothing is changed while it answers")
{
    juce::Random r (4); constexpr int delay = 100; Seam s (SR, delay); double phase = 0; float before = 0, steepest = 0; int away = 0, well = 0, gone = 0; bool exact = true, dry = true; std::array<float, delay> line {}; size_t at = 0;
    for (int k = 0; k < 4000; ++k)
    {
        // The plugin is an amplifier by 1.6 with a delay of its own. While it is away it hears nothing, so what it held comes out when it is back.
        const int n = 1 + r.nextInt (kBlock); if (away == 0 && r.nextInt (60) == 0) away = 1 + r.nextInt (30); const bool here = away == 0; if (! here) --away; float d[kBlock], w[kBlock], o[kBlock], z[kBlock] {}, q[kBlock]; for (int i = 0; i < n; ++i) { phase += 2 * pi * 300 / SR; d[i] = 0.5f * (float) std::sin (phase - 2 * pi * 300 / SR * delay); if (here) { w[i] = line[at]; line[at] = 0.8f * (float) std::sin (phase); at = (at + 1) % delay; } }
        const float *a[] { d, z }, *b[] { w, z }; float* out[] { o, q }; s.join (a, here ? b : nullptr, out, n); well = here ? well + n : 0; gone = here ? 0 : gone + n; if (k > 20) for (int i = 0; i < n; ++i) { steepest = std::max (steepest, std::abs (o[i] - before)); before = o[i]; } else before = o[n - 1];
        if (well - n > delay + SR / 20) exact &= std::memcmp (o, w, (size_t) n * 4) == 0; if (gone - n > SR / 20) dry &= std::memcmp (o, d, (size_t) n * 4) == 0;
    }
    CHECK (exact); CHECK (dry); CHECK_NEAR (steepest, 0.0314, 0.008);
}
TEST ("apart: two sides that run at the same time never see half of a block")
{
    const auto t = trips (3); std::cout << "    " << t.blocks << " blocks, " << t.late << " late" << std::endl; CHECK (t.blocks > 1000 && t.wrong == 0); CHECK (t.late > 0); CHECK (t.notes >= t.heard && t.notes - t.heard < 100); // the last ones were still waiting
}
