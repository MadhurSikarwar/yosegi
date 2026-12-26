#include "Helpers.h"
#include "core/Player.h"
using namespace yosegi; using namespace yosegi::test;

/** Which moment of the song is heard, and what effects are told about it. The sound here says of itself where it comes from: each sample is its own frame, divided by 2^20. A float holds that exactly. */
namespace
{
constexpr double unit = 1.0 / (1 << 20);
Source counting (int64 frames) { return makeSource (frames, 2, [] (int64 i, int) { return (float) ((double) i * unit); }); }
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }

/** An effect that only holds the sound back, and compares what it is told with what it gets. */
struct Late : PluginFactory
{
    struct P : Processor
    {
        P (Late& o, int d) : owner (o), delay (d), l ((size_t) d + 1), r ((size_t) d + 1) {}
        void update (const FxParams&) override {}
        void reset() override { std::fill (l.begin(), l.end(), 0.f); std::fill (r.begin(), r.end(), 0.f); }
        int latency() const override { return delay; }
        void song (const SongTime& t) override { now = t; ++owner.told; owner.last = t; }
        void process (float* L, float* R, int n, const float*, const float*) override
        {
            if (owner.compares && L[0] > 0) { ++owner.compared; const auto here = (int64) std::llround (L[0] / unit); if (here != now.frame && owner.wrong++ < 3) printf ("     told %lld, and got %lld\n", (long long) now.frame, (long long) here); }
            for (int i = 0; i < n; ++i) { l[at] = L[i]; r[at] = R[i]; at = (at + 1) % l.size(); L[i] = l[at]; R[i] = r[at]; }
        }
        Late& owner; SongTime now; const int delay; std::vector<float> l, r; size_t at = 0;
    };
    std::map<String, int> delays; bool compares = true; int told = 0, compared = 0, wrong = 0; SongTime last; std::unique_ptr<Processor> create (const Effect& e, double) override { return std::make_unique<P> (*this, delays[e.id]); }
};
Effect plugin (const char* id) { auto e = makeEffect (FxType::plugin); e.id = id; return e; }

/** Plays a loop and says how many samples were not the ones that belong there, after the first round. */
int wrongInLoop (const Project& p, PluginFactory* f, int64 from, int64 to, int block)
{
    Engine e (SR, f); e.setProject (p); Player play (e); play.setLoop (true, from, to); play.seek (from); play.play(); std::vector<float> L ((size_t) block), R ((size_t) block); int bad = 0; const auto length = to - from;
    for (int64 at = 0; at < length * 5; at += block)
    {
        play.render (L.data(), R.data(), block); for (int i = 0; i < block; ++i) { const auto t = at + i - e.latency(); if (t < length) continue; const auto want = (double) (from + t % length) * unit; bad += std::abs (L[(size_t) i] - want) > 1e-6; }
    }
    return bad;
}
}

TEST ("transport: a loop plays all of itself, whatever delay its effects have")
{
    const auto s = counting (SR * 4); for (int64 length : { 20000, 1000 }) for (int block : { 128, 480 }) for (int kind : { 0, 1, 2, 3, 4, 5 })
    {
        // Without effects, with some on the track, on the clip, and on both of them and the master. Then with a clip elsewhere on the track whose effects take longer than those of the one in the loop, which has none or a shorter one: it is read later, so that both leave the track together.
        Late f; f.delays = { { "track", 700 }, { "clip1", 1500 }, { "clip2", 900 }, { "master", 300 } }; Project p; p.softCuts = false; auto t = trackOf (s); if (kind == 1 || kind == 3) t.effects = { plugin ("track") }; if (kind == 2 || kind == 3) t.clips[0].effects = { plugin ("clip1"), plugin ("clip2") }; if (kind >= 4) { auto far = clipOf (s, SR * 20); far.effects = { plugin ("clip1"), plugin ("clip2") }; t.clips.push_back (far); } if (kind == 5) { t.clips[0].effects = { plugin ("short") }; f.delays["short"] = 500; } p.add (t); if (kind == 3) p.edit ("master")->effects = { plugin ("master") };
        const int bad = wrongInLoop (p, &f, SR, SR + length, block); that (bad == 0, "every sample is the one that belongs there", String (length) + " frames, blocks of " + String (block) + ", effects " + String (kind) + ": " + String (bad) + " wrong", __LINE__);
    }
}

TEST ("transport: every effect is told the moment that its sound belongs to")
{
    // On clips, tracks, a bus and the master, each behind the delays of others. The sound itself says which frame it is.
    const auto s = counting (SR * 6); Late f; f.delays = { { "a", 0 }, { "b", 700 }, { "c", 64 }, { "clip1", 1500 }, { "clip2", 333 }, { "bus", 100 }, { "m1", 2000 }, { "m2", 5 } };
    Project p; p.softCuts = false; auto t = trackOf (s); t.id = "one"; t.output = "bus"; t.effects = { plugin ("a"), plugin ("b"), plugin ("c") }; t.clips[0].effects = { plugin ("clip1"), plugin ("clip2") }; p.add (t); auto b = makeTrack ("bus", 1, Track::Kind::bus); b.id = "bus"; b.effects = { plugin ("bus") }; p.add (b); p.edit ("master")->effects = { plugin ("m1"), plugin ("m2") };
    Engine e (SR, &f); e.setProject (p); Player play (e); std::vector<float> L (512), R (512); auto run = [&] (int blocks, int size) { for (int i = 0; i < blocks; ++i) play.render (L.data(), R.data(), size); }; auto fine = [&] (const char* what, int line) { that (f.wrong == 0 && f.compared > 200, what, String (f.wrong) + " of " + String (f.compared) + " wrong", line); f.wrong = f.compared = 0; };
    play.play(); run (400, 128); fine ("while it plays", __LINE__); run (300, 77); fine ("in blocks of any size", __LINE__); play.seek (SR * 2); run (300, 128); fine ("after a jump", __LINE__);
    play.setLoop (true, SR, SR + 3000); play.seek (SR); run (600, 128); fine ("in a loop that is shorter than the delays", __LINE__); CHECK (f.last.is (SongTime::looping) && f.last.is (SongTime::playing) && ! f.last.is (SongTime::recording)); play.setLoop (false, 0, 0); run (300, 480); fine ("after the loop", __LINE__); CHECK (! f.last.is (SongTime::looping));
    // While nothing moves they are told that, and where it stands.
    play.monitoring = true; play.stop(); run (50, 128); const auto still = f.last.frame; f.told = 0; run (20, 128); CHECK (! f.last.is (SongTime::playing) && f.last.frame == still && f.told == 20 * 6 /* clips are not read then */); f.wrong = f.compared = 0; play.play(); run (400, 128); fine ("and when it goes on with an open microphone", __LINE__);
    // Work that nobody listens to runs up to its start, and the frames before are said as well.
    f.wrong = f.compared = 0; Render r (p, "master", &f); r.run (SR * 3, SR * 4, [] (const float*, int64) {}); fine ("in an export", __LINE__); CHECK (f.last.is (SongTime::playing) && ! f.last.is (SongTime::looping));
}
TEST ("transport: bars and beats are the ones that the grid shows")
{
    Project p; p.bpm = 90; p.beatsPerBar = 3; p.beatOffset = 5000; p.tempos = { { SR * 7, 133, 4 }, { SR * 11, 60, 7 } }; const TempoMap t (p); int bad = 0; double before = -1e9;
    for (int64 f = -SR; f < SR * 20; f += 97)
    {
        const auto s = songTime (t, f, SR); const auto at = t.position ((double) f); const auto& part = t.at ((double) f); const double within = s.beat - s.bar; // from the start of the bar
        bad += s.bars != at.bar || std::abs (within - (at.beat + at.phase)) > 1e-5 || s.perBar != part.perBar || s.bpm != part.bpm || s.bar > s.beat + 1e-6 || std::abs (s.bar - std::round (s.bar)) > 1e-9 || s.beat < before; before = s.beat;
    }
    that (bad == 0, "every place", String (bad), __LINE__);
    // Where a tempo change cuts a bar short, the count goes on with the next bar, so its first beat is a whole one.
    for (auto& c : p.tempos) { const auto s = songTime (t, c.frame, SR); that (std::abs (s.beat - s.bar) < 1e-9 && s.bpm == c.bpm, "a change begins a bar", String (s.beat, 3) + ", " + String (s.bar, 3), __LINE__); }
    // Beats that were played by hand: the count never goes back, although no bar is as long as its tempo says.
    { Project q; q.beatsPerBar = 4; std::vector<int64> beats; juce::Random r (5); for (int i = 0; i < 200; ++i) beats.push_back (1000 + i * SR / 2 + r.nextInt (1200)); followBeats (q, beats); const TempoMap u (q); double last = -1; int back = 0; for (int64 f = 0; f < SR * 100; f += 31) { const auto s = songTime (u, f, SR); back += s.beat < last - 1e-12; last = s.beat; } that (back == 0 && q.tempos.size() > 5, "played by hand", String (back) + ", " + String ((int) q.tempos.size()) + " changes", __LINE__); }
    // Without a tempo it is the one that echoes take then.
    { const auto s = songTime (TempoMap (Project()), SR * 3, SR); CHECK (s.bpm == 120 && s.beat == 6 && s.bar == 4 && s.bars == 1 && s.perBar == 4); } { const auto s = songTime (TempoMap (Project()), -100, SR); CHECK (s.beat < 0 && s.bar == -4); }
}
namespace
{
/** Open in the first half of every beat and shut in the second, as plugins do that follow the beat. Counts on by itself within a block. */
struct Rhythm : PluginFactory
{
    struct P : Processor { SongTime now; void update (const FxParams&) override {} void reset() override {} void song (const SongTime& t) override { now = t; } void process (float* L, float* R, int n, const float*, const float*) override { for (int i = 0; i < n; ++i) { const double b = now.beat + i * now.bpm / (60 * now.rate); if (b - std::floor (b) >= 0.5) L[i] = R[i] = 0; } } };
    std::unique_ptr<Processor> create (const Effect& e, double) override { late.compares = false; if (e.id == "late") return std::make_unique<Late::P> (late, 900); return std::make_unique<P>(); } Late late;
};
}
TEST ("transport: an effect that follows the beat does so to the sample, played and exported")
{
    const auto s = makeSource (SR * 8, 2, [] (int64, int) { return 0.5f; }); Project p; p.bpm = 100; p.beatOffset = 2000; p.tempos = { { SR * 4, 140, 4 } }; auto t = trackOf (s); t.effects = { plugin ("late"), plugin ("gate") }; p.add (t); const TempoMap tempo (p);
    auto wrong = [&] (const std::vector<float>& x, int64 from) { int bad = 0; for (size_t i = 0; i < x.size(); ++i) { const double b = tempo.score ((double) (from + (int64) i)), part = b - std::floor (b); if (part < 1e-3 || part > 1 - 1e-3 || std::abs (part - 0.5) < 1e-3) continue; /* within a few samples of the switch, and of the change of tempo inside a block */ bad += (x[i] > 0.4f) != (part < 0.5); } return bad; };
    Rhythm f; Render r (p, "master", &f); std::vector<float> made; r.run (SR, SR * 7, [&] (const float* v, int64 n) { for (int64 i = 0; i < n; i += 2) made.push_back (v[i]); }); const int a = wrong (made, SR); that (a <= kBlock, "exported", String (a), __LINE__);
    Rhythm g; Engine e (SR, &g); e.setProject (p); Player play (e); play.play(); std::vector<float> heard, L (333), R (333); while (heard.size() < (size_t) SR * 7) { play.render (L.data(), R.data(), 333); heard.insert (heard.end(), L.begin(), L.end()); } heard.erase (heard.begin(), heard.begin() + e.latency() + 1000); const int b = wrong (heard, 1000); that (b <= kBlock, "played", String (b), __LINE__);
}
