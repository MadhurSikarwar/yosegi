// The sound card's side of the program (src/app/Audio.cpp) and its background jobs (src/app/Jobs.h), as they are, while everything
// that somebody can do happens at random moments. What is not real: the card, plugins, and the window that would ask for all this.
#include "Audio.h"
#include "calm.h"
#include <cstdio>

using namespace yosegi;

/** Waits for nothing, a moment or a little longer, so that the threads meet at other places each time. */
struct Dice { std::minstd_rand r; explicit Dice (unsigned s) : r (s) {} int of (int n) { return (int) (r() % (unsigned) n); } void rest() { switch (of (8)) { case 0: std::this_thread::yield(); break; case 1: std::this_thread::sleep_for (std::chrono::microseconds (of (300))); break; case 2: std::this_thread::sleep_for (std::chrono::milliseconds (of (4))); break; default: break; } } };
static std::atomic<int64> blocks { 0 }, odd { 0 }; static int64 all = 0; static std::atomic<int> size { 480 }; static std::atomic<unsigned> seed { 1 };

struct Card : juce::AudioIODevice, juce::Thread
{
    Card() : AudioIODevice ("Card", "Test"), Thread ("card") {} ~Card() override { close(); } double rate = 48000; int block = 480; bool opened = false; juce::BigInteger ins, outs; juce::AudioIODeviceCallback* client = nullptr;
    juce::StringArray getOutputChannelNames() override { return { "L", "R" }; } juce::StringArray getInputChannelNames() override { return { "1", "2" }; } juce::Array<double> getAvailableSampleRates() override { return { 44100, 48000, 96000 }; } juce::Array<int> getAvailableBufferSizes() override { return { 64, 128, 480, 2048 }; } int getDefaultBufferSize() override { return 480; }
    String open (const juce::BigInteger& i, const juce::BigInteger& o, double r, int b) override { stop(); ins = i; outs = o; rate = r > 0 ? r : 48000; block = b > 0 ? b : size.load(); opened = true; return {}; } void close() override { stop(); opened = false; } bool isOpen() override { return opened; } bool isPlaying() override { return client != nullptr; } String getLastError() override { return {}; }
    void start (juce::AudioIODeviceCallback* c) override { stop(); client = c; if (c) { c->audioDeviceAboutToStart (this); startThread(); } } void stop() override { stopThread (20000); if (auto* c = std::exchange (client, nullptr)) c->audioDeviceStopped(); }
    int getCurrentBufferSizeSamples() override { return block; } double getCurrentSampleRate() override { return rate; } int getCurrentBitDepth() override { return 32; } juce::BigInteger getActiveOutputChannels() const override { return outs; } juce::BigInteger getActiveInputChannels() const override { return ins; } int getOutputLatencyInSamples() override { return 600; } int getInputLatencyInSamples() override { return 300; }
    void run() override
    {
        Dice d (++seed); std::vector<float> L ((size_t) block), R (L), I (L); for (size_t i = 0; i < I.size(); ++i) I[i] = 0.2f * (float) std::sin ((double) i * 0.1); const float* in[] { I.data(), I.data() }; float* out[] { L.data(), R.data() };
        // As fast as it can and no faster than a real card would be allowed to be, which is about ten times too fast.
        while (! threadShouldExit()) { { const calm::Inside watched; client->audioDeviceIOCallbackWithContext (in, ins.countNumberOfSetBits(), out, 2, block, {}); } for (auto* x : out) for (int i = 0; i < block; ++i) odd += ! (std::abs (x[i]) < 30); ++blocks; std::this_thread::sleep_for (std::chrono::microseconds ((int) (1e5 * block / rate) + d.of (200))); }
    }
};
struct Cards : juce::AudioIODeviceType { Cards() : AudioIODeviceType ("Test") {} void scanForDevices() override {} juce::StringArray getDeviceNames (bool) const override { return { "Card" }; } int getDefaultDeviceIndex (bool) const override { return 0; } int getIndexOfDevice (juce::AudioIODevice* d, bool) const override { return d ? 0 : -1; } bool hasSeparateInputsAndOutputs() const override { return true; } juce::AudioIODevice* createDevice (const String&, const String&) override { return new Card; } };

static Source tone (const juce::File& f, int64 frames, int channels, double hz) { PcmWriter w (f); std::vector<float> x ((size_t) (frames * channels)); for (int64 i = 0; i < frames; ++i) for (int c = 0; c < channels; ++c) x[(size_t) (i * channels + c)] = 0.2f * (float) std::sin (2 * pi * hz * (double) i / 48000 + c); w.write (x.data(), (int64) x.size()); w.finish(); return { f.getFullPathName(), frames, channels }; }
static int broken = 0; static void need (bool ok, const char* what) { if (! ok) { ++broken; std::printf ("FAILED: %s\n", what); } }

static void sound (int seconds, unsigned first, const juce::File& dir)
{
    seed = first; Dice d (first * 77 + 1); const auto a = tone (dir.getChildFile ("a.f32"), 48000 * 6, 2, 220), b = tone (dir.getChildFile ("b.f32"), 48000 * 2, 1, 330), other = tone (dir.getChildFile ("c.f32"), 48000 * 3, 2, 440);
    Project p; p.bpm = 120; auto clipOf = [] (const Source& s, int64 at) { Clip c; c.id = newId(); c.source = c.dry = s; c.start = at; c.length = s.frames; return c; }; auto t = makeTrack ("one", 0); t.id = "one"; t.clips = { clipOf (a, 0) }; t.effects = { makeEffect (FxType::eq), makeEffect (FxType::compressor) }; t.armed = true; t.monitor = true; p.add (std::move (t)); auto u = makeTrack ("two", 1); u.id = "two"; u.clips = { clipOf (b, 24000) }; p.add (std::move (u));
    auto keys = makeTrack ("keys", 2); keys.id = "keys"; keys.kind = Track::Kind::instrument; keys.effects = { makeEffect (FxType::synth) }; p.add (std::move (keys));
    Plugins none; Audio audio (none); audio.devices.addAudioDeviceType (std::make_unique<Cards>()); need (audio.open().isEmpty(), "the card opens"); need (audio.openInputs (2).isEmpty(), "with inputs"); audio.sync (p); audio.setKeyboardTrack ("keys", true); std::atomic<bool> done { false };
    // Two keyboards.
    std::vector<std::thread> hands; for (int k = 0; k < 2; ++k) hands.emplace_back ([&, k] { Dice e (first * 13 + (unsigned) k); while (! done) { const int n = 48 + e.of (24); audio.note (n, 90); e.rest(); audio.note (n, 0); std::this_thread::sleep_for (std::chrono::microseconds (200 + e.of (2000))); } });
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds (seconds); int rounds = 0, takes = 0, notes = 0, cards = 0; double sum = 0; std::vector<float> seen (4096); juce::MessageManager& loop = *juce::MessageManager::getInstance(); audio.player().play();
    while (std::chrono::steady_clock::now() < end)
    {
        ++rounds; d.rest(); switch (d.of (18))
        {
            case 0: p.edit ("one")->volumeDb = -d.of (12); audio.sync (p); break;
            case 1: p.bpm = 60 + d.of (120); audio.sync (p); break;
            case 2: if (d.of (6) == 0 && ! audio.recording()) { p.sampleRate = p.sampleRate == 48000 ? 44100 : 48000; audio.sync (p); if (d.of (3)) audio.player().play(); } break;
            case 3: audio.preview (d.of (2) ? other : b, d.of (3) ? 0 : 20000, d.of (3) ? -1 : 30000 + d.of (9000)); break;
            case 4: audio.stopPreview(); break;
            case 5: audio.forgetPreview(); break;
            case 6: audio.setReference (d.of (4) ? &other : &a, -d.of (6), d.of (2) == 0); break;
            case 7: if (! audio.recording()) { if (audio.startRecording (p, dir)) audio.player().play(); } break;
            case 8: case 9: if (audio.recording()) { for (auto& x : audio.stopRecording()) { ++takes; juce::WavAudioFormat wav; auto in = x.file.createInputStream(); const std::unique_ptr<juce::AudioFormatReader> r (in ? wav.createReaderFor (in.release(), true) : nullptr); need (r != nullptr && r->lengthInSamples > 0, "a take can be read"); x.file.deleteFile(); } notes += (int) audio.takePerformance().messages.size(); } break;
            case 10: audio.countIn (9600, 4800, 4); break;
            case 11: audio.cancelCount(); audio.metronome = d.of (2) == 0; audio.mono = d.of (4) == 0; break;
            case 12: audio.restartLoudness(); break;
            case 13: audio.player().seek (d.of (48000 * 6)); if (d.of (3)) audio.player().play(); else audio.player().stop(); break;
            case 14: if (d.of (8) == 0) { auto s = audio.devices.getAudioDeviceSetup(); const int sizes[] { 64, 128, 480, 2048 }; const double rates[] { 44100, 48000, 96000 }; s.bufferSize = sizes[d.of (4)]; s.sampleRate = rates[d.of (3)]; need (audio.devices.setAudioDeviceSetup (s, true).isEmpty(), "the card opens again"); ++cards; } break;
            case 15: audio.setKeyboardTrack (d.of (2) ? "keys" : "one", d.of (2) == 0); break;
            case 16: p.edit ("one")->armed = d.of (4) != 0; p.edit ("keys")->armed = d.of (2) == 0; p.loop = d.of (2) == 0; p.loopStart = d.of (48000); p.loopEnd = p.loopStart + 500 + d.of (48000); audio.sync (p); break;
            default: audio.engine().masterTap.latest (seen.data(), (int) seen.size()); audio.referenceTap.latest (seen.data(), 512); audio.stereo.latest (seen.data(), seen.data() + 2048, 2048); sum += seen[9] + audio.inputLevel (0) + (double) audio.previewFrame() + (double) audio.heard() + audio.beatsLeft() + (audio.previewing() ? 1 : 0) + (double) audio.lostFrames(); break;
        }
        if (rounds % 16 == 0) loop.runDispatchLoopUntil (1);
    }
    done = true; for (auto& h : hands) h.join(); audio.stopRecording(); std::printf ("sound, from %u: %lld blocks, %d rounds of changes, %d takes, %d notes recorded, the card opened %d times, %lld samples that are no numbers (%d)\n", first, (long long) (all += blocks.load(), blocks.exchange (0)), rounds, takes, notes, cards, (long long) odd.load(), std::isfinite (sum)); need (odd == 0, "only numbers come out");
}

static void jobs (int seconds, unsigned first)
{
    // Hundreds of them, in every lane, stopped and held at random, and in the end thrown away with those that still run.
    Dice d (first); const auto end = std::chrono::steady_clock::now() + std::chrono::seconds (seconds); juce::MessageManager& loop = *juce::MessageManager::getInstance(); int started = 0, finished = 0, stopped = 0, failed = 0, lives = 0; std::atomic<int> running { 0 };
    while (std::chrono::steady_clock::now() < end)
    {
        ++lives; Jobs q; int here = 0, back = 0; q.onError = [&] (const String&) { ++failed; ++back; }; double sum = 0; for (int k = 0; k < 40; ++k)
        {
            ++started; ++here; const auto lane = (Jobs::Lane) d.of (4); const unsigned s = (unsigned) started * 31u; auto held = std::make_shared<std::vector<int>> (1000, k);
            auto job = q.start ("job " + String (k), [s, held, &running] (const Job& j) { ++running; struct Out { std::atomic<int>& n; ~Out() { --n; } } out { running }; Dice e (s); int64 sum_ = 0; for (int i = 0; i < 20; ++i) { j.check(); j.update (i / 20.0, "step " + String (i)); sum_ += (*held)[(size_t) i]; e.rest(); if (e.of (200) == 0) throw std::runtime_error ("went wrong"); } return std::pair (sum_, held); }, [&, held] (const std::pair<int64, std::shared_ptr<std::vector<int>>>& r) { ++finished; ++back; need (r.first == 20 * (*held)[0], "the result of a job"); }, lane, d.of (2) ? std::function<void (const String&)> ([&] (const String& e) { ++back; ++(e.isEmpty() ? stopped : failed); }) : std::function<void (const String&)>());
            if (d.of (6) == 0) job->paused = true; if (d.of (5) == 0) q.cancel (job->id); if (d.of (3) == 0) loop.runDispatchLoopUntil (1); for (auto& x : q.active) { sum += x->progress; sum += x->message().length(); if (d.of (4) == 0) x->paused = false; }
        }
        for (auto& x : q.active) x->paused = false; if (d.of (3) == 0) continue; /* thrown away as they are */ const auto wait = std::chrono::steady_clock::now(); while (! q.active.empty() && std::chrono::steady_clock::now() - wait < std::chrono::seconds (60)) loop.runDispatchLoopUntil (2); need (q.active.empty(), "all jobs come to an end"); need (back <= here && std::isfinite (sum), "nobody hears of a job twice");
    }
    loop.runDispatchLoopUntil (20); need (running == 0, "nothing runs on"); std::printf ("jobs, from %u: %d started in %d queues, %d finished, %d stopped, %d failed\n", first, started, lives, finished, stopped, failed);
}

int main (int argc, char** argv)
{
    const int seconds = argc > 1 ? std::atoi (argv[1]) : 20; juce::ScopedJuceInitialiser_GUI init; const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("yosegi-race-" + newId()); dir.createDirectory(); setenv ("YOSEGI_HOME", dir.getChildFile ("home").getFullPathName().toRawUTF8(), 1);
    for (unsigned k = 1; k <= 3; ++k) { sound (std::max (1, seconds / 5), k, dir); jobs (std::max (1, seconds / 10), k); } dir.deleteRecursively();
   #if YOSEGI_CALM
    // JUCE's AudioDeviceManager holds a lock of its own around each block, and enlarges a buffer in the first block after a card was opened with longer ones. Of Yosegi's own there has to be nothing at all.
    for (const bool ours : { true, false }) { std::printf ("%s asked on the thread of the sound card, in %lld blocks:", ours ? "Yosegi" : "JUCE", (long long) all); for (int k = 0; k < calm::kinds; ++k) std::printf (" %s %ld", calm::name ((calm::Kind) k), calm::count ((calm::Kind) k, ours)); std::printf ("\n"); }
    need (calm::works(), "the watch itself works"); for (int k = 0; k < calm::kinds; ++k) need (calm::count ((calm::Kind) k) == 0, calm::name ((calm::Kind) k)); for (auto k : { calm::waiting, calm::file, calm::thread }) need (calm::count (k, false) == 0, "nor of JUCE"); need (calm::count (calm::memory, false) < 100, "JUCE's memory only when a card is opened");
   #endif
    std::printf ("%s\n", broken ? "something went wrong" : "all of it went well"); return broken ? 1 : 0;
}
