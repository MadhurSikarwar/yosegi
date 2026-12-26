#include "Remote.h"
#include "core/Crossing.h"
#include "core/System.h"
#include <thread>
#include <windows.h>
#include <avrt.h>
#pragma comment (lib, "avrt.lib")

namespace yosegi
{
namespace
{
struct Handle { HANDLE h = nullptr; Handle() = default; ~Handle() { close(); } void close() { if (auto* x = std::exchange (h, nullptr)) CloseHandle (x); } JUCE_DECLARE_NON_COPYABLE (Handle) };

/* ---------- messages: what it is, how long it is, and what it says ---------- */
enum class Word : juce::uint32 { start = 1, started, problem, settings, end }; struct Head { Word word; juce::uint32 size; }; constexpr juce::uint32 longest = (64 << 20) + (1 << 20); /* the settings of a plugin, and some room */ constexpr int maxParams = 1 << 16;
bool put (HANDLE to, const void* data, size_t size) { auto* p = static_cast<const char*> (data); while (size > 0) { DWORD n = 0; if (! WriteFile (to, p, (DWORD) std::min<size_t> (size, 1 << 20), &n, nullptr) || n == 0) return false; p += n; size -= n; } return true; }
bool put (HANDLE to, Word w, const juce::MemoryBlock& m = {}) { const Head h { w, (juce::uint32) m.getSize() }; return put (to, &h, sizeof (h)) && put (to, m.getData(), m.getSize()); }
bool take (HANDLE from, void* data, size_t size) { auto* p = static_cast<char*> (data); while (size > 0) { DWORD n = 0; if (! ReadFile (from, p, (DWORD) std::min<size_t> (size, 1 << 20), &n, nullptr) || n == 0) return false; p += n; size -= n; } return true; }

/** Going to sleep and being woken takes longer than most plugins need for a block, and how much longer varies. So the thread that plays watches for the answer for a tenth of a millisecond before it sleeps. docs/PLUGINS.md says what else was tried. */
template <typename F> bool comesSoon (F&& there) { static const LONGLONG moment = [] { LARGE_INTEGER f; QueryPerformanceFrequency (&f); return f.QuadPart / 10000; }(); LARGE_INTEGER now, first; QueryPerformanceCounter (&first); do { for (int i = 0; i < 20; ++i) { if (there()) return true; YieldProcessor(); } QueryPerformanceCounter (&now); } while (now.QuadPart - first.QuadPart < moment); return false; }

/** A plugin in a process of its own, seen from Yosegi. While it answers in time, its sound is the same as if it ran in here. When it does not, the dry sound is heard with the same delay, as for an effect that is switched off. */
class Remote final : public Guest
{
public:
    Remote (double rate, bool waits) : sr (rate), patient (waits) {}
    ~Remote() override
    {
        if (listed) Running::get().remove (this); const struct Last { Remote& r; ~Last() { r.other.reset(); if (r.shared) UnmapViewOfFile (r.shared); } } last { *this }; if (! other || ! other->started()) return;
        // One that is well may put its things away. Whatever is left then ends with the process object.
        if (! failed && ! over() && put (to.h, Word::end)) WaitForSingleObject (other->handle(), 1000);
    }
    bool start (const juce::PluginDescription& d, const juce::MemoryBlock& state, String& problem)
    {
        name = d.name; auto* me = GetCurrentProcess(); Handle map, theirIn, theirOut, given[5]; problem = "could not be started (Windows has no room for its process)";
        map.h = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof (Crossing), nullptr); if (! map.h) return false; auto* view = MapViewOfFile (map.h, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof (Crossing)); if (! view) return false; shared = new (view) Crossing;
        asked.h = CreateEventW (nullptr, FALSE, FALSE, nullptr); done.h = CreateEventW (nullptr, FALSE, FALSE, nullptr); clock.h = CreateWaitableTimerExW (nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); if (! clock.h) clock.h = CreateWaitableTimerExW (nullptr, nullptr, 0, TIMER_ALL_ACCESS);
        if (! asked.h || ! done.h || ! clock.h || ! CreatePipe (&theirIn.h, &to.h, nullptr, 1 << 16) || ! CreatePipe (&from.h, &theirOut.h, nullptr, 1 << 20)) return false;
        // It gets copies of these five, with no more rights than it needs. They are closed here as soon as it has them, so that a pipe ends when the other side does.
        const std::pair<HANDLE, DWORD> what[] { { map.h, FILE_MAP_READ | FILE_MAP_WRITE }, { asked.h, SYNCHRONIZE }, { done.h, EVENT_MODIFY_STATE }, { theirIn.h, GENERIC_READ }, { theirOut.h, GENERIC_WRITE } }; ProcessNeeds needs; juce::StringArray numbers; for (size_t i = 0; i < 5; ++i) { if (! DuplicateHandle (me, what[i].first, me, &given[i].h, what[i].second, TRUE, 0)) return false; needs.handles.push_back (given[i].h); numbers.add (String ((juce::int64) reinterpret_cast<uintptr_t> (given[i].h))); }
        needs.memory = (int64) juce::SystemStats::getMemorySizeInMegabytes() << 19; /* half of what the computer has */ needs.programs = 1; other = std::make_unique<Process> (juce::StringArray { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(), pluginHostSwitch, numbers.joinIntoString (",") }, needs); for (auto& g : given) g.close(); theirIn.close(); theirOut.close(); if (! other->started()) return false;
        // The settings can be larger than the pipe, so they are written beside the waiting. Should it never read them, ending it ends the writing.
        juce::MemoryOutputStream o; o.writeDouble (sr); o.writeBool (patient); { const auto x = d.createXml(); o.writeString (x ? x->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()) : String()); } o.write (state.getData(), state.getSize()); juce::MemoryBlock m, said; o.flush(); m = o.getMemoryBlock(); std::thread writer ([&] { put (to.h, Word::start, m); });
        const bool here = hear (Word::started, said, 60000); const bool ended = over(); if (! here) other->kill(); writer.join(); if (! here) { problem = said.getSize() > 0 ? "could not be started (" + said.toString().substring (0, 300) + ")" : ended ? String ("crashed while it was starting") : String ("did not start within 60 seconds"); return false; }
        // Nothing that it says about itself is taken for granted.
        juce::MemoryInputStream s (said, false); const int delay = s.readInt(), count = s.readInt(); if (delay < 0 || delay > (int) (sr * 20) || count < 0 || count > maxParams) { other->kill(); problem = "could not be started (what it says about itself cannot be)"; return false; }
        values = std::vector<std::atomic<float>> ((size_t) count); for (auto& v : values) { const float x = s.readFloat(); v = std::isfinite (x) ? juce::jlimit (0.f, 1.f, x) : 0.f; names.add (s.readString().substring (0, 60)); } dry.emplace (delay); line.emplace (*shared, count); seam.emplace (sr, delay); if (! patient) { Running::get().add (this); listed = true; } problem.clear(); return true;
    }

    bool usable() const override { return ! failed && ! over(); }
    String trouble() const override { return slow ? " does not answer and is switched off" : " has crashed and is switched off"; }
    bool settings (juce::MemoryBlock& m) override
    {
        if (owes) { if (! hear (Word::settings, m, 0)) return false; owes = false; } // that was the answer to an earlier question, and is old by now
        if (over() || ! put (to.h, Word::settings)) return false; owes = true; if (! hear (Word::settings, m, 1000)) return false; owes = false; return true;
    }
    void letGo() override { if (over()) return; if (juce::MemoryBlock m; settings (m)) lastState = m.toBase64Encoding(); other->kill(); }
    int processId() const override { return (int) GetProcessId (other->handle()); } int late() const override { return missed; }

    int latency() const override { return dry->len; }
    void update (const FxParams&) override {}
    void reset() override { line->reset(); dry->reset(); seam->reset(); }
    void midi (const MidiBlock& b) override { line->midi (b); }
    void automate (int i, double v) override { if (! juce::isPositiveAndBelow (i, (int) values.size())) return; values[(size_t) i] = (float) v; line->automate (i, (float) v); }
    int paramCount() const override { return (int) values.size(); } String paramName (int i) const override { return names[i]; } double paramValue (int i) const override { return juce::isPositiveAndBelow (i, (int) values.size()) ? values[(size_t) i].load() : 0.f; }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        if (n < 1) return; float a[kBlock], b[kBlock], x[kBlock], y[kBlock]; dry->process (L, R, a, b, n); bool here = false;
        // One that is still busy with an earlier block is not waited for again. That block is dropped when it comes.
        if (! failed) { if (line->answered()) { line->ask (L, R, n); SetEvent (asked.h); here = wait (patient ? 10 : deviceBlock * 0.5); } else line->skip(); }
        if (here) { line->take (x, y, n); inARow = 0; }
        else if (patient) { failed = true; throw std::runtime_error ((name + (over() ? " has crashed" : " has not answered for 10 seconds") + ", so this was stopped").toStdString()); }
        else if (! failed) { ++missed; const auto now = juce::Time::getMillisecondCounter(); if (inARow++ == 0) since = now; if (inARow >= 50 && now - since > 2000) slow = failed = true; /* a computer that is busy for a moment is no reason */ }
        const float *d[] { a, b }, *w[] { x, y }; float* o[] { L, R }; seam->join (d, here ? w : nullptr, o, n);
    }

private:
    bool over() const { return WaitForSingleObject (other->handle(), 0) == WAIT_OBJECT_0; }
    /** Waits for the answer to what has just been asked, but never longer than this. */
    bool wait (double seconds)
    {
        if (comesSoon ([&] { return line->answered(); })) return true; LARGE_INTEGER due; due.QuadPart = -(LONGLONG) (seconds * 1e7); const bool timed = SetWaitableTimer (clock.h, &due, 0, nullptr, nullptr, FALSE) != FALSE; const HANDLE all[] { other->handle(), clock.h, done.h };
        for (;;) { const auto r = WaitForMultipleObjects (3, all, FALSE, timed ? 60000 : (DWORD) std::ceil (seconds * 1000)); if (line->answered()) return true; if (r == WAIT_OBJECT_0 + 2) continue; /* a sign for an earlier block */ if (r == WAIT_OBJECT_0) failed = true; return false; }
    }
    /** Waits for a message of this kind, or for one about a problem. False when none came in time, when the process has ended, or when it does not keep to the rules, which ends it. */
    bool hear (Word wanted, juce::MemoryBlock& said, int ms)
    {
        for (const auto start = juce::Time::getMillisecondCounter();;)
        {
            if (inbox.size() >= sizeof (Head))
            {
                Head h; std::memcpy (&h, inbox.data(), sizeof (h)); if (h.size > longest) { failed = true; other->kill(); return false; }
                if (const size_t all = sizeof (h) + h.size; inbox.size() >= all) { said.replaceAll (inbox.data() + sizeof (h), h.size); inbox.erase (inbox.begin(), inbox.begin() + (std::ptrdiff_t) all); if (h.word == wanted) return true; if (h.word == Word::problem) return false; said.reset(); continue; }
            }
            // Asking first whether it has ended means that what it said last is still heard.
            const bool ended = over(); DWORD there = 0; if (! PeekNamedPipe (from.h, nullptr, 0, nullptr, &there, nullptr)) { WaitForSingleObject (other->handle(), 1000); return false; } if (there > 0) { const auto at = inbox.size(); inbox.resize (at + there); if (! take (from.h, inbox.data() + at, there)) return false; continue; }
            if (ended || juce::Time::getMillisecondCounter() - start >= (juce::uint32) ms) return false; WaitForSingleObject (other->handle(), 1);
        }
    }

    const double sr; const bool patient; bool listed = false, owes = false; std::unique_ptr<Process> other; Crossing* shared = nullptr; Handle asked, done, clock, to, from; std::vector<char> inbox;
    juce::StringArray names; std::vector<std::atomic<float>> values; std::atomic<bool> failed { false }, slow { false }; std::atomic<int> missed { 0 }; int inARow = 0; juce::uint32 since = 0; std::optional<DelayLine> dry; std::optional<Asking> line; std::optional<Seam> seam;
};

/* ---------- the other process ---------- */
/** Has one plugin. Its messages are read on a thread of their own and answered on the message thread, and blocks are answered on a third. It ends when Yosegi says so, when Yosegi ends, and when anything is wrong. */
struct Host
{
    explicit Host (const juce::StringArray& numbers)
    {
        auto h = [&] (int i) { return reinterpret_cast<HANDLE> ((uintptr_t) numbers[i].getLargeIntValue()); }; asked = h (1); done = h (2); in = h (3); out = h (4);
        shared = static_cast<Crossing*> (MapViewOfFile (h (0), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof (Crossing))); if (numbers.size() != 5 || shared == nullptr || shared->madeBy != Crossing::version || shared->size != sizeof (Crossing)) leave (2); /* Yosegi may have been replaced by a newer one while it runs */ formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
        std::thread ([this] { for (;;) { Head q; if (! take (in, &q, sizeof (q)) || q.size > longest) leave (0); auto m = std::make_shared<juce::MemoryBlock> (q.size); if (! take (in, m->getData(), q.size)) leave (0); juce::MessageManager::callAsync ([this, w = q.word, m] { hear (w, *m); }); } }).detach();
    }
    [[noreturn]] static void leave (UINT code) { TerminateProcess (GetCurrentProcess(), code); std::abort(); }
    void hear (Word w, const juce::MemoryBlock& m)
    {
        if (w == Word::start && ! plugin)
        {
            juce::MemoryInputStream s (m, false); const double sr = s.readDouble(); const bool patient = s.readBool(); const auto x = juce::parseXML (s.readString()); juce::MemoryBlock state; s.readIntoMemoryBlock (state); juce::PluginDescription d; if (! x || ! d.loadFromXml (*x) || ! (sr >= 1000 && sr <= 1e6)) leave (2);
            String problem; plugin = startHere (formats, d, state, sr, problem); juce::MemoryOutputStream o; if (! plugin) { o << problem.fromFirstOccurrenceOf ("(", false, false).upToLastOccurrenceOf (")", false, false); if (o.getDataSize() == 0) leave (3); put (out, Word::problem, o.getMemoryBlock()); return; }
            const int count = std::min (plugin->paramCount(), maxParams); o.writeInt (plugin->latency()); o.writeInt (count); for (int i = 0; i < count; ++i) { o.writeFloat ((float) plugin->paramValue (i)); o.writeString (plugin->paramName (i)); }
            quit = CreateEventW (nullptr, TRUE, FALSE, nullptr); sound = std::thread ([this, patient] { play (patient); }); put (out, Word::started, o.getMemoryBlock());
        }
        else if (w == Word::settings) { juce::MemoryBlock now; if (plugin && ! plugin->settings (now)) leave (3); if (now.getSize() < longest) put (out, Word::settings, now); }
        else if (w == Word::end) { if (plugin) { SetEvent (quit); sound.join(); plugin.reset(); } leave (0); }
    }
    void play (bool patient)
    {
        // As in Yosegi: sound that somebody listens to goes before everything else, and what is too quiet to hear counts as silence.
        if (! patient) { DWORD i = 0; if (auto* h = AvSetMmThreadCharacteristicsW (L"Pro Audio", &i)) AvSetMmThreadPriority (h, AVRT_PRIORITY_CRITICAL); } const juce::ScopedNoDenormals fast; juce::uint32 last = 0; const HANDLE all[] { quit, asked };
        while (WaitForMultipleObjects (2, all, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) if (const auto a = answer (*shared, last, *plugin); a == Answer::given) SetEvent (done); else if (a == Answer::impossible) leave (3);
    }
    HANDLE asked, done, in, out, quit = nullptr; Crossing* shared; juce::AudioPluginFormatManager formats; std::unique_ptr<Guest> plugin; std::thread sound;
};
} // namespace

std::unique_ptr<Guest> startApart (const juce::PluginDescription& d, const juce::MemoryBlock& state, double sr, bool patient, String& problem) { auto r = std::make_unique<Remote> (sr, patient); if (! r->start (d, state, problem)) return nullptr; return r; }
void hostPlugin (const String& handles)
{
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX); static Host* host; host = new Host (juce::StringArray::fromTokens (handles, ",", {})); // it is there until the process ends
}
} // namespace yosegi
