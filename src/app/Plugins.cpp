#include "Plugins.h"
#include "Look.h"
#include "Remote.h"
#include "core/Cache.h"
#include "core/Crossing.h"
#include "core/System.h"
#include <thread>

namespace yosegi
{
namespace
{
/** Calls into a plugin. A fault in there ends in false instead of the end of Yosegi. What the plugin was doing stays half done, so it may not be called again. */
template <typename F> bool guarded (F&& f) { return os::guarded ([] (void* p) { (*static_cast<std::remove_reference_t<F>*> (p))(); }, &f); }

/** The window of a plugin, in whichever process that runs. */
struct PluginWindow : juce::DocumentWindow
{
    PluginWindow (const String& title, juce::AudioPluginInstance& i, std::function<void()> whenClosed) : DocumentWindow (title, ui::col::base, closeButton), closed (std::move (whenClosed))
    {
        setUsingNativeTitleBar (true); auto* ed = i.hasEditor() ? i.createEditorAndMakeActive() : nullptr; if (ed == nullptr) ed = new juce::GenericAudioProcessorEditor (i); setContentOwned (ed, true); setResizable (ed->isResizable(), false); centreWithSize (getWidth(), getHeight()); setAlwaysOnTop (true); setVisible (true);
    }
    ~PluginWindow() override { guarded ([&] { clearContentComponent(); }); }
    void closeButtonPressed() override { juce::MessageManager::callAsync (closed); }
    std::function<void()> closed;
};

/** What a plugin asks when it wants to know where the song is. It is asked while the plugin works on a block, on the same thread. */
struct SongHead final : juce::AudioPlayHead
{
    SongTime now;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; const bool plays = now.is (SongTime::playing);
        p.setTimeInSamples (now.frame); p.setTimeInSeconds ((double) now.frame / now.rate); p.setBpm (now.bpm);
        p.setPpqPosition (now.beat); p.setPpqPositionOfLastBarStart (now.bar); p.setBarCount (now.bars); p.setTimeSignature (TimeSignature { now.perBar, 4 });
        if (now.is (SongTime::looping)) p.setLoopPoints (LoopPoints { now.loopStart, now.loopEnd });
        p.setIsPlaying (plays); p.setIsRecording (plays && now.is (SongTime::recording)); p.setIsLooping (now.is (SongTime::looping)); return p;
    }
};

/** A plugin that runs in this process: in Yosegi itself, or in the one that it has for itself. */
class Hosted final : public Guest, private juce::AudioProcessorListener
{
public:
    Hosted (std::unique_ptr<juce::AudioPluginInstance> p, double sr) : plugin (std::move (p))
    {
        instrument = plugin->getPluginDescription().isInstrument; if (instrument) { auto l = plugin->getBusesLayout(); if (! l.outputBuses.isEmpty()) { l.outputBuses.getReference (0) = juce::AudioChannelSet::stereo(); plugin->setBusesLayout (l); } } else {
        plugin->enableAllBuses(); juce::AudioProcessor::BusesLayout stereo; stereo.inputBuses.add (juce::AudioChannelSet::stereo()); stereo.outputBuses.add (juce::AudioChannelSet::stereo()); plugin->setBusesLayout (stereo); }
        head.now.rate = sr; plugin->setPlayHead (&head); plugin->setRateAndBufferSizeDetails (sr, kBlock); plugin->prepareToPlay (sr, kBlock); delay = says = std::clamp (plugin->getLatencySamples(), 0, longest = longestDelay (sr)); channels = std::max ({ 2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels() }); space.setSize (channels, kBlock); notes.ensureSize (1 << 14);
        name = plugin->getName(); plugin->addListener (this); Running::get().add (this);
    }
    ~Hosted() override { Running::get().remove (this); closeWindow(); const bool lost = hidden || ! usable(); if (hidden) window.release(); plugin->setPlayHead (nullptr); /* the plugin may outlive this, and so may its window, but never without it */ if (lost || ! guarded ([&] { plugin->removeListener (this); plugin->releaseResources(); plugin.reset(); })) plugin.release(); /* rather lost than touched again */ }
    bool usable() const override { return ! failed && ! hangs(); }
    bool hangs() const override { const auto t = since.load(); return t != 0 && juce::Time::getMillisecondCounter() - t > 4000; }
    bool state (juce::MemoryBlock& m) override { if (! guarded ([&] { plugin->getStateInformation (m); })) failed = true; return ! failed; }
    String settings() override { if (juce::MemoryBlock m; usable() && state (m)) last = m.toBase64Encoding(); return last; }
    void look (PluginNews& news) override
    {
        if (! usable() && ! std::exchange (told, true)) news.said.add (name + (failed ? " has crashed and is switched off" : " does not come back, so there is no more sound") + ". Your work is all there. Save the project, then start Yosegi again."); if (odd > 50 && ! std::exchange (toldOdd, true)) news.said.add (name + " gives out values that are no sound. They are silenced."); if (const auto e = edits.load(); e != seen) { seen = e; news.edited |= windowOpen(); }
    }
    bool showWindow (const String& title) override { if (! usable()) return false; if (window) { putAway (false); window->toFront (true); } else if (! guarded ([&] { window = std::make_unique<PluginWindow> (title, *plugin, [w = juce::WeakReference<Hosted> (this)] { if (w) w->closeWindow(); }); })) { failed = true; return false; } return true; }
    /** Closing it runs the plugin's own code, which often waits for its sound thread. One that has crashed or hangs may never let go of what that waits for, and Yosegi would stand still with it. So the window of such a one is only put out of sight, by the system and without a word to the plugin. */
    void closeWindow() override { if (const auto t = since.load(); failed || (t != 0 && juce::Time::getMillisecondCounter() - t > 200)) putAway (true); else { window.reset(); hidden = false; } }
    bool windowOpen() const override { return window != nullptr && ! hidden; }
    /** In a process of its own it says what is; Yosegi hears of that and settles it there. */
    int latency() const override { return ear.load() ? says.load() : delay; }
    bool settle (bool) override { const int d = says; if (failed || d == delay) return false; delay = d; return true; } // nothing holds its sound back here, so one that is shorter counts at once
    void update (const FxParams&) override {}
    void reset() override { if (! failed && ! guarded ([&] { plugin->reset(); })) failed = true; notes.clear(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        // What is no number makes the engine go past this effect, with the delay that it had.
        if (failed) { notes.clear(); L[0] = NAN; return; }
        for (int c = 0; c < channels; ++c) if (c < 2) space.copyFrom (c, 0, c ? R : L, n); else space.clear (c, 0, n);
        juce::AudioBuffer<float> part (space.getArrayOfWritePointers(), channels, n); since = std::max (1u, juce::Time::getMillisecondCounter()); if (! guarded ([&] { plugin->processBlock (part, notes); })) failed = true; since = 0; notes.clear(); if (failed) { L[0] = NAN; return; } const int outs = plugin->getTotalNumOutputChannels(); const float *l = part.getReadPointer (0), *r = part.getReadPointer (outs > 1 ? 1 : 0);
        // A broken plugin must not be able to poison the whole mix.
        bool good = true; for (int i = 0; i < n; ++i) { const float a = l[i], b = r[i]; L[i] = audible (a); R[i] = audible (b); good &= L[i] == a && R[i] == b; } if (! good) ++odd;
    }
    bool generates() const override { return instrument; }
    void midi (const MidiBlock& b) override { for (int i = 0; i < b.count; ++i) { const auto& e = b.events[(size_t) i]; const juce::uint8 raw[] { e.status, e.a, e.b }; notes.addEvent (raw, e.status == 0xd0 ? 2 : 3, e.offset); } }
    void song (const SongTime& t) override { head.now = t; }
    void automate (int i, double v) override { if (failed) return; if (auto* p = param (i); p && ! guarded ([&] { p->setValue ((float) v); })) failed = true; }
    int paramCount() const override { return plugin->getParameters().size(); }
    String paramName (int i) const override { auto* p = param (i); return p ? p->getName (60) : String(); }
    double paramValue (int i) const override { auto* p = param (i); return p ? p->getValue() : 0; }
    juce::AudioProcessorParameter* param (int i) const { return plugin->getParameters()[i]; }
    void putAway (bool away) { if (window && hidden != away) { hidden = away; if (auto* p = window->getPeer()) p->setVisible (! away); } }
    std::unique_ptr<juce::AudioPluginInstance> plugin; std::atomic<bool> failed { false }; String last;

private:
    void audioProcessorParameterChanged (juce::AudioProcessor*, int i, float v) override { ++edits; if (auto* e = ear.load()) e->moved (i, v); }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& c) override { if (c.latencyChanged) says = std::clamp (plugin->getLatencySamples(), 0, longest); if (c.programChanged || c.nonParameterStateChanged) { ++edits; if (auto* e = ear.load()) e->changed(); } }
    std::atomic<juce::uint32> since { 0 }, /* when it was asked for the block that it is working on */ edits { 0 }; juce::uint32 seen = 0; std::atomic<int> says { 0 }; bool instrument = false, told = false, toldOdd = false, hidden = false; int delay = 0, longest = 0, channels = 2; juce::AudioBuffer<float> space; juce::MidiBuffer notes; SongHead head; std::unique_ptr<PluginWindow> window; JUCE_DECLARE_WEAK_REFERENCEABLE (Hosted)
};
} // namespace

std::unique_ptr<Guest> startHere (juce::AudioPluginFormatManager& formats, const juce::PluginDescription& d, const juce::MemoryBlock& state, double sr, String& problem, bool offline)
{
    auto p = formats.createPluginInstance (d, sr, kBlock, problem); if (! p) { problem = "could not be started (" + problem + ")"; return nullptr; } p->setNonRealtime (offline); std::unique_ptr<Hosted> h;
    if (! guarded ([&] { if (state.getSize() > 0) p->setStateInformation (state.getData(), (int) state.getSize()); h = std::make_unique<Hosted> (std::move (p), sr); }) || ! h) { problem = "crashed while it was starting"; p.release(); return nullptr; } return h;
}

Plugins::Plugins()
{
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>()); if (auto xml = juce::parseXML (listFile())) known.recreateFromXml (*xml);
    // The name of a plugin is only still there when the program ended while that plugin was starting.
    tried.addLines (triedFile().loadFileAsString()); stopped.addLines (stoppedFile().loadFileAsString()); if (const auto bad = loadingFile().loadFileAsString().trim(); bad.isNotEmpty()) { stopped.addIfNotAlreadyThere (bad); stoppedFile().replaceWithText (stopped.joinIntoString ("\n")); loadingFile().deleteFile(); }
}
Plugins::~Plugins() { closeAll(); begun.clear(); waitForLeaving (2500); }

/* ---------- the second Yosegi ---------- */
int lookAtPlugin (const juce::File& question)
{
    os::crashQuietly();
    const auto q = juce::parseXML (question); if (! q) return 2; juce::AudioPluginFormatManager formats; formats.addFormat (std::make_unique<juce::VST3PluginFormat>()); juce::XmlElement answer ("ANSWER");
    if (q->hasTagName ("FIND")) { juce::OwnedArray<juce::PluginDescription> found; formats.getFormat (0)->findAllTypesForFile (found, q->getStringAttribute ("file")); for (auto* d : found) if (auto x = d->createXml()) answer.addChildElement (x.release()); }
    else
    {
        juce::PluginDescription d; auto* x = q->getFirstChildElement(); if (x == nullptr || ! d.loadFromXml (*x)) return 2; const double sr = q->getDoubleAttribute ("rate", 48000); String error; auto p = formats.createPluginInstance (d, sr, kBlock, error);
        if (! p) answer.setAttribute ("problem", error.isEmpty() ? String ("It gave no reason") : error);
        else
        {
            // Everything that will be asked of it later: its settings, a second of sound with a note in it, silence, and its settings once more.
            juce::MemoryBlock m; if (pluginState (q->getStringAttribute ("state"), m) && m.getSize() > 0) p->setStateInformation (m.getData(), (int) m.getSize()); { Hosted h (std::move (p), sr); juce::Random r (1); std::array<float, kBlock> L, R; MidiBlock on, off; on.add (0, 0x90, 60, 100); off.add (0, 0x80, 60, 0); for (int k = 0; k < (int) sr / kBlock; ++k) { for (size_t i = 0; i < (size_t) kBlock; ++i) { const bool heard = k * kBlock < sr / 2; L[i] = heard ? r.nextFloat() * 0.5f - 0.25f : 0; R[i] = heard ? r.nextFloat() * 0.5f - 0.25f : 0; } if (k == 2) h.midi (on); if (k == 100) h.midi (off); h.process (L.data(), R.data(), kBlock, nullptr, nullptr); if (h.failed) return 3; } h.reset(); if (h.failed) return 3; juce::MemoryBlock now; h.plugin->getStateInformation (now); }
        }
    }
    // The answer appears in one step, so half of one is never read.
    const auto part = question.withFileExtension (".part"); return answer.writeTo (part) && moveToNew (part, question.withFileExtension (".answer")) ? 0 : 2;
}

/** Asks a second Yosegi, which ends with everything it has started when the time is up. */
static std::unique_ptr<juce::XmlElement> ask (const juce::XmlElement& question, int seconds, const Job& job)
{
    Temps temp; const auto q = temp (".xml"), a = temp (".answer"); temp (".part"); if (! question.writeTo (q)) throw std::runtime_error ("the question could not be written"); String how; try { runTool ({ juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(), lookAtPluginSwitch, q.getFullPathName() }, job, [] (const String&) {}, { seconds, seconds }); }
    catch (const Cancelled&) { throw; } catch (const ToolFailure& e) { how = e.kind == ToolFailure::silent || e.kind == ToolFailure::tooLong ? "it did not answer within " + String (seconds) + " seconds" : e.kind == ToolFailure::failed ? String ("it crashed") : String::fromUTF8 (e.what()); }
    // Many fall over their own feet when they are unloaded. By then the answer is there.
    if (auto x = juce::parseXML (a)) return x; throw std::runtime_error ((how.isEmpty() ? String ("it gave no answer") : how).toStdString());
}

int Plugins::scan (const Job& job, juce::StringArray* refused, const juce::FileSearchPath* folders)
{
    { const juce::ScopedLock sl (lock); stopped.clear(); bad.clear(); stoppedFile().deleteFile(); } known.clearBlacklistedFiles(); // whoever asks for plugins wants to try them again
    auto& vst3 = *formats.getFormat (0); juce::StringArray files; for (auto& f : vst3.searchPathsForPlugins (folders ? *folders : vst3.getDefaultLocationsToSearch(), true, false)) if (! known.isListingUpToDate (f, vst3)) files.addIfNotAlreadyThere (f);
    // Several at once, because most of the time goes into waiting for a program to start.
    std::atomic<int> next { 0 }, done { 0 }; std::atomic<bool> stop { false }; juce::CriticalSection results; std::vector<std::thread> crew; for (int k = 0; k < std::min (4, files.size()); ++k) crew.emplace_back ([&]
    {
        for (int i; ! stop && (i = next++) < files.size();)
        {
            // Whatever is thrown has to be caught in here, because nobody is above this thread. That goes for the report as well: it throws when somebody has cancelled.
            const auto name = juce::File (files[i]).getFileNameWithoutExtension(); try { { const juce::ScopedLock sl (results); job.update ((double) done / files.size(), name); } juce::XmlElement q ("FIND"); q.setAttribute ("file", files[i]); const auto a = ask (q, 60, { {}, [&] { return stop.load(); } }); const juce::ScopedLock sl (results); for (auto& t : known.getTypes()) if (t.fileOrIdentifier == files[i]) known.removeType (t); for (auto* x : a->getChildIterator()) if (juce::PluginDescription d; d.loadFromXml (*x)) known.addType (d); }
            catch (const Cancelled&) { stop = true; return; } catch (const std::exception& e) { const juce::ScopedLock sl (results); if (refused) refused->add (name + " (" + String::fromUTF8 (e.what()) + ")"); } ++done;
        }
    });
    while (done < files.size() && ! stop) { if (job.cancelled && job.cancelled()) stop = true; juce::Thread::sleep (20); } for (auto& t : crew) t.join(); if (auto xml = known.createXml()) xml->writeTo (listFile()); job.check(); return known.getNumTypes();
}

/** Names a plugin as it is now, and the settings that it is to get. */
static String trialOf (const juce::PluginDescription& d, const String& state)
{
    juce::File f (d.fileOrIdentifier); if (f.isDirectory()) for (const auto& in : { f.getChildFile ("Contents/x86_64-win").getChildFile (f.getFileName()), f.getChildFile ("Contents/x86_64-linux").getChildFile (f.getFileNameWithoutExtension() + ".so"), f.getChildFile ("Contents/aarch64-linux").getChildFile (f.getFileNameWithoutExtension() + ".so"), f.getChildFile ("Contents/MacOS").getChildFile (f.getFileNameWithoutExtension()) }) if (in.existsAsFile()) { f = in; break; } return fingerprint (d.createIdentifierString() + "|" + f.getFullPathName() + "|" + String (f.getSize()) + "|" + String (f.getLastModificationTime().toMilliseconds()) + "|" + state);
}
void Plugins::remember (const String& key) const { const juce::ScopedLock sl (lock); if (tried.contains (key)) return; tried.add (key); if (tried.size() > 2000) tried.removeRange (0, tried.size() - 2000); triedFile().replaceWithText (tried.joinIntoString ("\n")); }
bool Plugins::survives (const juce::PluginDescription& d, const Effect& e, double sr, String& why_, const Job& job)
{
    const auto key = trialOf (d, e.state); { const juce::ScopedLock sl (lock); if (tried.contains (key)) return true; if (const auto b = bad.find (key); b != bad.end()) { why_ = b->second; return false; } }
    String problem; try { juce::XmlElement q ("TRY"); q.setAttribute ("rate", sr); q.setAttribute ("state", e.state); if (auto x = d.createXml()) q.addChildElement (x.release()); const auto a = ask (q, 60, job); if (a->hasAttribute ("problem")) problem = e.pluginName + " could not be started (" + a->getStringAttribute ("problem") + ")"; } catch (const Cancelled&) { throw; } catch (const std::exception& x) { problem = e.pluginName + " was tried out first, and " + String::fromUTF8 (x.what()); }
    if (problem.isEmpty()) { remember (key); return true; } why_ = problem; const juce::ScopedLock sl (lock); bad[key] = problem; return false;
}
void Plugins::tryOut (const Project& p, const Job& job)
{
    std::vector<const Effect*> all; auto look = [&] (const std::vector<Effect>& fx) { for (auto& e : fx) if (e.type == FxType::plugin) all.push_back (&e); }; look (p.master->effects); for (auto& t : p.tracks) { look (t->effects); for (auto& c : t->clips) look (c.effects); }
    std::atomic<size_t> next { 0 }; std::atomic<bool> stop { false }; std::vector<std::thread> crew; for (size_t k = 0; k < std::min<size_t> (4, all.size()); ++k) crew.emplace_back ([&] { for (size_t i; ! stop && (i = next++) < all.size();) try { String w; juce::MemoryBlock m; const auto& e = *all[i]; if (e.state.isNotEmpty() && ! pluginState (e.state, m)) continue; if (const auto d = find (e, w)) survives (*d, e, p.sampleRate, w, { {}, job.cancelled }); } catch (const Cancelled&) { stop = true; } catch (const std::exception&) {} }); for (auto& t : crew) t.join(); job.check();
}
void Plugins::trust (const std::vector<Effect>& fx) const { for (auto& e : fx) if (String w; e.type == FxType::plugin && e.state.isNotEmpty()) if (const auto d = find (e, w)) remember (trialOf (*d, e.state)); }

PluginNews Plugins::look() { PluginNews r; const juce::ScopedLock sl (Running::get().lock); for (auto* g : Running::get().all) if (g->owner == this) { PluginNews one; g->look (one); for (auto& t : one.said) r.said.addIfNotAlreadyThere (t); r.edited |= one.edited; } return r; }
bool Plugins::stuck() const { const juce::ScopedLock sl (Running::get().lock); for (auto* g : Running::get().all) if (g->owner == this && g->hangs()) return true; return false; }

Effect Plugins::effectFor (const juce::PluginDescription& d) { auto e = makeEffect (FxType::plugin); e.pluginName = d.name; if (auto x = d.createXml()) e.plugin = x->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()); return e; }

std::optional<juce::PluginDescription> Plugins::find (const Effect& e) { return find (e, lastError); }
std::optional<juce::PluginDescription> Plugins::find (const Effect& e, String& whyNot) const
{
    auto no = [&] (const String& w) { whyNot = (e.pluginName.isEmpty() ? String ("A plugin") : e.pluginName) + w; return std::nullopt; };
    juce::PluginDescription d; const auto xml = e.plugin.contains ("<!") ? nullptr : juce::parseXML (e.plugin); if (! xml || ! d.loadFromXml (*xml) || (d.uniqueId == 0 && d.deprecatedUid == 0)) return no (" has no plugin information");
    std::optional<juce::PluginDescription> r; for (auto& k : known.getTypes()) if (k.pluginFormatName == d.pluginFormatName && (d.uniqueId != 0 ? k.uniqueId == d.uniqueId : k.deprecatedUid == d.deprecatedUid)) if (! r || k.fileOrIdentifier == d.fileOrIdentifier) r = k;
    if (! r) return no (" has not been found on this computer"); if (! juce::File (r->fileOrIdentifier).exists()) return no (" is no longer where it was"); const juce::ScopedLock sl (lock); if (stopped.contains (r->createIdentifierString())) return no (" stopped Yosegi when it was started last time"); return r;
}
juce::StringArray Plugins::missing (const Project& p, const Engine& e)
{
    juce::StringArray r; auto look = [&] (const std::vector<Effect>& fx) { for (auto& x : fx) if (x.type == FxType::plugin && e.processor (x.id) == nullptr) { r.addIfNotAlreadyThere (x.pluginName.isEmpty() ? String ("A plugin without a name") : x.pluginName); if (const auto w = why.find (x.id); w != why.end()) lastError = w->second; } };
    look (p.master->effects); for (auto& t : p.tracks) { look (t->effects); for (auto& c : t->clips) look (c.effects); } return r;
}

/** Stands for a plugin that did not start for work that nobody listens to. The first block ends that work, so that nothing is made without the plugin. */
struct Absent final : Processor { explicit Absent (const String& w) : why (w) {} void update (const FxParams&) override {} void reset() override {} void process (float*, float*, int, const float*, const float*) override { throw std::runtime_error (why.toStdString()); } const String why; };

/** Many processes start at the same time, because most of that goes into waiting. More than eight would only stand in each other's way. */
void Plugins::beginNext() { while (! waiting.empty() && begun.size() < 8) { auto& o = waiting.front(); if (auto g = beginApart (o.plugin, o.state, o.sr, o.patient)) begun[o.id] = std::move (g); waiting.pop_front(); } }
void Plugins::prepare (const std::vector<const Effect*>& all, double sr, bool patient)
{
    begun.clear(); waiting.clear(); { const juce::ScopedLock sl (lock); if (! apart && exceptions.empty()) return; } for (auto* e : all) { String no; juce::MemoryBlock m; if (e->state.isNotEmpty() && ! pluginState (e->state, m)) continue; const auto d = find (*e, no); if (! d || ! runsApart (*d)) continue; const auto key = trialOf (*d, e->state); { const juce::ScopedLock sl (lock); if (! tried.contains (key)) continue; } waiting.push_back ({ e->id, *d, e->state, sr, patient }); } beginNext();
}
std::unique_ptr<Processor> Plugins::make (const Effect& e, double sr, bool patient)
{
    struct Remember { Plugins& p; const String& id; bool ok = false; ~Remember() { if (ok) p.why.erase (id); else p.why[id] = p.lastError; } } known_ { *this, e.id };
    const auto d = find (e); if (! d) return nullptr; juce::MemoryBlock state; if (e.state.isNotEmpty() && ! pluginState (e.state, state)) { lastError = e.pluginName + " has settings that are damaged or too large"; return nullptr; }
    if (! survives (*d, e, sr, lastError, {})) return nullptr; String problem;
    if (runsApart (*d))
    {
        std::unique_ptr<Guest> g; if (const auto b = begun.find (e.id); b != begun.end()) { g = std::move (b->second); begun.erase (b); } else { std::erase_if (waiting, [&] (auto& o) { return o.id == e.id; }); g = beginApart (*d, e.state, sr, patient); } beginNext(); if (awaitApart (*g, problem)) { g->id = e.id; g->owner = this; known_.ok = true; return g; }
        lastError = e.pluginName + " " + problem; if (patient) return std::make_unique<Absent> (lastError); return nullptr;
    }
    loadingFile().replaceWithText (d->createIdentifierString()); struct Survived { ~Survived() { loadingFile().deleteFile(); } } survived;
    try { auto g = startHere (formats, *d, state, sr, problem, patient); if (! g) { lastError = e.pluginName + " " + problem; return nullptr; } g->id = e.id; g->owner = this; known_.ok = true; return g; }
    catch (...) { lastError = e.pluginName + " failed while it was starting"; return nullptr; }
}

bool Plugins::runsApart (const juce::PluginDescription& d) const
{
    const juce::ScopedLock sl (lock); const auto it = exceptions.find (d.createIdentifierString()); return it == exceptions.end() ? apart.load() : it->second;
}
Plugins::Place Plugins::placeOf (const Effect& e) const
{
    String no; const auto d = find (e, no); if (! d) return Place::likeOthers;
    const juce::ScopedLock sl (lock); const auto it = exceptions.find (d->createIdentifierString()); return it == exceptions.end() ? Place::likeOthers : it->second ? Place::ownProcess : Place::inside;
}
void Plugins::setPlace (const Effect& e, Place p)
{
    String no; const auto d = find (e, no); if (! d) return; const juce::ScopedLock sl (lock); const auto id = d->createIdentifierString();
    if (p == Place::likeOthers) exceptions.erase (id); else exceptions[id] = p == Place::ownProcess;
}
juce::var Plugins::places() const
{
    juce::Array<juce::var> all; const juce::ScopedLock sl (lock);
    for (auto& [id, own] : exceptions) { auto* o = new juce::DynamicObject(); o->setProperty ("plugin", id); o->setProperty ("ownProcess", own); all.add (o); }
    return all;
}
void Plugins::setPlaces (const juce::var& v)
{
    const juce::ScopedLock sl (lock); exceptions.clear(); if (auto* all = v.getArray()) for (auto& o : *all) if (const auto id = o["plugin"].toString(); id.isNotEmpty() && o["ownProcess"].isBool() && exceptions.size() < 1000) exceptions[id] = (bool) o["ownProcess"];
}

bool Plugins::showWindow (const Effect& e, Processor* live)
{
    auto* g = dynamic_cast<Guest*> (live); if (g == nullptr) return false; if (g->showWindow (e.pluginName)) return true; lastError = g->name + (g->usable() ? " does not answer, so its window cannot be opened" : g->stopped() ? " is switched off" : g->comesBack() ? " is being started again" : " has crashed and is switched off"); return false;
}
void Plugins::closeWindow (const String& id) { const juce::ScopedLock sl (Running::get().lock); for (auto* g : Running::get().all) if (g->owner == this && g->id == id) g->closeWindow(); }
void Plugins::closeAll() { const juce::ScopedLock sl (Running::get().lock); for (auto* g : Running::get().all) if (g->owner == this) g->closeWindow(); }
String Plugins::condition (Processor* live)
{
    if (live == nullptr) return "Not loaded";
    const auto* g = dynamic_cast<Guest*> (live); if (g == nullptr) return {};
    if (g->stopped()) return "Failed too often, so it is off";
    if (g->hangs()) return "Does not answer";
    if (! g->usable()) return g->comesBack() ? "Is being started again" : "Has crashed and is off";
    return {};
}
bool Plugins::isOff (Processor* live) { auto* g = dynamic_cast<Guest*> (live); return g != nullptr && g->stopped(); }
void Plugins::startAgain (Processor* live) { if (auto* g = dynamic_cast<Guest*> (live)) g->startAgain(); }
String Plugins::stateOf (Processor* live) { auto* g = dynamic_cast<Guest*> (live); return g ? g->settings() : String(); }
} // namespace yosegi
