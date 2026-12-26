#include "Remote.h"
#include "Look.h"
#include "core/Crossing.h"
#include "core/Wire.h"
#include <thread>
#include <windows.h>
#include <avrt.h>
#pragma comment (lib, "avrt.lib")

/** The other process: it has one plugin and does what Yosegi asks of it. */
namespace yosegi
{
namespace
{
/** Its messages are read on a thread of their own and answered on the message thread, which also has the window. Blocks are answered on a third. It ends when Yosegi says so, when Yosegi ends, and when anything is wrong. */
struct Host : private juce::Timer, private Guest::Ear
{
    explicit Host (const juce::StringArray& numbers)
    {
        auto h = [&] (int i) { return reinterpret_cast<HANDLE> ((uintptr_t) numbers[i].getLargeIntValue()); }; asked = h (1); done = h (2); in = h (3); out = h (4);
        shared = static_cast<Crossing*> (MapViewOfFile (h (0), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof (Crossing))); if (numbers.size() != 5 || shared == nullptr || shared->madeBy != Crossing::version || shared->size != sizeof (Crossing) || shared->most != kBlock) leave (2); /* Yosegi may have been replaced by a newer one while it runs */ formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
        std::thread ([this]
        {
            Inbox inbox; std::vector<char> piece (1 << 16); for (;;)
            {
                DWORD n = 0; if (! ReadFile (in, piece.data(), (DWORD) piece.size(), &n, nullptr) || n == 0) leave (0); inbox.add (piece.data(), n); while (auto m = inbox.next()) { auto one = std::make_shared<Message> (std::move (*m)); juce::MessageManager::callAsync ([this, one] { hear (*one); }); } if (inbox.broken()) leave (2);
            }
        }).detach(); startTimerHz (4); // often enough, because nobody calls it deaf before five seconds
    }

private:
    [[noreturn]] static void leave (UINT code) { TerminateProcess (GetCurrentProcess(), code); std::abort(); }
    void say (Word w, juce::uint32 number, const juce::MemoryBlock& m)
    {
        Head h; h.word = (juce::uint32) w; h.number = number; h.size = (juce::uint32) m.getSize(); if (m.getSize() > longest (w)) return; auto put = [this] (const void* d, size_t size) { auto* p = static_cast<const char*> (d); while (size > 0) { DWORD n = 0; if (! WriteFile (out, p, (DWORD) std::min<size_t> (size, 1 << 20), &n, nullptr) || n == 0) leave (0); p += n; size -= n; } }; put (&h, sizeof (h)); put (m.getData(), m.getSize());
    }
    void hear (const Message& m)
    {
        switch (m.word)
        {
            case Word::start: start (m); break;
            case Word::settings: if (plugin) { juce::MemoryBlock now; if (! plugin->state (now)) leave (3); say (Word::settings, m.number, now); } break;
            case Word::open: if (plugin && plugin->showWindow (m.text.toString())) shared->window = 1; if (plugin && ! plugin->usable()) leave (3); break;
            case Word::close: if (plugin) plugin->closeWindow(); shared->window = 0; break;
            case Word::end: if (plugin) { plugin->ear = nullptr; plugin->closeWindow(); SetEvent (quit); sound.join(); plugin.reset(); } leave (0); // its own way out would run through whatever the plugin has left behind
            case Word::started: case Word::problem: leave (2);
        }
    }
    void start (const Message& m)
    {
        const auto order = StartOrder::from (m.text); juce::PluginDescription d; const auto x = order ? juce::parseXML (order->plugin) : nullptr; if (plugin || ! x || ! d.loadFromXml (*x) || order->rate != shared->rate) leave (2);
        String problem; plugin = startHere (formats, d, order->state, order->rate, problem, order->patient); if (! plugin) { juce::MemoryOutputStream o; o << problem.fromFirstOccurrenceOf ("(", false, false).upToLastOccurrenceOf (")", false, false).substring (0, 900); o.flush(); if (o.getDataSize() == 0) leave (3); say (Word::problem, m.number, o.getMemoryBlock()); return; }
        About a; a.delay = plugin->latency(); const int count = std::min (plugin->paramCount(), About::maxParams); for (int i = 0; i < count; ++i) { a.values.push_back ((float) plugin->paramValue (i)); a.names.add (plugin->paramName (i)); if (i < Crossing::maxValues) shared->value[(size_t) i] = a.values.back(); } shared->delay = a.delay;
        plugin->ear = this; quit = CreateEventW (nullptr, TRUE, FALSE, nullptr); sound = std::thread ([this, patient = order->patient] { play (patient); }); say (Word::started, m.number, a.text());
    }
    void play (bool patient)
    {
        // As in Yosegi: sound that somebody listens to goes before everything else, and what is too quiet to hear counts as silence.
        if (! patient) { DWORD i = 0; if (auto* h = AvSetMmThreadCharacteristicsW (L"Pro Audio", &i)) AvSetMmThreadPriority (h, AVRT_PRIORITY_CRITICAL); } const juce::ScopedNoDenormals fast; juce::uint32 last = 0; const HANDLE all[] { quit, asked };
        while (WaitForMultipleObjects (2, all, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) for (;;) { const auto a = answer (*shared, last, *plugin); if (a == Answer::given) SetEvent (done); else if (a == Answer::impossible) leave (3); else break; }
    }
    void moved (int i, float v) override { if (juce::isPositiveAndBelow (i, Crossing::maxValues)) shared->value[(size_t) i].store (v, std::memory_order_relaxed); shared->touched.fetch_add (1, std::memory_order_release); }
    void changed() override { shared->touched.fetch_add (1, std::memory_order_release); }
    /** Shows Yosegi that somebody is at home here, and tells it what nobody has asked for. */
    void timerCallback() override { shared->beat.fetch_add (1, std::memory_order_relaxed); if (! plugin) return; shared->delay = plugin->latency(); shared->odd = plugin->odd.load(); shared->window = plugin->windowOpen() ? 1u : 0u; }

    HANDLE asked, done, in, out, quit = nullptr; Crossing* shared; juce::AudioPluginFormatManager formats; std::unique_ptr<Guest> plugin; std::thread sound;
};
} // namespace

void hostPlugin (const String& handles)
{
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX); static ui::Look look; juce::LookAndFeel::setDefaultLookAndFeel (&look); static Host* host; host = new Host (juce::StringArray::fromTokens (handles, ",", {})); // it is there until the process ends
}
} // namespace yosegi
