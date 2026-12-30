// Plugins in processes of their own, tried without Yosegi's window: the same sound to the last bit, what is heard when one is late, ends, changes its delay or gives out nonsense, how it is started again, its window, and how long everything takes.
#include "app/Plugins.h"
#include "core/Crossing.h"
#include "core/Patience.h"
#include "core/Player.h"
#include "core/Render.h"
#include "core/Wire.h"
#include "Watched.h"
#include <iostream>
#include "core/System.h"
#include "../Machine.h"
#if JUCE_WINDOWS
 #include <windows.h>
 #include <psapi.h>
#endif

using namespace yosegi;

/** What every process with a test plugin looks at: the word that tells it what to do, or what to do wrong, the delay that it is to have, and what it was told about the song. The same as in tests/plugin/plugin.cpp. */
struct Told { juce::int64 frame, bars; double seconds, bpm, beat, bar, loopStart, loopEnd; int perBar, known, plays, records, loops, offline, frames; float heard; };
struct Room { char word[16]; std::atomic<int> delay, count; Told told[8192]; }; static Room* room = nullptr;
void openFaults() { const auto name = "yosegi-test-" + String (test::ownName()); room = static_cast<Room*> (test::sharedRoom (name, sizeof (Room), true)); test::setEnv ("YOSEGI_TEST_PLUGIN_ROOM", name); }
void setFault (const char* what) { char all[16] {}; std::memcpy (all, what, std::min<size_t> (15, std::strlen (what))); if (room) std::memcpy (room->word, all, 16); }
static void setDelay (int samples) { if (room) room->delay = samples; }
/** Opens a file so that nobody else can do anything with it, as some virus scanners do. */
void* openAlone (const juce::File& f) { return new test::HeldFile (f, false); } void closeAlone (void* h) { delete static_cast<test::HeldFile*> (h); }
/** Takes the place of a plugin host when the word begins with "rogue", and breaks the rules. False when it does not. */
bool rogueHost (const String& handles)
{
    if (room == nullptr) room = static_cast<Room*> (test::sharedRoom (juce::SystemStats::getEnvironmentVariable ("YOSEGI_TEST_PLUGIN_ROOM", {}), sizeof (Room), false)); const String word (room ? room->word : ""); if (! word.startsWith ("rogue")) return false;
    const auto n = juce::StringArray::fromTokens (handles, ",", {}); auto handle = [&] (int i) { return os::named (n[i]); }; auto say = [&] (juce::uint32 mark, juce::uint32 what, juce::uint32 size, const juce::MemoryBlock& m) { const juce::uint32 head[] { mark, what, 1, size }; os::put (handle (4), head, 16); if (m.getSize() > 0) os::put (handle (4), m.getData(), m.getSize()); }; auto about = [] (int delay, int count) { juce::MemoryOutputStream o; o.writeInt (delay); o.writeInt (count); o.flush(); return o.getMemoryBlock(); };
    if (word == "rogue size") say (Head::sign, 2, 0xffffffffu, {}); if (word == "rogue mark") say (7, 2, 8, about (0, 0)); if (word == "rogue word") say (Head::sign, 99, 8, about (0, 0)); if (word == "rogue delay") say (Head::sign, 2, 8, about (-5, 0)); if (word == "rogue count") say (Head::sign, 2, 8, about (0, 0x7fffffff)); if (word == "rogue end") os::endNow (0);
    if (word == "rogue block") { say (Head::sign, 2, 8, about (100, 0)); auto* c = static_cast<juce::uint32*> (os::look (handle (0), sizeof (Crossing))); for (juce::uint32 k = 1; c != nullptr; k = k * 1664525u + 1013904223u) { c[k % (sizeof (Crossing) / 4)] = k; c[(k >> 8) % 64] = k >> 3; os::give (handle (2)); } }
    juce::Thread::sleep (60000); return true;
}

namespace
{
constexpr int SR = 48000; using Check = std::function<void (const String&, bool, const String&)>; using Sound = std::vector<float>;
template <typename F> void gui (F f) { juce::WaitableEvent done; juce::MessageManager::callAsync ([&] { f(); done.signal(); }); done.wait(); }
struct Fault { explicit Fault (const char* w) { setFault (w); } ~Fault() { setFault (""); } };
Source recording (const juce::File& f, const std::function<float (int64, int)>& s, int64 frames) { PcmWriter w (f); Sound x; for (int64 i = 0; i < frames; ++i) for (int c = 0; c < 2; ++c) x.push_back (s (i, c)); w.write (x.data(), (int64) x.size()); w.finish(); return { f.getFullPathName(), frames, 2 }; }
Clip clipOf (const Source& s, int64 at) { Clip c; c.id = newId(); c.source = c.dry = s; c.start = at; c.length = s.frames; return c; }

/* ---------- other processes ---------- */
bool runs (int id) { return test::alive (id); }
/** Ends a process the hard way, and waits until it is gone. */
bool endProcess (int id) { return test::endHard (id); }
/** Lets it stand still, whatever it is doing. */
void hold (int id, bool on) { test::holdStill (id, on); }
/** The hosts that this program has started and that still run. */
int hosts() { return test::childrenNamed (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFileName().substring (0, 15)); }
#if JUCE_WINDOWS
struct Other { HANDLE h; explicit Other (int id, DWORD rights = PROCESS_ALL_ACCESS) : h (id > 0 ? OpenProcess (rights, FALSE, (DWORD) id) : nullptr) {} ~Other() { if (h) CloseHandle (h); } };
HWND windowOf (int id) { struct Look { DWORD id; HWND h; } l { (DWORD) id, nullptr }; EnumWindows ([] (HWND h, LPARAM p) -> BOOL { auto& q = *reinterpret_cast<Look*> (p); DWORD owner = 0; GetWindowThreadProcessId (h, &owner); wchar_t t[80] {}; GetWindowTextW (h, t, 80); RECT r {}; GetClientRect (h, &r); if (owner == q.id && IsWindowVisible (h) && t[0] != 0 && r.right > 100) { q.h = h; return FALSE; } return TRUE; }, (LPARAM) &l); return l.h; }
/** The colour in the middle of a window, asked of the window itself, so that it does not matter what lies over it. */
COLORREF colourOf (HWND w) { RECT r {}; GetClientRect (w, &r); auto* screen = GetDC (nullptr); auto* dc = CreateCompatibleDC (screen); auto* b = CreateCompatibleBitmap (screen, r.right, r.bottom); auto* was = SelectObject (dc, b); PrintWindow (w, dc, 1 | 2); const auto c = GetPixel (dc, r.right / 2, r.bottom / 2); SelectObject (dc, was); DeleteObject (b); DeleteDC (dc); ReleaseDC (nullptr, screen); return c; }
/** JUCE takes a click only when nothing lies over its window at that place, so the window goes on top first. It is not waited for, because one of these windows does not answer. */
void clickIn (HWND w, double x) { SetWindowPos (w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS); RECT r {}; GetClientRect (w, &r); POINT p { (LONG) (r.right * x), r.bottom / 2 }; for (;;) { auto* c = ChildWindowFromPointEx (w, p, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED); if (c == nullptr || c == w) break; MapWindowPoints (w, c, &p, 1); w = c; } const auto at = MAKELPARAM (p.x, p.y); PostMessageW (w, WM_MOUSEMOVE, 0, at); PostMessageW (w, WM_LBUTTONDOWN, MK_LBUTTON, at); PostMessageW (w, WM_LBUTTONUP, 0, at); }
#endif
/** Waits for something that has to come. It ends as soon as it is there, so more patience in a watched build hides nothing. */
template <typename F> bool soon (F f, int ms = 5000) { if (test::watchedBuild) ms *= 5; const auto from = juce::Time::getMillisecondCounter(); while (! f()) { if (juce::Time::getMillisecondCounter() - from > (juce::uint32) ms) return false; juce::Thread::sleep (10); } return true; }
#if JUCE_WINDOWS
/** Whether the plugin shows its window. Windows is asked itself, and elsewhere the plugin says so. */
bool isOpen (Guest*, int id) { return windowOf (id) != nullptr; }
/** Clicks until it has done what it should, five times at most: another window may have come on top in just that moment. */
template <typename F> bool clickUntil (HWND w, double x, F done) { for (int i = 0; i < 5; ++i) { clickIn (w, x); if (soon (done, 1000)) return true; } return false; }
/** False once the thread that has this window does nothing any more. */
bool answers (HWND w) { DWORD_PTR r = 0; return SendMessageTimeoutW (w, WM_NULL, 0, 0, SMTO_BLOCK, 200, &r) != 0; }
#else
bool isOpen (Guest* g, int) { return g->windowOpen(); }
#endif

/** Plays a project the way a sound card has it played, or as fast as it goes, and looks after the plugins meanwhile, as the window does. */
struct Card : juce::Timer
{
    Card (const juce::KnownPluginList& all, bool apart, const Project& p, bool keep = true) : project (p) { deviceBlock = (double) kBlock / SR; gui ([&] { host = std::make_unique<Plugins>(); for (auto& d : all.getTypes()) host->known.addType (d); host->apart = apart; engine = std::make_unique<Engine> (p.sampleRate, host.get()); const auto t = juce::Time::getMillisecondCounterHiRes(); engine->setProject (p); started = juce::Time::getMillisecondCounterHiRes() - t; engine->reset(); if (keep) startTimerHz (20); }); }
    ~Card() override { gui ([&] { stopTimer(); engine.reset(); host.reset(); }); deviceBlock = 0.01; }
    void timerCallback() override { const auto n = host->look(); { const juce::ScopedLock sl (lock); said.addArray (n.said); if (n.edited) edited = true; } if (engine->settle (true)) { engine->setProject (project); ++plans; } }
    String heard() { const juce::ScopedLock sl (lock); const auto s = said.joinIntoString ("|"); said.clear(); return s; }
    Guest* guest (const String& id) const { return dynamic_cast<Guest*> (engine->processor (id)); }
    /** Before each block, `before` gets its number. A sound card with longer blocks has several made `together`. Times are in milliseconds, for each block of the card. */
    Sound play (int blocks, bool inTime, const std::function<void (int)>& before = {}, std::vector<double>* times = nullptr, const std::function<int (int)>& sizes = {}, int together = 1, const MidiMessage* keys = nullptr)
    {
        Sound out; out.reserve ((size_t) blocks * kBlock * 2); const auto timer = os::clock(); double next = Patience::now(); if (inTime) { deviceBlock = (double) (kBlock * together) / engine->sr; os::thisThreadPlays(); } // as the thread of a sound card
        for (int k = 0; k < blocks; ++k)
        {
            const int n = sizes ? sizes (k) : kBlock; if (inTime && k % together == 0) { next += (double) n * together / engine->sr; const double t = Patience::now(); if (t < next) { if (os::ring (timer, next - t)) os::wait (timer, 100); } else next = t; }
            if (before) before (k); if (inTime && k % together == 0) Patience::mine().begin (deviceBlock); float L[kBlock], R[kBlock]; EngineInput in; if (keys && k % 200 == 0) { in.midi = keys; in.midiCount = 1; } if (keys && k % 200 == 100) { in.midi = keys + 1; in.midiCount = 1; } const double from = Patience::now(); engine->process (at, n, L, R, true, in); const double took = Patience::now() - from; if (k % together == together - 1) Patience::mine().finish(); if (times) { if (k % together == 0) times->push_back (0); times->back() += took * 1000; } at += n; for (int i = 0; i < n; ++i) { out.push_back (L[i]); out.push_back (R[i]); }
        }
        os::close (timer); return out;
    }
    Project project; std::unique_ptr<Plugins> host; std::unique_ptr<Engine> engine; juce::CriticalSection lock; juce::StringArray said; std::atomic<bool> edited { false }; std::atomic<int> plans { 0 }; double started = 0; int64 at = 0;
};
/** Whether to play both once more before comparing them. A block that came late is dry for that moment, as it should be, so it says nothing about whether the sound is the same. Any computer can hold up a program once. One that is late each time still fails, and so does a sound that differs without anything being late. */
bool playAgain (int late, int turn) { if (late == 0 || turn >= 4 || test::watchedBuild) return false; std::cout << "     " << late << " blocks came late, so both are played once more" << std::endl; return true; }
/** Where two sounds stop being the same to the last bit, in blocks, or -1. The second one may come later by some samples. */
int firstDifference (const Sound& a, const Sound& b, int from = 0, int shift = 0) { const auto s = (size_t) shift * 2; for (size_t i = (size_t) from * kBlock * 2; i < a.size() && i + s < b.size(); ++i) if (std::memcmp (&a[i], &b[i + s], 4) != 0) return (int) (i / (kBlock * 2)); return -1; }
bool same (const Sound& a, const Sound& b, int from, int to) { return a.size() >= (size_t) to * kBlock * 2 && b.size() >= (size_t) to * kBlock * 2 && std::memcmp (a.data() + (size_t) from * kBlock * 2, b.data() + (size_t) from * kBlock * 2, (size_t) (to - from) * kBlock * 2 * 4) == 0; }
float steepest (const Sound& x) { float m = 0; for (size_t i = 2; i < x.size(); ++i) m = std::max (m, std::abs (x[i] - x[i - 2])); return m; }
String errorOf (const std::function<void()>& f) { try { f(); return {}; } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } }
bool finite (const Sound& s) { return std::all_of (s.begin(), s.end(), [] (float v) { return std::isfinite (v) && std::abs (v) < 100; }); }
String three (std::vector<double> ms) { std::sort (ms.begin(), ms.end(), std::greater<>()); return String (ms[0], 2) + ", " + String (ms[1], 2) + ", " + String (ms[2], 2) + " ms"; }

/** The computer has other things to do as well, so one block in fifty may take longer. */
bool within (std::vector<double> ms, double most) { std::sort (ms.begin(), ms.end()); return ms[(size_t) ((double) (ms.size() - 1) * 0.98)] < most; }

struct Tests
{
    const juce::KnownPluginList& all; const juce::PluginDescription effect, synth; const juce::File folder; const Check& report; String state;
    void check (const String& what, bool ok, const String& info = {}) const { report (what, ok, info); }
    Effect plugin (const String& id, const String& with = {}, bool instrument = false) const { auto e = Plugins::effectFor (instrument ? synth : effect); e.id = id; e.state = with; return e; }
    Project one (const Effect& e, const Source& s) const { Project p; auto t = makeTrack ("one", 0); t.id = "t"; t.clips = { clipOf (s, 0) }; t.effects = { e }; p.add (t); return p; }
    Sound mix (const Project& p, bool apart, double* ms = nullptr, int seconds = 6) const { Sound x; std::unique_ptr<Plugins> host; std::unique_ptr<Render> r; gui ([&] { host = std::make_unique<Plugins>(); for (auto& d : all.getTypes()) host->known.addType (d); host->apart = apart; r = std::make_unique<Render> (p, "master", host.get()); }); const auto t = juce::Time::getMillisecondCounterHiRes(); r->run (0, p.sampleRate * seconds, [&] (const float* v, int64 n) { x.insert (x.end(), v, v + n); }, { {}, {}, [&] { x.clear(); } }); if (ms) *ms = juce::Time::getMillisecondCounterHiRes() - t; gui ([&] { r.reset(); host.reset(); }); return x; }

    /** Every way in which the engine speaks to a plugin: a curve, switching on and off, settings from a project, clips with effects of their own, which start anew each time, and one after the other. */
    void sameSound()
    {
        juce::Random r (3); const auto noise = recording (folder.getChildFile ("noise.f32"), [&] (int64 i, int c) { return 0.3f * (float) std::sin (0.03 * (double) i + c) + r.nextFloat() * 0.2f - 0.1f; }, SR * 5); Project q; auto x = makeTrack ("one", 0); x.effects = { plugin ("s") }; q.add (x);
        { Card c (all, true, q); if (auto* g = c.guest ("s")) { check ("it has a process of its own", g->processId() > 0 && g->processId() != test::ownId(), String (g->processId())); check ("its controls are known", g->paramCount() > 0 && g->paramName (0) == "Gain", String (g->paramCount()) + ", " + g->paramName (0)); g->automate (0, 0.3); c.play (4, false); gui ([&] { state = Plugins::stateOf (g); }); } } check ("its settings come back from there", state.isNotEmpty(), String (state.length()) + " letters");
        Project p; auto a = makeTrack ("curves", 0); a.id = "a"; a.clips = { clipOf (noise, 0) }; a.effects = { makeEffect (FxType::eq), plugin ("curved"), plugin ("switched", state), makeEffect (FxType::compressor) }; a.lanes = { { "fx:curved:p0", { { 0, 0.2 }, { SR * 2, 0.95 }, { SR * 4, 0.4 } } }, { "fx:switched:on", { { 0, 1 }, { SR, 0 }, { SR * 2, 1 } } } }; p.add (a);
        auto b = makeTrack ("clips", 1); b.id = "b"; for (int i = 0; i < 3; ++i) { auto c = clipOf (noise, SR / 2 + i * SR * 3 / 2); c.length = SR; c.offset = i * 5000; c.effects = { plugin ("clip" + String (i), i == 1 ? state : String()) }; b.clips.push_back (c); } p.add (b); p.edit ("master")->effects = { plugin ("last", state), makeEffect (FxType::limiter) }; Project without = p; for (auto* id : { "a", "b", "master" }) { auto* t = without.edit (id); std::erase_if (t->effects, [] (auto& e) { return e.type == FxType::plugin; }); for (auto& c : t->clips) c.effects.clear(); }
        double inside = 0, outside = 0, later = 0; const auto in = mix (p, false, &inside), out = mix (p, true, &outside), none = mix (without, false); check ("a mix is the same to the last bit", in.size() == (size_t) SR * 12 && in == out, String (firstDifference (in, out)) + ", " + String (inside, 0) + " and " + String (outside, 0) + " ms for 6 s with 6 plugins"); check ("and the plugins were heard in it", firstDifference (in, none) >= 0); oneBlockLater = true; const auto third = mix (p, true, &later); oneBlockLater = false; check ("also when nobody waits for them", in == third, String (firstDifference (in, third)) + ", " + String (later, 0) + " ms");
        auto sizes = [] (int k) { return 1 + (k * 37) % kBlock; }; for (int turn = 0; turn < 5; ++turn) { Card one_ (all, false, p), two (all, true, p); const auto s = one_.play (3000, false, {}, nullptr, sizes), t = two.play (3000, false, {}, nullptr, sizes); int late = 0; for (auto* id : { "curved", "switched", "last", "clip0", "clip1", "clip2" }) late += two.guest (id) ? two.guest (id)->late() : 1000; if (playAgain (late, turn)) continue; turn = 5; check ("so is playing in blocks of every size", test::rightUnlessLate (late, s == t), String (firstDifference (s, t)) + ", " + String (late) + " late"); }
        // One block later it is the same sound with that much more delay for each plugin on the longest way.
        for (int turn = 0; turn < 5; ++turn) { Card one_ (all, false, p); const auto s = one_.play (1500, false); deviceBlock = (double) kBlock / SR; oneBlockLater = true; Card two (all, true, p); const auto t = two.play (1500, true); oneBlockLater = false; const int more = two.engine->latency() - one_.engine->latency(); int late = 0; for (auto* id : { "curved", "switched", "last", "clip0", "clip1", "clip2" }) late += two.guest (id) ? two.guest (id)->late() : 1000; if (playAgain (late, turn)) continue; turn = 5; check ("one block later it is the same sound", more == 3 * kBlock && test::rightUnlessLate (late, firstDifference (s, t, 0, more) < 0), String (more) + " samples, " + String (firstDifference (s, t, 0, more)) + ", " + String (late) + " late"); }
    }
    void rates()
    {
        // At every rate the plugin has to know of it, or the notes of the instrument are wrong.
        for (int rate : { 8000, 44100, 96000, 192000 }) { Project p; p.sampleRate = rate; auto t = makeTrack ("notes", 0, Track::Kind::instrument); t.id = "k"; t.effects = { plugin ("s", {}, true), plugin ("e") }; Clip c; c.id = newId(); c.midi = true; c.length = rate; c.notes = { { rate / 10, rate / 2, 69, 100 } }; t.clips = { c }; p.add (t); const auto a = mix (p, false, nullptr, 1), b = mix (p, true, nullptr, 1); int up = 0; for (size_t i = 2; i < b.size(); i += 2) up += b[i - 2] <= 0 && b[i] > 0; check ("at " + String (rate) + " Hz the note is right, and the same", a == b && std::abs (up - 220) <= 2, String (up) + " waves, " + String (firstDifference (a, b))); }
    }
    void instruments()
    {
        Project p; auto t = makeTrack ("notes", 0, Track::Kind::instrument); t.id = "k"; t.armed = true; t.effects = { plugin ("s", {}, true), plugin ("e", state) }; Clip c; c.id = newId(); c.midi = true; c.length = SR * 4; for (int i = 0; i < 40; ++i) c.notes.push_back ({ i * 4801, 4000 + i * 37, 40 + i, 60 + i }); t.clips = { c }; t.lanes = { { "fx:s:p0", { { 0, 0.3 }, { SR * 3, 1 } } } }; p.add (t); const auto a = mix (p, false), b = mix (p, true); check ("an instrument sounds the same to the last bit", a == b && steepest (a) > 0.001f, String (firstDifference (a, b)));
        const MidiMessage keys[] { { 17, 0x90, 60, 100 }, { 3, 0x80, 60, 0 } }; Project q = p; q.edit ("k")->clips.clear(); { Card x (all, false, q), y (all, true, q); const auto s = x.play (1000, false, {}, nullptr, {}, 1, keys), u = y.play (1000, false, {}, nullptr, {}, 1, keys); const int late = lateOf (y, "s") + lateOf (y, "e"); check ("and so do notes from a keyboard", steepest (s) > 0.001f && test::rightUnlessLate (late, s == u), String (firstDifference (s, u)) + ", " + String (late) + " late"); }
        { Card y (all, true, p); auto* g = y.guest ("s"); bool ended = false; const auto s = y.play (1500, true, [&] (int k) { if (k == 200) ended = endProcess (g ? g->processId() : 0); }); float quiet = 1, back = 0; for (int k = 210; k < 1500; ++k) { float m = 0; for (int i = 0; i < kBlock; ++i) m = std::max (m, std::abs (s[(size_t) (k * kBlock + i) * 2])); quiet = std::min (quiet, m); if (k > 1000) back = std::max (back, m); } check ("one that ends is silent, and plays on as soon as it is back", ended && quiet < 1e-4f && back > 0.01f && g && g->usable(), String (quiet, 5) + ", " + String (back, 3) + ", " + y.heard()); }
    }
    /** How many blocks of a plugin have come too late so far. Then the dry sound takes their place, and what is heard is not the same to the last bit. */
    static int lateOf (const Card& c, const String& id) { auto* g = c.guest (id); return g ? g->late() : 0; }
    /** A steady tone, in which every click can be seen. With the plugin switched off it is the dry sound with the same delay. */
    struct Tone { Project p; Sound wet, dry; float slope = 0; }; Tone tone; static constexpr int blocks = 4000;
    void makeTone()
    {
        const auto s = recording (folder.getChildFile ("tone.f32"), [] (int64 i, int) { return 0.5f * (float) std::sin (2 * 3.14159265 * 220 * (double) i / SR); }, SR * 30); tone.p = one (plugin ("p"), s); Project off = tone.p; off.edit ("t")->effects[0].bypass = true; { Card x (all, false, tone.p); tone.wet = x.play (blocks, false); } { Card x (all, false, off); tone.dry = x.play (blocks, false); } tone.slope = std::max (steepest (tone.wet), steepest (tone.dry));
    }
    bool noClick (const Sound& s) const { return steepest (s) < tone.slope * 1.25f; } String slopes (const Sound& s) const { return String (steepest (s), 4) + " against " + String (tone.slope, 4); }
    /** Whether somebody looks after the plugins. Nobody does for a moment in the next check: on a quick computer a plugin is back after 200 ms, and then the dry sound that is looked for has ended already. */
    static void keep (Card& x, bool on) { juce::MessageManager::callAsync ([&x, on] { if (on) x.startTimerHz (20); else x.stopTimer(); }); }
    void ends()
    {
        for (const bool later : { false, true })
        {
            oneBlockLater = later; deviceBlock = (double) kBlock / SR; Card x (all, true, tone.p); auto* g = x.guest ("p"); const int id = g ? g->processId() : 0, more = later ? kBlock : 0; bool ended = false; int lateThen = 0, lateFirst = 0; const auto s = x.play (1200, true, [&] (int k) { if (k == 50) keep (x, false); if (k == 100) { lateFirst = lateOf (x, "p"); ended = endProcess (id); } if (k == 125) keep (x, true); if (k == 1000 && g) lateThen = g->late(); }); const int late = g ? g->late() - lateThen : 0; const String how = later ? " (one block later)" : ""; auto part = [&] (const Sound& r, int a, int b) { for (size_t i = (size_t) a * kBlock * 2; i < (size_t) b * kBlock * 2; ++i) if (s[i + (size_t) more * 2] != r[i]) return false; return true; };
            check ("its process is ended while it plays" + how, ended); check ("until then it is heard" + how, test::rightUnlessLate (lateFirst, part (tone.wet, 0, 98)), String (firstDifference (tone.wet, s, 0, more)) + ", " + String (lateFirst) + " late"); check ("then the dry sound with the same delay" + how, part (tone.dry, 116, 120), String (firstDifference (tone.dry, s, 116, more))); check ("then it is back by itself" + how, g && g->usable() && g->processId() != id && test::rightUnlessLate (late, part (tone.wet, 1000, 1190)), String (firstDifference (tone.wet, s, 1000, more))); check ("without a click" + how, noClick (s), slopes (s)); const auto said = x.heard(); check ("and it is said" + how, said == effect.name + " has crashed and is being started again. The song goes on meanwhile.", said); oneBlockLater = false;
        }
    }
    void standsStill()
    {
        std::vector<double> ms; Card x (all, true, tone.p); auto* g = x.guest ("p"); int lateFirst = 0, lateThen = 0; const auto s = x.play (400, true, [&] (int k) { if (k == 100) { lateFirst = lateOf (x, "p"); setFault ("hang"); } if (k == 160) setFault (""); if (k == 190) lateThen = lateOf (x, "p"); }, &ms); const int late = g ? g->late() : 0, since = late - lateThen; check ("one that stands still for a moment is late", late >= 50 && test::limit (late < 90), String (late)); check ("until then it is heard", test::rightUnlessLate (lateFirst, same (s, tone.wet, 0, 100)), String (firstDifference (s, tone.wet)) + ", " + String (lateFirst) + " late"); check ("the dry sound takes its place", same (s, tone.dry, 115, 160), String (firstDifference (s, tone.dry, 115))); check ("and it is heard again afterwards", g && g->usable() && test::rightUnlessLate (since, same (s, tone.wet, 200, 400)), String (firstDifference (s, tone.wet, 200)) + ", " + String (since) + " late"); check ("no click either way", noClick (s), slopes (s)); check ("the sound waits for it once, and not longer than half a block", test::limit (within (ms, 1.4)), three (ms)); const auto said = x.heard(); check ("nobody is bothered with it", said.isEmpty(), said);
    }
    void neverBack()
    {
        std::vector<double> ms; Card x (all, true, tone.p); auto* g = x.guest ("p"); String was; gui ([&] { was = Plugins::stateOf (g); }); { const Fault f ("hang"); x.play (blocks, true, {}, &ms); } const auto said = x.heard(); check ("one that never answers is started again three times and then stays off", said.contains ("does not answer any more and is being started again") && said.contains ("has stopped answering once more, and is switched off") && g && g->stopped() && ! x.host->stuck(), said); check ("nobody waits for it longer than half a block", test::limit (within (ms, 1.4)), three (ms)); String now; const auto from = juce::Time::getMillisecondCounter(); gui ([&] { now = Plugins::stateOf (g); }); check ("its settings are kept", was.isNotEmpty() && now == was && juce::Time::getMillisecondCounter() - from < 100); check ("no process is left of it", soon ([] { return hosts() == 0; }), String (hosts())); gui ([&] { Plugins::startAgain (g); }); check ("and it can be started by hand", soon ([&] { return g->usable(); })); x.at = 0; int lateThen = 0; const auto s = x.play (300, true, [&] (int k) { if (k == 30) lateThen = lateOf (x, "p"); }); const int late = lateOf (x, "p") - lateThen; const auto then = x.heard(); check ("then it plays as before", g->usable() && then.isEmpty() && test::rightUnlessLate (late, same (s, tone.wet, 40, 300)), String (firstDifference (s, tone.wet, 40)) + ", " + String (late) + " late " + then);
    }
    void crashesAlways() { Card x (all, true, tone.p); auto* g = x.guest ("p"); { const Fault f ("play"); x.play (1500, true); } const auto said = x.heard(); check ("one that crashes each time stays off after three tries", g && g->stopped() && said.contains ("has crashed once more, and is switched off"), said); }
    void tooSlow() { std::vector<double> ms; Card x (all, true, tone.p); Sound s; { const Fault f ("slow"); s = x.play (1100, true, {}, &ms); } auto* g = x.guest ("p"); const auto said = x.heard(); check ("one that takes three blocks for each is given up", said.contains ("does not answer any more"), said + ", " + String (g ? g->late() : 0) + " late"); check ("and never holds the sound for longer than half a block", test::limit (within (ms, 2.2)) && finite (s), three (ms)); }
   #if JUCE_WINDOWS
    void badSettings()
    {
        // Somebody turns a control to where the plugin does not survive it, and those settings were fetched before it crashed.
        Card x (all, true, tone.p); auto* g = x.guest ("p"); String was; gui ([&] { was = Plugins::stateOf (g); g->showWindow ("Test"); }); HWND w = nullptr; check ("its window is there", soon ([&] { return (w = windowOf (g->processId())) != nullptr; })); juce::Thread::sleep (200);
        check ("its control is turned all the way up", clickUntil (w, 0.99, [&] { return std::abs (g->paramValue (0) - 0.99) < 0.02; }), String (g->paramValue (0), 3));
        // Yosegi fetches settings by itself, but only once a second. So the plugin gets 1.6 s in which it survives them, and crashes 0.8 s after that.
        const Fault none (""); const auto s = x.play (2200, true, [] (int k) { if (k == 600) setFault ("loud"); }); String now; gui ([&] { now = Plugins::stateOf (g); }); const auto said = x.heard(); check ("it is started again with the settings that it worked with", said.contains ("with the settings that it worked with before") && g->usable() && now == was, said); check ("and sounds as it did then", firstDifference (Sound (s.end() - 200 * kBlock * 2, s.end()), Sound (tone.wet.begin() + 2000 * kBlock * 2, tone.wet.begin() + 2200 * kBlock * 2)) < 0);
    }
   #else
    void badSettings() {} // needs a click into the window of another program, which only Windows makes possible here
   #endif
    void nonsense() { const Fault f ("nan"); Card x (all, false, tone.p), y (all, true, tone.p); const auto a = x.play (300, true), b = y.play (300, true); const int late = lateOf (y, "p"); check ("values that are no sound are silenced, the same way outside as inside", finite (b) && steepest (b) > 0 && test::rightUnlessLate (late, a == b), String (firstDifference (a, b)) + ", " + String (late) + " late"); check ("and it is said once", soon ([&] { return y.said.size() > 0; }, 1000) && y.heard() == effect.name + " gives out values that are no sound. They are silenced."); }
    void delays()
    {
        // Beside it lies the same sound without a plugin, so that both together show whether they are in time: they are the same, one of them lower.
        for (const int how : { 0, 1, 2 })
        {
            oneBlockLater = how == 2; deviceBlock = (double) kBlock / SR; setDelay (100); Card x (all, how > 0, tone.p); const int before = x.engine->latency(); const auto s = x.play (1600, true, [&] (int k) { if (k == 200) setDelay (3000); if (k == 800) setDelay (40); }); const int after = x.engine->latency(); setDelay (0); oneBlockLater = false; const String name = how == 0 ? "inside" : how == 1 ? "outside" : "one block later";
            auto at = [&] (int k, int delay) { const auto g = std::pow (10.0, -12 / 20.0); double worst = 0; for (int i = 0; i < 4 * kBlock; ++i) { const auto t = (int64) k * kBlock + i; worst = std::max (worst, std::abs ((double) s[(size_t) t * 2] - g * 0.5 * std::sin (2 * 3.14159265 * 220 * (double) (t - delay) / SR))); } return worst; }; const int more = how == 2 ? kBlock : 0, end = how == 0 ? 40 : 3000 + more;
            check ("a delay that becomes longer is made up for: " + name, before == 100 + more && at (195 - 4, before) < 1e-3 && at (700, 3000 + more) < 1e-3, String (before) + ", " + String (at (700, 3000 + more), 4)); check ("and one that becomes shorter: " + name, after == end && at (1500, end) < 1e-3, String (after) + ", " + String (at (1500, end), 4));
        }
        setDelay (900); const auto right = mix (tone.p, false, nullptr, 8); setDelay (100); for (const bool apart : { false, true }) { Sound x; std::unique_ptr<Plugins> host; std::unique_ptr<Render> r; gui ([&] { host = std::make_unique<Plugins>(); for (auto& d : all.getTypes()) host->known.addType (d); host->apart = apart; r = std::make_unique<Render> (tone.p, "master", host.get()); }); int calls = 0, again = 0; r->run (0, SR * 8, [&] (const float* v, int64 n) { x.insert (x.end(), v, v + n); }, { [&] (double) { if (++calls == 5) { setDelay (900); juce::Thread::sleep (150); } }, {}, [&] { x.clear(); ++again; } }); check (String ("an export in which the delay grows is in time from its first sample: ") + (apart ? "outside" : "inside"), again == 1 && x == right, String (again) + " more, " + String (firstDifference (x, right))); gui ([&] { r.reset(); host.reset(); }); setDelay (100); } setDelay (0);
    }
    /** Eight tracks with three plugins each. One process is ended and two stand still at the same moment. The rest of the song must not notice. */
    void many()
    {
        Project p; std::vector<Source> s; for (int i = 0; i < 8; ++i) { s.push_back (recording (folder.getChildFile ("many" + String (i) + ".f32"), [i] (int64 t, int) { return 0.1f * (float) std::sin (0.01 * (i + 1) * (double) t); }, SR * 12)); auto t = makeTrack ("t" + String (i), i); t.id = "t" + String (i); t.clips = { clipOf (s.back(), 0) }; for (int k = 0; k < 3; ++k) t.effects.push_back (plugin (t.id + "p" + String (k))); p.add (t); }
        Project off = p; for (auto* id : { "t2", "t5", "t7" }) off.edit (id)->effects[1].bypass = true; Sound right, wrong; { Card x (all, false, p); right = x.play (1500, false); } { Card x (all, false, off); wrong = x.play (1500, false); } auto apartBy = [] (const Sound& a, const Sound& b, int from, int to) { double m = 0; for (size_t i = (size_t) from * kBlock * 2; i < (size_t) to * kBlock * 2; ++i) m = std::max (m, (double) std::abs (a[i] - b[i])); return m; };
        std::vector<double> ms; Card x (all, true, p); int first = 0; for (int i = 0; i < 8; ++i) for (int k = 0; k < 3; ++k) if (auto* g = x.guest ("t" + String (i) + "p" + String (k))) first += g->processId() > 0; check ("twenty-four plugins have a process each", first == 24 && hosts() == 24, String (first) + ", started in " + String (x.started, 0) + " ms"); const int a = x.guest ("t2p1")->processId(), b = x.guest ("t5p1")->processId(), c = x.guest ("t7p1")->processId();
        int then = 0; const auto s1 = x.play (1500, true, [&] (int k) { if (k == 300) { hold (a, true); hold (b, true); endProcess (c); } if (k == 340) { hold (a, false); hold (b, false); } if (k == 1200) for (int i = 0; i < 8; ++i) for (int q = 0; q < 3; ++q) then += x.guest ("t" + String (i) + "p" + String (q))->late(); }, &ms); int late = 0, since = -then; for (int i = 0; i < 8; ++i) for (int q = 0; q < 3; ++q) since += x.guest ("t" + String (i) + "p" + String (q))->late(); for (int i = 0; i < 8; ++i) for (int k = 0; k < 3; ++k) if (k != 1 || (i != 2 && i != 5 && i != 7)) late += x.guest ("t" + String (i) + "p" + String (k))->late(); std::vector<double> calm (ms.begin(), ms.begin() + 290), storm (ms.begin() + 290, ms.begin() + 360); check ("while three fail, only they are left out", late > 0 || apartBy (s1, wrong, 316, 325) < 1e-5, String (apartBy (s1, wrong, 316, 325), 7) + ", " + String (late) + " others late"); 
        // Every plugin is heard in every block, so the sound is right only when all of them are there. One moment in which the computer stands still makes all twenty-four late at once, which says nothing about that. So it has to be right for a hundred blocks in a row.
        int row = 0, best = 0; for (int k = 1200; k < 1500; ++k) { row = apartBy (s1, right, k, k + 1) < 1e-5 ? row + 1 : 0; best = std::max (best, row); } check ("afterwards all of them are back", test::limit (best >= 100), String (best) + " blocks in a row, " + String (since) + " late in 300");
        check ("two that hang at once hold the sound no longer than one", test::limit (within (storm, 2.67)), three (storm) + ", before " + three (calm));
    }
    /* ---------- the position in the song ---------- */
    /** What the plugins were told while something went on. */
    static std::vector<Told> toldDuring (const std::function<void()>& what) { room->count = 0; { const Fault f ("tell"); what(); } return { room->told, room->told + std::min (8192, room->count.load()) }; }
    /** Plays with a transport, in blocks that begin anywhere. */
    static Sound roll (Card& c, Player& p, int blocks, int size, const std::function<void (int)>& before = {}) { Sound out; std::vector<float> L ((size_t) size), R ((size_t) size); for (int k = 0; k < blocks; ++k) { if (before) before (k); p.render (L.data(), R.data(), size); for (int i = 0; i < size; ++i) { out.push_back (L[(size_t) i]); out.push_back (R[(size_t) i]); } } juce::ignoreUnused (c); return out; }
    void song()
    {
        // The sound says of itself which frame it is, so each plugin can tell whether the position belongs to it. Two of them, the second one behind the delay of the first, and one more on the clip.
        const auto s = recording (folder.getChildFile ("counting.f32"), [] (int64 i, int) { return (float) ((double) i / (1 << 20)); }, SR * 12);
        auto count = [&] (int rate) { Project p; p.sampleRate = rate; p.softCuts = false; p.bpm = 97; p.beatsPerBar = 3; p.beatOffset = 1234; p.tempos = { { rate * 2, 141, 4 } }; auto t = makeTrack ("one", 0); t.id = "t"; t.clips = { clipOf (s, 0) }; t.effects = { plugin ("p"), plugin ("q") }; t.lanes = { { "fx:p:p0", { { 0, 1 } } }, { "fx:q:p0", { { 0, 1 } } } }; /* they leave the level alone */ p.add (t); return p; };
        for (const int how : { 0, 1, 2 }) for (const int rate : { SR, 44100, 96000 })
        {
            if (how == 2 && rate != SR) continue; const String where = String (how == 0 ? "inside" : how == 1 ? "outside" : "one block later") + ", " + String (rate) + " Hz"; oneBlockLater = how == 2; deviceBlock = 0.01; const auto p = count (rate); const TempoMap tempo (p); Card x (all, how > 0, p); oneBlockLater = false; Player play (*x.engine);
            // When an answer comes too late the dry sound takes its place, and the step to it fades away, so that there is no click. Here the sound rises by one for each frame, so what comes next begins up to one frame lower, or by as much as the song has just jumped. That is what it should be. So for each late answer some blocks may be off by that much, and without one none may. What the plugins are told has to be right in any case.
            auto late = [&] { int n = 0; if (how > 0) for (auto* id : { "p", "q" }) if (auto* g = x.guest (id)) n += g->late(); return n; }; int lateThen = 0, step = 1, blocksEach = 2;
            auto wrong = [&] (const std::vector<Told>& v, juce::String& why) { int bad = 0, seen = 0, faded = 0; const int lateNow = late() - lateThen; for (auto& t : v) { const auto right = songTime (tempo, t.frame, rate); const auto off = t.heard <= 0 ? 0 : std::abs (t.frame - (int64) std::llround ((double) t.heard * (1 << 20))); if (off > 0 && off <= step) ++faded; const bool ok = (t.known & 0x5f) == 0x5f /* all but the number of the bar, for which VST3 has no place */ && (off == 0 || (off <= step && lateNow > 0)) && std::abs (t.seconds - (double) t.frame / rate) < 1e-9 && t.bpm == right.bpm && std::abs (t.beat - right.beat) < 1e-9 && t.bar == right.bar && t.perBar == right.perBar; seen += t.heard > 0; if (! ok && bad++ == 0) why = "frame " + String (t.frame) + ", heard " + String ((double) t.heard * (1 << 20), 1) + ", bpm " + String (t.bpm) + ", beat " + String (t.beat) + ", known " + String (t.known); } why << ", " << bad << " of " << (int) v.size() << ", " << seen << " with sound, " << lateNow << " late, " << faded << " faded"; return bad > 0 || seen < 50 || faded > lateNow * blocksEach; }; String why;
            play.play(); lateThen = late(); auto v = toldDuring ([&] { roll (x, play, 1100, 256); }); check ("plugins are told the position of the very block that they get: " + where, ! wrong (v, why), why); check ("and that it plays, for somebody who listens: " + where, ! v.empty() && std::all_of (v.begin(), v.end(), [] (auto& t) { return t.plays && ! t.records && ! t.loops && ! t.offline; }));
            if (how == 1 && rate == SR)
            {
                // And with one that is late for sure.
                why = {}; lateThen = late(); const int id = x.guest ("p")->processId(); v = toldDuring ([&] { roll (x, play, 300, 256, [id] (int k) { if (k == 100) hold (id, true); if (k == 101) hold (id, false); }); }); const bool off = wrong (v, why); check ("also when an answer comes too late", late() > lateThen && ! off, why);
            }
            play.setLoop (true, rate * 3, rate * 3 + 5000); play.seek (rate * 3); why = {}; roll (x, play, 20, 256); lateThen = late(); step = 5000; blocksEach = 12; v = toldDuring ([&] { roll (x, play, 200, 256); }); const bool loops = ! v.empty() && std::all_of (v.begin(), v.end(), [&] (auto& t) { return t.loops && (t.known & 128) && std::abs (t.loopStart - tempo.score (rate * 3)) < 1e-9 && std::abs (t.loopEnd - tempo.score (rate * 3 + 5000)) < 1e-9; }); check ("also in a loop, whose ends they are told: " + where, ! wrong (v, why) && loops, why);
            play.setLoop (false, 0, 0); play.monitoring = true; play.stop(); roll (x, play, 20, 256); v = toldDuring ([&] { roll (x, play, 20, 256); }); check ("and that it stands still: " + where, ! v.empty() && std::all_of (v.begin(), v.end(), [&] (auto& t) { return ! t.plays && t.frame == v[0].frame; }), String ((int) v.size()));
        }
        for (const bool apart : { false, true }) { const auto p = count (SR); const auto v = toldDuring ([&] { mix (p, apart, nullptr, 2); }); bool fine = ! v.empty(); for (auto& t : v) fine &= t.offline && t.plays && (t.heard <= 0 || t.frame == (int64) std::llround ((double) t.heard * (1 << 20))); check (String ("in an export they are told that nobody listens: ") + (apart ? "outside" : "inside"), fine, String ((int) v.size())); }
        // What it is good for: effects that follow the beat, and an instrument that plays its notes in turn.
        const auto noise = recording (folder.getChildFile ("steady.f32"), [] (int64 i, int c) { return 0.25f + 0.2f * (float) std::sin (0.013 * (double) i + c); }, SR * 8); Project q; q.bpm = 110; q.beatOffset = 3000; q.tempos = { { SR * 3, 150, 3 } }; { auto t = makeTrack ("one", 0); t.id = "t"; t.clips = { clipOf (noise, 0) }; t.effects = { plugin ("p"), plugin ("q") }; q.add (t); } const TempoMap beat (q);
        for (const char* word : { "rhythm", "echo" })
        {
            const Fault f (word); const auto in = mix (q, false), out = mix (q, true); Card a (all, false, q), b (all, true, q); Player pa (*a.engine), pb (*b.engine); pa.play(); pb.play(); const auto ha = roll (a, pa, 800, 300), hb = roll (b, pb, 800, 300); int late = 0; for (auto* id : { "p", "q" }) late += b.guest (id)->late();
            check (String (word) + ": the same to the last bit inside and outside, exported", in == out && steepest (in) > 0, String (firstDifference (in, out))); check (String (word) + ": and played", late > 0 || ha == hb, String (firstDifference (ha, hb)) + ", " + String (late) + " late");
            if (String (word) == "rhythm") { int bad = 0; for (size_t i = 0; i < in.size(); i += 2) { const double at = beat.score ((double) (i / 2)), part = at - std::floor (at); if (part < 0.01 || part > 0.99 || std::abs (part - 0.5) < 0.01) continue; bad += (std::abs (in[i]) > 1e-4f) != (part < 0.5); } check ("rhythm: it opens and shuts with the beat, behind another plugin as well", bad <= 2 * kBlock, String (bad)); }
            else { /* two of them hold the sound back by two beats and 200 samples, which the engine makes up for */ const int beats = 2 * juce::roundToInt (SR * 60 / 110.0); double worst = 0; for (int64 i = 60000; i < 140000 /* before the tempo changes */; ++i) { const double v = 0.25 + 0.2 * std::sin (0.013 * (double) (i - beats)); worst = std::max (worst, std::abs (in[(size_t) i * 2] - v * std::pow (10.0, -24 / 20.0))); } check ("echo: a beat is as long as the tempo says", worst < 1e-3, String (worst, 5)); }
        }
        {
            const Fault f ("arp"); Project p; p.bpm = 100; auto t = makeTrack ("notes", 0, Track::Kind::instrument); t.id = "k"; t.effects = { plugin ("s", {}, true) }; Clip c; c.id = newId(); c.midi = true; c.length = SR * 6; for (int n : { 45, 57, 69 }) c.notes.push_back ({ 0, SR * 6, n, 100 }); t.clips = { c }; p.add (t); const auto in = mix (p, false), out = mix (p, true); check ("arp: the same to the last bit inside and outside", in == out, String (firstDifference (in, out)));
            // The notes are an octave apart, so the number of waves in each sixteenth says which one it was.
            const double step = SR * 60 / 100.0 / 4; int bad = 0; for (int k = 0; k < 36; ++k) { int up = 0; const auto from = (size_t) (k * step + step * 0.1), to = (size_t) (k * step + step * 0.9); for (size_t i = from; i < to; ++i) up += in[i * 2] <= 0 && in[(i + 1) * 2] > 0; const double hz = 110.0 * std::pow (2.0, k % 3); bad += std::abs (up - hz * 0.8 * step / SR) > 1.5; } check ("arp: each sixteenth has the note whose turn it is", bad == 0, String (bad) + " of 36 wrong");
        }
    }
    /* ---------- time ---------- */
    /** What some blocks of a sound card took, in milliseconds. */
    struct Timing
    {
        double block = 0; std::vector<double> took, waited;
        static double at (std::vector<double> v, double part) { std::sort (v.begin(), v.end()); return v.empty() ? 0 : v[(size_t) (part * (double) (v.size() - 1))]; }
        double at (double part) const { return at (took, part); }
        /** How many blocks waited longer than this for plugins. A computer that is busy can hold the thread itself, so one in a hundred is let pass where this is checked. */
        int waitedOver (double ms) const { return (int) std::count_if (waited.begin(), waited.end(), [ms] (double t) { return t > ms; }); }
        bool keeps (double ms) const { return waitedOver (ms) <= std::max (1, (int) waited.size() / 100); }
        int missed() const { return (int) std::count_if (took.begin(), took.end(), [this] (double t) { return t > block; }); }
        String text() const { auto q = [this] (double p) { return String (at (p), 3); }; return q (0.5) + "; " + q (0.95) + "; " + q (0.99) + "; " + (took.size() >= 1000 ? q (0.999) : String ("-")) + "; " + q (1) + "; " + String (missed()) + " of " + String ((int) took.size()) + "; " + String (at (waited, 0.99), 3) + "; " + String (at (waited, 1), 3); }
    };
    /** Plays the way a sound card with blocks of so many frames has it played, on a thread as Windows gives it to one. `before` runs before each block, outside of its time. `stall` keeps the thread busy at the start of each block, for that part of it, as heavy effects or another program would. */
    static Timing drive (Card& c, int frames, int blocks, const std::function<void (int)>& before = {}, const std::function<double (int)>& stall = {})
    {
        Timing r; const double sr = c.engine->sr; r.block = 1000.0 * frames / sr; deviceBlock = frames / sr;
        std::thread ([&]
        {
            os::thisThreadPlays();
            const auto timer = os::clock(); float L[kBlock], R[kBlock]; double next = Patience::now();
            for (int k = 0; k < blocks; ++k)
            {
                if (before) before (k); next += frames / sr; const double t = Patience::now();
                if (t < next) { if (os::ring (timer, next - t)) os::wait (timer, 100); } else next = t;
                const double from = Patience::now(); const PatienceBlock time (frames / sr); if (stall) for (const double until = from + stall (k) * frames / sr; Patience::now() < until;) os::breathe();
                for (int done = 0; done < frames; done += kBlock) { const int n = std::min (kBlock, frames - done); c.engine->process (c.at, n, L, R); c.at += n; }
                r.took.push_back ((Patience::now() - from) * 1000); r.waited.push_back ((Patience::mine().onAnswers() + Patience::mine().onSilence()) * 1000);
            }
            os::close (timer);
        }).join();
        deviceBlock = 0.01; return r;
    }
    /** So many plugins, four on each track. */
    Project crowd (int plugins, int rate = SR) const { Project p; p.sampleRate = rate; for (int i = 0; i < (plugins + 3) / 4; ++i) { auto t = makeTrack ("t", i); t.id = "t" + String (i); auto c = tone.p.track ("t")->clips[0]; c.id = newId(); t.clips = { c }; for (int k = 0; k < 4 && i * 4 + k < plugins; ++k) t.effects.push_back (plugin ("p" + String (i * 4 + k))); p.add (t); } return p; }
    /** Lets some of the plugins of a crowd stand still for ten blocks of every fifty, all at the same moment. */
    static std::function<void (int)> storms (Card& c, int from, int to) { std::vector<int> ids; for (int i = from; i < to; ++i) if (auto* g = c.guest ("p" + String (i))) ids.push_back (g->processId()); return [ids] (int k) { if (k % 50 == 20) for (int id : ids) hold (id, true); if (k % 50 == 30) for (int id : ids) hold (id, false); }; }
    static void tell (int frames, int rate, const String& what, const Timing& t) { std::cout << "     " << frames << "; " << rate << "; " << what << "; " << t.text() << std::endl; }
    static void tellHead() { std::cout << "     frames; rate; what; p50; p95; p99; p99.9; longest; later than the block; waited, p99; waited, longest" << std::endl; }
    /** All waiting in one block ends at one moment, whatever goes wrong. */
    void deadlines()
    {
        tellHead();
        // A timer that Windows does not make, does not set, or that never rings. For the last one there is only the clock of Windows, whose ticks can be 16 ms apart.
        for (int fault : { 1, 2, 3 })
        {
            testTimerFault = fault; Card x (all, true, crowd (8), false); const auto t = drive (x, 256, 400, storms (x, 0, 4)); testTimerFault = 0; const String what = fault == 1 ? "no timer" : fault == 2 ? "a timer that cannot be set" : "a timer that never rings";
            tell (256, SR, what + ", 4 of 8 plugins hang", t); check (what + " does not hold the sound", x.guest ("p0") != nullptr && test::limit (t.keeps (fault == 3 ? t.block + 20 : t.block * 0.9)), String (Timing::at (t.waited, 1), 2) + " ms of " + String (t.block, 1));
        }
        // Many that hang at once share the time of one block.
        { Card x (all, true, crowd (24), false); const auto t = drive (x, 64, 1000, storms (x, 0, 24)); tell (64, SR, "24 of 24 plugins hang", t); check ("twenty-four that hang at once are waited for no longer than one", test::limit (t.keeps (t.block * 0.9)), t.text()); }
        // One block that is much too late already is no reason to wait for each plugin anew.
        { Card x (all, true, crowd (8), false); const auto t = drive (x, 128, 400, storms (x, 0, 8), [] (int k) { return k % 50 == 20 ? 5.0 : 0.0; }); tell (128, SR, "8 of 8 hang in a block that is five blocks late", t); std::vector<double> then; for (size_t k = 20; k < t.waited.size(); k += 50) then.push_back (t.waited[k]); check ("a block that is late already waits for nobody", test::limit (Timing::at (then, 0.8) < 0.1), String (Timing::at (then, 1), 3) + " ms at most in " + String ((int) then.size())); }
        // Others have used the time up, so the plugins never get any of it. That is not their fault.
        { Card x (all, true, crowd (4)); const auto t = drive (x, 128, 1800, {}, [] (int) { return 0.9; }); tell (128, SR, "0.9 of each block used up before", t); const auto said = x.heard(); check ("plugins that are given no time are not taken for hanging", said.isEmpty() && x.guest ("p0") && x.guest ("p0")->usable(), said); const auto after = drive (x, 128, 200); const int late = x.guest ("p0")->late(); drive (x, 128, 200); check ("and are heard as soon as there is time", test::limit (x.guest ("p0")->late() - late < 5), String (x.guest ("p0")->late() - late) + " late; " + after.text()); }
        // The sound card asks for another number of frames each time.
        {
            // What Yosegi does wrong when the size changes, it does each time. The computer itself may stand still for two milliseconds at any moment, and with blocks of 32 frames that alone makes 24 late answers of eight plugins. So all sizes are gone through three times, and the middle one of the three counts.
            // On a shared computer that can happen in two of three. Then it is measured for three times as long, and the middle one of all nine counts, with the same limit.
            // The computer stands still anywhere, and what a change does wrong is right behind it. So the first three blocks after each change are looked at by themselves, in every turn: nearly all changes have to go without a late answer there.
            Card x (all, true, crowd (8), false); std::vector<int> late; juce::StringArray said; int changes = 0, behind = 0; auto middle = [&] { auto v = late; std::sort (v.begin(), v.end()); return v[v.size() / 2]; };
            for (int turn = 0; turn < 9 && (turn != 3 || middle() >= 20); ++turn)
            {
                int had = lateOf (x, 8); const int before = had; juce::StringArray where;
                for (int frames : { 480, 64, 1024, 128, 32, 441, 256 })
                {
                    bool soon = false; auto look = [&] (int k) { const int n = lateOf (x, 8); if (n != had) { where.add (String (k - 1) + " of " + String (frames)); soon |= k <= 3; } had = n; }; // before block k, so it was the one in front of it
                    const int blocks = (int) (0.4 * SR / frames); const auto t = drive (x, frames, blocks, look); look (blocks); ++changes; behind += soon; tell (frames, SR, "8 plugins, the size of the blocks changes while it plays", t);
                }
                late.push_back (had - before); said.add (String (late.back()) + " late" + (where.isEmpty() ? String() : " in " + String (where.size()) + " blocks: number " + where.joinIntoString (", ", 0, 12) + (where.size() > 12 ? ", ..." : "")));
            }
            std::cout << "     changing sizes: " << behind << " of " << changes << " changes had a late answer right behind them; " << said.joinIntoString ("; ") << std::endl; check ("blocks whose size changes are answered in time", test::limit (middle() < 20), said.joinIntoString ("; ")); check ("and so are the first blocks after nearly every change", test::limit (behind * 10 < changes), String (behind) + " of " + String (changes) + " changes with a late one");
        }
    }
    static int lateOf (Card& c, int plugins) { int n = 0; for (int i = 0; i < plugins; ++i) if (auto* g = c.guest ("p" + String (i))) n += g->late(); return n; }
    /** Every size of block at every rate, with plugins that answer, with three of eight that hang at the same moment, and on a computer that is busy. Takes more than a minute, and needs the computer to itself. */
    void matrix()
    {
        tellHead(); int bad = 0; for (int rate : { 44100, 48000, 88200, 96000, 192000 })
        {
            Card x (all, true, crowd (8, rate), false); for (int frames : { 32, 64, 128, 256, 512, 1024 }) for (bool hang : { false, true })
            {
                const int blocks = juce::jlimit (3, 30, (int) (1.2 * rate / frames / 50)) * 50; /* whole rounds of the storm, so that nobody is left standing still */ const auto t = drive (x, frames, blocks, hang ? storms (x, 0, 3) : std::function<void (int)>()); tell (frames, rate, hang ? "3 of 8 hang" : "8 answer", t); bad += ! t.keeps (t.block * 0.9);
            }
        }
        check ("at every rate and with every size of block the waiting ends in time", bad == 0, String (bad) + " of 60 did not");
        {
            std::atomic<bool> stop { false }; std::vector<std::thread> crew; for (int i = 0; i < juce::SystemStats::getNumCpus(); ++i) crew.emplace_back ([&stop] { volatile double v = 1; while (! stop) v = v * 1.0000001; });
            Card x (all, true, crowd (8), false); for (int frames : { 64, 128, 512 }) for (bool hang : { false, true }) { const auto t = drive (x, frames, frames > 128 ? 300 : 1200, hang ? storms (x, 0, 3) : std::function<void (int)>()); tell (frames, SR, String (hang ? "3 of 8 hang" : "8 answer") + ", every core is busy", t); check ("a busy computer changes nothing about that: " + String (frames) + (hang ? ", some hang" : ""), test::limit (t.keeps (t.block * 0.9)), t.text()); }
            stop = true; for (auto& c : crew) c.join();
        }
    }
   #if JUCE_WINDOWS
    void window()
    {
        Card x (all, true, tone.p); auto* g = x.guest ("p"); const int id = g->processId(); check ("no window is open at first", windowOf (id) == nullptr && ! g->windowOpen()); bool shown = false; gui ([&] { shown = g->showWindow ("My plugin"); }); HWND w = nullptr; check ("its window opens in its own process", shown && soon ([&] { return (w = windowOf (id)) != nullptr && g->windowOpen(); })); wchar_t title[80] {}; GetWindowTextW (w, title, 80); check ("with its title", String (title) == "My plugin", title); COLORREF c = 0; const bool drawn = soon ([&] { c = colourOf (w); return c == RGB (0x22, 0x66, 0xcc); }); check ("and what the plugin draws", drawn, String::toHexString ((int) c));
        x.edited = false; const bool moved = clickUntil (w, 0.75, [&] { return std::abs (g->paramValue (0) - 0.75) < 0.02; }); check ("moving a control in it is heard of here", moved, String (g->paramValue (0), 3)); check ("and counts as a change", soon ([&] { return x.edited.load(); })); String s; gui ([&] { s = Plugins::stateOf (g); }); const auto loud = x.play (400, true); { Card y (all, true, one (plugin ("p", s), tone.p.track ("t")->clips[0].source)); const auto again = y.play (400, true); check ("a project has it in its settings", firstDifference (loud, again, 20) < 0 && firstDifference (again, tone.wet) >= 0, String (firstDifference (loud, again, 20)) + ", " + String (y.guest ("p")->paramValue (0), 3)); }
        g->automate (0, 0.25); x.play (4, true); check ("a curve moves it as well", std::abs (g->paramValue (0) - 0.25) < 1e-6); gui ([&] { g->showWindow ("My plugin"); }); juce::Thread::sleep (150); { const auto now = windowOf (id); wchar_t t[80] {}; GetWindowTextW (now, t, 80); RECT q {}; GetClientRect (now, &q); check ("asking twice opens it once", now == w, String (t) + " " + String ((int) q.right) + ", " + String ((int) IsWindow (w)) + String ((int) IsWindowVisible (w))); } PostMessageW (w, WM_CLOSE, 0, 0); check ("somebody can close it", soon ([&] { return windowOf (id) == nullptr && ! g->windowOpen(); })); gui ([&] { g->showWindow ("My plugin"); }); soon ([&] { return g->windowOpen(); }); gui ([&] { x.host->closeWindow ("p"); }); check ("and so can Yosegi", soon ([&] { return windowOf (id) == nullptr && ! g->windowOpen(); })); check ("all that while it plays", g->usable() && g->processId() == id && x.heard().isEmpty());
        // The thread with the window stands still. The sound does not depend on it.
        gui ([&] { g->showWindow ("My plugin"); }); soon ([&] { return (w = windowOf (id)) != nullptr; }); juce::Thread::sleep (200); String kept, now; gui ([&] { kept = Plugins::stateOf (g); }); setFault ("deaf"); clickUntil (w, 0.5, [w] { return ! answers (w); }); const int late = g->late(); x.play (2300, true); const auto said = x.heard(); const auto from = juce::Time::getMillisecondCounter(); gui ([&] { now = Plugins::stateOf (g); }); check ("a window that does not answer is said, and saving does not wait for it", said.contains ("The window of " + effect.name + " does not answer") && now == kept && juce::Time::getMillisecondCounter() - from < 100, said); check ("the sound goes on", g->usable() && g->late() == late, String (g->late() - late) + " late"); setFault (""); check ("and it can come back", soon ([&] { bool ok = false; gui ([&] { ok = g->showWindow ("My plugin"); }); return ok; }));
        { const Fault f ("window"); gui ([&] { g->closeWindow(); }); soon ([&] { return ! g->windowOpen(); }); gui ([&] { g->showWindow ("My plugin"); }); check ("a window that crashes takes nothing else along", soon ([&] { int is = 0; gui ([&] { is = g->processId(); }); return is != id && is > 0; }) && x.heard().contains ("is being started again")); }
    }
   #else
    /** The window itself is not looked into here, only that it opens and closes in its own process, and that the sound goes on. */
    void window()
    {
        Card x (all, true, tone.p); auto* g = x.guest ("p"); const int id = g->processId(); bool shown = false; gui ([&] { shown = g->showWindow ("My plugin"); }); check ("its window opens in its own process", shown && soon ([&] { return g->windowOpen(); })); x.play (400, true); gui ([&] { x.host->closeWindow ("p"); }); check ("and closes again", soon ([&] { return ! g->windowOpen(); })); check ("all that while it plays", g->usable() && g->processId() == id && x.heard().isEmpty());
        { const Fault f ("window"); gui ([&] { g->showWindow ("My plugin"); }); check ("a window that crashes takes nothing else along", soon ([&] { int is = 0; gui ([&] { is = g->processId(); }); return is != id && is > 0; }) && x.heard().contains ("is being started again")); }
    }
   #endif
    void leaves()
    {
        int id = 0;
       #if JUCE_WINDOWS
        HANDLE p = nullptr; { Card x (all, true, tone.p); id = x.guest ("p")->processId(); p = OpenProcess (SYNCHRONIZE | PROCESS_QUERY_INFORMATION, FALSE, (DWORD) id); x.play (20, true); } DWORD code = 99; const bool gone = WaitForSingleObject (p, 1500) == WAIT_OBJECT_0; GetExitCodeProcess (p, &code); CloseHandle (p); check ("a process that is not needed any more ends in peace", gone && code == 0, String ((int) code));
       #else
        { Card x (all, true, tone.p); id = x.guest ("p")->processId(); x.play (20, true); } check ("a process that is not needed any more ends", soon ([id] { return ! runs (id); }, 1500), String (id));
       #endif
        check ("and none is left", soon ([] { return hosts() == 0; }), String (hosts()));
    }
    /** Work that nobody listens to must not go on without the plugin. */
    /** The sound card changes to longer blocks, so what nobody waits for needs more time. */
    void longerBlocks() { deviceBlock = (double) kBlock / SR; oneBlockLater = true; Card x (all, true, tone.p, false); const int before = x.engine->latency(); auto look = [&] (double block) { deviceBlock = block; gui ([&] { if (x.engine->settle()) x.engine->setProject (x.project); }); x.play (20, false); return x.engine->latency(); }; const int a = look (480.0 / SR), b = look (512.0 / 44100), c = look (4096.0 / SR), d = look (64.0 / SR); oneBlockLater = false; const int e = look (0.01); check ("with other blocks of the sound card the delay follows", before == 228 && a == 612 && b == 740 && c == 100 && d == 228 && e == 100, String (before) + ", " + String (a) + ", " + String (b) + ", " + String (c) + ", " + String (d) + ", " + String (e)); }
    void exports()
    {
        auto stopped = [&] (const std::function<void (Render&, int)>& during) { std::unique_ptr<Plugins> host; std::unique_ptr<Render> render; gui ([&] { host = std::make_unique<Plugins>(); for (auto& d : all.getTypes()) host->known.addType (d); host->apart = true; render = std::make_unique<Render> (tone.p, "master", host.get()); }); int calls = 0; const auto e = errorOf ([&] { render->run (0, SR * 10, [] (const float*, int64) {}, { [&] (double) { during (*render, calls++); }, {}, {} }); }); juce::StringArray said; gui ([&] { said = host->look().said; render.reset(); host.reset(); }); return e + (said.isEmpty() ? "" : " and " + said.joinIntoString ("|")); };
        const auto ended = stopped ([] (Render& x, int k) { if (k == 2) if (auto* g = dynamic_cast<Guest*> (x.engine.processor ("p"))) endProcess (g->processId()); }); check ("an export stops when its process ends", ended == effect.name + " has crashed, so this was stopped", ended);
        { const auto hung = stopped ([] (Render&, int k) { if (k == 2) setFault ("hang"); }); setFault (""); check ("and when it does not answer for ten seconds", hung == effect.name + " has not answered for 10 seconds, so this was stopped", hung); }
        { const auto held = stopped ([] (Render&, int k) { if (k == 2) { setFault ("hang"); std::thread ([] { juce::Thread::sleep (700); setFault (""); }).detach(); } }); check ("but waits for one that is only slow", held.isEmpty(), held); }
        { setFault ("load"); const auto absent = stopped ([] (Render&, int) {}); setFault (""); check ("and does not begin without one that does not start", absent == effect.name + " crashed while it was starting", absent); }
        // A single track is made without starting what it does not need.
        Project p = tone.p; auto t = *p.track ("t"); t.id = "u"; t.effects = { plugin ("q"), plugin ("r") }; for (auto& c : t.clips) c.id = newId(); p.add (t); std::unique_ptr<Plugins> host; std::unique_ptr<Render> r; gui ([&] { host = std::make_unique<Plugins>(); for (auto& d : all.getTypes()) host->known.addType (d); host->apart = true; r = std::make_unique<Render> (p, "t", host.get()); }); check ("one track needs only its own plugins", hosts() == 1, String (hosts())); gui ([&] { r.reset(); host.reset(); });
    }
    /** Another program in its place, which does not keep to the rules. */
    void rogues()
    {
        for (auto [word, says] : { std::pair { "rogue size", "crashed while it was starting" }, std::pair { "rogue mark", "crashed while it was starting" }, std::pair { "rogue word", "crashed while it was starting" }, std::pair { "rogue delay", "what it says about itself cannot be" }, std::pair { "rogue count", "what it says about itself cannot be" }, std::pair { "rogue end", "crashed while it was starting" } }) { const Fault f (word); const auto from = juce::Time::getMillisecondCounter(); Card x (all, true, tone.p); check (String (word) + " is refused", x.guest ("p") == nullptr && x.host->lastError.contains (says) && juce::Time::getMillisecondCounter() - from < 5000, x.host->lastError); }
        std::unique_ptr<Card> x; { const Fault f ("rogue block"); x = std::make_unique<Card> (all, true, tone.p); } std::vector<double> ms; const auto s = x->play (1500, true, {}, &ms); check ("one that writes everywhere and signals all the time does no harm", x->guest ("p") != nullptr && std::all_of (s.begin(), s.end(), [] (float v) { return std::isfinite (v); }) && within (ms, 1.4), three (ms) + ", " + x->heard());
    }
    /** One that somebody else has made: the same sound as inside, its settings, its window, and a while of playing. Some are never twice the same, which shows in two mixes that are both made inside. Then only the level is compared. */
    void other (const juce::PluginDescription& d) const
    {
        const auto noise = recording (folder.getChildFile ("other.f32"), [] (int64 i, int c) { return 0.2f * (float) std::sin (0.031 * (double) i + c) * (i % 24000 < 9000 ? 1.f : 0.1f); }, SR * 5); Project p; auto t = makeTrack ("other", 0, d.isInstrument ? Track::Kind::instrument : Track::Kind::audio); t.id = "t"; auto e = Plugins::effectFor (d); e.id = "p"; t.effects = { e }; if (d.isInstrument) { Clip c; c.id = newId(); c.midi = true; c.length = SR * 4; for (int i = 0; i < 12; ++i) c.notes.push_back ({ i * SR / 4, SR / 5, 48 + i * 2, 100 }); t.clips = { c }; } else t.clips = { clipOf (noise, 0) }; p.add (t); auto level = [] (const Sound& s) { double q = 0; for (float v : s) q += (double) v * v; return gainToDb (std::sqrt (q / (double) std::max<size_t> (1, s.size()))); };
        const auto a = mix (p, false, nullptr, 5), b = mix (p, false, nullptr, 5), c = mix (p, true, nullptr, 5); const auto info = String (level (a), 1) + " and " + String (level (c), 1) + " dB, " + String (firstDifference (a, c)); if (a == b) check (d.name + " sounds the same to the last bit", a == c, info); else check (d.name + " is never twice the same, and as loud outside as inside", std::abs (level (a) - level (c)) < std::abs (level (a) - level (b)) + 1, info + ", twice inside " + String (level (b), 1));
        Card x (all, true, p); auto* g = x.guest ("p"); if (g == nullptr) { check (d.name + " starts", false, x.host->lastError); return; } const int id = g->processId(); String s; gui ([&] { s = Plugins::stateOf (g); g->showWindow (d.name); }); const bool open = soon ([&] { return isOpen (g, id); }, 15000); std::vector<double> ms; const auto played = x.play (1100, true, {}, &ms); const int late = g->late(); gui ([&] { g->closeWindow(); }); const bool shut = soon ([&] { return ! isOpen (g, id); }); std::sort (ms.begin(), ms.end()); const auto said = x.heard(); check (d.name + " plays, with its window open", open && shut && finite (played) && g->usable() && g->processId() == id && said.isEmpty(), String ((int) open) + String ((int) shut) + ", " + String (late) + " of 1100 late, 99 % " + String (ms[ms.size() * 99 / 100], 2) + " ms, " + String (s.length()) + " letters of settings " + said);
        Project q = p; q.edit ("t")->effects[0].state = s; const auto again = mix (q, true, nullptr, 5); check (d.name + " has its settings back", a == b ? again == c : std::abs (level (again) - level (c)) < std::abs (level (a) - level (b)) + 1, String (level (again), 1) + " dB, " + String (firstDifference (again, c)));
    }
};
}

void apart (const juce::KnownPluginList& all, const juce::PluginDescription& effect, const juce::PluginDescription& synth, const juce::File& folder, const std::function<void (const String&, bool, const String&)>& report, const String& which)
{
    Tests t { all, effect, synth, folder, report, {}, {} }; t.makeTone(); if (which == "sound") { t.sameSound(); t.rates(); t.instruments(); } if (which == "failing") { t.ends(); t.standsStill(); t.neverBack(); t.crashesAlways(); t.tooSlow(); t.nonsense(); t.many(); t.leaves(); } if (which == "window") { t.window(); t.badSettings(); } if (which == "work") { t.delays(); t.longerBlocks(); t.exports(); t.rogues(); } if (which == "song") t.song(); if (which == "deadlines") t.deadlines(); if (which == "matrix") t.matrix(); if (which == "others") for (auto& d : all.getTypes()) if (! d.isDuplicateOf (effect) && ! d.isDuplicateOf (synth)) t.other (d);
}

#if ! JUCE_WINDOWS
void apartSpeed (const juce::KnownPluginList&, const juce::PluginDescription&, const juce::File&, const std::function<void (const String&, bool, const String&)>&, int) {} // measured on Windows only
#else
/** Inside, outside, and outside one block later, in turns of 25 blocks, so that whatever else the computer does meets all three alike. Prints milliseconds for one block of the sound card. */
void apartSpeed (const juce::KnownPluginList& all, const juce::PluginDescription& effect, const juce::File& folder, const std::function<void (const String&, bool, const String&)>& report, int turns)
{
    juce::Random r (3); const auto noise = recording (folder.getChildFile ("speed.f32"), [&] (int64, int) { return r.nextFloat() * 0.2f - 0.1f; }, SR * 60); struct Layout { const char* name; int tracks, each; }; const char* const names[] { "inside", "outside", "outside, later" }; std::cout << "     plugins; frames; way; p50; p95; p99; p99.9; longest; late; processor, % of one" << std::endl;
    for (const auto& l : { Layout { "1", 1, 1 }, Layout { "4 in a row", 1, 4 }, Layout { "10 in a row", 1, 10 }, Layout { "16 tracks with 1", 16, 1 }, Layout { "8 tracks with 3", 8, 3 } }) for (const int frames : { 64, 128, 256, 512 })
    {
        if (frames == 512 && l.each != 10) continue; Project p; for (int i = 0; i < l.tracks; ++i) { auto t = makeTrack ("t", i); t.id = "t" + String (i); t.clips = { clipOf (noise, 0) }; for (int k = 0; k < l.each; ++k) { auto e = Plugins::effectFor (effect); e.id = t.id + "p" + String (k); t.effects.push_back (e); } p.add (t); }
        deviceBlock = (double) frames / SR; std::array<std::unique_ptr<Card>, 3> cards; for (size_t w = 0; w < 3; ++w) { oneBlockLater = w == 2; cards[w] = std::make_unique<Card> (all, w > 0, p, false); deviceBlock = (double) frames / SR; } std::array<std::vector<double>, 3> ms; std::array<double, 3> busy {}; std::array<int, 3> late {};
        auto work = [] (Card& c) { double s = 0; const juce::ScopedLock sl (Running::get().lock); for (auto* g : Running::get().all) if (g->owner == c.host.get()) if (const Other o (g->processId()); o.h) { ULONG64 n = 0; QueryProcessCycleTime (o.h, &n); s += (double) n; } return s; }; /* cycles, because the times of a process are only sampled */ static const double cycles = [] { ULONG64 a = __rdtsc(); const double t = Patience::now(); juce::Thread::sleep (100); return (double) (__rdtsc() - a) / (Patience::now() - t); }(); std::array<double, 3> idle {}; for (size_t w = 1; w < 3; ++w) { const double a = work (*cards[w]), t = Patience::now(); juce::Thread::sleep (1000); const double b = work (*cards[w]); idle[w] = (b - a) / (Patience::now() - t); busy[w] = -b; } const double began = Patience::now();
        std::thread sound ([&]
        {
            os::thisThreadPlays(); const auto timer = os::clock(); double next = Patience::now(); int64 at = 0; float L[kBlock], R[kBlock];
            for (int k = 0; k < turns * 75; ++k)
            {
                const auto w = (size_t) (k / 25) % 3; next += (double) frames / SR; const double t = Patience::now(); if (t < next) { if (os::ring (timer, next - t)) os::wait (timer, 100); } else next = t;
                const double from = Patience::now(); const PatienceBlock time ((double) frames / SR); for (int done = 0; done < frames; done += kBlock) { const int n = std::min (kBlock, frames - done); cards[w]->engine->process (at, n, L, R); at += n; } const double took = (Patience::now() - from) * 1000; if (k % 25 >= 2) ms[w].push_back (took); if (at > SR * 55) at = 0;
            } os::close (timer);
        }); sound.join(); oneBlockLater = false; const double wall = Patience::now() - began; for (size_t w = 1; w < 3; ++w) { busy[w] += work (*cards[w]) - idle[w] * std::max (0.0, wall - turns * 25.0 * frames / SR); /* while the others play it only waits */ const juce::ScopedLock sl (Running::get().lock); for (auto* g : Running::get().all) if (g->owner == cards[w]->host.get()) late[w] += g->late(); }
        const double block = 1000.0 * frames / SR, played = turns * 25 * block / 1000; for (size_t w = 0; w < 3; ++w) { auto& v = ms[w]; double own = 0; for (double x : v) own += x; std::sort (v.begin(), v.end()); auto q = [&] (double f) { return String (v[(size_t) (f * (double) (v.size() - 1))], 3); }; std::cout << "     " << l.name << "; " << frames << "; " << names[w] << "; " << q (0.5) << "; " << q (0.95) << "; " << q (0.99) << "; " << q (0.999) << "; " << String (v.back(), 3) << "; " << late[w] << "; " << String ((own / 1000 + busy[w] / cycles) / played * 100, 1) << std::endl; if (w == 2 && l.each == 10) report ("ten in a row, one block later, take less than a quarter of " + String (block, 2) + " ms", v[(size_t) (0.999 * (double) (v.size() - 1))] < block / 4, q (0.999)); }
        if (l.each == 10 && frames == 128) { double mb = 0; int n = 0; const juce::ScopedLock sl (Running::get().lock); for (auto* g : Running::get().all) if (g->owner == cards[1]->host.get()) if (const Other o (g->processId()); o.h) { PROCESS_MEMORY_COUNTERS_EX m {}; m.cb = sizeof (m); GetProcessMemoryInfo (o.h, reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&m), sizeof (m)); mb += (double) m.PrivateUsage / 1048576; ++n; } std::cout << "     each process takes " << String (mb / std::max (1, n), 1) << " MB of its own, and ten start in " << String (cards[1]->started, 0) << " ms, against " << String (cards[0]->started, 0) << " inside. One that only waits takes " << String (idle[1] / cycles / std::max (1, n) * 100, 2) << " % of a core" << std::endl; }
    }
}
#endif
