#include "Helpers.h"
#include "core/Automation.h"
#include <cstdlib>
#include <new>

using namespace yosegi;
using namespace yosegi::test;

/** What must not happen while a sound card waits. */
namespace watched { static thread_local bool on = false; static thread_local int taken = 0, given = 0; struct Scope { Scope() { taken = given = 0; on = true; } ~Scope() { on = false; } }; }
#if ! defined (__SANITIZE_ADDRESS__) && ! defined (__SANITIZE_THREAD__)
void* operator new (size_t n) { if (watched::on) ++watched::taken; if (auto* p = std::malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete (void* p) noexcept { if (watched::on && p) ++watched::given; std::free (p); }
void operator delete (void* p, size_t) noexcept { if (watched::on && p) ++watched::given; std::free (p); }
#endif

namespace
{
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
Clip notes() { Clip c; c.id = newId(); c.midi = true; c.length = SR * 4; for (int i = 0; i < 32; ++i) c.notes.push_back ({ i * SR / 8, SR / 9, 40 + i, 100 }); return c; }
/** Something of everything: every effect on a clip, a track, a bus and the master, curves, sends, a sidechain, notes and two instruments. */
Project everything()
{
    Project p; p.bpm = 120; const auto s = makeSource (SR * 4, 2, noise (0.3)); auto t = trackOf (s); t.id = "one"; t.clips[0].effects = { makeEffect (FxType::reverb), makeEffect (FxType::compressor) }; t.clips[0].fadeIn = 4000; t.clips[0].level = { { 0, 0 }, { SR, -12 } }; auto second = clipOf (s, SR * 2); t.clips.push_back (second);
    for (auto& f : allSpecs()) if (f.type != FxType::plugin && f.type != FxType::synth && f.type != FxType::sampler) { auto e = makeEffect (f.type); if (f.type == FxType::room) { e.impulse = makeSource (SR / 2, 2, noise (0.1, 3)); e.set ("room", 8); } if (f.type == FxType::compressor) e.sidechain = "two"; if (f.type == FxType::delay) e.set ("sync", 3); t.effects.push_back (e); }
    p.add (t); auto u = trackOf (s, SR / 2); u.id = "two"; auto b = makeTrack ("bus", 2, Track::Kind::bus); b.id = "bus"; b.effects = { makeEffect (FxType::reverb) }; u.sends = { { "bus", -6, false } }; u.volume = { { 0, 0 }, { SR * 2, -20 } }; u.panning = { { 0, -1 }, { SR * 3, 1 } }; p.add (u); p.add (b); auto* one = p.edit ("one"); one->sends = { { "bus", -3, true } };
    for (auto& lane : possibleLanes (p, *one)) if (const auto i = laneInfo (p, *one, lane)) one->lanes.push_back ({ lane, { { 0, i->lo }, { SR, i->hi }, { SR * 3, i->lo } } });
    for (auto type : { FxType::synth, FxType::sampler }) { auto k = makeTrack ("notes", 3, Track::Kind::instrument); auto e = makeEffect (type); if (type == FxType::sampler) e.impulse = makeSource (SR, 1, tone (220)); k.effects = { e, makeEffect (FxType::chorus) }; k.clips = { notes() }; p.add (k); } p.edit ("master")->effects = { makeEffect (FxType::multiband), makeEffect (FxType::limiter) }; return p;
}
/** An effect that goes wrong once in a while. */
struct Broken : PluginFactory
{
    struct P : Processor { Broken& b; explicit P (Broken& x) : b (x) {} void update (const FxParams&) override {} void reset() override { ++b.resets; } void process (float* L, float*, int n, const float*, const float*) override { if (b.bad-- == 0) L[n / 2] = NAN; } }; int bad = 1 << 30; std::atomic<int> resets { 0 }; std::unique_ptr<Processor> create (const Effect&, double) override { return std::make_unique<P> (*this); }
};
}

TEST ("realtime: a block takes no memory and gives none back")
{
    auto p = everything(); Engine e (SR); e.setProject (p); float L[kBlock], R[kBlock]; std::vector<float> in (kBlock, 0.1f); const float* mic[] { in.data(), in.data() }; const MidiMessage key { 5, 0x90, 60, 100 }; float top = 0; int64 pos = 0; int blocks = 0, taken = 0, given = 0;
    auto run = [&] (int n, bool rolling) { for (int i = 0; i < n; ++i, pos += rolling ? kBlock : 0, ++blocks) { { const watched::Scope w; e.process (pos, kBlock, L, R, rolling, { mic, 2, &key, 1, 0 }); } taken += watched::taken; given += watched::given; for (int k = 0; k < kBlock; ++k) top = std::max (top, std::abs (L[k])); } };
    // From the first block on, after jumps, while it stands still, and when the project changes in between.
    run (SR * 4 / kBlock, true); { const watched::Scope w; e.reset(); } taken += watched::taken; pos = SR; run (50, true); run (50, false); p.edit ("one")->volumeDb = -3; p.edit ("one")->effects.erase (p.edit ("one")->effects.begin()); e.setProject (p); run (100, true); p.edit ("one")->effects.clear(); p.edit ("one")->lanes.clear(); e.setProject (p); e.setProject (p); run (100, true); that (taken == 0 && given == 0 && top > 0.01f, "memory", String (taken) + " taken and " + String (given) + " given back in " + String (blocks) + " blocks", __LINE__);
    { const watched::Scope w; std::vector<int> v (100); juce::ignoreUnused (v.data()); } 
   #if ! defined (__SANITIZE_ADDRESS__) && ! defined (__SANITIZE_THREAD__)
    CHECK (watched::taken == 1); // the watch itself works
   #endif
}
TEST ("realtime: a value that is no number is gone after its block")
{
    // From a microphone, into effects that remember.
    { Project p; auto t = makeTrack ("mic", 0); t.monitor = true; t.effects = { makeEffect (FxType::eq), makeEffect (FxType::reverb), makeEffect (FxType::compressor), makeEffect (FxType::delay) }; p.add (t); Engine e (SR); e.setProject (p); float L[kBlock], R[kBlock]; std::vector<float> in (kBlock); const float* mic[] { in.data() }; bool fine = true; float top = 0; for (int i = 0; i < 400; ++i) { for (size_t k = 0; k < in.size(); ++k) in[k] = 0.3f * (float) std::sin ((double) (i * kBlock + (int) k) * 0.05); if (i == 100) in[7] = NAN; if (i == 101) in[9] = INFINITY; e.process (0, kBlock, L, R, false, { mic, 1 }); for (int k = 0; k < kBlock; ++k) { fine &= std::isfinite (L[k]) && std::isfinite (R[k]); if (i > 200) top = std::max (top, std::abs (L[k])); } } CHECK (fine && top > 0.1f && top < 2); CHECK (std::isfinite (e.loudness.truePeak.load()) && std::isfinite (e.meter ("master")->rms[0].load())); }
    // From an effect: what came in goes past it for this block.
    { Broken f; f.bad = 100; Project p; auto t = trackOf (makeSource (SR * 2, 2, tone (440))); auto x = makeEffect (FxType::plugin); t.effects = { x, makeEffect (FxType::reverb) }; p.add (t); Engine e (SR, &f); e.setProject (p); const int before = f.resets; float L[kBlock], R[kBlock]; bool fine = true; float top = 0; for (int i = 0; i < 200; ++i) { e.process (i * kBlock, kBlock, L, R); for (int k = 0; k < kBlock; ++k) fine &= std::isfinite (L[k]); if (i == 100 || i > 150) for (int k = 0; k < kBlock; ++k) top = std::max (top, std::abs (L[k])); } CHECK (fine && top > 0.2f && f.resets == before + 1); }
}
TEST ("realtime: everything works at every rate a project can have")
{
    const auto p = everything(); for (int rate : { 8000, 11025, 16000, 21999, 22050, 44100, 88200, 96000, 192000, 384000 }) { Engine e (rate); auto q = p; q.sampleRate = rate; e.setProject (q); float L[kBlock], R[kBlock], top = 0; bool fine = true; for (int i = 0; i < 600; ++i) { e.process ((int64) i * kBlock, kBlock, L, R); for (int k = 0; k < kBlock; ++k) { fine &= std::isfinite (L[k]) && std::isfinite (R[k]); top = std::max (top, std::abs (L[k])); } if (i == 300) e.reset(); } that (fine && top > 0.001f && top < 8, "sound", String (rate) + " Hz, up to " + String (top, 3), __LINE__); }
}
