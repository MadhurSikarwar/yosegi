#include "Helpers.h"
#include "core/Player.h"
using namespace yosegi; using namespace yosegi::test;

namespace
{
/** A plugin whose delay changes while it plays. It lowers the level by half. */
struct Shifty : PluginFactory
{
    struct P : Processor { Shifty& f; std::vector<float> l = std::vector<float> (8192), r = std::vector<float> (8192); int64 at = 0; int told; explicit P (Shifty& x) : f (x), told (x.delay) {} void update (const FxParams&) override {} void reset() override { std::fill (l.begin(), l.end(), 0.f); std::fill (r.begin(), r.end(), 0.f); ++f.resets; } int latency() const override { return told; } bool settle (bool onlyLonger) override { if (f.delay == told || (onlyLonger && f.delay < told)) return false; told = f.delay; return true; } void planned (int d) override { f.plan = d; }
        void process (float* L, float* R, int n, const float*, const float*) override { if (++f.blocks == f.changeAt) f.delay = f.changeTo; for (int i = 0; i < n; ++i, ++at) { l[(size_t) at & 8191] = L[i]; r[(size_t) at & 8191] = R[i]; L[i] = l[(size_t) (at - f.delay) & 8191] * 0.5f; R[i] = r[(size_t) (at - f.delay) & 8191] * 0.5f; } } };
    int delay = 100, blocks = 0, changeAt = -1, changeTo = 0, plan = -1, made = 0, resets = 0; juce::StringArray expected; std::unique_ptr<Processor> create (const Effect&, double) override { ++made; return std::make_unique<P> (*this); } void expect (const std::vector<const Effect*>& e, double) override { for (auto* x : e) expected.add (x->id); }
};
Effect plugin (const char* id) { auto e = makeEffect (FxType::plugin); e.id = id; return e; }
}

TEST ("latency: an effect whose delay changes is in time again with the next plan")
{
    // A track with it and one without, where an impulse every tenth of a second shows whether both are in the same place.
    const auto s = makeSource (SR * 6, 2, [] (int64 i, int) { return i % 4800 == 0 ? 0.5f : 0.f; }); Shifty f; Project p; auto t = trackOf (s); t.id = "a"; t.effects = { plugin ("x") }; p.add (t); auto u = trackOf (s); u.id = "b"; p.add (u); Engine e (SR, &f); e.setProject (p); CHECK (f.made == 1 && f.expected.joinIntoString (",") == "x"); int64 pos = 0; auto wrong = [&] (int blocks) { int bad = 0, seen = 0; for (int k = 0; k < blocks; ++k, pos += kBlock) { float L[kBlock], R[kBlock]; e.process (pos, kBlock, L, R); for (int i = 0; i < kBlock; ++i) if (std::abs (L[i]) > 0.1f) { ++seen; bad += (pos + i - e.latency()) % 4800 != 0 || std::abs (L[i] - 0.75f) > 1e-3f; } } return seen ? bad : -1; };
    CHECK (e.latency() == 100 && ! e.settle() && wrong (200) == 0 && f.plan == 100); f.delay = 900; CHECK (e.settle()); e.setProject (p); wrong (20); CHECK (e.latency() == 900 && f.made == 1 && wrong (300) == 0 && f.plan == 900); f.delay = 30; CHECK (! e.settle (true) && e.settle()); e.setProject (p); wrong (20); CHECK (e.latency() == 30 && wrong (300) == 0 && f.made == 1);
}
TEST ("latency: a mix in which a delay grows starts from the beginning, and only then")
{
    const auto s = makeSource (SR * 3, 2, noise (0.3)); Project p; auto t = trackOf (s); t.effects = { plugin ("x") }; p.add (t); p.add (trackOf (s)); const auto dir = tempDir(); auto make = [&] (Shifty& f, const char* name) { Render r (p, "master", &f); const auto to = dir.getChildFile (name); bounceToFile (r, 0, SR * 3, to, std::nullopt); juce::MemoryBlock m; to.loadFileAsData (m); return m; };
    Shifty a, b, c, d; b.changeAt = 700; b.changeTo = 1200; c.delay = 1200; d.delay = 1200; d.changeAt = 700; d.changeTo = 300; const auto one = make (a, "one.f32"), two = make (b, "two.f32"), three = make (c, "three.f32"); CHECK (one.getSize() == (size_t) SR * 3 * 8 && one == three && two == three); CHECK (b.made == 1 && b.resets == 2 && a.resets == 1); make (d, "four.f32"); CHECK (d.resets == 1); // a shorter one can be held back, and is not a reason
}
TEST ("latency: a curve switches an effect where its sound comes out")
{
    // It halves the level, and is switched off after one second. However long its delay is, that is heard at one second.
    const auto s = makeSource (SR * 3, 2, [] (int64, int) { return 0.4f; }); for (int delay : { 0, 100, 5000 }) { Shifty f; f.delay = delay; Project p; auto t = trackOf (s); t.id = "a"; t.effects = { plugin ("x") }; t.lanes = { { "fx:x:on", { { 0, 1 }, { SR, 0 } } } }; p.add (t); Render r (p, "master", &f); std::vector<float> x; r.run (0, SR * 2, [&] (const float* v, int64 n) { for (int64 i = 0; i < n; i += 2) x.push_back (v[i]); }); const auto at = std::find_if (x.begin(), x.end(), [] (float v) { return v > 0.3f; }) - x.begin(); CHECK_NEAR ((double) at, SR, 500); }
}
TEST ("latency: plugins that are not heard are not started")
{
    Shifty f; Project p; const auto s = makeSource (SR, 2, noise (0.1)); for (auto* id : { "a", "b", "c" }) { auto t = trackOf (s); t.id = id; t.effects = { plugin ((String (id) + "x").toRawUTF8()) }; t.clips[0].effects = { plugin ((String (id) + "y").toRawUTF8()) }; p.add (t); } Render r (p, "b", &f); CHECK (f.made == 2 && f.expected.joinIntoString (",") == "by,bx"); Shifty g; Render all (p, "master", &g); CHECK (g.made == 6 && g.expected.size() == 6);
}
TEST ("latency: a plugin that is taken away is freed without another change")
{
    // The sound thread only lets go of it. Until now it was freed with the next change of the project, so that a plugin nobody has any more went on running for as long as nobody did anything.
    struct Counted : PluginFactory
    {
        struct P : Processor { int& n; explicit P (int& x) : n (x) { ++n; } ~P() override { --n; } void update (const FxParams&) override {} void reset() override {} void process (float*, float*, int, const float*, const float*) override {} };
        int alive = 0; std::unique_ptr<Processor> create (const Effect&, double) override { return std::make_unique<P> (alive); }
    } f;
    const auto s = makeSource (SR, 2, noise (0.1)); Project with; auto t = trackOf (s); t.id = "a"; t.effects = { plugin ("x") }; with.add (t); auto without = with; without.edit ("a")->effects.clear();
    Engine e (SR, &f); float L[kBlock], R[kBlock]; e.setProject (with); e.process (0, kBlock, L, R); CHECK (f.alive == 1);
    e.setProject (without); CHECK (f.alive == 1); /* it may still be playing */ e.process (kBlock, kBlock, L, R); e.tidy(); CHECK (f.alive == 0);
    // The same while the song is stopped. Nothing is asked of the engine then, but the sound card goes on asking the player.
    Player play (e); std::vector<float> l (480), r (480); e.setProject (with); play.play(); play.render (l.data(), r.data(), 480); CHECK (f.alive == 1); play.stop(); for (int i = 0; i < 4; ++i) play.render (l.data(), r.data(), 480); e.tidy(); CHECK (f.alive == 1);
    e.setProject (without); play.render (l.data(), r.data(), 480); e.tidy(); CHECK (f.alive == 0); CHECK (std::all_of (l.begin(), l.end(), [] (float v) { return v == 0; }));
}
