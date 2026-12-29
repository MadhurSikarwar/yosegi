#include "Audio.h"
#include "core/Patience.h"
#include "core/System.h"

namespace yosegi
{
static juce::File setupFile() { return Folders::home().getChildFile ("audio.xml"); }

Audio::Audio (Plugins& p) : Thread ("Yosegi read-ahead"), plugins (p), eng (std::make_unique<Engine> (48000, &p)), play (std::make_unique<Player> (*eng)) { for (auto& f : feed) f.resize (1 << 16); change ([this] (Scene& s) { s.play = play.get(); }); adopt(); /* nobody else is there yet */ disk.startThread(); startThread(); }
Audio::~Audio() { devices.removeChangeListener (this); stopRecording(); devices.removeMidiInputDeviceCallback ({}, &keys); devices.removeAudioCallback (this); devices.closeAudioDevice(); stopThread (2000); disk.stopThread (2000); }

String Audio::open()
{
    const auto xml = juce::parseXML (setupFile()); auto e = devices.initialise (0, 2, xml.get(), true); if (devices.getCurrentAudioDevice() == nullptr && e.isEmpty()) e = "No sound output was found"; devices.addAudioCallback (this); devices.addChangeListener (this); for (auto& d : juce::MidiInput::getAvailableDevices()) devices.setMidiInputDeviceEnabled (d.identifier, true); devices.addMidiInputDeviceCallback ({}, &keys); return e;
}
void Audio::saveSetup() { if (auto x = devices.createStateXml()) x->writeTo (setupFile()); }

/* ---------- a card that goes away ---------- */
void Audio::audioDeviceError (const String& what) { const std::lock_guard g (problemLock); problem = what; }
bool Audio::isThere (const String& name) const { for (auto* t : const_cast<juce::AudioDeviceManager&> (devices).getAvailableDeviceTypes()) for (const bool in : { false, true }) if (t->getDeviceNames (in).contains (name)) return true; return false; }
/** True when somebody has chosen to have no card at all. */
bool Audio::wantsNone() const { const auto x = devices.createStateXml(); return x && x->getStringAttribute ("audioOutputDeviceName").isEmpty() && x->getStringAttribute ("audioInputDeviceName").isEmpty() && x->hasAttribute ("audioOutputDeviceName"); }

void Audio::reopen()
{
    if (working && ! asking()) return; // see watchCard
    const auto chosen = devices.createStateXml(); const int inputs = std::max (0, devices.getAudioDeviceSetup().inputChannels.countNumberOfSetBits());
    devices.closeAudioDevice(); for (auto* t : devices.getAvailableDeviceTypes()) if (t->getTypeName() == devices.getCurrentAudioDeviceType()) t->scanForDevices();
    // First the same card as it was, then whatever Windows has.
    devices.restartLastAudioDevice(); if (devices.getCurrentAudioDevice() == nullptr) devices.initialise (inputs, 2, chosen.get(), true);
}

String Audio::useAgain()
{
    if (lost.setup.outputDeviceName.isEmpty() && lost.setup.inputDeviceName.isEmpty()) return {};
    if (lost.type != devices.getCurrentAudioDeviceType()) devices.setCurrentAudioDeviceType (lost.type, false);
    return devices.setAudioDeviceSetup (lost.setup, true);
}

Audio::CardNews Audio::watchCard()
{
    const auto t = std::max (1u, juce::Time::getMillisecondCounter()); auto* d = devices.getCurrentAudioDevice(); const auto name = d ? d->getName() : String(); const bool changed = std::exchange (listChanged, false); CardNews news;
    if (d != nullptr && asking())
    {
        const bool back = std::exchange (told, false); silentSince = 0; tries = 0;
        if (card.isEmpty() || name == card) { if (good.setup.outputDeviceName.isEmpty() || changed || back) good = { devices.getAudioDeviceSetup(), devices.getCurrentAudioDeviceType() }; card = name; if (back) { news.kind = CardNews::returned; news.wanted = news.now = name; missing = {}; return news; } }
        else
        {
            // Somebody has chosen another one, or the one from before is gone.
            const auto before = std::exchange (card, name); const auto was = std::exchange (good, { devices.getAudioDeviceSetup(), devices.getCurrentAudioDeviceType() }); if (isThere (before)) missing = {}; else { missing = before; lost = was; news.kind = CardNews::another; news.wanted = before; news.now = name; return news; }
        }
        if (changed && missing.isNotEmpty()) { if (missing == name) missing = {}; else if (isThere (missing)) { news.kind = CardNews::there; news.wanted = std::exchange (missing, {}); news.now = name; } }
        return news;
    }
    // The card has asked, and a plugin inside does not come back with an answer. That is no fault of the card, and closing it would wait for that plugin for ever. Plugins are watched by themselves.
    if (working) { silentSince = 0; return news; }
    if (card.isEmpty() || (d == nullptr && wantsNone()))
    {
        // There was none when Yosegi started. The first one that is plugged in is taken.
        silentSince = 0; if (card.isEmpty() && d == nullptr && changed && ! wantsNone()) reopen(); return news;
    }
    if (silentSince == 0) silentSince = t; if (t - silentSince < 2000) return news; // one that is being set up anew is silent for a moment
    if (! std::exchange (told, true)) { news.kind = CardNews::stopped; news.wanted = card; { const std::lock_guard g (problemLock); news.problem = std::exchange (problem, {}); } lastTry = 0; }
    if (lastTry == 0 || t - lastTry > (tries < 15 ? 2000u : 10000u)) { lastTry = t; ++tries; reopen(); } return news;
}

String Audio::openInputs (int count)
{
    if (auto* d = devices.getCurrentAudioDevice(); d && d->getActiveInputChannels().countNumberOfSetBits() >= count) return {};
    auto s = devices.getAudioDeviceSetup(); if (s.inputDeviceName.isEmpty()) if (auto* t = devices.getCurrentDeviceTypeObject()) { const auto names = t->getDeviceNames (true); s.inputDeviceName = names[std::max (0, t->getDefaultDeviceIndex (true))]; } if (s.inputDeviceName.isEmpty()) return "No recording input was found";
    s.useDefaultInputChannels = false; s.inputChannels.setRange (0, std::max (2, count), true); const auto e = devices.setAudioDeviceSetup (s, true); saveSetup(); return e;
}

void Audio::sync (const Project& p)
{
    if (p.sampleRate != (int) projectRate)
    {
        auto e = std::make_unique<Engine> (p.sampleRate, &plugins); auto n = std::make_unique<Player> (*e); plugins.closeAll();
        /* The one who reads ahead may wait for a slow disk. The sound card does not wait for that: it plays the old engine until it takes the new one. */ n->level = play->level.load(); previewWanted = 0; referenceOn = false; { const std::lock_guard g (prefetchLock); eng.swap (e); play.swap (n); projectRate = p.sampleRate; } change ([this] (Scene& s) { s.play = play.get(); s.rate = projectRate; s.preview.reset(); s.reference.reset(); }); settle(); n.reset(); e.reset();
    }
    eng->setProject (p); play->setLoop (p.loop && (! rec || loopTakes), p.loopStart, p.loopEnd); anyMonitor = std::any_of (p.tracks.begin(), p.tracks.end(), [] (auto& t) { return t->monitor || (playsNotes (*t) && t->armed); }); { const auto* k = p.track (keyboardTrack); keyboardListens = k && playsNotes (*k); } eng->midiHash = Engine::hash (keyboardTrack); updateMonitoring(); if (auto next = std::make_shared<const TempoMap> (p); ! (*next == *wanted.tempo)) change ([&] (Scene& s) { s.tempo = next; });
}

const Audio::Scene& Audio::adopt()
{
    return scenes.take ([this] (const Scene& was, const Scene& is) { if (was.play != is.play) { fed = 0; held = -1; for (auto& r : resample) r.reset(); } if (was.previewId != is.previewId) previewPos = is.previewFrom; rate = is.rate; });
}
/** Waits until the sound thread has let go of the scene before, so that files can be closed and engines go. That takes one block. Where nobody asks for sound, it is done here. */
void Audio::settle()
{
    for (const auto from = juce::Time::getMillisecondCounter(); scenes.waiting() && asking() && juce::Time::getMillisecondCounter() - from < 400;) juce::Thread::sleep (1);
    if (scenes.waiting()) { const juce::ScopedLock sl (devices.getAudioCallbackLock()); adopt(); } scenes.collect();
}

int64 Audio::deviceLatency() const { auto* d = devices.getCurrentAudioDevice(); return d ? (int64) (d->getOutputLatencyInSamples() * projectRate / deviceRate) : 0; }

void Audio::setKeyboardTrack (const String& id, bool listens) { keyboardTrack = id; eng->midiHash = Engine::hash (id); keyboardListens = listens; updateMonitoring(); }
void Audio::note (int pitch, int velocity) { auto m = velocity > 0 ? juce::MidiMessage::noteOn (1, pitch, (juce::uint8) velocity) : juce::MidiMessage::noteOff (1, pitch); m.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001); keys.handleIncomingMidiMessage (nullptr, m); }
Audio::Performance Audio::takePerformance() { return std::exchange (performance, {}); }

void Audio::preview (const Source& s, int64 from, int64 to)
{
    auto f = PcmFile::open (s); if (! f) return; play->stop(); previewWanted = 0; const int64 end = to < 0 ? f->frames : std::min (to, f->frames), at = std::clamp<int64> (from, 0, end); const bool other = wanted.preview != nullptr; const int id = ++previews; previewPos = at; change ([&] (Scene& q) { q.preview = f; q.previewEnd = end; q.previewFrom = at; q.previewId = id; }); if (other) settle(); /* the file before is closed now */ previewWanted = id;
}
void Audio::forgetPreview() { previewWanted = 0; if (! wanted.preview) return; change ([] (Scene& s) { s.preview.reset(); }); settle(); }

bool Audio::startRecording (const Project& p, const juce::File& folder)
{
    auto* d = devices.getCurrentAudioDevice(); if (d == nullptr || rec) return false; const int inputs = d->getActiveInputChannels().countNumberOfSetBits(); std::vector<Writer> w; folder.createDirectory(); juce::WavAudioFormat wav; const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S");
    for (auto& t : p.tracks)
    {
        if (! t->armed || t->kind != Track::Kind::audio || t->input >= inputs) continue; const bool stereo = t->stereoInput && t->input + 1 < inputs; const auto f = folder.getNonexistentChildFile (juce::File::createLegalFileName (t->name + " " + stamp), ".wav"); std::unique_ptr<juce::OutputStream> o = f.createOutputStream(); if (! o) continue;
        if (auto wr = wav.createWriterFor (o, juce::AudioFormatWriterOptions{}.withSampleRate (deviceRate).withNumChannels (stereo ? 2 : 1).withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint))) w.push_back ({ { t->id, f, 0 }, t->input, stereo, std::make_unique<DiskWriter> (std::move (wr), disk, 1 << 17) });
    }
    const bool notes = std::any_of (p.tracks.begin(), p.tracks.end(), [] (auto& t) { return t->armed && playsNotes (*t); }); if (w.empty() && ! notes) return false; auto r = std::make_shared<Recorder>(); r->writers = std::move (w); r->notes = notes; r->card = d->getName(); r->rate = deviceRate; r->outDelay = d->getOutputLatencyInSamples(); r->inDelay = d->getInputLatencyInSamples(); if (notes) r->performance.messages.reserve (1 << 16); recKnown = false; cut = false; dropped = 0; performance = {}; change ([&] (Scene& s) { s.recorder = r; }); rec = true; return true;
}

std::vector<Audio::Take> Audio::stopRecording()
{
    if (! rec) return {}; rec = false; std::vector<Writer> w; std::vector<Take> takes; double at = deviceRate; int64 late = 0;
    if (const auto r = std::exchange (wanted.recorder, nullptr)) { change ([] (Scene&) {}); settle(); /* from here on it is ours alone */ w = std::move (r->writers); performance = std::move (r->performance); at = r->rate; late = (int64) ((r->outDelay + r->inDelay) * projectRate / at); }
    // The player hears a frame one output latency after it is rendered and reaches us one input latency later.
    for (auto& x : w)
    {
        x.out.reset(); if (! recKnown) { x.take.file.deleteFile(); continue; } x.take.start = recStart - late;
        // A full disk shows only in the length of the finished file.
        juce::WavAudioFormat wav; auto in = x.take.file.createInputStream(); const std::unique_ptr<juce::AudioFormatReader> r (in ? wav.createReaderFor (in.release(), true) : nullptr); const int64 whole = x.tape.total - x.tape.owed; x.take.lost = (double) (x.tape.lost + std::max<int64> (0, whole - (r ? r->lengthInSamples : 0))) / at; takes.push_back (x.take);
    } return takes;
}

void Audio::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    // A recording goes on over a change of the block size. Another card hears something else, and at another rate the rest of the file would play too fast or too slow. No block is asked for at this moment, so the scene can be read.
    if (rec) if (const auto* r = wanted.recorder.get(); r != nullptr && (r->card != d->getName() || r->rate != d->getCurrentSampleRate())) cut = true;
    deviceRate = d->getCurrentSampleRate(); deviceBlock = std::max (32, d->getCurrentBufferSizeSamples()) / std::max (1.0, deviceRate.load()); outputDelay = d->getOutputLatencyInSamples(); keys.last = 0; fed = 0; held = -1; for (auto& r : resample) r.reset(); const int ch = juce::jlimit (1, 32, d->getActiveInputChannels().countNumberOfSetBits()); mic.setSize (ch, 1 << 15); heardMic.setSize (ch, (int) feed[0].size()); }

/** Brings what the microphones hear to the rate of the project: `n` new samples come in, and `want` go to the mix. */
const float* const* Audio::hearInput (const float* const* in, int channels, int n, int want)
{
    // The mix is not asked for exactly as much as arrives in each block, so a few samples of silence go first.
    if (held < 0) { held = (int) std::ceil (8 * deviceRate / rate) + 8; mic.clear(); for (auto& b : bring) b.reset(); } if (held + n > mic.getNumSamples() || want > heardMic.getNumSamples()) { held = -1; return nullptr; }
    int used = 0; for (int c = 0; c < channels; ++c) { mic.copyFrom (c, held, in[c], n); if (want > 0) { used = bring[(size_t) c].process (deviceRate / rate, mic.getReadPointer (c), heardMic.getWritePointer (c), want, held + n, 0); fullLevel (heardMic.getWritePointer (c), want); } } held += n - used;
    for (int c = 0; c < channels; ++c) std::memmove (mic.getWritePointer (c), mic.getReadPointer (c) + used, (size_t) held * sizeof (float)); return heardMic.getArrayOfReadPointers();
}

void Audio::setReference (const Source* s, double gainDb, bool on)
{
    if (s != nullptr) { auto f = PcmFile::open (*s); if (f != wanted.reference) change ([&] (Scene& q) { q.reference = f; }); } referenceGain = dbToGain (gainDb); referenceOn = on && wanted.reference;
}

void Audio::Keys::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    const int n = m.getRawDataSize(); const auto* d = m.getRawData(); const int status = n > 0 ? d[0] & 0xf0 : 0; if (n < 2 || n > 3 || status < 0x80 || status == 0xc0 || status == 0xf0) return; Key k; k.time = m.getTimeStamp(); k.size = (juce::uint8) n; std::copy_n (d, n, k.data.begin()); push (k);
}
/** What was played on a keyboard since the last block, one block late and spread as it was played. */
void Audio::hearKeys (int n)
{
    liveCount = 0; const double now = juce::Time::getMillisecondCounterHiRes() * 0.001, block = n / deviceRate, since = keys.last > 0 ? now - keys.last : block, span = std::clamp (since, block, 32 * block), out = n * rate / deviceRate; keys.last = now;
    if (keys.lost.exchange (false)) for (int c : { 64, 123 }) live[(size_t) liveCount++] = { 0, 0xb0, (juce::uint8) c, 0 }; // some may have been the end of a note, so all of them end
    KeyQueue::Key k; for (juce::uint32 i = 0; i < KeyQueue::places && liveCount < (int) live.size() && keys.pop (k); ++i) { const auto status = (juce::uint8) (k.data[0] & 0xf0); if (status == 0x90) ++keysPlayed; live[(size_t) liveCount++] = { (int) std::clamp (out * (1 - (now - k.time) / span), 0.0, out - 1), status, k.data[1], k.size > 2 ? k.data[2] : (juce::uint8) 0 }; }
}

void Audio::click (float* L, float* R)
{
    if (clickPhase >= 0.03) return;
    const float v = (float) (0.35 * std::exp (-clickPhase * 160) * std::sin (2 * pi * clickHz * clickPhase)); *L += v; *R += v; clickPhase += 1 / rate;
}

void Audio::render (const Scene& scene, float* L, float* R, int n, Engine::Input in)
{
    auto* const p = scene.play;
    if (const int64 left = counting; left > 0)
    {
        const int m = (int) std::min<int64> (n, left); p->render (L, R, m, in); const double beat = countBeat;
        for (int i = 0; i < m; ++i) { const double before = (double) (left - i), k = std::ceil (before / beat); if (k * beat - before < 1) { clickPhase = 0; const int bar = countBar; clickHz = (int64) k % bar == 0 ? 1600 : 1050; } click (L + i, R + i); }
        auto expected = left; if (! counting.compare_exchange_strong (expected, left - m)) return; if (left > m) return;
        p->play(); if (m == n) return; const float* shifted[32]; auto rest = in; rest.channels = shifted; rest.count = std::min (in.count, 32); rest.midiBase += m; for (int c = 0; c < rest.count; ++c) shifted[c] = in.channels[c] + m; render (scene, L + m, R + m, n - m, rest); return;
    }
    const int64 at = std::min (p->heard(), p->outputFrame()); const bool rolling = p->playing(); p->render (L, R, n, in); const auto* reference = scene.reference.get();
    referenceMix.target = referenceOn && rolling ? 1 : 0;
    if (reference && (referenceMix.target > 0 || referenceMix.cur > 0))
    {
        // The mix keeps running underneath, so switching back and forth stays in time.
        float a[kBlock], b[kBlock]; const double g = referenceGain;
        for (int i = 0; i < n; i += kBlock)
        {
            const int m = std::min (kBlock, n - i); reference->read ((at + i) % std::max<int64> (1, reference->frames), m, a, b); const double d = referenceMix.step (m, rate, 0.01); double k = referenceMix.cur;
            for (int j = 0; j < m; ++j) { k += d; a[j] = (float) (a[j] * g); b[j] = (float) (b[j] * g); L[i + j] += (float) ((a[j] - L[i + j]) * k); R[i + j] += (float) ((b[j] - R[i + j]) * k); } referenceMix.finish (d, k); referenceTap.add (a, b, m);
        }
    }
    else referenceMix.cur = 0;
    if (mono) for (int i = 0; i < n; ++i) L[i] = R[i] = (L[i] + R[i]) * 0.5f;
    stereo.add (L, R, n, rate);
    if (const auto* previewFile = scene.preview.get(); previewFile && previewWanted == scene.previewId && previewEnded != scene.previewId) { const int64 previewFrom = scene.previewFrom, previewEnd = scene.previewEnd; float a[256], b[256]; for (int i = 0; i < n; i += 256) { const int m = std::min (256, n - i); const int64 now = previewPos; previewFile->read (now, m, a, b); for (int k = 0; k < m; ++k) { /* a stretch begins and ends softly, so that it adds no clicks of its own */ float g = 1; if (previewFrom > 0) g = std::min (g, (float) (now + k - previewFrom) / 240); if (previewEnd < previewFile->frames) g = std::min (g, std::max (0.f, (float) (previewEnd - now - k) / 240)); L[i + k] += a[k] * g; R[i + k] += b[k] * g; } previewPos = now + m; } if (previewPos >= previewEnd) previewEnded = scene.previewId; }
    if (metronome && rolling && ! scene.tempo->empty())
    {
        // Clicks fall on the lines of the grid that start in this block, or in the few milliseconds before it.
        for (int i = 0; i < n; ++i)
        {
            const double f = (double) (at + i); const auto& part = scene.tempo->at (f); const double beats = (f - (double) part.start) / part.beat, whole = std::floor (beats);
            if ((beats - whole) * part.beat < 1 && f > -1) { clickPhase = 0; const auto k = (int64) whole % part.perBar; clickHz = k == 0 ? 1600 : 1050; } click (L + i, R + i);
        }
    }
}

void Audio::audioDeviceIOCallbackWithContext (const float* const* in, int nIn, float* const* out, int nOut, int n, const juce::AudioIODeviceCallbackContext&)
{
    const struct Working { std::atomic<bool>& on; explicit Working (std::atomic<bool>& w) : on (w) { on = true; } ~Working() { on = false; } } now_ (working);
    static thread_local bool known = false; if (! known) { known = true; player_ = os::thisThread(); } // each time that a card is opened it brings a new one
    const PatienceBlock time (std::max (32, n) / std::max (1.0, deviceRate.load())); // waiting for plugins ends at one moment, counted from here
    for (int c = 0; c < std::min (nIn, (int) inputPeaks.size()); ++c) { float m = inputPeaks[(size_t) c] * 0.9f; for (int i = 0; i < n; ++i) m = std::max (m, std::abs (in[c][i])); inputPeaks[(size_t) c] = m; }
    const auto& scene = adopt(); auto* const play_ = scene.play; asked = std::max (1u, juce::Time::getMillisecondCounter()); period = (juce::uint32) (1000.0 * n / deviceRate); hearKeys (n); const double perSample = rate / deviceRate; auto* recorder = rec && ! cut ? scene.recorder.get() : nullptr;
    if (recorder && recorder->notes && play_->playing())
    {
        // Someone who plays along hears the song one output latency late, so their notes belong that much earlier.
        auto& performance_ = recorder->performance; const auto now = play_->outputFrame() - (int64) ((n + outputDelay) * perSample); if (performance_.end == 0) performance_.start = std::max<int64> (0, now); performance_.end = std::max<int64> (1, now + (int64) (n * perSample));
        for (int i = 0; i < liveCount; ++i) if (performance_.messages.size() < performance_.messages.capacity()) performance_.messages.push_back ({ now + live[(size_t) i].offset, live[(size_t) i].status, live[(size_t) i].a, live[(size_t) i].b });
    }
    if (recorder && play_->playing()) { if (! recKnown) { recKnown = true; recStart = play_->outputFrame() - (deviceRate == rate ? 0 : fed + (int) juce::WindowedSincInterpolator::getBaseLatency()); } for (auto& w : recorder->writers) if (w.input < nIn) { const float* ch[] { in[w.input], w.stereo && w.input + 1 < nIn ? in[w.input + 1] : in[w.input] }; w.tape.add ([&w] (const float* const* x, int k) { return w.out->write (x, k); }, ch, n); if (w.tape.lost > dropped) dropped = w.tape.lost; } }
    if (nOut == 0) return; float *L = out[0], *R = nOut > 1 ? out[1] : feed[1].data();
    if (deviceRate == rate) { for (int i = 0; i < n;) { const int m = std::min (n - i, 4096); const float* shifted[32]; Engine::Input part { shifted, std::min (nIn, 32), live.data(), liveCount, i, rec.load() }; for (int c = 0; c < part.count; ++c) shifted[c] = in[c] + i; render (scene, L + i, nOut > 1 ? R + i : R, m, part); if (nOut == 1) for (int k = 0; k < m; ++k) L[i + k] = (L[i + k] + R[k]) * 0.5f; i += m; } }
    else
    {
        // The sound card runs at another rate than the project, so the mix is converted on the way out.
        // A long block at a low rate can need more than there is room for, so it is made in pieces.
        const double ratio = rate / deviceRate; const int most = std::max (1, (int) ((double) feed[0].size() / 2 / ratio)); for (int done = 0; done < n;)
        {
            const int m = std::min (n - done, most), want = (int) std::ceil (m * ratio) + 4, open = play_->monitoring ? std::min ({ nIn, mic.getNumChannels(), 32 }) : 0; const float* const* mics = nullptr; const float* from[32]; for (int c = 0; c < open; ++c) from[c] = in[c] + done; if (open > 0) mics = hearInput (from, open, m, std::max (0, want - fed)); else held = -1;
            if (want > fed) { for (int i = 0; i < liveCount; ++i) live[(size_t) i].offset = std::min (live[(size_t) i].offset, want - fed - 1); render (scene, feed[0].data() + fed, feed[1].data() + fed, want - fed, { mics, mics ? open : 0, live.data(), liveCount, 0, rec.load() }); if (nOut == 1) for (int i = fed; i < want; ++i) feed[0][(size_t) i] = (feed[0][(size_t) i] + feed[1][(size_t) i]) * 0.5f; fed = want; liveCount = 0; }
            const int used = resample[0].process (ratio, feed[0].data(), L + done, m); if (nOut > 1) resample[1].process (ratio, feed[1].data(), R + done, m); fullLevel (L + done, m); if (nOut > 1) fullLevel (R + done, m); fed = std::max (0, fed - used); for (auto& f : feed) std::memmove (f.data(), f.data() + used, (size_t) fed * sizeof (float)); done += m;
        }
    }
    for (int c = 2; c < nOut; ++c) std::fill_n (out[c], n, 0.f);
}

void Audio::run()
{
    // JUCE gives the thread of a sound card no rank on Linux. Without one, whatever else is busy makes it wait.
    auto raise = [this] { if (const int t = player_; t != raised) { raised = t; before = os::letPlay (t); } };
    while (! threadShouldExit()) { raise(); { const std::lock_guard g (prefetchLock); const auto ahead = (int64) (projectRate * 3); const int64 pos = play->playing() ? play->rendering() : play->heard(); eng->prefetch (pos, ahead); } wait (120); }
}
} // namespace yosegi
