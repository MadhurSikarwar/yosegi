#include "Helpers.h"
#include "Trips.h"
#include "core/Patience.h"
#include "core/Wire.h"
using namespace yosegi; using namespace yosegi::test;

namespace
{
/** Writes down in which order it is told things. */
struct Diary : Processor { String said; void update (const FxParams&) override {} void reset() override { said << "reset "; } void automate (int i, double v) override { said << i << "=" << v << " "; ++count; } void midi (const MidiBlock& b) override { for (int i = 0; i < b.count; ++i) said << "note@" << b.events[(size_t) i].offset << " "; } void process (float* L, float* R, int n, const float*, const float*) override { said << "play" << n << " "; for (int i = 0; i < n; ++i) { L[i] += 1; R[i] = NAN; } } int latency() const override { return 7; } int count = 0; };
void that (bool ok, const char* what, const String& info, int line) { yosegi::test::check (ok, what, __FILE__, line, info.toStdString()); }
}

TEST ("apart: what a plugin is told arrives with the block, in its order")
{
    auto c = std::make_unique<Crossing>(); Asking a (*c, 1000); Diary p; juce::uint32 last = 0; float L[kBlock] { 0.25f }, R[kBlock] {}, x[kBlock], y[kBlock]; CHECK (a.out() == 0 && a.ready() == 0 && answer (*c, last, p) == Answer::nothing);
    MidiBlock m; m.add (7, 0x90, 60, 100); a.automate (5, 0.5f); a.automate (2, 0.25f); a.automate (5, 0.75f); a.automate (-1, 1); a.automate (1000, 1); a.midi (m); a.ask (L, R, 100); CHECK (a.out() == 1 && a.ready() == 0); CHECK (answer (*c, last, p) == Answer::given && a.ready() == 1); CHECK (p.said == "5=0.75 2=0.25 note@7 play100 "); a.take (x, y, 100); CHECK (x[0] == 1.25f && y[0] == 0.f && y[99] == 0.f && a.out() == 0 && a.delay (3, 100) == 7); CHECK (answer (*c, last, p) == Answer::nothing);
    // While it cannot be asked, the last value counts, and notes are due as soon as it can. Starting anew forgets the notes.
    auto trip = [&] (int n) { a.ask (L, R, n); answer (*c, last, p); a.take (x, y, n); }; p.said.clear(); a.midi (m); a.skip(); a.automate (1, 0.5f); a.midi (m); a.skip(); a.automate (1, 1.f); trip (1); CHECK (p.said == "1=1 note@0 note@0 play1 "); p.said.clear(); a.midi (m); a.reset(); a.automate (1, 0); trip (128); CHECK (p.said == "reset 1=0 play128 ");
    // More than there is room for goes with the next block, and nothing is lost.
    p.count = 0; for (int i = 0; i < 600; ++i) a.automate (i, 0.5f); for (int k = 0; k < 3; ++k) trip (8); CHECK (p.count == 600); trip (8); CHECK (p.count == 600);
    // Several can be out at a time, and come back in order.
    p.said.clear(); for (int k = 1; k <= 15; ++k) { L[0] = (float) k; a.ask (L, R, k); } CHECK (a.out() == 15); for (int k = 0; k < 15; ++k) CHECK (answer (*c, last, p) == Answer::given); CHECK (a.ready() == 15); for (int k = 1; k <= 15; ++k) { a.take (x, y, k); CHECK (x[0] == (float) k + 1); } CHECK (a.out() == 0);
}
TEST ("apart: all waiting in one block ends at the same moment")
{
    // A block of 10 ms has 8.5 for waiting, and one plugin gets 5 of them at most.
    Patience p; p.begin (0.010, 100); CHECK_NEAR (p.until (100), 100.005, 1e-9); CHECK_NEAR (p.until (100.005), 100.0085, 1e-9); CHECK (p.until (100.009) < 100.009);
    CHECK (p.until (100.060) < 100.060); // however late it is already, nobody gets anything new
    // What the others usually need stays theirs. Waiting in vain takes nothing of that away, and answers use it up.
    for (int i = 0; i < 200; ++i) { p.begin (0.010, 101 + i); p.waited (0.002, true); } p.begin (0.010, 400); CHECK_NEAR (p.until (400), 400.005, 1e-6); CHECK_NEAR (p.until (400.003), 400.0065, 1e-6);
    p.waited (0.0035, false); CHECK_NEAR (p.until (400.0035), 400.0065, 1e-6); CHECK (p.onSilence() == 0.0035 && p.onAnswers() == 0); p.waited (0.002, true); CHECK_NEAR (p.until (400.0055), 400.0085, 1e-6);
    p.finish(); deviceBlock = 0.01; CHECK_NEAR (p.until (500), 500.005, 1e-9); // outside of any block there is no such moment
}
TEST ("apart: numbers from the other process are not believed")
{
    auto fresh = [] { return std::make_unique<Crossing>(); }; Diary p; float L[kBlock] {}, R[kBlock] {}; auto spoilt = [&] (auto&& spoil) { auto c = fresh(); juce::uint32 last = 0; Asking a (*c, 1); spoil (*c, c->place[a.ask (L, R, 8)]); return answer (*c, last, p) == Answer::impossible; };
    for (int n : { 0, -1, kBlock + 1, 1 << 30, std::numeric_limits<int>::min() }) CHECK (spoilt ([n] (auto&, auto& q) { q.frames = n; })); for (int n : { -1, Crossing::maxChanges + 1 }) CHECK (spoilt ([n] (auto&, auto& q) { q.changes = n; })); for (int n : { -1, 1025 }) CHECK (spoilt ([n] (auto&, auto& q) { q.notes.count = n; })); CHECK (spoilt ([] (auto& c, auto&) { c.asked = 17; })); CHECK (p.said.isEmpty());
    // Of what the other side counts, only what can be is taken.
    auto c = fresh(); Asking a (*c, 1); a.ask (L, R, 8); a.ask (L, R, 8); for (auto n : { 0u, 3u, 1000u, ~0u }) { c->done = n; CHECK (a.ready() == 0 && a.out() == 2); } c->done = 2; CHECK (a.ready() == 2); for (auto v : { NAN, INFINITY, -INFINITY, 1e30f }) CHECK (audible (v) == 0.f); c->place[1].out[0][3] = NAN; c->place[1].out[1][5] = 1e20f; float x[kBlock], y[kBlock]; a.take (x, y, 8); CHECK (x[3] == 0.f && y[5] == 0.f); for (int d : { -1, 101, std::numeric_limits<int>::min(), std::numeric_limits<int>::max() }) { c->delay = d; CHECK (a.delay (12, 100) == 12); }
    struct Failed : Halver { void process (float* l, float*, int, const float*, const float*) override { l[0] = NAN; } } f; juce::uint32 last = 2; a.ask (L, R, 8); CHECK (answer (*c, last, f) == Answer::impossible && a.ready() == 1);
    // Whatever stands there, nobody leaves the memory or comes to no end.
    juce::Random r (8); for (int k = 0; k < 2000; ++k) { auto q = fresh(); Asking b (*q, 4); Ferry ferry (48000, 1000, false); Ferry::Lines lines (r.nextInt (600)); ferry.use (&lines); ferry.begin (0); juce::uint32 l = 0; bool fine = true; for (int i = 0; i < 30; ++i) { float u[kBlock] {}, v[kBlock] {}; auto* raw = reinterpret_cast<juce::uint32*> (q.get()); for (int j = r.nextInt (6); --j >= 0;) raw[r.nextInt ((int) (r.nextInt (4) ? 256 : sizeof (Crossing)) / 4)] = r.nextBool() ? (juce::uint32) r.nextInt() : (juce::uint32) r.nextInt (20); int tries = 0; ferry.process (u, v, 1 + r.nextInt (kBlock), &b, 1 + r.nextInt (15), [] {}, [&] { answer (*q, l, p); return ++tries < 5; }); for (int j = 0; j < kBlock; ++j) fine &= std::isfinite (u[j]) && std::isfinite (v[j]); } p.said.clear(); if (! fine) { CHECK (fine); break; } }
}
TEST ("apart: messages that break the rules are not read")
{
    auto bytes = [] (juce::uint32 mark, juce::uint32 word, juce::uint32 size, size_t there) { juce::MemoryBlock m; const juce::uint32 h[] { mark, word, 5, size }; m.append (h, sizeof (h)); m.setSize (m.getSize() + there, true); return m; }; auto broken = [] (const juce::MemoryBlock& m) { Inbox i; i.add (m.getData(), m.getSize()); return ! i.next() && i.broken(); }; const auto sign = Head::sign;
    CHECK (broken (bytes (sign + 1, 3, 0, 0))); CHECK (broken (bytes (sign, 0, 0, 0))); CHECK (broken (bytes (sign, 8, 0, 0))); CHECK (broken (bytes (sign, (juce::uint32) Word::end, 1, 1))); CHECK (broken (bytes (sign, (juce::uint32) Word::open, 4097, 0))); CHECK (broken (bytes (sign, (juce::uint32) Word::settings, 0xffffffffu, 0)));
    // In pieces of any size it is the same.
    Inbox in; const auto one = bytes (sign, (juce::uint32) Word::open, 100, 100), two = bytes (sign, (juce::uint32) Word::close, 0, 0); juce::MemoryBlock both (one); both.append (two.getData(), two.getSize()); int seen = 0; for (size_t i = 0; i < both.getSize(); ++i) { in.add (both.begin() + i, 1); while (const auto m = in.next()) { CHECK (m->number == 5 && m->text.getSize() == (seen ? 0u : 100u)); ++seen; } } CHECK (seen == 2 && ! in.broken());
    // What a plugin says about itself.
    About a; a.delay = 100; a.values = { 0.5f, 0.25f }; a.names = { "Gain", "Mix" }; const auto good = a.text(); const auto back = About::from (good, 1000); CHECK (back && back->delay == 100 && back->values == a.values && back->names == a.names); CHECK (! About::from (good, 99)); for (size_t n = 0; n < good.getSize(); ++n) CHECK (! About::from (juce::MemoryBlock (good.getData(), n), 1000)); { auto more = good; more.append ("x", 1); CHECK (! About::from (more, 1000)); } a.values = { NAN, 7.f }; const auto odd = About::from (a.text(), 1000); CHECK (odd && odd->values[0] == 0.f && odd->values[1] == 1.f); { juce::MemoryOutputStream o; o.writeInt (0); o.writeInt (0x7fffffff); o.flush(); CHECK (! About::from (o.getMemoryBlock(), 1000)); }
    StartOrder s; s.rate = 48000; s.plugin = "<P/>"; s.state = juce::MemoryBlock ("abc", 3); const auto t = StartOrder::from (s.text()); CHECK (t && t->rate == 48000 && t->plugin == s.plugin && t->state == s.state); for (double rate : { 0.0, -1.0, (double) NAN, (double) INFINITY, 1e9 }) { s.rate = rate; CHECK (! StartOrder::from (s.text())); }
    // Noise, and good messages with a few bytes changed.
    juce::Random r (5); for (int k = 0; k < 20000; ++k) { Inbox i; auto m = r.nextBool() ? both : good; if (r.nextInt (4) == 0) { m.setSize ((size_t) r.nextInt (200)); r.fillBitsRandomly (m.getData(), m.getSize()); } else for (int j = 1 + r.nextInt (4); --j >= 0;) m[(size_t) r.nextInt ((int) m.getSize())] = (char) r.nextInt (256); i.add (m.getData(), m.getSize()); while (const auto q = i.next()) if (q->text.getSize() > m.getSize()) CHECK (false); if (const auto q = About::from (m, 1000)) CHECK (q->delay >= 0 && q->delay <= 1000 && q->values.size() * 5 <= m.getSize()); StartOrder::from (m); }
}
TEST ("apart: no click when a plugin fails or comes back, and nothing is changed while it answers")
{
    juce::Random r (4); constexpr int delay = 100; for (int lead : { 0, 256 })
    {
        // The plugin is an amplifier by 1.6 with a delay of its own. It works at once, or stands still for a while.
        struct Plugin : Processor { std::array<float, delay> line {}; size_t at = 0; void update (const FxParams&) override {} void reset() override {} void process (float* L, float* R, int n, const float*, const float*) override { for (int i = 0; i < n; ++i) { const float old = line[at]; line[at] = L[i] * 1.6f; at = (at + 1) % delay; L[i] = old; R[i] = 0; } } int latency() const override { return delay; } } plugin;
        auto c = std::make_unique<Crossing>(); Asking a (*c, 0); Ferry f (SR, 1000, false); Ferry::Lines lines (delay + lead); f.use (&lines); f.begin (delay); juce::uint32 last = 0; int64 time = 0; float before = 0, steepest = 0; int away = 0, well = 0, gone = 0; bool exact = true, dry = true; auto wave = [] (int64 t) { return t < 0 ? 0.f : 0.5f * (float) std::sin (2 * pi * 300 / SR * (double) t); };
        for (int k = 0; k < 6000; ++k)
        {
            const int n = 1 + r.nextInt (kBlock); if (away == 0 && r.nextInt (80) == 0) away = 1 + r.nextInt (40); const bool works = away == 0; if (! works) --away; float L[kBlock], R[kBlock] {}; for (int i = 0; i < n; ++i) L[i] = wave (time + i); const bool here = f.process (L, R, n, &a, lead ? 15 : 1, [] {}, [&] { return works && answer (*c, last, plugin) == Answer::given; }); if (works) while (answer (*c, last, plugin) == Answer::given) {}
            well = here ? well + n : 0; gone = here ? 0 : gone + n; for (int i = 0; i < n; ++i) { steepest = std::max (steepest, std::abs (L[i] - before)); before = L[i]; const float d = wave (time + i - delay - lead); if (well - n > delay + SR / 20) exact &= L[i] == d * 1.6f; if (gone - n > SR / 20) dry &= L[i] == d; } time += n;
        }
        that (exact, "its own sound", String (lead), __LINE__); that (dry, "the dry sound", String (lead), __LINE__); that (steepest < 0.0314 * 1.3, "no click", String (lead) + ": " + String (steepest, 4), __LINE__);
    }
}
TEST ("apart: a delay that changes keeps its place")
{
    // It becomes shorter, longer than the engine knows, and the engine hears of it a little later. What counts is where an impulse comes out.
    struct Plugin : Processor { std::vector<float> line = std::vector<float> (4096); int64 at = 0; int delay = 200; void update (const FxParams&) override {} void reset() override {} void process (float* L, float* R, int n, const float*, const float*) override { for (int i = 0; i < n; ++i, ++at) { line[(size_t) at & 4095] = L[i]; L[i] = R[i] = line[(size_t) (at - delay) & 4095]; } } int latency() const override { return delay; } } plugin;
    auto c = std::make_unique<Crossing>(); Asking a (*c, 0); Ferry f (SR, 4000, false); Ferry::Lines first (200), second (700), third (50); f.use (&first); f.begin (200); juce::uint32 last = 0; int64 time = 0; int total = 200, wrong = 0, seen = 0; auto run = [&] (int blocks) { for (int k = 0; k < blocks; ++k) { float L[kBlock], R[kBlock]; for (int i = 0; i < kBlock; ++i) L[i] = R[i] = (time + i) % 4800 == 0 ? 1.f : 0.f; f.process (L, R, kBlock, &a, 1, [&] { answer (*c, last, plugin); }, [] { return false; }); for (int i = 0; i < kBlock; ++i) if (L[i] > 0.9f) { ++seen; wrong += (time + i - total) % 4800 != 0; } time += kBlock; } };
    run (200); plugin.delay = 50; run (200); CHECK (wrong == 0); plugin.delay = 700; run (3); f.use (&second); total = 700; run (300); CHECK (wrong == 0); plugin.delay = 50; run (30); f.use (&third); total = 50; run (300); that (wrong == 0 && seen > 20, "in its place", String (wrong) + " of " + String (seen), __LINE__);
}
TEST ("apart: two sides that run at the same time never see half of a block")
{
    for (int ahead : { 0, 2 }) { const auto t = trips (2.5, ahead); std::cout << "    " << t.blocks << " blocks, " << t.late << " late" << std::endl; that (t.blocks > 1000 && t.wrong == 0, "nothing wrong", String (t.wrong) + " of " + String (t.blocks), __LINE__); CHECK (t.late > 0); that (t.notes >= t.heard && t.notes - t.heard < t.blocks / 700 + 100, "notes", String (t.notes) + ", " + String (t.heard), __LINE__); }
}
