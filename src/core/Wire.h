#pragma once
#include "Midi.h"

/** Messages between Yosegi and the process of a plugin: everything that is not sound. Whatever comes from the other side is read here, so that nothing else has to doubt it. */
namespace yosegi
{
enum class Word : juce::uint32 { start = 1, started, problem, settings, open, close, end };
/** The longest that a message of this kind can be. */
inline juce::uint32 longest (Word w) { switch (w) { case Word::start: return (65u << 20); case Word::started: return 20u << 20; case Word::settings: return 64u << 20; case Word::problem: case Word::open: return 4096; case Word::close: case Word::end: return 0; } return 0; }
struct Head { static constexpr juce::uint32 sign = 0x32475359; juce::uint32 mark = sign, word = 0, number = 0 /* of the question, and the same in its answer */, size = 0; bool fits() const { return mark == sign && word >= (juce::uint32) Word::start && word <= (juce::uint32) Word::end && size <= longest ((Word) word); } };
struct Message { Word word; juce::uint32 number; juce::MemoryBlock text; };

/** Puts messages together from what arrives in pieces. After one that breaks the rules nothing more is believed. */
class Inbox
{
public:
    void add (const void* d, size_t n) { if (! bad) { const auto* p = static_cast<const char*> (d); room.insert (room.end(), p, p + n); } }
    std::optional<Message> next()
    {
        Head h; if (bad || room.size() < sizeof (h)) return {}; std::memcpy (&h, room.data(), sizeof (h)); if (! h.fits()) { bad = true; room.clear(); room.shrink_to_fit(); return {}; } if (room.size() - sizeof (h) < h.size) return {};
        Message m { (Word) h.word, h.number, juce::MemoryBlock (room.data() + sizeof (h), h.size) }; room.erase (room.begin(), room.begin() + (std::ptrdiff_t) (sizeof (h) + h.size)); return m;
    }
    bool broken() const { return bad; }

private:
    std::vector<char> room; bool bad = false;
};

/** What the other process is to start. */
struct StartOrder
{
    static constexpr int maxText = 1 << 16; double rate = 0; bool patient = false; juce::String plugin; juce::MemoryBlock state;
    juce::MemoryBlock text() const { juce::MemoryOutputStream o; o.writeDouble (rate); o.writeBool (patient); o.writeString (plugin); o.write (state.getData(), state.getSize()); o.flush(); return o.getMemoryBlock(); }
    static std::optional<StartOrder> from (const juce::MemoryBlock& m) { StartOrder s; juce::MemoryInputStream i (m, false); s.rate = i.readDouble(); s.patient = i.readBool(); s.plugin = i.readString(); if (! (s.rate >= 1000 && s.rate <= 1e6) || s.plugin.isEmpty() || s.plugin.length() > maxText) return {}; i.readIntoMemoryBlock (s.state); return s; }
};
/** What a plugin says about itself when it has started. */
struct About
{
    static constexpr int maxParams = 1 << 16; int delay = 0; std::vector<float> values; juce::StringArray names;
    juce::MemoryBlock text() const { juce::MemoryOutputStream o; o.writeInt (delay); o.writeInt ((int) values.size()); for (size_t i = 0; i < values.size(); ++i) { o.writeFloat (values[i]); o.writeString (names[(int) i].substring (0, 60)); } o.flush(); return o.getMemoryBlock(); }
    static std::optional<About> from (const juce::MemoryBlock& m, int longestDelay)
    {
        About a; juce::MemoryInputStream i (m, false); if (m.getSize() < 8) return {}; a.delay = i.readInt(); const int count = i.readInt(); if (a.delay < 0 || a.delay > longestDelay || count < 0 || count > maxParams || (juce::int64) count * 5 > i.getNumBytesRemaining() || (count > 0 && m[m.getSize() - 1] != 0)) return {}; // each takes at least five bytes, so no room is made for more than there can be, and the last name has an end
        a.values.reserve ((size_t) count); for (int k = 0; k < count; ++k) { if (i.getNumBytesRemaining() < 5) return {}; const float v = i.readFloat(); a.values.push_back (std::isfinite (v) ? juce::jlimit (0.f, 1.f, v) : 0.f); a.names.add (i.readString().substring (0, 60)); } if (! i.isExhausted()) return {}; return a;
    }
};
} // namespace yosegi
