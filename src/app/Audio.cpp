#include "Audio.h"
#include "core/Patience.h"

namespace yosegi
{
static juce::File setupFile() { return Folders::home().getChildFile ("audio.xml"); }

Audio::Audio (Plugins& p) : Thread ("Yosegi read-ahead"), plugins (p), eng (std::make_unique<Engine> (48000, &p)), play (std::make_unique<Player> (*eng)) { for (auto& f : feed) f.resize (1 << 16); arriving.ensureSize (1 << 14); performance.messages.reserve (1 << 16); disk.startThread(); startThread(); }
Audio::~Audio() { stopRecording(); devices.removeMidiInputDeviceCallback ({}, &keys); devices.removeAudioCallback (this); devices.closeAudioDevice(); stopThread (2000); disk.stopThread (2000); }

String Audio::open()
{
    const auto xml = juce::parseXML (setupFile()); auto e = devices.initialise (0, 2, xml.get(), true); if (devices.getCurrentAudioDevice() == nullptr && e.isEmpty()) e = "No sound output was found"; devices.addAudioCallback (this); keys.reset (48000); for (auto& d : juce::MidiInput::getAvailableDevices()) devices.setMidiInputDeviceEnabled (d.identifier, true); devices.addMidiInputDeviceCallback ({}, &keys); return e;
}
void Audio::saveSetup() { if (auto x = devices.createStateXml()) x->writeTo (setupFile()); }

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
        /* The one who reads ahead may wait for a slow disk. The sound card must not wait for that as well, so its lock is taken last. */ { const std::lock_guard g (prefetchLock); const juce::ScopedLock sl (devices.getAudioCallbackLock()); n->level = play->level.load(); eng.swap (e); play.swap (n); projectRate = p.sampleRate; fed = 0; held = -1; previewOn = false; reference.reset(); referenceOn = false; for (auto& r : resample) r.reset(); } n.reset(); e.reset();
    }
    eng->setProject (p); play->setLoop (p.loop && (! rec || loopTakes), p.loopStart, p.loopEnd); anyMonitor = std::any_of (p.tracks.begin(), p.tracks.end(), [] (auto& t) { return t->monitor || (playsNotes (*t) && t->armed); }); { const auto* k = p.track (keyboardTrack); keyboardListens = k && playsNotes (*k); } eng->midiHash = Engine::hash (keyboardTrack); updateMonitoring(); if (auto next = std::make_shared<const TempoMap> (p); ! (*next == *tempo)) { const juce::ScopedLock sl (devices.getAudioCallbackLock()); tempo.swap (next); }
}

int64 Audio::deviceLatency() const { auto* d = devices.getCurrentAudioDevice(); return d ? (int64) (d->getOutputLatencyInSamples() * projectRate / deviceRate) : 0; }

void Audio::setKeyboardTrack (const String& id, bool listens) { keyboardTrack = id; eng->midiHash = Engine::hash (id); keyboardListens = listens; updateMonitoring(); }
void Audio::note (int pitch, int velocity) { auto m = velocity > 0 ? juce::MidiMessage::noteOn (1, pitch, (juce::uint8) velocity) : juce::MidiMessage::noteOff (1, pitch); m.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001); keys.addMessageToQueue (m); }
Audio::Performance Audio::takePerformance() { Performance p; p.messages.reserve (performance.messages.capacity()); { const juce::ScopedLock sl (devices.getAudioCallbackLock()); p.messages.swap (performance.messages); p.start = performance.start; p.end = performance.end; } return p; }

void Audio::preview (const Source& s, int64 from, int64 to) { auto f = PcmFile::open (s); if (! f) return; play->stop(); const auto frames = f->frames; /* the file before is closed after the lock is gone */ const juce::ScopedLock sl (devices.getAudioCallbackLock()); previewFile.swap (f); previewEnd = to < 0 ? frames : std::min (to, frames); previewPos = previewFrom = std::clamp<int64> (from, 0, previewEnd); previewOn = true; }
void Audio::forgetPreview() { decltype (previewFile) old; const juce::ScopedLock sl (devices.getAudioCallbackLock()); previewOn = false; previewFile.swap (old); }

bool Audio::startRecording (const Project& p, const juce::File& folder)
{
    auto* d = devices.getCurrentAudioDevice(); if (d == nullptr || rec) return false; const int inputs = d->getActiveInputChannels().countNumberOfSetBits(); std::vector<Writer> w; folder.createDirectory(); juce::WavAudioFormat wav; const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S");
    for (auto& t : p.tracks)
    {
        if (! t->armed || t->kind != Track::Kind::audio || t->input >= inputs) continue; const bool stereo = t->stereoInput && t->input + 1 < inputs; const auto f = folder.getNonexistentChildFile (juce::File::createLegalFileName (t->name + " " + stamp), ".wav"); std::unique_ptr<juce::OutputStream> o = f.createOutputStream(); if (! o) continue;
        if (auto wr = wav.createWriterFor (o, juce::AudioFormatWriterOptions{}.withSampleRate (deviceRate).withNumChannels (stereo ? 2 : 1).withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint))) w.push_back ({ { t->id, f, 0 }, t->input, stereo, std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (wr.release(), disk, 1 << 17) });
    }
    const bool notes = std::any_of (p.tracks.begin(), p.tracks.end(), [] (auto& t) { return t->armed && playsNotes (*t); }); if (w.empty() && ! notes) return false; const juce::ScopedLock sl (devices.getAudioCallbackLock()); writers = std::move (w); recKnown = false; dropped = 0; recNotes = notes; performance.messages.clear(); performance.start = performance.end = 0; rec = true; return true;
}

std::vector<Audio::Take> Audio::stopRecording()
{
    if (! rec) return {}; std::vector<Writer> w; { const juce::ScopedLock sl (devices.getAudioCallbackLock()); rec = false; w.swap (writers); } std::vector<Take> takes; auto* d = devices.getCurrentAudioDevice(); const int64 late = d ? (int64) ((d->getOutputLatencyInSamples() + d->getInputLatencyInSamples()) * projectRate / deviceRate) : 0;
    // The player hears a frame one output latency after it is rendered and reaches us one input latency later.
    for (auto& x : w)
    {
        x.out.reset(); if (! recKnown) { x.take.file.deleteFile(); continue; } x.take.start = recStart - late;
        // A full disk shows only in the length of the finished file.
        juce::WavAudioFormat wav; auto in = x.take.file.createInputStream(); const std::unique_ptr<juce::AudioFormatReader> r (in ? wav.createReaderFor (in.release(), true) : nullptr); const int64 whole = x.tape.total - x.tape.owed; x.take.lost = (double) (x.tape.lost + std::max<int64> (0, whole - (r ? r->lengthInSamples : 0))) / deviceRate; takes.push_back (x.take);
    } return takes;
}

void Audio::audioDeviceAboutToStart (juce::AudioIODevice* d) { deviceRate = d->getCurrentSampleRate(); deviceBlock = std::max (32, d->getCurrentBufferSizeSamples()) / std::max (1.0, deviceRate.load()); keys.reset (deviceRate); fed = 0; held = -1; for (auto& r : resample) r.reset(); const int ch = juce::jlimit (1, 32, d->getActiveInputChannels().countNumberOfSetBits()); mic.setSize (ch, 1 << 15); heardMic.setSize (ch, (int) feed[0].size()); }

/** Brings what the microphones hear to the rate of the project: `n` new samples come in, and `want` go to the mix. */
const float* const* Audio::hearInput (const float* const* in, int channels, int n, int want)
{
    // The mix is not asked for exactly as much as arrives in each block, so a few samples of silence go first.
    if (held < 0) { held = (int) std::ceil (8 * deviceRate / projectRate) + 8; mic.clear(); for (auto& b : bring) b.reset(); } if (held + n > mic.getNumSamples() || want > heardMic.getNumSamples()) { held = -1; return nullptr; }
    int used = 0; for (int c = 0; c < channels; ++c) { mic.copyFrom (c, held, in[c], n); if (want > 0) used = bring[(size_t) c].process (deviceRate / projectRate, mic.getReadPointer (c), heardMic.getWritePointer (c), want, held + n, 0); } held += n - used;
    for (int c = 0; c < channels; ++c) std::memmove (mic.getWritePointer (c), mic.getReadPointer (c) + used, (size_t) held * sizeof (float)); return heardMic.getArrayOfReadPointers();
}

void Audio::setReference (const Source* s, double gainDb, bool on)
{
    if (s != nullptr) { auto f = PcmFile::open (*s); const juce::ScopedLock sl (devices.getAudioCallbackLock()); reference.swap (f); } referenceGain = dbToGain (gainDb); referenceOn = on && reference;
}

void Audio::click (float* L, float* R)
{
    if (clickPhase >= 0.03) return;
    const float v = (float) (0.35 * std::exp (-clickPhase * 160) * std::sin (2 * pi * clickHz * clickPhase)); *L += v; *R += v; clickPhase += 1 / projectRate;
}

void Audio::render (float* L, float* R, int n, Engine::Input in)
{
    if (const int64 left = counting; left > 0)
    {
        const int m = (int) std::min<int64> (n, left); play->render (L, R, m, in); const double beat = countBeat;
        for (int i = 0; i < m; ++i) { const double before = (double) (left - i), k = std::ceil (before / beat); if (k * beat - before < 1) { clickPhase = 0; const int bar = countBar; clickHz = (int64) k % bar == 0 ? 1600 : 1050; } click (L + i, R + i); }
        auto expected = left; if (! counting.compare_exchange_strong (expected, left - m)) return; if (left > m) return;
        play->play(); if (m == n) return; const float* shifted[32]; Engine::Input rest { shifted, std::min (in.count, 32), in.midi, in.midiCount, in.midiBase + m }; for (int c = 0; c < rest.count; ++c) shifted[c] = in.channels[c] + m; render (L + m, R + m, n - m, rest); return;
    }
    const int64 at = std::min (play->heard(), play->outputFrame()); const bool rolling = play->playing(); play->render (L, R, n, in);
    referenceMix.target = referenceOn && rolling ? 1 : 0;
    if (reference && (referenceMix.target > 0 || referenceMix.cur > 0))
    {
        // The mix keeps running underneath, so switching back and forth stays in time.
        float a[kBlock], b[kBlock]; const double g = referenceGain;
        for (int i = 0; i < n; i += kBlock)
        {
            const int m = std::min (kBlock, n - i); reference->read ((at + i) % std::max<int64> (1, reference->frames), m, a, b); const double d = referenceMix.step (m, projectRate, 0.01); double k = referenceMix.cur;
            for (int j = 0; j < m; ++j) { k += d; a[j] = (float) (a[j] * g); b[j] = (float) (b[j] * g); L[i + j] += (float) ((a[j] - L[i + j]) * k); R[i + j] += (float) ((b[j] - R[i + j]) * k); } referenceMix.finish (d, k); referenceTap.add (a, b, m);
        }
    }
    else referenceMix.cur = 0;
    if (mono) for (int i = 0; i < n; ++i) L[i] = R[i] = (L[i] + R[i]) * 0.5f;
    stereo.add (L, R, n, projectRate);
    if (previewOn && previewFile) { float a[256], b[256]; for (int i = 0; i < n; i += 256) { const int m = std::min (256, n - i); const int64 now = previewPos; previewFile->read (now, m, a, b); for (int k = 0; k < m; ++k) { /* a stretch begins and ends softly, so that it adds no clicks of its own */ float g = 1; if (previewFrom > 0) g = std::min (g, (float) (now + k - previewFrom) / 240); if (previewEnd < previewFile->frames) g = std::min (g, std::max (0.f, (float) (previewEnd - now - k) / 240)); L[i + k] += a[k] * g; R[i + k] += b[k] * g; } previewPos = now + m; } if (previewPos >= previewEnd) previewOn = false; }
    if (metronome && rolling && ! tempo->empty())
    {
        // Clicks fall on the lines of the grid that start in this block, or in the few milliseconds before it.
        for (int i = 0; i < n; ++i)
        {
            const double f = (double) (at + i); const auto& part = tempo->at (f); const double beats = (f - (double) part.start) / part.beat, whole = std::floor (beats);
            if ((beats - whole) * part.beat < 1 && f > -1) { clickPhase = 0; const auto k = (int64) whole % part.perBar; clickHz = k == 0 ? 1600 : 1050; } click (L + i, R + i);
        }
    }
}

void Audio::audioDeviceIOCallbackWithContext (const float* const* in, int nIn, float* const* out, int nOut, int n, const juce::AudioIODeviceCallbackContext&)
{
    Patience::begin();
    for (int c = 0; c < std::min (nIn, (int) inputPeaks.size()); ++c) { float m = inputPeaks[(size_t) c] * 0.9f; for (int i = 0; i < n; ++i) m = std::max (m, std::abs (in[c][i])); inputPeaks[(size_t) c] = m; }
    // What was played on a keyboard since the last block. The collector hands it over one block late, spread as it was played.
    arriving.clear(); keys.removeNextBlockOfMessages (arriving, n); liveCount = 0; const double perSample = projectRate / deviceRate; for (const auto m : arriving) { const auto* d = m.data; const int status = d[0] & 0xf0; if (status < 0x80 || status == 0xc0 || status == 0xf0 || m.numBytes < 2 || liveCount == (int) live.size()) continue; if (status == 0x90) ++keysPlayed; live[(size_t) liveCount++] = { (int) (m.samplePosition * perSample), (juce::uint8) status, d[1], (juce::uint8) (m.numBytes > 2 ? d[2] : 0) }; }
    if (rec && recNotes && play->playing())
    {
        // Someone who plays along hears the song one output latency late, so their notes belong that much earlier.
        auto* dev = devices.getCurrentAudioDevice(); const auto now = play->outputFrame() - (int64) ((n + (dev ? dev->getOutputLatencyInSamples() : 0)) * perSample); if (performance.end == 0) performance.start = std::max<int64> (0, now); performance.end = std::max<int64> (1, now + (int64) (n * perSample));
        for (int i = 0; i < liveCount; ++i) if (performance.messages.size() < performance.messages.capacity()) performance.messages.push_back ({ now + live[(size_t) i].offset, live[(size_t) i].status, live[(size_t) i].a, live[(size_t) i].b });
    }
    if (rec && play->playing()) { if (! recKnown) { recKnown = true; recStart = play->outputFrame() - (deviceRate == projectRate ? 0 : fed + (int) juce::WindowedSincInterpolator::getBaseLatency()); } for (auto& w : writers) if (w.input < nIn) { const float* ch[] { in[w.input], w.stereo && w.input + 1 < nIn ? in[w.input + 1] : in[w.input] }; w.tape.add ([&w] (const float* const* x, int k) { return w.out->write (x, k); }, ch, n); if (w.tape.lost > dropped) dropped = w.tape.lost; } }
    if (nOut == 0) return; float *L = out[0], *R = nOut > 1 ? out[1] : feed[1].data();
    if (deviceRate == projectRate) { for (int i = 0; i < n;) { const int m = std::min (n - i, 4096); const float* shifted[32]; Engine::Input part { shifted, std::min (nIn, 32), live.data(), liveCount, i }; for (int c = 0; c < part.count; ++c) shifted[c] = in[c] + i; render (L + i, nOut > 1 ? R + i : R, m, part); if (nOut == 1) for (int k = 0; k < m; ++k) L[i + k] = (L[i + k] + R[k]) * 0.5f; i += m; } }
    else
    {
        // The sound card runs at another rate than the project, so the mix is converted on the way out.
        // A long block at a low rate can need more than there is room for, so it is made in pieces.
        const double ratio = projectRate / deviceRate; const int most = std::max (1, (int) ((double) feed[0].size() / 2 / ratio)); for (int done = 0; done < n;)
        {
            const int m = std::min (n - done, most), want = (int) std::ceil (m * ratio) + 4, open = play->monitoring ? std::min ({ nIn, mic.getNumChannels(), 32 }) : 0; const float* const* mics = nullptr; const float* from[32]; for (int c = 0; c < open; ++c) from[c] = in[c] + done; if (open > 0) mics = hearInput (from, open, m, std::max (0, want - fed)); else held = -1;
            if (want > fed) { for (int i = 0; i < liveCount; ++i) live[(size_t) i].offset = std::min (live[(size_t) i].offset, want - fed - 1); render (feed[0].data() + fed, feed[1].data() + fed, want - fed, { mics, mics ? open : 0, live.data(), liveCount, 0 }); if (nOut == 1) for (int i = fed; i < want; ++i) feed[0][(size_t) i] = (feed[0][(size_t) i] + feed[1][(size_t) i]) * 0.5f; fed = want; liveCount = 0; }
            const int used = resample[0].process (ratio, feed[0].data(), L + done, m); if (nOut > 1) resample[1].process (ratio, feed[1].data(), R + done, m); fed = std::max (0, fed - used); for (auto& f : feed) std::memmove (f.data(), f.data() + used, (size_t) fed * sizeof (float)); done += m;
        }
    }
    for (int c = 2; c < nOut; ++c) std::fill_n (out[c], n, 0.f);
}

void Audio::run()
{
    while (! threadShouldExit()) { { const std::lock_guard g (prefetchLock); const auto ahead = (int64) (projectRate * 3); const int64 pos = play->playing() ? play->rendering() : play->heard(); eng->prefetch (pos, ahead); } wait (120); }
}
} // namespace yosegi
