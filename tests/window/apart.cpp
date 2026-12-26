// Plugins in processes of their own, as far as it can be tried without a window: the same sound to the last bit, what is heard when one is late or ends, and how long it takes.
#include "app/Plugins.h"
#include "app/Remote.h"
#include "core/Crossing.h"
#include "core/Render.h"
#include <iostream>
#include <windows.h>
#include <avrt.h>

using namespace yosegi;

/** Memory that every process with the test plugin looks into, for the word that tells it what to do wrong. */
static char* room = nullptr;
void openFaults() { const auto name = "yosegi-test-" + String (juce::Time::getHighResolutionTicks()); auto* h = CreateFileMappingA (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 16, name.toRawUTF8()); room = h ? static_cast<char*> (MapViewOfFile (h, FILE_MAP_WRITE, 0, 0, 16)) : nullptr; _putenv_s ("YOSEGI_TEST_PLUGIN_ROOM", name.toRawUTF8()); }
void setFault (const char* what) { char all[16] {}; std::memcpy (all, what, std::min<size_t> (15, std::strlen (what))); if (room) std::memcpy (room, all, 16); }
/** Ends a process the hard way, and waits until it is gone. */
bool endProcess (int id) { auto* h = id > 0 ? OpenProcess (PROCESS_TERMINATE | SYNCHRONIZE, FALSE, (DWORD) id) : nullptr; if (! h) return false; const bool ok = TerminateProcess (h, 9) && WaitForSingleObject (h, 5000) == WAIT_OBJECT_0; CloseHandle (h); return ok; }
bool processRuns (int id) { auto* h = id > 0 ? OpenProcess (SYNCHRONIZE, FALSE, (DWORD) id) : nullptr; if (! h) return false; const bool on = WaitForSingleObject (h, 0) != WAIT_OBJECT_0; CloseHandle (h); return on; }

/** Takes the place of a plugin host when the word begins with "rogue", and breaks the rules. False when it does not. */
bool rogueHost (const String& handles)
{
    if (room == nullptr) if (auto* h = OpenFileMappingA (FILE_MAP_READ, FALSE, juce::SystemStats::getEnvironmentVariable ("YOSEGI_TEST_PLUGIN_ROOM", {}).toRawUTF8())) room = static_cast<char*> (MapViewOfFile (h, FILE_MAP_READ, 0, 0, 16)); const String word (room ? room : ""); if (! word.startsWith ("rogue")) return false;
    const auto n = juce::StringArray::fromTokens (handles, ",", {}); auto handle = [&] (int i) { return reinterpret_cast<HANDLE> ((uintptr_t) n[i].getLargeIntValue()); }; auto say = [&] (juce::uint32 what, juce::uint32 size, const juce::MemoryOutputStream& o) { DWORD k = 0; const juce::uint32 head[] { what, size }; WriteFile (handle (4), head, 8, &k, nullptr); if (o.getDataSize() > 0) WriteFile (handle (4), o.getData(), (DWORD) o.getDataSize(), &k, nullptr); }; juce::MemoryOutputStream o;
    if (word == "rogue size") say (2, 0xffffffffu, o); if (word == "rogue delay") { o.writeInt (-5); o.writeInt (0); say (2, 8, o); } if (word == "rogue count") { o.writeInt (0); o.writeInt (0x7fffffff); say (2, 8, o); } if (word == "rogue end") TerminateProcess (GetCurrentProcess(), 0);
    if (word == "rogue block") { o.writeInt (100); o.writeInt (0); say (77, 0, {}); say (2, 8, o); auto* c = static_cast<juce::uint32*> (MapViewOfFile (handle (0), FILE_MAP_WRITE, 0, 0, sizeof (Crossing))); for (juce::uint32 k = 1; c != nullptr; k = k * 1664525u + 1013904223u) { c[k % (sizeof (Crossing) / 4)] = k; SetEvent (handle (2)); } }
    Sleep (60000); return true;
}

namespace
{
constexpr int SR = 48000; using Check = std::function<void (const String&, bool, const String&)>; using Sound = std::vector<float>;
template <typename F> void gui (F f) { juce::WaitableEvent done; juce::MessageManager::callAsync ([&] { f(); done.signal(); }); done.wait(); }
struct Fault { explicit Fault (const char* w) { setFault (w); } ~Fault() { setFault (""); } };
Source recording (const juce::File& f, const std::function<float (int64, int)>& s, int64 frames) { PcmWriter w (f); Sound x; for (int64 i = 0; i < frames; ++i) for (int c = 0; c < 2; ++c) x.push_back (s (i, c)); w.write (x.data(), (int64) x.size()); w.finish(); return { f.getFullPathName(), frames, 2 }; }
Clip clipOf (const Source& s, int64 at) { Clip c; c.id = newId(); c.source = c.dry = s; c.start = at; c.length = s.frames; return c; }

/** Plays a project the way a sound card has it played, or as fast as it goes. */
struct Card
{
    Card (const juce::PluginDescription& d, bool apart, const Project& p) { gui ([&] { host = std::make_unique<Plugins>(); host->known.addType (d); host->apart = apart; engine = std::make_unique<Engine> (SR, host.get()); engine->setProject (p); engine->reset(); }); }
    ~Card() { gui ([&] { engine.reset(); host.reset(); }); }
    Guest* guest (const String& id) const { return dynamic_cast<Guest*> (engine->processor (id)); }
    /** Before each block, `before` gets its number. A sound card with longer blocks has several made `together`. Times are in milliseconds, for each block of the card. */
    Sound play (int blocks, bool inTime, const std::function<void (int)>& before = {}, std::vector<double>* times = nullptr, const std::function<int (int)>& sizes = {}, int together = 1)
    {
        Sound out; out.reserve ((size_t) blocks * kBlock * 2); auto* timer = CreateWaitableTimerExW (nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); LARGE_INTEGER f, a, b; QueryPerformanceFrequency (&f); int64 at = 0; QueryPerformanceCounter (&a); auto next = a.QuadPart;
        for (int k = 0; k < blocks; ++k)
        {
            const int n = sizes ? sizes (k) : kBlock; if (inTime && k % together == 0) { next += f.QuadPart * n * together / SR; QueryPerformanceCounter (&a); if (a.QuadPart < next) { LARGE_INTEGER due; due.QuadPart = -((next - a.QuadPart) * 10000000 / f.QuadPart); SetWaitableTimer (timer, &due, 0, nullptr, nullptr, FALSE); WaitForSingleObject (timer, 100); } else next = a.QuadPart; }
            if (before) before (k); float L[kBlock], R[kBlock]; QueryPerformanceCounter (&a); engine->process (at, n, L, R); QueryPerformanceCounter (&b); if (times) { if (k % together == 0) times->push_back (0); times->back() += (double) (b.QuadPart - a.QuadPart) * 1000 / (double) f.QuadPart; } at += n; for (int i = 0; i < n; ++i) { out.push_back (L[i]); out.push_back (R[i]); }
        }
        CloseHandle (timer); return out;
    }
    std::unique_ptr<Plugins> host; std::unique_ptr<Engine> engine;
};
/** Where two sounds stop being the same to the last bit, or start, in blocks. */
int firstDifference (const Sound& a, const Sound& b, int from = 0) { for (size_t i = (size_t) from * kBlock * 2; i < std::min (a.size(), b.size()); ++i) if (std::memcmp (&a[i], &b[i], 4) != 0) return (int) (i / (kBlock * 2)); return a.size() == b.size() ? -1 : (int) (std::min (a.size(), b.size()) / (kBlock * 2)); }
bool same (const Sound& a, const Sound& b, int from, int to) { return a.size() >= (size_t) to * kBlock * 2 && b.size() >= (size_t) to * kBlock * 2 && std::memcmp (a.data() + (size_t) from * kBlock * 2, b.data() + (size_t) from * kBlock * 2, (size_t) (to - from) * kBlock * 2 * 4) == 0; }
float steepest (const Sound& x) { float m = 0; for (size_t i = 2; i < x.size(); ++i) m = std::max (m, std::abs (x[i] - x[i - 2])); return m; }
String errorOf (const std::function<void()>& f) { try { f(); return {}; } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } }
}

void apart (const juce::PluginDescription& d, const juce::File& folder, const Check& report)
{
    auto check = [&] (const String& what, bool ok, const String& info = {}) { report (what, ok, info); };
    // Every way in which the engine speaks to a plugin: a curve, switching on and off, settings from a project, clips with effects of their own, which start anew each time, and one after the other.
    juce::Random r (3); const auto noise = recording (folder.getChildFile ("noise.f32"), [&] (int64 i, int c) { return 0.3f * (float) std::sin (0.03 * (double) i + c) + r.nextFloat() * 0.2f - 0.1f; }, SR * 5); String state; { auto e = Plugins::effectFor (d); e.id = "s"; Project p; auto t = makeTrack ("one", 0); t.effects = { e }; p.add (t); Card c (d, true, p); if (auto* g = c.guest ("s")) { check ("it has a process of its own", g->processId() > 0 && g->processId() != (int) GetCurrentProcessId(), String (g->processId())); check ("its controls are known", g->paramCount() > 0 && g->paramName (0) == "Gain", String (g->paramCount()) + ", " + g->paramName (0)); g->automate (0, 0.3); c.play (4, false); gui ([&] { state = Plugins::stateOf (g); }); } check ("its settings come back from there", state.isNotEmpty(), state); }
    Project p; auto plugin = [&] (const char* id, const String& with = {}) { auto e = Plugins::effectFor (d); e.id = id; e.state = with; return e; }; auto a = makeTrack ("curves", 0); a.id = "a"; a.clips = { clipOf (noise, 0) }; a.effects = { makeEffect (FxType::eq), plugin ("curved"), plugin ("switched", state), makeEffect (FxType::compressor) }; a.lanes = { { "fx:curved:p0", { { 0, 0.2 }, { SR * 2, 0.95 }, { SR * 4, 0.4 } } }, { "fx:switched:on", { { 0, 1 }, { SR, 0 }, { SR * 2, 1 } } } }; p.add (a);
    auto b = makeTrack ("clips", 1); b.id = "b"; for (int i = 0; i < 3; ++i) { auto c = clipOf (noise, SR / 2 + i * SR * 3 / 2); c.length = SR; c.offset = i * 5000; c.effects = { plugin (("clip" + String (i)).toRawUTF8(), i == 1 ? state : String()) }; b.clips.push_back (c); } p.add (b); p.edit ("master")->effects = { plugin ("last", state), makeEffect (FxType::limiter) }; Project without = p; for (auto* id : { "a", "b", "master" }) { auto* t = without.edit (id); std::erase_if (t->effects, [] (auto& e) { return e.type == FxType::plugin; }); for (auto& c : t->clips) c.effects.clear(); }
    auto mix = [&] (const Project& q, bool out, double* ms = nullptr) { Sound x; std::unique_ptr<Plugins> host; std::unique_ptr<Render> render; gui ([&] { host = std::make_unique<Plugins>(); host->known.addType (d); host->apart = out; render = std::make_unique<Render> (q, "master", host.get()); }); const auto t = juce::Time::getMillisecondCounterHiRes(); render->run (0, SR * 6, [&] (const float* v, int64 n) { x.insert (x.end(), v, v + n); }); if (ms) *ms = juce::Time::getMillisecondCounterHiRes() - t; gui ([&] { render.reset(); host.reset(); }); return x; };
    double inside = 0, outside = 0; const auto in = mix (p, false, &inside), out = mix (p, true, &outside), none = mix (without, false); check ("a mix is the same to the last bit", in.size() == (size_t) SR * 12 && firstDifference (in, out) < 0, "first difference in block " + String (firstDifference (in, out)) + ", " + String (inside, 0) + " and " + String (outside, 0) + " ms for 6 s with 6 plugins"); check ("and the plugins were heard in it", firstDifference (in, none) >= 0);
    auto sizes = [] (int k) { return 1 + (k * 37) % kBlock; }; { Card x (d, false, p), y (d, true, p); const auto one = x.play (3000, false, {}, nullptr, sizes); auto two = y.play (3000, false, {}, nullptr, sizes); int late = 0; for (auto* id : { "curved", "switched", "last" }) late += y.guest (id) ? y.guest (id)->late() : 1000; check ("so is playing in blocks of every size", late == 0 && firstDifference (one, two) < 0, String (firstDifference (one, two)) + ", " + String (late) + " late"); }

    // A steady tone, in which every click can be seen. With the plugin switched off it is the dry sound with the same delay.
    const auto tone = recording (folder.getChildFile ("tone.f32"), [] (int64 i, int) { return 0.5f * (float) std::sin (2 * 3.14159265 * 220 * (double) i / SR); }, SR * 12); Project q; auto t = makeTrack ("tone", 0); t.id = "t"; t.clips = { clipOf (tone, 0) }; t.effects = { plugin ("p") }; q.add (t); Project off = q; off.edit ("t")->effects[0].bypass = true; constexpr int blocks = 400; Sound wet, dry; { Card x (d, false, q); wet = x.play (blocks, false); } { Card x (d, false, off); dry = x.play (blocks, false); } const float slope = std::max (steepest (wet), steepest (dry)); std::vector<double> ms;
    {
        Card x (d, true, q); auto* g = x.guest ("p"); const int id = g ? g->processId() : 0; bool ended = false; const auto s = x.play (blocks, true, [&] (int k) { if (k == 100) ended = endProcess (id); }); check ("its process is ended while it plays", ended); check ("until then it is heard", same (s, wet, 0, 100), String (firstDifference (s, wet))); check ("then the dry sound with the same delay", same (s, dry, 115, blocks), String (firstDifference (s, dry, 115))); check ("without a click", steepest (s) < slope * 1.25f, String (steepest (s), 4) + " against " + String (slope, 4)); juce::StringArray said; gui ([&] { said = x.host->failures(); }); check ("and it is said", said.joinIntoString ("|") == d.name + " has crashed and is switched off", said.joinIntoString ("|"));
    }
    {
        // It stands still for a moment, and comes back.
        Card x (d, true, q); auto* g = x.guest ("p"); const auto s = x.play (blocks, true, [&] (int k) { if (k == 100) setFault ("hang"); if (k == 160) setFault (""); }, &ms); const int late = g ? g->late() : 0; check ("one that stands still for a moment is late", late >= 50 && late < 90, String (late)); check ("the dry sound takes its place", same (s, wet, 0, 100) && same (s, dry, 115, 160), String (firstDifference (s, dry, 115))); check ("and it is heard again afterwards", same (s, wet, 200, blocks) && g && g->usable(), String (firstDifference (s, wet, 200))); check ("no click either way", steepest (s) < slope * 1.25f, String (steepest (s), 4) + " against " + String (slope, 4)); std::sort (ms.begin(), ms.end()); check ("the sound waits for it once", ms[ms.size() - 1] < 9 && ms[ms.size() - 3] < 2.67, String (ms[ms.size() - 1], 2) + ", " + String (ms[ms.size() - 2], 2) + ", " + String (ms[ms.size() - 3], 2) + " ms"); juce::StringArray said; gui ([&] { said = x.host->failures(); }); check ("nobody is bothered with it", said.isEmpty(), said.joinIntoString ("|"));
    }
    {
        // It never comes back.
        Card x (d, true, q); auto* g = x.guest ("p"); const int id = g ? g->processId() : 0; String was, now; gui ([&] { was = Plugins::stateOf (g); }); const Fault f ("hang"); x.play (1000, true); juce::StringArray said; bool stuck = true; const auto from = juce::Time::getMillisecondCounter(); gui ([&] { said = x.host->failures(); stuck = x.host->stuck(); now = Plugins::stateOf (g); }); check ("one that does not come back is given up", said.joinIntoString ("|") == d.name + " does not answer and is switched off" && ! stuck, said.joinIntoString ("|")); check ("its process is gone", id > 0 && ! processRuns (id)); check ("its settings are kept", was.isNotEmpty() && now == was); check ("and nobody has waited long", juce::Time::getMillisecondCounter() - from < 2000, String (juce::Time::getMillisecondCounter() - from) + " ms");
    }

    // Another program in its place, which does not keep to the rules.
    for (auto [word, says] : { std::pair { "rogue size", "crashed while it was starting" }, std::pair { "rogue delay", "what it says about itself cannot be" }, std::pair { "rogue count", "what it says about itself cannot be" }, std::pair { "rogue end", "crashed while it was starting" } }) { const Fault f (word); const auto from = juce::Time::getMillisecondCounter(); Card x (d, true, q); check (String (word) + " is refused", x.guest ("p") == nullptr && x.host->lastError.contains (says) && juce::Time::getMillisecondCounter() - from < 5000, x.host->lastError); }
    { std::unique_ptr<Card> x; { const Fault f ("rogue block"); x = std::make_unique<Card> (d, true, q); } ms.clear(); const auto s = x->play (1000, true, {}, &ms); std::sort (ms.begin(), ms.end()); juce::StringArray said; gui ([&] { said = x->host->failures(); }); check ("one that writes everywhere and signals all the time does no harm", x->guest ("p") != nullptr && std::all_of (s.begin(), s.end(), [] (float v) { return std::isfinite (v); }) && ms.back() < 9 && said.size() == 1, String (ms.back(), 2) + " ms, " + said.joinIntoString ("|")); }

    // Work that nobody listens to must not go on without the plugin.
    auto stopped = [&] (const std::function<void (Render&)>& first, const std::function<void (Render&, int)>& during) { std::unique_ptr<Plugins> host; std::unique_ptr<Render> render; gui ([&] { host = std::make_unique<Plugins>(); host->known.addType (d); host->apart = true; render = std::make_unique<Render> (q, "master", host.get()); first (*render); }); int calls = 0; const auto e = errorOf ([&] { render->run (0, SR * 10, [] (const float*, int64) {}, { [&] (double) { during (*render, calls++); }, {} }); }); juce::StringArray said; gui ([&] { said = host->failures(); render.reset(); host.reset(); }); return e + (said.isEmpty() ? "" : " and " + said.joinIntoString ("|")); };
    const auto ended = stopped ([] (Render&) {}, [] (Render& x, int k) { if (k == 2) if (auto* g = dynamic_cast<Guest*> (x.engine.processor ("p"))) endProcess (g->processId()); }); check ("an export stops when its process ends", ended == d.name + " has crashed, so this was stopped", ended);
    { const auto hung = stopped ([] (Render&) {}, [] (Render&, int k) { if (k == 2) setFault ("hang"); }); setFault (""); check ("and when it does not answer for ten seconds", hung == d.name + " has not answered for 10 seconds, so this was stopped", hung); }
    { const auto held = stopped ([] (Render&) {}, [] (Render&, int k) { if (k == 2) { setFault ("hang"); std::thread ([] { Sleep (700); setFault (""); }).detach(); } }); check ("but waits for one that is only slow", held.isEmpty(), held); }
    { setFault ("load"); const auto absent = stopped ([] (Render&) {}, [] (Render&, int) {}); setFault (""); check ("and does not begin without one that does not start", absent == d.name + " crashed while it was starting", absent); }
}

/** Ten in a row, at the pace of a sound card. To be run with nothing beside it. */
void apartSpeed (const juce::PluginDescription& d, const juce::File& folder, const Check& report)
{
    auto check = [&] (const String& what, bool ok, const String& info = {}) { report (what, ok, info); };
    juce::Random r (3); const auto noise = recording (folder.getChildFile ("noise.f32"), [&] (int64, int) { return r.nextFloat() * 0.2f - 0.1f; }, SR * 25); Project p; auto t = makeTrack ("ten", 0); t.clips = { clipOf (noise, 0) }; for (int i = 0; i < 10; ++i) { auto e = Plugins::effectFor (d); e.id = "p" + String (i); t.effects.push_back (e); } p.add (t);
    const int all = (int) std::thread::hardware_concurrency(); struct Case { bool apart; int busy, together; }; for (const auto& [apart, busy, together] : { Case { false, 0, 1 }, Case { true, 0, 1 }, Case { true, all, 1 }, Case { true, 0, 4 } })
    {
        const auto from = juce::Time::getMillisecondCounterHiRes(); Card c (d, apart, p); const double start = juce::Time::getMillisecondCounterHiRes() - from; std::atomic<bool> stop { false }; std::vector<std::thread> load; for (int i = 0; i < busy; ++i) load.emplace_back ([&] { volatile double x = 1; while (! stop) x = x * 1.0000001 + 1e-9; });
        std::vector<double> ms; std::thread sound ([&] { DWORD i = 0; if (auto* h = AvSetMmThreadCharacteristicsW (L"Pro Audio", &i)) AvSetMmThreadPriority (h, AVRT_PRIORITY_CRITICAL); c.play (6000, true, {}, &ms, {}, together); }); sound.join(); stop = true; for (auto& x : load) x.join(); int late = 0; for (int i = 0; i < 10; ++i) if (auto* g = c.guest ("p" + String (i))) late += g->late();
        std::sort (ms.begin(), ms.end()); auto at = [&] (double q) { return ms[(size_t) (q * (double) (ms.size() - 1))]; }; const auto said = String (apart ? "outside, " : "inside, ") + String (together * kBlock) + " frames" + (busy ? ", " + String (busy) + " busy threads" : String()) + ": median " + String (at (0.5), 3) + ", 99 % " + String (at (0.99), 3) + ", 99.9 % " + String (at (0.999), 3) + ", longest " + String (ms.back(), 3) + " ms, " + String (late) + " late, started in " + String (start, 0) + " ms"; if (! apart) std::cout << "     " << said << std::endl; else check ("ten plugins take less than a quarter of " + String (1000.0 * together * kBlock / SR, 2) + " ms" + (busy ? " on a busy computer" : ""), at (0.999) < 1000.0 * together * kBlock / SR / 4 && late == 0, said);
    }
}
