#include "Engine.h"
#include "Edit.h"
#include "Automation.h"
#include "Tempo.h"

namespace yosegi
{
using Buf = std::array<float, kBlock>;

/* ---------- meters ---------- */
void Meter::add (const float* L, const float* R, int n, double sr)
{
    const float* in[] { L, R }; const double k = std::exp (-n / (0.08 * sr)); bool over = false;
    for (size_t c = 0; c < 2; ++c)
    {
        float top = 0; double sum = 0; for (int i = 0; i < n; ++i) { top = std::max (top, std::abs (in[c][i])); sum += (double) in[c][i] * in[c][i]; }
        float seen = peak[c]; while (top > seen && ! peak[c].compare_exchange_weak (seen, top)) {}
        const double r = rms[c]; rms[c] = (float) std::sqrt (r * r * k + sum / n * (1 - k)); over |= top > 1.f;
    }
    if (over) clipped = true;
}
static constexpr auto relaxed = std::memory_order_relaxed;
void Tap::add (const float* L, const float* R, int n) { const auto w = written.load (relaxed); for (int i = 0; i < n; ++i) data[(size_t) ((w + i) & (size - 1))].store ((L[i] + R[i]) * 0.5f, relaxed); written.store (w + n, std::memory_order_release); }
void Tap::latest (float* d, int n) const { const auto w = written.load (std::memory_order_acquire); for (int i = 0; i < n; ++i) { const auto k = w - n + i; d[i] = k < 0 ? 0.f : data[(size_t) (k & (size - 1))].load (relaxed); } }

void StereoMeter::add (const float* L, const float* R, int n, double sr)
{
    const double k = std::exp (-1 / (0.25 * sr)); auto w = written.load();
    for (int i = 0; i < n; ++i) { const double a = L[i], b = R[i]; lr = a * b + (lr - a * b) * k; ll = a * a + (ll - a * a) * k; rr = b * b + (rr - b * b) * k; l[(size_t) ((w + i) & (size - 1))].store (L[i], relaxed); r[(size_t) ((w + i) & (size - 1))].store (R[i], relaxed); }
    written.store (w + n, std::memory_order_release); const double e = std::sqrt (ll * rr); silent = ll + rr < 1e-9; correlation = e > 1e-12 ? (float) juce::jlimit (-1.0, 1.0, lr / e) : 0.f;
}
void StereoMeter::latest (float* a, float* b, int n) const { const auto w = written.load (std::memory_order_acquire); for (int i = 0; i < n; ++i) { const auto k = w - n + i; a[i] = k < 0 ? 0.f : l[(size_t) (k & (size - 1))].load (relaxed); b[i] = k < 0 ? 0.f : r[(size_t) (k & (size - 1))].load (relaxed); } }

static double shape (FadeCurve c, double t) { return c == FadeCurve::linear ? t : c == FadeCurve::equalPower ? std::sin (t * pi / 2) : t * t * (3 - 2 * t); }
double fadeGain (const Clip& c, int64 i)
{
    double g = 1; if (i < c.fadeIn) g *= shape (c.curve, (i + 0.5) / (double) c.fadeIn);
    if (const auto left = c.length - i; left <= c.fadeOut) g *= shape (c.curve, std::max (0.0, (left - 0.5) / (double) c.fadeOut)); return g;
}

/** True when every sample is a number. Zero times anything else is none. */
static bool sound (const float* L, const float* R, int n) { float s = 0; for (int i = 0; i < n; ++i) s += L[i] * 0.f + R[i] * 0.f; return s == 0; }

/* ---------- plan: an immutable description the audio thread swaps in ---------- */
/** One effect plus a dry path of equal delay, so bypassing neither shifts timing nor clicks. */
struct Engine::Slot
{
    Slot (FxType t, std::shared_ptr<Processor> p) : type (t), proc (std::move (p)), dry (proc ? proc->latency() : 0), instrument (proc && proc->generates()) {}
    FxType type; const std::shared_ptr<Processor> proc; /* another slot takes it over when its delay changes */ DelayLine dry; const bool instrument; Smooth wet { 1 }; bool bypass = false;
    void reset() { if (proc) proc->reset(); dry.reset(); wet.cur = NAN; }
    void process (float* L, float* R, int n, bool original, double sr, const float* sl, const float* srr)
    {
        if (! proc) return;
        wet.target = bypass || (original && ! instrument) ? 0 : 1; const double d = wet.step (n, sr, 0.008); Buf a, b; dry.process (L, R, a.data(), b.data(), n); proc->process (L, R, n, sl, srr);
        // A value that is no number would stay in the memory of a filter, and of all that follow, until the program ends. The effect forgets what it heard, and this block goes past it.
        if (! sound (L, R, n)) { proc->reset(); std::copy_n (a.data(), n, L); std::copy_n (b.data(), n, R); }
        if (d == 0 && wet.cur == 1) return;
        double w = wet.cur; for (int i = 0; i < n; ++i) { w += d; const auto k = (size_t) i; L[i] = (float) (a[k] + (L[i] - a[k]) * w); R[i] = (float) (b[k] + (R[i] - b[k]) * w); }
        wet.finish (d, w); if (wet.cur == 0) proc->reduction = 0;
    }
};
/** A curve for one setting of an effect. Below 100 the index is a parameter, from 100 on an EQ band's frequency, gain or Q, and -1 switches the effect on and off. */
struct ParamLane { int index; std::vector<AutoPoint> points; bool stepped, log; double last = NAN; };
struct Engine::SlotPlan
{
    std::shared_ptr<Slot> slot; FxParams params; bool bypass; int side = -1; std::shared_ptr<DelayLine> sideDelay; int late = 0; std::vector<ParamLane> lanes; bool syncs = false; bool synced() const { return syncs; }
    /** Moves the settings to where their curves are. Effects glide to a new value over some milliseconds, so curves are read that much `ahead`; switches are not. Allocates nothing. */
    void follow (int64 frame, int64 ahead, int64 leaves /* the moment whose sound comes out of the effect now */, const TempoMap& tempo, double sr)
    {
        bool moved = false;
        for (auto& l : lanes)
        {
            const double v = curveAt (l.points, l.index < 0 ? leaves /* switched where its sound comes out */ : l.stepped || slot->type == FxType::plugin ? frame : frame + ahead, l.stepped, l.log); if (v == l.last) continue; l.last = v;
            if (l.index < 0) { slot->bypass = v < 0.5; continue; }
            if (slot->type == FxType::plugin) { if (slot->proc) slot->proc->automate (l.index, v); continue; }
            if (l.index < 100) params.p[(size_t) l.index] = v; else { auto& b = params.bands[(size_t) (l.index - 100) / 3]; (l.index % 3 == 1 ? b.freq : l.index % 3 == 2 ? b.gain : b.q) = v; } moved = true;
        }
        if (synced())
        {
            const auto note = juce::roundToInt (params.p[6]); double ms = noteBeats (note) * (tempo.empty() ? sr / 2 : tempo.at ((double) frame).beat) / sr * 1000; while (ms > 4000) ms /= 2;
            if (note > 0 && ms != params.p[0]) { params.p[0] = ms; moved = true; }
        }
        if (moved && slot->proc) slot->proc->update (params);
    }
};
static std::vector<ParamLane> lanesFor (const Project& p, const Track& t, const Effect& e)
{
    std::vector<ParamLane> r;
    for (auto& l : t.lanes)
    {
        const auto [id, what] = effectLane (l.target); if (id != e.id || l.points.empty()) continue; const auto info = laneInfo (p, t, l.target); if (! info || (what.startsWith ("band") && what.substring (4).getIntValue() >= maxBands)) continue; int index = -1;
        if (what == "on") {} else if (e.type == FxType::plugin) index = what.substring (1).getIntValue(); else if (what.startsWith ("band")) index = 100 + 3 * what.substring (4).getIntValue() + (what.endsWith (".freq") ? 0 : what.endsWith (".gain") ? 1 : 2);
        else { const auto& ps = spec (e.type).params; for (size_t i = 0; i < ps.size(); ++i) if (what == ps[i].key) index = (int) i; }
        r.push_back ({ index, l.points, info->stepped, info->log });
    }
    return r;
}
struct Engine::ClipPlan
{
    Clip clip; std::shared_ptr<const PcmFile> wet, dry; double gain; Lips lips;
    std::vector<SlotPlan> chain; int late = 0; int64 tail = 0; std::shared_ptr<bool> running; // effects of its own, their delay, how long they ring on, and whether they were heard last time
    /** Level at a frame counted from the clip's start, which may lie a little outside it. */
    double level (int64 i) const { return edge (i) * lineGain (clip, i); }
    double edge (int64 i) const { const double g = gain * lipIn (lips, i) * (tail > 0 ? 1 : lipOut (lips, clip.length, i)); return i >= 0 && i < clip.length && (i < clip.fadeIn || clip.length - i <= clip.fadeOut) ? g * fadeGain (clip, i) : g; } // with effects that ring on, the end fades on its way into them instead
    int64 from() const { return clip.start - lips.before; } int64 to() const { return clip.end() + lips.after; }
};
struct Engine::Edge { int from; bool pre, main; double gain; std::shared_ptr<DelayLine> delay; std::shared_ptr<Smooth> smooth; std::vector<AutoPoint> points; };
struct Engine::Node
{
    Meter meter; Smooth in { 1 }, gl { 1 }, gr { 1 }, gate { 1 }; Buf L {}, R {}, preL {}, preR {}; std::map<String, std::shared_ptr<Smooth>> sends;
    MidiBlock midi; std::array<bool, 128> held {}; int64 expected = -1; const MidiPart* seen = nullptr; // notes started by clips
    void reset() { in.cur = gl.cur = gr.cur = gate.cur = NAN; held.fill (false); expected = -1; } // sends belong to the thread that builds plans
};
struct Engine::NodePlan
{
    std::shared_ptr<Node> node; std::vector<SlotPlan> chain; std::vector<ClipPlan> clips; std::vector<Edge> inputs; std::vector<AutoPoint> volume, pan, mute; std::shared_ptr<const MidiPart> part; bool notes = false, armed = false; int inLatency = 0, stage = 0; /* the delay of the slowest clip */ std::shared_ptr<DelayLine> align;
    double inGain = 1, volumeDb = 0, panPos = 0; bool audible = true, monitor = false, stereoIn = false, used = true; int input = 0, outLatency = 0; juce::uint32 idHash = 0;
};
struct Engine::Plan { std::vector<NodePlan> nodes; int output = 0; TempoMap tempo; };

bool pluginState (const String& s, juce::MemoryBlock& m)
{
    // The text begins with the number of bytes, and JUCE makes room for as many as it says.
    const auto size = s.upToFirstOccurrenceOf (".", false, false); if (size.isEmpty() || size.length() > 9 || ! size.containsOnly ("0123456789")) return false; const auto n = (int64) size.getIntValue(), letters = (int64) s.getNumBytesAsUTF8() - size.length() - 1;
    return n <= 64 << 20 && letters >= (n * 8 + 5) / 6 && letters <= (n * 8 + 5) / 6 + 4 && m.fromBase64Encoding (s) && (int64) m.getSize() == n;
}

Engine::Engine (double r, PluginFactory* f) : loudness (r), sr (r), factory (f) {}
Engine::~Engine() { delete pending.exchange (nullptr); delete current; collect(); }
void Engine::retryPlugins() { const juce::ScopedLock sl (prefetchLock); std::erase_if (slots, [] (auto& s) { return s.second->type == FxType::plugin && ! s.second->proc; }); }
bool Engine::settle (bool onlyLonger) { bool r = false; for (auto& s : slots) if (s.second->type == FxType::plugin && s.second->proc) r |= s.second->proc->settle (onlyLonger); return r; }
void Engine::collect() { for (auto& r : retired) delete r.exchange (nullptr); }

std::shared_ptr<DelayLine> Engine::delayFor (const String& key, int length, std::map<String, std::shared_ptr<DelayLine>>& keep)
{
    auto it = delays.find (key); auto d = it != delays.end() && it->second->len == length ? it->second : std::make_shared<DelayLine> (length); keep[key] = d; return d;
}

void Engine::setProject (const Project& p)
{
    collect(); auto plan = std::make_unique<Plan>(); std::vector<const Track*> all; for (auto& t : p.tracks) all.push_back (t.get()); all.push_back (p.master.get());
    const int count = (int) all.size(), master = count - 1; std::map<String, int> index; for (int i = 0; i < count; ++i) index[all[(size_t) i]->id] = i;
    auto find = [&] (const String& id) { auto it = index.find (id); return it == index.end() ? -1 : it->second; };

    // Who feeds whom. A sidechain that would make a circle is ignored and the effect listens to itself.
    std::vector<std::vector<int>> feeds ((size_t) count);
    auto needs = [&] (int a, int b) { std::vector<bool> seen ((size_t) count); std::vector<int> next { a }; while (! next.empty()) { const int i = next.back(); next.pop_back(); if (i == b) return true; if (seen[(size_t) i]) continue; seen[(size_t) i] = true; for (int f : feeds[(size_t) i]) next.push_back (f); } return false; };
    auto link = [&] (int from, int to) { if (from < 0 || to < 0 || needs (from, to)) return false; feeds[(size_t) to].push_back (from); return true; };
    auto outputOf = [&] (const Track& t) { const int o = t.output.isEmpty() ? master : find (t.output); return o >= 0 && all[(size_t) o]->kind == Track::Kind::bus ? o : master; };
    for (int i = 0; i < master; ++i) { link (i, outputOf (*all[(size_t) i])); for (auto& s : all[(size_t) i]->sends) if (const int b = find (s.bus); b >= 0 && all[(size_t) b]->kind == Track::Kind::bus) link (i, b); }
    std::map<String, int> side; for (int i = 0; i < count; ++i) for (auto& e : all[(size_t) i]->effects) if (e.sidechain.isNotEmpty()) if (const int s = find (e.sidechain); link (s, i)) side[e.id] = s;

    std::vector<int> order; std::vector<bool> seen ((size_t) count), used ((size_t) count);
    std::function<void (int)> visit = [&] (int i) { if (seen[(size_t) i]) return; seen[(size_t) i] = true; for (int f : feeds[(size_t) i]) visit (f); order.push_back (i); }; for (int i = 0; i < count; ++i) visit (i);
    const int out = std::max (0, find (target) < 0 ? master : find (target)); std::function<void (int)> use = [&] (int i) { if (used[(size_t) i]) return; used[(size_t) i] = true; for (int f : feeds[(size_t) i]) use (f); }; use (out);

    unheard.clear(); for (int i = 0; i < count; ++i) if (! used[(size_t) i]) { for (auto& e : all[(size_t) i]->effects) unheard.insert (e.id); for (auto& c : all[(size_t) i]->clips) for (auto& e : c.effects) unheard.insert (e.id); }

    // Soloing a track keeps the buses it runs through; soloing a bus keeps what feeds it.
    const bool alone = out != master, solo = ! alone && std::any_of (all.begin(), all.end(), [] (auto* t) { return t->solo; }); std::vector<bool> audible ((size_t) count, ! solo);
    if (solo)
    {
        std::function<void (int)> down = [&] (int i) { audible[(size_t) i] = true; if (i == master) return; down (outputOf (*all[(size_t) i])); for (auto& s : all[(size_t) i]->sends) if (const int b = find (s.bus); b >= 0 && ! audible[(size_t) b]) down (b); };
        std::function<void (int)> up = [&] (int i) { audible[(size_t) i] = true; for (int k = 0; k < master; ++k) if (k != i && outputOf (*all[(size_t) k]) == i) up (k); };
        for (int i = 0; i < master; ++i) if (all[(size_t) i]->solo) { down (i); up (i); } audible[(size_t) master] = true;
    }
    for (int i = 0; i < master; ++i) if (all[(size_t) i]->mute && ! automated (*all[(size_t) i], "mute") && ! (alone && i == out)) audible[(size_t) i] = false;

    // Plugins are only started where they are heard. With a target that is not the master, that is a part of the project.
    auto slotFor = [&] (std::shared_ptr<Slot> s, const Effect& e, bool heard) { if (! s || s->type != e.type) return std::make_shared<Slot> (e.type, e.type == FxType::plugin ? (factory && heard ? factory->create (e, sr) : nullptr) : makeProcessor (e.type, sr)); return s->proc && s->proc->latency() != s->dry.len ? std::make_shared<Slot> (s->type, s->proc) : s; };
    if (factory) { std::vector<const Effect*> wanted; auto look = [&] (const std::vector<Effect>& fx) { for (auto& e : fx) if (e.type == FxType::plugin && ! slots.contains (e.id)) wanted.push_back (&e); }; for (int i : order) if (used[(size_t) i]) { for (auto& c : all[(size_t) i]->clips) if (! c.midi) look (c.effects); look (all[(size_t) i]->effects); } if (! wanted.empty()) factory->expect (wanted, sr); }

    std::map<String, std::shared_ptr<Slot>> nextSlots; std::map<String, std::shared_ptr<Node>> nextNodes; std::map<String, std::shared_ptr<DelayLine>> nextDelays; std::map<String, std::shared_ptr<bool>> nextRunning; std::vector<int> place ((size_t) count), lat ((size_t) count); auto files = std::make_shared<std::vector<ClipPlan>>();
    // One that is there is found in memory. One that is missing would be looked for on the disk again for each of its clips, and there may be thousands.
    std::vector<Source> gone; auto open = [&gone] (const Source& x) -> std::shared_ptr<const PcmFile> { if (std::find (gone.begin(), gone.end(), x) != gone.end()) return nullptr; auto f = PcmFile::open (x); if (! f && x.path.isNotEmpty()) gone.push_back (x); return f; };
    for (int i : order)
    {
        const auto& t = *all[(size_t) i]; NodePlan n; place[(size_t) i] = (int) plan->nodes.size(); n.used = used[(size_t) i]; n.idHash = hash (t.id);
        auto& node = nextNodes[t.id] = nodes.contains (t.id) ? nodes[t.id] : std::make_shared<Node>(); n.node = node;
        int before = 0; for (int f : feeds[(size_t) i]) before = std::max (before, lat[(size_t) f]);
        const auto played = playedClips (t, p.crossfade); const auto lips = p.softCuts ? cutLips (played, (int) (sr * 0.001)) : std::vector<Lips> (played.size());
        for (size_t q = 0; q < played.size(); ++q) { const auto& c = played[q]; ClipPlan cp { c, open (c.source), open (c.dry), dbToGain (c.gainDb), lips[q] }; cp.clip.name.clear(); cp.clip.edits.clear(); files->push_back (cp);
            if (! c.effects.empty() && ! c.midi)
            {
                bool rings = false; for (auto& e : c.effects)
                {
                    // Copies of a clip have effects of their own. Should two ever share one, each still gets its own state.
                    const auto key = nextSlots.contains (e.id) ? e.id + ":" + c.id : e.id; auto sl = slotFor (slots.contains (key) ? slots[key] : nullptr, e, used[(size_t) i]); nextSlots[key] = sl;
                    cp.chain.push_back ({ sl, FxParams (e, sr), e.bypass, -1, nullptr, cp.late }); cp.chain.back().syncs = e.type == FxType::delay && e.get ("sync") > 0.5; cp.late += sl->dry.len; rings |= ! e.bypass && (e.type == FxType::reverb || e.type == FxType::delay || e.type == FxType::room || e.type == FxType::plugin);
                }
                const bool goesOn = std::any_of (played.begin(), played.end(), [&] (auto& o) { return o.start == c.end() && o.source == c.source && o.offset == c.offset + c.length; }); cp.tail = rings && c.fadeOut == 0 && ! goesOn ? (int64) (sr * 6) : 0; auto& state = nextRunning[c.id] = running.contains (c.id) ? running[c.id] : std::make_shared<bool> (false); cp.running = state; n.stage = std::max (n.stage, cp.late);
            }
            n.clips.push_back (std::move (cp)); }
        // Clips without effects are read a little later, so that all of them leave the track together.
        before = std::max (before, n.stage); n.align = delayFor (t.id, before - n.stage, nextDelays); int here = before;
        for (auto& e : t.effects)
        {
            auto s = slotFor (slots.contains (e.id) ? slots[e.id] : nullptr, e, used[(size_t) i]); nextSlots[e.id] = s; SlotPlan sp { s, FxParams (e, sr), e.bypass, -1, nullptr, here, lanesFor (p, t, e) }; sp.syncs = e.type == FxType::delay && (e.get ("sync") > 0.5 || automated (t, "fx:" + e.id + ":sync"));
            if (auto it = side.find (e.id); it != side.end()) { sp.side = place[(size_t) it->second]; sp.sideDelay = delayFor ("side" + e.id, here - lat[(size_t) it->second], nextDelays); }
            n.chain.push_back (std::move (sp)); here += s->dry.len;
        }
        n.outLatency = lat[(size_t) i] = here;
        std::map<String, std::shared_ptr<Smooth>> sends; // only those that there still are. The master stays for as long as Yosegi runs, and would remember every track that was ever there
        for (int k = 0; k < master; ++k)
        {
            const auto& f = *all[(size_t) k]; auto add = [&] (bool main, bool pre, double db, std::vector<AutoPoint> points = {}) { const auto key = f.id + ">" + t.id + (main ? "" : "send"); const auto old = node->sends.find (key); auto smooth = old != node->sends.end() ? old->second : std::make_shared<Smooth> (1); sends[key] = smooth; n.inputs.push_back ({ place[(size_t) k], pre, main, dbToGain (db), delayFor (key, before - lat[(size_t) k], nextDelays), smooth, std::move (points) }); };
            if (outputOf (f) == i && k != i) add (true, false, 0);
            if (t.kind == Track::Kind::bus && k != i) for (auto& s : f.sends) if (s.bus == t.id && ! needs (k, i)) { add (false, s.preFader, s.db, lanePoints (f, "send:" + s.bus)); break; }
        }
        node->sends.swap (sends); n.volume = t.volume; n.pan = t.panning; n.mute = lanePoints (t, "mute"); n.inLatency = before; n.inGain = dbToGain (t.inputGainDb); n.volumeDb = t.volumeDb; n.panPos = t.pan; n.audible = audible[(size_t) i]; n.monitor = t.monitor && t.kind == Track::Kind::audio; n.notes = playsNotes (t); n.armed = t.armed; if (n.notes) n.part = midiPart (t); n.input = t.input; n.stereoIn = t.stereoInput;
        plan->nodes.push_back (std::move (n));
    }
    plan->tempo = TempoMap (p); plan->output = place[(size_t) out]; totalLatency = lat[(size_t) out];
    { const juce::ScopedLock sl (prefetchLock); clipsForPrefetch = files; slots.swap (nextSlots); nodes.swap (nextNodes); }
    delays.swap (nextDelays); running.swap (nextRunning); delete pending.exchange (plan.release());
}

/* ---------- audio thread ---------- */
void Engine::takePlan()
{
    auto* p = pending.exchange (nullptr); if (p == nullptr) return;
    auto begin = [] (SlotPlan& s) { s.slot->bypass = s.bypass; if (s.slot->proc) { s.slot->proc->planned (s.slot->dry.len); s.slot->proc->update (s.params); } };
    for (auto& n : p->nodes) { for (auto& s : n.chain) begin (s); for (auto& c : n.clips) for (auto& s : c.chain) begin (s); }
    if (auto* old = std::exchange (current, p)) for (auto& r : retired) { Plan* none = nullptr; if (r.compare_exchange_strong (none, old)) break; }
}

static void ramp (Smooth& a, Smooth& b, float* L, float* R, int n, double sr, double seconds = 0.006)
{
    const double da = a.step (n, sr, seconds), db = b.step (n, sr, seconds); double x = a.cur, y = b.cur; if (da == 0 && db == 0 && x == 1 && y == 1) return;
    for (int i = 0; i < n; ++i) { x += da; y += db; L[i] = (float) (L[i] * x); R[i] = (float) (R[i] * y); } a.finish (da, x); b.finish (db, y);
}

/** Collects what a track's instruments hear in this block: its clips while the song runs, and the keyboard. */
void Engine::gather (NodePlan& p, int64 pos, int n, bool rolling, Input in)
{
    auto& nd = *p.node; auto& out = nd.midi; out.count = 0; const auto& part = *p.part;
    // After a jump, a stop or an edit, notes that should no longer sound are ended and those that should already sound are started.
    if (! rolling || pos != nd.expected || nd.seen != p.part.get())
    {
        std::array<int, 128> want {}; const bool jumped = rolling && pos != nd.expected; if (rolling) for (int q = 0; q < 128; ++q) want[(size_t) q] = part.sounding (q, pos);
        for (size_t i = 0; i < 128; ++i) { if (nd.held[i] && ! want[i]) { out.add (0, 0x80, (int) i, 0); nd.held[i] = false; } else if (want[i] && ! nd.held[i]) { out.add (0, 0x90, (int) i, want[i]); nd.held[i] = true; } } if (jumped || ! rolling) { if (nd.expected >= 0) out.add (0, 0xb0, 64, 0); } nd.seen = p.part.get();
    }
    nd.expected = rolling ? pos + n : -1;
    if (rolling) for (auto e = std::lower_bound (part.events.begin(), part.events.end(), pos, [] (auto& m, int64 f) { return m.frame < f; }); e != part.events.end() && e->frame < pos + n && out.count < (int) out.events.size(); ++e) { out.add ((int) (e->frame - pos), e->status, e->a, e->b); if (e->status == 0x90) nd.held[e->a & 127] = true; else if (e->status == 0x80) nd.held[e->a & 127] = false; }
    if (in.midiCount > 0 && (p.armed || p.idHash == midiHash.load (std::memory_order_relaxed)))
    {
        for (int i = 0; i < in.midiCount; ++i) if (const int at = in.midi[i].offset - in.midiBase; at >= 0 && at < n) out.add (at, in.midi[i].status, in.midi[i].a, in.midi[i].b);
        for (int i = 1; i < out.count; ++i) { const auto m = out.events[(size_t) i]; int k = i; for (; k > 0 && out.events[(size_t) k - 1].offset > m.offset; --k) out.events[(size_t) k] = out.events[(size_t) k - 1]; out.events[(size_t) k] = m; } // both lists are in order already, and nothing here may allocate
    }
}

/** What an effect is told about the moment that a frame stands for. */
SongTime Engine::timeOf (int64 frame, bool rolling) const
{
    auto t = songTime (current->tempo, frame, sr); if (rolling) t.flags |= SongTime::playing; if (rolling && given.recording) t.flags |= SongTime::recording;
    if (given.looping) { t.flags |= SongTime::looping; t.loopStart = songTime (current->tempo, given.loopStart, sr).beat; t.loopEnd = songTime (current->tempo, given.loopEnd, sr).beat; }
    return t;
}

/** Adds what the clips of a track give to this block. What leaves them now went in `stage` samples ago, and a clip with effects of its own is read ahead of that by their delay. When the song goes back to the start of a loop, each of the two jumps at its own time. So a block can fall into pieces here. */
void Engine::playClips (NodePlan& p, int n, bool dry)
{
    float *L = p.node->L.data(), *R = p.node->R.data();
    for (int done = 0; done < n;)
    {
        const auto out = past.before (p.stage - done); const int m = (int) std::min<int64> (n - done, out.left);
        for (auto& c : p.clips)
        {
            if (c.chain.empty()) { playPlain (c, out.frame, m, L + done, R + done, dry); continue; }
            for (int part = 0; part < m;)
            {
                const int64 ago = p.stage - c.late - done - part; const int k = (int) std::min<int64> (m - part, past.before (ago).left);
                playTreated (c, ago, out.frame + part, k, L + done + part, R + done + part, dry); part += k;
            }
        }
        done += m;
    }
}

void Engine::playPlain (const ClipPlan& c, int64 out, int n, float* L, float* R, bool dry) const
{
    const int64 s = std::max (out, c.from()), e = std::min (out + n, c.to()); if (e <= s) return;
    const auto& file = dry ? c.dry : c.wet; if (! file) return;
    Buf a, b; const int m = (int) (e - s), at = (int) (s - out); const int64 rel = s - c.clip.start; file->read (c.clip.offset + rel, m, a.data(), b.data());
    const bool plain = c.clip.level.empty() && rel >= std::max<int64> (c.clip.fadeIn, c.lips.in) && c.clip.length - rel - m >= std::max<int64> (c.clip.fadeOut, c.lips.out);
    for (int i = 0; i < m; ++i) { const double g = plain ? c.gain : c.level (rel + i); L[at + i] += (float) (a[(size_t) i] * g); R[at + i] += (float) (b[(size_t) i] * g); }
}

/** A clip with effects of its own. They are fed what went in so many samples `ago`, and the frame `out` comes out of them. */
void Engine::playTreated (ClipPlan& c, int64 ago, int64 out, int n, float* L, float* R, bool dry)
{
    const int64 in = past.before (ago).frame;
    // Effects hear half a second of what comes before the clip, so that they have settled when it starts, and are fed ahead by their own delay.
    const int64 warm = c.from() - (int64) (sr * 0.5), over = c.to() + c.tail;
    // Just after a jump they are fed the start of the loop while the end of it still comes out. Then each of the two is reason enough to go on.
    const bool straight = in - out == c.late, needed = straight ? in + n > warm && out < over : (in + n > warm && in < over) || (out + n > c.from() && out < over);
    if (! needed) { *c.running = false; return; }
    if (! std::exchange (*c.running, true)) for (auto& s : c.chain) s.slot->reset();
    Buf a, b; std::fill_n (a.data(), n, 0.f); std::fill_n (b.data(), n, 0.f); const auto& file = dry ? c.dry : c.wet;
    if (const int64 s = std::max (in, warm), e = std::min (in + n, c.to()); file && e > s) file->read (c.clip.offset + s - c.clip.start, (int) (e - s), a.data() + (s - in), b.data() + (s - in));
    if (c.tail > 0) for (int i = 0; i < n; ++i) if (const int64 at = in + i - c.clip.start; at >= c.clip.length - c.lips.out && at < c.clip.length + c.lips.after) { const double g = lipOut (c.lips, c.clip.length, at); a[(size_t) i] = (float) (a[(size_t) i] * g); b[(size_t) i] = (float) (b[(size_t) i] * g); }
    for (auto& s : c.chain)
    {
        if (s.synced()) s.follow (in, 0, in, current->tempo, sr);
        if (s.slot->type == FxType::plugin && s.slot->proc) s.slot->proc->song (timeOf (past.before (ago + s.late).frame, true));
        s.slot->process (a.data(), b.data(), n, dry, sr, a.data(), b.data());
    }
    const double last = c.tail > 0 ? c.gain * lineGain (c.clip, c.clip.length - 1) : 0;
    for (int i = 0; i < n; ++i)
    {
        const int64 at = out + i - c.clip.start; if (at < -c.lips.before) continue;
        const double g = at < c.clip.length + (c.tail > 0 ? 0 : c.lips.after) ? c.level (at) : c.tail > 0 ? last * std::max (0.0, 1 - (double) (at - c.clip.length) / (double) c.tail) : 0;
        L[i] += (float) (a[(size_t) i] * g); R[i] += (float) (b[(size_t) i] * g);
    }
}

void Engine::run (NodePlan& p, int64 pos, int n, bool rolling, bool dry, Input in)
{
    auto& nd = *p.node; float *L = nd.L.data(), *R = nd.R.data(); std::fill_n (L, n, 0.f); std::fill_n (R, n, 0.f); Buf a, b;
    if (rolling) playClips (p, n, dry); else for (auto& c : p.clips) if (c.running) *c.running = false;
    if (p.monitor && in.channels && p.input < in.count) { const float *l = in.channels[p.input], *r = p.stereoIn && p.input + 1 < in.count ? in.channels[p.input + 1] : l; for (int i = 0; i < n; ++i) { L[i] += l[i]; R[i] += r[i]; } if (! sound (L, R, n)) for (int i = 0; i < n; ++i) { if (! std::isfinite (L[i])) L[i] = 0; if (! std::isfinite (R[i])) R[i] = 0; } /* not every driver can be trusted */ }
    p.align->process (L, R, L, R, n);
    for (auto& e : p.inputs)
    {
        auto& f = *current->nodes[(size_t) e.from].node; e.delay->process (e.pre ? f.preL.data() : f.L.data(), e.pre ? f.preR.data() : f.R.data(), a.data(), b.data(), n);
        // Without effects a send would only add a second copy, so comparing with the original leaves sends out.
        const bool moving = ! e.points.empty(); e.smooth->target = dry && ! e.main ? 0 : moving ? dbToGain (curveAt (e.points, past.before (p.inLatency).frame + n)) : e.gain; const double d = e.smooth->step (n, sr, moving ? 1e-9 : 0.006); double g = e.smooth->cur;
        for (int i = 0; i < n; ++i) { g += d; L[i] = (float) (L[i] + a[(size_t) i] * g); R[i] = (float) (R[i] + b[(size_t) i] * g); } e.smooth->finish (d, g);
    }
    nd.in.target = p.inGain; { Smooth copy = nd.in; ramp (nd.in, copy, L, R, n, sr); }
    if (p.notes) gather (p, pos, n, rolling, in);
    for (auto& s : p.chain)
    {
        if (p.notes && s.slot->proc) s.slot->proc->midi (nd.midi);
        const auto then = past.before (s.late).frame; if (s.slot->type == FxType::plugin && s.slot->proc) s.slot->proc->song (timeOf (then, rolling));
        if (! s.lanes.empty() || s.synced()) s.follow (then + n, (int64) (sr * 0.011), past.before (s.late + s.slot->dry.len).frame + n, current->tempo, sr);
        const float *sl = L, *srr = R; if (s.side >= 0) { auto& f = *current->nodes[(size_t) s.side].node; s.sideDelay->process (f.L.data(), f.R.data(), a.data(), b.data(), n); sl = a.data(); srr = b.data(); }
        s.slot->process (L, R, n, dry, sr, sl, srr);
    }
    // The signal here is late by the latency so far, so automation is read at the matching time.
    const int64 when = past.before (p.outLatency).frame + n; const bool audible = p.audible && (p.mute.empty() || curveAt (p.mute, when, true) < 0.5); nd.gate.target = audible ? 1 : 0; std::copy_n (L, n, nd.preL.data()); std::copy_n (R, n, nd.preR.data()); { Smooth copy = nd.gate; ramp (nd.gate, copy, nd.preL.data(), nd.preR.data(), n, sr); }
    const double vol = audible ? dbToGain (p.volumeDb + curveAt (p.volume, when)) : 0, pan = juce::jlimit (-1.0, 1.0, p.panPos + curveAt (p.pan, when));
    nd.gl.target = vol * (pan > 0 ? std::cos (pan * pi / 2) : 1); nd.gr.target = vol * (pan < 0 ? std::cos (pan * pi / 2) : 1); ramp (nd.gl, nd.gr, L, R, n, sr, p.volume.empty() && p.pan.empty() ? 0.006 : 1e-9); // automation must not lag
    nd.meter.add (L, R, n, sr); if (p.idHash == tapHash.load (std::memory_order_relaxed)) trackTap.add (L, R, n);
}

void Engine::process (int64 pos, int n, float* L, float* R, bool rolling, Input in)
{
    jassert (n <= kBlock); const juce::ScopedNoDenormals fast; takePlan(); past.go (pos, n, rolling); given = in;
    if (current == nullptr) { std::fill_n (L, n, 0.f); std::fill_n (R, n, 0.f); return; }
    const bool dry = original.load (std::memory_order_relaxed); for (auto& nd : current->nodes) if (nd.used) run (nd, pos, n, rolling, dry, in);
    const auto& o = *current->nodes[(size_t) current->output].node; std::copy_n (o.L.data(), n, L); std::copy_n (o.R.data(), n, R); loudness.process (L, R, n); masterTap.add (L, R, n);
}

void Engine::reset()
{
    takePlan(); past.clear(); if (current == nullptr) return;
    for (auto& n : current->nodes) { n.node->reset(); n.align->reset(); for (auto& e : n.inputs) { e.delay->reset(); e.smooth->cur = NAN; } for (auto& s : n.chain) { s.slot->reset(); if (s.sideDelay) s.sideDelay->reset(); } for (auto& c : n.clips) if (c.running) { *c.running = false; for (auto& s : c.chain) s.slot->reset(); } }
}

/* ---------- other threads ---------- */
void Engine::prefetch (int64 pos, int64 n) const
{
    std::shared_ptr<const std::vector<ClipPlan>> files; { const juce::ScopedLock sl (prefetchLock); files = clipsForPrefetch; } if (! files) return;
    for (auto& c : *files) if (c.clip.start < pos + n && c.clip.end() > pos) { const auto s = std::max (pos, c.clip.start), e = std::min (pos + n, c.clip.end()); for (auto* f : { c.wet.get(), c.dry.get() }) if (f) f->touch (c.clip.offset + s - c.clip.start, e - s); }
}
Meter* Engine::meter (const String& id) const { const juce::ScopedLock sl (prefetchLock); auto it = nodes.find (id); return it == nodes.end() ? nullptr : &it->second->meter; }
Processor* Engine::processor (const String& id) const { const juce::ScopedLock sl (prefetchLock); auto it = slots.find (id); return it == slots.end() ? nullptr : it->second->proc.get(); }
float Engine::reduction (const String& id) const { auto* p = processor (id); return p ? p->reduction.load() : 0.f; }
} // namespace yosegi
