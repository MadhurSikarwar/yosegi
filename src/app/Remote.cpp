#include "Remote.h"
#include "core/Crossing.h"
#include "core/Patience.h"
#include "core/System.h"
#include "core/Wire.h"
#include <condition_variable>
#include <thread>
#include <windows.h>

namespace yosegi
{
namespace
{
juce::uint32 now() { return juce::Time::getMillisecondCounter(); }
struct Handle { HANDLE h = nullptr; Handle() = default; ~Handle() { close(); } void close() { if (auto* x = std::exchange (h, nullptr)) CloseHandle (x); } JUCE_DECLARE_NON_COPYABLE (Handle) };
bool put (HANDLE to, const void* data, size_t size) { auto* p = static_cast<const char*> (data); while (size > 0) { DWORD n = 0; if (! WriteFile (to, p, (DWORD) std::min<size_t> (size, 1 << 20), &n, nullptr) || n == 0) return false; p += n; size -= n; } return true; }
bool put (HANDLE to, Word w, juce::uint32 number, const juce::MemoryBlock& m = {}) { Head h; h.word = (juce::uint32) w; h.number = number; h.size = (juce::uint32) m.getSize(); return h.fits() && put (to, &h, sizeof (h)) && put (to, m.getData(), m.getSize()); }
double seconds() { return Patience::now(); }

/** Watches for something until a moment, without going to sleep. Looks at least once. */
template <typename F> bool comesBefore (F&& there, double until)
{
    do { for (int i = 0; i < 20; ++i) { if (there()) return true; YieldProcessor(); } } while (seconds() < until);
    return false;
}

/** One process with one plugin, and everything that leads to it. It is made, asked and ended on one thread, which never has to wait. Only `asking`, the two events and what follows them are for the thread that plays. */
class Link
{
public:
    enum class State { starting, ready, failed };
    explicit Link (const StartOrder& order) : rate (order.rate)
    {
        auto* me = GetCurrentProcess(); Handle map, theirIn, theirOut, given[5]; map.h = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof (Crossing), nullptr); auto* view = map.h ? MapViewOfFile (map.h, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof (Crossing)) : nullptr; if (view == nullptr) return; shared = new (view) Crossing; shared->rate = order.rate;
        asked.h = CreateEventW (nullptr, FALSE, FALSE, nullptr); done.h = CreateEventW (nullptr, FALSE, FALSE, nullptr); if (testTimerFault != 1) clock.h = CreateWaitableTimerExW (nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); // it works without one as well, see ring
        if (! asked.h || ! done.h || ! CreatePipe (&theirIn.h, &to.h, nullptr, 1 << 16) || ! CreatePipe (&from.h, &theirOut.h, nullptr, 1 << 20)) return;
        // It gets copies of these five, with no more rights than it needs. They are closed here as soon as it has them, so that a pipe ends when the other side does.
        const std::pair<HANDLE, DWORD> what[] { { map.h, FILE_MAP_READ | FILE_MAP_WRITE }, { asked.h, SYNCHRONIZE }, { done.h, EVENT_MODIFY_STATE }, { theirIn.h, GENERIC_READ }, { theirOut.h, GENERIC_WRITE } }; ProcessNeeds needs; juce::StringArray numbers; for (size_t i = 0; i < 5; ++i) { if (! DuplicateHandle (me, what[i].first, me, &given[i].h, what[i].second, TRUE, 0)) return; needs.handles.push_back (given[i].h); numbers.add (String ((juce::int64) reinterpret_cast<uintptr_t> (given[i].h))); }
        needs.memory = (int64) juce::SystemStats::getMemorySizeInMegabytes() << 19; /* half of what the computer has */ needs.programs = 64; /* some draw their window with a browser of several */ other = std::make_unique<Process> (juce::StringArray { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(), pluginHostSwitch, numbers.joinIntoString (",") }, needs); if (! other->started()) { other.reset(); return; }
        // The settings can be larger than the pipe, so they are written beside everything else. Should they never be read, ending the process ends the writing.
        try { writer = std::thread ([h = to.h, m = order.text()] { put (h, Word::start, 1, m); }); } catch (const std::exception&) { return; } state = State::starting; problem.clear(); begun = now();
    }
    ~Link() { kill(); if (shared) UnmapViewOfFile (shared); }
    /** Reads what has arrived. With `ms` it waits that long for the start to succeed or fail. */
    State look (int ms = 0)
    {
        for (const auto from_ = now(); state == State::starting;)
        {
            const bool ended = over(); while (const auto m = next()) { if (m->word == Word::problem) problem = "could not be started (" + m->text.toString().substring (0, 300) + ")"; else if (m->word == Word::started) { if (auto a = About::from (m->text, longestDelay (rate))) { about = std::move (*a); asking.emplace (*shared, (int) about.values.size()); state = State::ready; } else problem = "could not be started (what it says about itself cannot be)"; } if (state == State::ready || problem.isNotEmpty()) break; }
            if (state == State::ready) break; if (problem.isEmpty() && (ended || inbox.broken())) problem = "crashed while it was starting"; else if (problem.isEmpty() && now() - begun > 60000) problem = "did not start within 60 seconds"; if (problem.isNotEmpty()) { state = State::failed; kill(); break; }
            if (now() - from_ >= (juce::uint32) ms) return state; WaitForSingleObject (other->handle(), 1);
        }
        if (state == State::ready && writer.joinable()) writer.join(); return state;
    }
    /** The next message that has arrived, if any. */
    std::optional<Message> next()
    {
        for (;;)
        {
            if (auto m = inbox.next()) return m; DWORD there = 0, got = 0; if (! other || inbox.broken() || ! PeekNamedPipe (from.h, nullptr, 0, nullptr, &there, nullptr) || there == 0) return {};
            piece.resize (std::min<size_t> (there, 1 << 20)); if (! ReadFile (from.h, piece.data(), (DWORD) piece.size(), &got, nullptr)) return {}; inbox.add (piece.data(), got);
        }
    }
    /** Says something, unless it does not listen any more: then the pipe could be full. */
    bool say (Word w, juce::uint32 number = 0, const juce::MemoryBlock& m = {}) { return state == State::ready && ! over() && listens() && put (to.h, w, number, m); }
    /** False while the thread that has its window has not moved for five seconds. */
    bool listens() { const auto b = shared->beat.load (std::memory_order_relaxed); if (b != beat || beatAt == 0) { beat = b; beatAt = std::max (1u, now()); } return now() - beatAt < 5000; }
    bool over() const { return ! other || WaitForSingleObject (other->handle(), 0) == WAIT_OBJECT_0; }
    void kill() { if (other) other->kill(); if (writer.joinable()) writer.join(); }
    bool broken() const { return inbox.broken(); }

    About about; String problem { "could not be started (Windows has no room for its process)" }; std::unique_ptr<Process> other; Crossing* shared = nullptr;
    // For the thread that plays.
    /** Has the clock ring when so many seconds are over. It rings up to half a millisecond too late, so it is set earlier. False when Windows has none that is exact, or does not set it. */
    bool ring (double after)
    {
        if (! clock.h || testTimerFault == 2) return false;
        LARGE_INTEGER due; due.QuadPart = testTimerFault == 3 ? -100000000LL : -std::max (1LL, (LONGLONG) (std::max (after * 0.5, after - 0.0005) * 1e7));
        return SetWaitableTimer (clock.h, &due, 0, nullptr, nullptr, FALSE) != FALSE;
    }
    std::optional<Asking> asking; Handle asked, done, clock; std::atomic<bool> failed { false }, slow { false };

private:
    const double rate; State state = State::failed; Handle to, from; Inbox inbox; std::vector<char> piece; std::thread writer; juce::uint32 begun = 0, beat = 0, beatAt = 0; JUCE_DECLARE_NON_COPYABLE (Link)
};

/** Processes that have been told to end. They may put their things away, but nobody has to wait for it. */
struct Leaving { std::mutex lock; std::condition_variable less; int count = 0; static Leaving& get() { static auto* l = new Leaving; return *l; } };
void leave (std::unique_ptr<Link> l)
{
    if (! l || l->failed || ! l->say (Word::end)) return; auto& all = Leaving::get(); auto done = [&all] (int by) { const std::lock_guard g (all.lock); all.count += by; all.less.notify_all(); }; done (1); auto* p = l.release();
    try { std::thread ([p, done] { WaitForSingleObject (p->other->handle(), 2000); delete p; done (-1); }).detach(); } catch (const std::exception&) { delete p; done (-1); }
}

/** A plugin in a process of its own, seen from Yosegi. While it answers in time, its sound is the same as if it ran in here. When it does not, the dry sound is heard with the same delay, as for an effect that is switched off. When the process ends, another one takes its place. */
class Remote final : public Guest
{
public:
    Remote (const juce::PluginDescription& d, const String& state, double rate, bool waits) : sr (rate), patient (waits), instrument (d.isInstrument), ferry (rate, longestDelay (rate), waits) { name = d.name; who = d.name.toStdString(); if (const auto x = d.createXml()) xml = x->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()); latest.text = good.text = state; link = make (state); }
    ~Remote() override { if (listed) Running::get().remove (this); leave (std::move (link)); leave (std::move (coming)); }
    bool await (String& problem)
    {
        if (link->look (60000) != Link::State::ready) { problem = link->problem; return false; } const auto n = link->about.values.size(); values = std::vector<std::atomic<float>> (n); for (size_t i = 0; i < n; ++i) values[i] = link->about.values[i]; names = link->about.names; driven = std::vector<std::atomic<char>> (n); drivenTo = std::vector<std::atomic<float>> (n);
        told = delayNow() + ahead(); lines.push_back (std::make_unique<Ferry::Lines> (told)); ferry.use (lines.back().get()); nextLines = usingLines = lines.back().get(); ferry.begin (link->about.delay); current = link.get(); next = using_ = current; started = now(); touched = link->shared->touched; if (! patient) { wanted = unchanged = true; Running::get().add (this); listed = true; } return true;
    }

    /* ---------- message thread ---------- */
    bool usable() const override { return link && ! link->failed && ! link->over(); }
    String settings() override
    {
        // The answer to an earlier question is old by now, so it is known by its number.
        if (link && link->say (Word::settings, ++question)) for (const auto start = now(); now() - start < 1000 && ! link->over() && ! link->broken();) { bool here = false; while (const auto m = link->next()) here |= hear (*m); if (here) break; WaitForSingleObject (link->other->handle(), 1); } return latest.text;
    }
    void look (PluginNews& news) override
    {
        tidy(); const auto t = now(); if (coming) { const auto s = coming->look(); if (s == Link::State::starting) return; auto fresh = std::move (coming); if (s == Link::State::ready && fresh->about.values.size() == values.size()) takeOver (std::move (fresh)); else if (s == Link::State::ready) stayOff (name + " is another version now, so it stays off", news); else if (! again()) stayOff (name + " " + fresh->problem + ", so it stays off", news); return; }
        if (off || ! link) return; if (link->failed || link->over() || link->broken()) { fell (news); return; }
        if (const auto n = link->shared->touched.load (std::memory_order_acquire); n != touched) { touched = n; wanted = true; if (windowOpen()) news.edited = true; for (size_t i = 0; i < std::min<size_t> (values.size(), Crossing::maxValues); ++i) if (const float v = link->shared->value[i].load (std::memory_order_relaxed); v >= 0 && v <= 1) values[i] = v; }
        // Its settings are fetched whenever they may have changed, so that they are there when it has gone. What it has worked with for a while is known to be good.
        while (const auto m = link->next()) hear (*m); if (wanted && t - fetched > 1000) { fetched = t; wanted = false; link->say (Word::settings, ++question); } if (latest.text != good.text && t - latest.at > 5000 && t - started > 5000) good = latest;
        if (const bool deaf = ! link->listens(); deaf != std::exchange (wasDeaf, deaf) && deaf) news.said.add ("The window of " + name + " does not answer. It goes on playing, and Yosegi keeps the settings that it had last."); if (! toldOdd && link->shared->odd.load (std::memory_order_relaxed) > 50) { toldOdd = true; news.said.add (name + " gives out values that are no sound. They are silenced."); }
    }
    bool showWindow (const String& title) override { if (! usable() || ! link->listens()) return false; AllowSetForegroundWindow (GetProcessId (link->other->handle())); juce::MemoryOutputStream o; o << title.substring (0, 200); o.flush(); return link->say (Word::open, 0, o.getMemoryBlock()); }
    void closeWindow() override { if (windowOpen()) link->say (Word::close); }
    bool windowOpen() const override { return usable() && link->shared->window.load (std::memory_order_relaxed) == 1; }
    bool stopped() const override { return off; } bool comesBack() const override { return ! off; }
    void startAgain() override { if (! off) return; off = false; falls.clear(); coming = make (latest.text); }
    int processId() const override { return usable() ? (int) GetProcessId (link->other->handle()) : 0; } int late() const override { return missed; }
    bool settle (bool onlyLonger) override { const int want = delayNow() + ahead(); if (! link || want == told || (onlyLonger && want < told)) return false; told = want; lines.push_back (std::make_unique<Ferry::Lines> (want)); nextLines.store (lines.back().get(), std::memory_order_release); tidy(); return true; }
    int latency() const override { return told; }
    int paramCount() const override { return (int) values.size(); } String paramName (int i) const override { return names[i]; } double paramValue (int i) const override { return juce::isPositiveAndBelow (i, (int) values.size()) ? values[(size_t) i].load() : 0.f; }

    /* ---------- the thread that plays ---------- */
    bool generates() const override { return instrument; }
    void update (const FxParams&) override {}
    void planned (int total) override { if (auto* l = nextLines.load (std::memory_order_acquire); l != usingLines.load (std::memory_order_relaxed) && l->total == total) { ferry.use (l); usingLines.store (l, std::memory_order_release); } }
    void reset() override { ferry.reset (current ? &*current->asking : nullptr); }
    void midi (const MidiBlock& b) override { current->asking->midi (b); }
    void song (const SongTime& t) override { moment = t; }
    void automate (int i, double v) override { if (! juce::isPositiveAndBelow (i, (int) values.size())) return; values[(size_t) i] = (float) v; drivenTo[(size_t) i] = (float) v; driven[(size_t) i] = 1; current->asking->automate (i, (float) v); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        if (n < 1) return;
        if (auto* l = next.load (std::memory_order_acquire); l != current) goOnWith (*l);
        auto& c = *current; c.asking->song (moment); const int ahead = ferry.lead() > 0 ? (int) Crossing::places - 1 : 1;
        // One that still owes an answer from before has had all the time since then.
        const bool owes = ! c.failed && c.asking->out() - c.asking->ready() >= ahead;
        Waiting w; const bool here = ferry.process (L, R, n, c.failed ? nullptr : &*c.asking, ahead, [&] { SetEvent (c.asked.h); }, [&] { return wait (c, w); });
        if (w.begun && ! patient) Patience::mine().waited (seconds() - w.from, here);
        if (here) { inARow = 0; return; }
        if (patient) { const bool ended = c.over(); c.failed = true; throw std::runtime_error (who + (ended ? " has crashed" : " has not answered for 10 seconds") + ", so this was stopped"); }
        if (c.failed) return;
        ++missed;
        // Where others had used up the time, a missing answer says nothing about this one.
        if (! owes && ferry.lead() == 0 && w.until - w.from < deviceBlock * 0.2) return;
        const auto t = now(); if (inARow++ == 0) since = t;
        if (inARow >= 50 && t - since > 2000) c.slow = c.failed = true; // a computer that is busy for a moment is no reason
    }

private:
    struct Kept { String text; juce::uint32 at = 0; };
    std::unique_ptr<Link> make (const String& state) const { StartOrder o; o.rate = sr; o.patient = patient; o.plugin = xml; if (state.isNotEmpty()) pluginState (state, o.state); return std::make_unique<Link> (o); }
    /** Its own delay, as it says it is now. */
    int delayNow() const { const int d = link ? link->shared->delay.load (std::memory_order_relaxed) : 0; return d >= 0 && d <= longestDelay (sr) ? d : 0; }
    /** What is added so that nobody has to wait for it. The answers for one block of the sound card come during the next, so it is as long as that, in whole blocks. Very long ones leave time enough anyway. */
    int ahead() const { if (! oneBlockLater) return 0; if (patient) return 8 * kBlock; const double w = deviceBlock * sr; const int blocks = (int) std::ceil ((std::abs (w - std::round (w)) < 0.001 ? std::round (w) : std::ceil (w) + 4) / kBlock); return blocks <= 8 ? blocks * kBlock : 0; }
    /** Another process has taken over, or the first one. Its curves are where they were. */
    void goOnWith (Link& l)
    {
        current = &l; using_.store (&l, std::memory_order_release); ferry.begin (l.about.delay); inARow = 0;
        for (size_t i = 0; i < driven.size(); ++i) if (driven[i]) l.asking->automate ((int) i, drivenTo[i]);
    }
    /** The waiting for one block: when it began, and the moment at which it ends whatever happens. Being woken for nothing does not move that. */
    struct Waiting { bool begun = false, armed = false; double from = 0, until = 0; };
    /** Waits for something to come. False when it is no use to go on. */
    bool wait (Link& c, Waiting& w)
    {
        const auto answered = [&c] { return c.asking->ready() > 0; };
        if (! w.begun) { w.begun = true; w.from = seconds(); w.until = patient ? w.from + 10 : Patience::mine().until (w.from); }
        auto t = seconds(); if (t >= w.until) return answered();
        // Going to sleep and being woken takes longer than most plugins need for a block, and how much longer varies. So this watches for a tenth of a millisecond before it sleeps, and does not sleep at all when so little time is left that a timer is not exact enough. docs/PLUGINS.md says what else was tried.
        const bool brief = ! patient && ! w.armed && w.until - t < 0.0007;
        if (comesBefore (answered, brief ? w.until : std::min (w.until, t + 0.0001))) return true;
        if (brief) return false;
        t = seconds(); if (! patient && ! w.armed) w.armed = c.ring (w.until - t);
        // Without a timer nothing would wake this thread in time, so it goes on watching.
        if (! patient && ! w.armed) { if (comesBefore (answered, w.until)) return true; if (c.over()) c.failed = true; return false; }
        // The time given here is only for a timer that does not ring. Windows counts it in whole milliseconds.
        const HANDLE all[] { c.other->handle(), c.done.h, c.clock.h }; const auto r = WaitForMultipleObjects (patient ? 2 : 3, all, FALSE, (DWORD) std::ceil (std::max (0.0, w.until - t) * 1000) + 1);
        if (answered()) return true;
        if (r == WAIT_OBJECT_0) c.failed = true;
        return r == WAIT_OBJECT_0 + 1; // a sign for an earlier block
    }
    /** True when it was the answer to the last question. */
    bool hear (const Message& m) { if (m.word != Word::settings || m.number != question) return false; if (const auto s = m.text.toBase64Encoding(); s != latest.text) latest = { s, now() }; if (std::exchange (unchanged, false)) good = latest; /* what it says right after its start is what it was started with */ return true; }
    /** The process is gone or of no use. */
    void fell (PluginNews& news)
    {
        const bool crashed = ! link->slow; link->failed = true; link->kill(); const auto was = latest.text; if (! again()) { stayOff (name + (crashed ? " has crashed" : " has stopped answering") + " once more, and is switched off", news); return; }
        news.said.add (name + (crashed ? " has crashed" : " does not answer any more") + " and is being started again" + (latest.text != was ? ", with the settings that it worked with before" : "") + ". The song goes on meanwhile.");
    }
    void stayOff (const String& why, PluginNews& news) { off = true; news.said.add (why + ". The song goes on without it, and its settings are kept. \"Start again\" in its effect tries it once more."); }
    /** Starts another process, three times in ten minutes at most. It gets the last settings, or, when it did not last long with them, those that it had worked with. */
    bool again()
    {
        const auto t = now(); std::erase_if (falls, [t] (auto f) { return t - f > 600000; }); falls.push_back (t); if (latest.text != good.text && (t - started < 10000 || t - latest.at < 5000 || falls.size() > 1)) latest = { good.text, t }; if (falls.size() > 3) return false; coming = make (latest.text); return true;
    }
    void takeOver (std::unique_ptr<Link> fresh)
    {
        started = now(); fetched = 0; wanted = true; unchanged = latest.text == good.text; touched = fresh->shared->touched; toldOdd = wasDeaf = false; for (size_t i = 0; i < values.size(); ++i) values[i] = driven[i] ? drivenTo[i].load() : fresh->about.values[i]; old.push_back (std::move (link)); link = std::move (fresh); next.store (link.get(), std::memory_order_release);
    }
    /** What the thread that plays does not use any more. It only ever goes on to the newest. */
    void tidy() { if (! old.empty() && using_.load (std::memory_order_acquire) == next.load()) old.clear(); if (lines.size() > 1 && usingLines.load (std::memory_order_acquire) == lines.back().get()) lines.erase (lines.begin(), lines.end() - 1); }

    const double sr; const bool patient, instrument; std::string who; /* a text of its own, for the thread that plays */ String xml; bool listed = false, off = false, wanted = false, unchanged = false, wasDeaf = false, toldOdd = false; std::unique_ptr<Link> link, coming; std::vector<std::unique_ptr<Link>> old; std::vector<juce::uint32> falls; Kept latest, good; juce::uint32 question = 1, fetched = 0, touched = 0, started = 0; int told = 0; juce::StringArray names;
    std::vector<std::atomic<float>> values; std::vector<std::atomic<char>> driven; std::vector<std::atomic<float>> drivenTo; /* what curves have set */ std::vector<std::unique_ptr<Ferry::Lines>> lines; std::atomic<Ferry::Lines*> nextLines { nullptr }, usingLines { nullptr }; std::atomic<Link*> next { nullptr }, using_ { nullptr }; std::atomic<int> missed { 0 };
    Link* current = nullptr; SongTime moment; Ferry ferry; int inARow = 0; juce::uint32 since = 0; // for the thread that plays
};
} // namespace

std::unique_ptr<Guest> beginApart (const juce::PluginDescription& d, const String& state, double sr, bool patient) { return std::make_unique<Remote> (d, state, sr, patient); }
bool awaitApart (Guest& g, String& problem) { return static_cast<Remote&> (g).await (problem); }
void waitForLeaving (int ms) { auto& all = Leaving::get(); std::unique_lock g (all.lock); all.less.wait_for (g, std::chrono::milliseconds (ms), [&] { return all.count == 0; }); }
} // namespace yosegi
