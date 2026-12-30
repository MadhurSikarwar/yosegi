#include <juce_audio_utils/juce_audio_utils.h>
#if JUCE_WINDOWS
 #include <windows.h>
#else
 #include <fcntl.h>
 #include <sys/mman.h>
 #include <unistd.h>
#endif

/** What the host said about the song when it asked for a block, and the first sample that it gave with that. */
struct Told { juce::int64 frame, bars; double seconds, bpm, beat, bar, loopStart, loopEnd; int perBar, known /* one bit for each of these that it gave at all */, plays, records, loops, offline, frames; float heard; };
/** What the tests want of this plugin, at once and in every process that it runs in: a word for something to do or to go wrong, and a delay. What it was told lies there as well. It is memory that they share with it, under the name in YOSEGI_TEST_PLUGIN_ROOM. */
struct Room { char word[16]; std::atomic<int> delay, count; Told told[8192]; };
static Room* room()
{
    // It is let go of when the plugin is unloaded, so that the tests can tell what Yosegi loses from what this one does.
    static const struct Look
    {
        Room* r = nullptr;
       #if JUCE_WINDOWS
        Look() { char name[80] {}; if (GetEnvironmentVariableA ("YOSEGI_TEST_PLUGIN_ROOM", name, sizeof (name)) == 0) return; if (HANDLE h = OpenFileMappingA (FILE_MAP_READ | FILE_MAP_WRITE, FALSE, name)) { r = static_cast<Room*> (MapViewOfFile (h, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof (Room))); CloseHandle (h); } }
        ~Look() { if (r) UnmapViewOfFile (r); }
       #else
        Look() { const char* name = std::getenv ("YOSEGI_TEST_PLUGIN_ROOM"); const int fd = name ? shm_open (("/" + std::string (name).substr (0, 29)).c_str(), O_RDWR, 0600) : -1; if (fd < 0) return; auto* p = mmap (nullptr, sizeof (Room), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); close (fd); if (p != MAP_FAILED) r = static_cast<Room*> (p); }
        ~Look() { if (r) munmap (r, sizeof (Room)); }
       #endif
    } look; return look.r;
}
/** "load", "state", "play" and "window" crash there, "hang" does not come back until the word is gone, "slow" takes 8 ms for a block, "nan" gives out what is no sound, "loud" crashes most of a second after the level was turned all the way up, and "deaf" stops the thread that has the window. These work: "tell" writes down what the host says about the song, "rhythm" lets the first half of each beat through, "echo" holds the sound back by one beat, and with "arp" the instrument plays the notes that are held one after the other, each for a sixteenth. */
static bool fault (const char* where) { return room() != nullptr && std::strncmp (room()->word, where, 16) == 0; }
static void crash() { volatile int* nowhere = nullptr; *nowhere = 1; }

/** Where the song is, as the host says it, and as the plugin counts on from there within a block. */
struct Song
{
    explicit Song (juce::AudioPlayHead* h, double sr) { if (h != nullptr) p = h->getPosition(); rate = sr; }
    double bpm() const { return p ? p->getBpm().orFallback (0) : 0; }
    double beat (int i) const { return (p ? p->getPpqPosition().orFallback (0) : 0) + i * bpm() / (60 * rate); }
    juce::Optional<juce::AudioPlayHead::PositionInfo> p; double rate;
};
static void write (const Song& s, bool offline, const juce::AudioBuffer<float>& b)
{
    const int at = room()->count.fetch_add (1); if (at >= 8192) return; auto& t = room()->told[at]; t = {}; t.frame = -1000000; if (! s.p) return; const auto& p = *s.p; auto take = [&t] (int bit, auto from, auto& to) { if (from.hasValue()) { t.known |= 1 << bit; to = *from; } };
    take (0, p.getTimeInSamples(), t.frame); take (1, p.getTimeInSeconds(), t.seconds); take (2, p.getBpm(), t.bpm); take (3, p.getPpqPosition(), t.beat); take (4, p.getPpqPositionOfLastBarStart(), t.bar); take (5, p.getBarCount(), t.bars);
    if (const auto q = p.getTimeSignature()) { t.known |= 1 << 6; t.perBar = q->numerator; } if (const auto l = p.getLoopPoints()) { t.known |= 1 << 7; t.loopStart = l->ppqStart; t.loopEnd = l->ppqEnd; }
    t.plays = p.getIsPlaying(); t.records = p.getIsRecording(); t.loops = p.getIsLooping(); t.offline = offline; t.frames = b.getNumSamples(); t.heard = b.getSample (0, 0);
}

struct Tester;
/** One colour, and a click sets the first control to where it was: 0 on the left, 1 on the right. */
struct Panel : juce::AudioProcessorEditor { explicit Panel (juce::AudioProcessor& p) : AudioProcessorEditor (p) { if (fault ("window")) crash(); setSize (400, 200); } /* Many wait here for their sound thread, so that it does not use a window that is gone. */ ~Panel() override { const juce::ScopedLock sl (processor.getCallbackLock()); } void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff2266cc)); } void mouseDown (const juce::MouseEvent& e) override { if (fault ("deaf")) while (fault ("deaf")) juce::Thread::sleep (20); auto* q = processor.getParameters()[0]; q->beginChangeGesture(); q->setValueNotifyingHost (juce::jlimit (0.f, 1.f, (float) e.x / (float) getWidth())); q->endChangeGesture(); } };

#if JucePlugin_IsSynth
constexpr const char* productName = "Test Synth";
#else
constexpr const char* productName = "Test Attenuator";
#endif
/** The effect lowers the level by 12 dB and has 100 samples of delay. The instrument plays a sine for each note. */
struct Tester : juce::AudioProcessor
{
   #if JucePlugin_IsSynth
    Tester() : AudioProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo())) { begin(); }
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    bool acceptsMidi() const override { return true; }
    /** The held note whose turn it is at this beat. */
    int turn (double beat) const { int n = 0; for (float h : held) n += h > 0; if (n == 0) return -1; int left = (int) ((juce::int64) std::floor (beat * 4) % n + n) % n; for (int k = 0; k < 128; ++k) if (held[k] > 0 && left-- == 0) return k; return -1; }
    void sound (juce::AudioBuffer<float>& b, juce::MidiBuffer& m, float g)
    {
        const bool arp = fault ("arp"); const Song song (arp ? getPlayHead() : nullptr, getSampleRate());
        b.clear(); auto next = m.cbegin(); for (int i = 0; i < b.getNumSamples(); ++i) { for (; next != m.cend() && (*next).samplePosition <= i; ++next) { const auto e = (*next).getMessage(); if (e.isNoteOn()) { held[e.getNoteNumber()] = e.getFloatVelocity(); phase[e.getNoteNumber()] = 0; } else if (e.isNoteOff()) held[e.getNoteNumber()] = 0; else if (e.isAllNotesOff()) std::fill (std::begin (held), std::end (held), 0.f); } const int only = arp ? turn (song.beat (i)) : -1; float s = 0; for (int k = 0; k < 128; ++k) if (held[k] > 0 && (! arp || k == only)) { s += held[k] * (float) std::sin (phase[k]); phase[k] += juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz (k) / getSampleRate(); } for (int c = 0; c < b.getNumChannels(); ++c) b.setSample (c, i, s * g); }
    }
    void quiet() { std::fill (std::begin (held), std::end (held), 0.f); } void settle (bool) {} float held[128] {}; double phase[128] {};
   #else
    Tester() : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())) { begin(); }
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainInputChannelSet() == juce::AudioChannelSet::stereo(); }
    bool acceptsMidi() const override { return false; }
    void sound (juce::AudioBuffer<float>& b, juce::MidiBuffer&, float g)
    {
        if (fault ("rhythm")) { const Song song (getPlayHead(), getSampleRate()); for (int i = 0; i < b.getNumSamples(); ++i) if (const auto x = song.beat (i); x - std::floor (x) >= 0.5) for (int c = 0; c < 2; ++c) b.setSample (c, i, 0); }
        if (fault ("echo")) { const Song song (getPlayHead(), getSampleRate()); const int back = song.bpm() > 0 ? juce::jlimit (1, 191999, juce::roundToInt (getSampleRate() * 60 / song.bpm())) : 1; for (int i = 0; i < b.getNumSamples(); ++i, ++written) for (int c = 0; c < 2; ++c) { past.setSample (c, (int) (written % 192000), b.getSample (c, i)); b.setSample (c, i, past.getSample (c, (int) ((written + 192000 - back) % 192000))); } }
        settle (false); for (int i = 0; i < b.getNumSamples(); ++i) { for (int c = 0; c < 2; ++c) { const float old = line.getSample (c, at); line.setSample (c, at, b.getSample (c, i) * g); b.setSample (c, i, old); } at = (at + 1) % delay; } }
    void quiet() { line.clear(); past.clear(); at = 0; }
    /** Takes the delay that the tests want. */
    void settle (bool always) { const int want = room() != nullptr && room()->delay > 0 ? std::min (room()->delay.load(), 48000) : 100; if (want == delay && ! always) return; delay = want; line.setSize (2, delay, false, false, true); quiet(); setLatencySamples (delay); }
    juce::AudioBuffer<float> line { 2, 48000 }, past { 2, 192000 }; juce::int64 written = 0; int at = 0, delay = 100;
   #endif
    void begin() { addParameter (gain = new juce::AudioParameterFloat ({ "gain", 1 }, "Gain", -24, 0, -12)); if (fault ("load")) crash(); }
    const juce::String getName() const override { return productName; }
    void prepareToPlay (double, int) override { settle (true); quiet(); }
    void releaseResources() override {} void reset() override { quiet(); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { if (fault ("tell")) write (Song (getPlayHead(), getSampleRate()), isNonRealtime(), b); if (fault ("play")) crash(); while (fault ("hang")) juce::Thread::sleep (20); if (fault ("slow")) juce::Thread::sleep (8); if (fault ("loud") && gain->get() > -1) { if (++loud > 300) crash(); } else loud = 0; sound (b, m, juce::Decibels::decibelsToGain (gain->get())); if (fault ("nan")) { b.setSample (0, 0, NAN); b.setSample (1, b.getNumSamples() / 2, INFINITY); b.setSample (0, b.getNumSamples() - 1, 1e30f); } }
    juce::AudioProcessorEditor* createEditor() override { return new Panel (*this); }
    bool hasEditor() const override { return true; } bool producesMidi() const override { return false; } double getTailLengthSeconds() const override { return 0; } int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram (int) override {} const juce::String getProgramName (int) override { return {}; } void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& m) override { juce::MemoryOutputStream (m, false).writeFloat (gain->get()); }
    void setStateInformation (const void* d, int n) override { if (fault ("state")) crash(); *gain = juce::MemoryInputStream (d, (size_t) n, false).readFloat(); }
    juce::AudioParameterFloat* gain = nullptr; int loud = 0;
};
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Tester; }
