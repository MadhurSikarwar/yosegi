// Reads projects, plugin settings, sound caches, MIDI files and messages of plugin processes that are damaged in every way the fuzzer thinks of.
// Build with -DYOSEGI_FUZZ=ON, then: yosegi_fuzz -max_total_time=300 -dict=tests/fuzz/project.dict corpus tests/fuzz/seeds
#include "core/Automation.h"
#include "core/Edit.h"
#include "core/Engine.h"
#include "core/Media.h"
#include "core/Midi.h"
#include "core/Wire.h"

using namespace yosegi;

namespace
{
[[noreturn]] void wrong (const char* what) { std::fprintf (stderr, "FAILED %s\n", what); std::abort(); }
bool plain (const String& id) { return safeName (id); }

/** Whatever a project says, what is made of it has to be sound, stay the same when it is saved, and play. */
void project (const String& text)
{
    juce::var v; if (juce::JSON::parse (text, v).failed()) return; Project p; try { p = projectFrom (v); } catch (const std::exception&) { return; }
    /* Tracks and clips are looked up together, effects on their own. */ std::set<String> places, effects; auto once = [] (std::set<String>& ids, const String& id) { if (! plain (id) || ! ids.insert (id).second) wrong ("an id that is not plain, or there twice"); }; if (! plain (p.id)) wrong ("the id of the project");
    for (auto& t : p.tracks)
    {
        once (places, t->id); if (t->output.isNotEmpty() && p.wouldLoop (t->id, t->output)) wrong ("a circle"); for (auto& s : t->sends) if (! p.track (s.bus) || p.wouldLoop (t->id, s.bus)) wrong ("a circle of sends"); for (auto& e : t->effects) once (effects, e.id);
        for (auto& c : t->clips) { once (places, c.id); if (c.start < 0 || c.length < 0 || c.end() > 2 * maxFrames || c.fadeIn + c.fadeOut > c.length || ! std::isfinite (c.gainDb)) wrong ("a clip"); for (auto& e : c.effects) once (effects, e.id); for (auto& x : c.edits) if (x.fftSize < 256 || x.fftSize > 32768 || ! juce::isPowerOfTwo (x.fftSize)) wrong ("an edit"); }
    }
    const auto saved = juce::JSON::toString (toVar (p)); if (juce::JSON::toString (toVar (projectFrom (juce::JSON::parse (saved)))) != saved) wrong ("saving changes it");
    if (p.tracks.size() > 40) return; keepOwnCache (p); strangePlaces (p, juce::File ("C:\\a\\b.yosegi")); Engine e (p.sampleRate); e.setProject (p); float L[kBlock], R[kBlock]; for (const auto at : { (int64) 0, (int64) 48000, maxFrames }) { e.process (at, kBlock, L, R); for (int i = 0; i < kBlock; ++i) if (! std::isfinite (L[i])) wrong ("the sound"); }
}
/** Numbers about a file that is much smaller. */
void cache (const juce::uint8* d, size_t n)
{
    static const auto file = [] { auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("yosegi-fuzz-" + newId() + ".f32"); std::vector<float> x (3000, 0.5f); f.replaceWithData (x.data(), x.size() * 4); return f; }(); if (n < 28) return;
    int64 frames, start, touch; int channels; std::memcpy (&frames, d, 8); std::memcpy (&start, d + 8, 8); std::memcpy (&touch, d + 16, 8); std::memcpy (&channels, d + 24, 4); const Source s { file.getFullPathName(), frames, channels }; const auto f = PcmFile::open (s); if (! f) return; if (f->frames * f->channels > 3000) wrong ("more than there is"); float L[97], R[97]; f->read (start, 97, L, R); f->touch (start, touch);
}
} // namespace

extern "C" int LLVMFuzzerTestOneInput (const juce::uint8* d, size_t n)
{
    static juce::ScopedJuceInitialiser_GUI init; if (n < 2 || n > 200000) return 0; const auto* rest = d + 1; const auto size = n - 1;
    switch (d[0])
    {
        case 'S': { juce::MemoryBlock m; if (pluginState (String::fromUTF8 ((const char*) rest, (int) size), m) && m.getSize() > size) wrong ("more settings than text"); break; }
        case 'C': cache (rest, size); break;
        case 'W': { Inbox i; i.add (rest, size); while (const auto m = i.next()) if (m->text.getSize() > size) wrong ("more message than there was"); const juce::MemoryBlock all (rest, size); if (const auto a = About::from (all, 1000)) if (a->delay < 0 || a->delay > 1000 || a->values.size() * 5 > size || a->names.size() != (int) a->values.size()) wrong ("what a plugin says about itself"); if (const auto s = StartOrder::from (all)) if (! (s->rate >= 1000 && s->rate <= 1e6) || s->state.getSize() > size) wrong ("an order to start"); break; }
        case 'M': { static const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("yosegi-fuzz-" + newId() + ".mid"); f.replaceWithData (rest, size); Project p; std::vector<MidiFileTrack> all; try { all = readMidi (f, p); } catch (const std::exception&) { break; } if (! (p.bpm >= 1 && p.bpm <= 999) || p.beatsPerBar < 1 || p.beatsPerBar > 32) wrong ("a tempo"); for (auto& t : p.tempos) if (! (t.bpm >= 1 && t.bpm <= 999) || t.frame < 0 || t.frame > maxFrames) wrong ("a change of tempo"); for (auto& t : all) { if (t.clip.length < 1 || t.clip.end() > 2 * maxFrames) wrong ("a clip of notes"); for (auto& x : t.clip.notes) if (x.start < 0 || x.length < 1 || x.pitch < 0 || x.pitch > 127 || x.velocity < 1 || x.velocity > 127) wrong ("a note"); auto k = makeTrack ("k", 0, Track::Kind::instrument); k.clips = { t.clip }; if (p.tracks.size() < 4) p.add (k); } project (juce::JSON::toString (toVar (p))); break; }
        default: project (String::fromUTF8 ((const char*) d, (int) n));
    }
    return 0;
}
