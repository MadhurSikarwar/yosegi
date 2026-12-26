#include <juce_audio_utils/juce_audio_utils.h>
#include <windows.h>

/** What the tests want of this plugin, at once and in every process that it runs in: a word for something to go wrong, and a delay. It lies in memory that they share with it, under the name in YOSEGI_TEST_PLUGIN_ROOM. */
struct Room { char word[16]; std::atomic<int> delay; };
static const Room* room() { static const Room* const r = [] { char name[80] {}; HANDLE h = GetEnvironmentVariableA ("YOSEGI_TEST_PLUGIN_ROOM", name, sizeof (name)) > 0 ? OpenFileMappingA (FILE_MAP_READ, FALSE, name) : nullptr; return h ? static_cast<const Room*> (MapViewOfFile (h, FILE_MAP_READ, 0, 0, sizeof (Room))) : nullptr; }(); return r; }
/** "load", "state", "play" and "window" crash there, "hang" does not come back until the word is gone, "slow" takes 8 ms for a block, "nan" gives out what is no sound, "loud" crashes most of a second after the level was turned all the way up, and "deaf" stops the thread that has the window. */
static bool fault (const char* where) { return room() != nullptr && std::strncmp (room()->word, where, 16) == 0; }
static void crash() { volatile int* nowhere = nullptr; *nowhere = 1; }

struct Tester;
/** One colour, and a click sets the first control to where it was: 0 on the left, 1 on the right. */
struct Panel : juce::AudioProcessorEditor { explicit Panel (juce::AudioProcessor& p) : AudioProcessorEditor (p) { if (fault ("window")) crash(); setSize (400, 200); } void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff2266cc)); } void mouseDown (const juce::MouseEvent& e) override { if (fault ("deaf")) while (fault ("deaf")) juce::Thread::sleep (20); auto* q = processor.getParameters()[0]; q->beginChangeGesture(); q->setValueNotifyingHost (juce::jlimit (0.f, 1.f, (float) e.x / (float) getWidth())); q->endChangeGesture(); } };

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
    void sound (juce::AudioBuffer<float>& b, juce::MidiBuffer& m, float g)
    {
        b.clear(); auto next = m.cbegin(); for (int i = 0; i < b.getNumSamples(); ++i) { for (; next != m.cend() && (*next).samplePosition <= i; ++next) { const auto e = (*next).getMessage(); if (e.isNoteOn()) { held[e.getNoteNumber()] = e.getFloatVelocity(); phase[e.getNoteNumber()] = 0; } else if (e.isNoteOff()) held[e.getNoteNumber()] = 0; else if (e.isAllNotesOff()) std::fill (std::begin (held), std::end (held), 0.f); } float s = 0; for (int k = 0; k < 128; ++k) if (held[k] > 0) { s += held[k] * (float) std::sin (phase[k]); phase[k] += juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz (k) / getSampleRate(); } for (int c = 0; c < b.getNumChannels(); ++c) b.setSample (c, i, s * g); }
    }
    void quiet() { std::fill (std::begin (held), std::end (held), 0.f); } void settle (bool) {} float held[128] {}; double phase[128] {};
   #else
    Tester() : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())) { begin(); }
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainInputChannelSet() == juce::AudioChannelSet::stereo(); }
    bool acceptsMidi() const override { return false; }
    void sound (juce::AudioBuffer<float>& b, juce::MidiBuffer&, float g) { settle (false); for (int i = 0; i < b.getNumSamples(); ++i) { for (int c = 0; c < 2; ++c) { const float old = line.getSample (c, at); line.setSample (c, at, b.getSample (c, i) * g); b.setSample (c, i, old); } at = (at + 1) % delay; } }
    void quiet() { line.clear(); at = 0; }
    /** Takes the delay that the tests want. */
    void settle (bool always) { const int want = room() != nullptr && room()->delay > 0 ? std::min (room()->delay.load(), 48000) : 100; if (want == delay && ! always) return; delay = want; line.setSize (2, delay, false, false, true); quiet(); setLatencySamples (delay); }
    juce::AudioBuffer<float> line { 2, 48000 }; int at = 0, delay = 100;
   #endif
    void begin() { addParameter (gain = new juce::AudioParameterFloat ({ "gain", 1 }, "Gain", -24, 0, -12)); if (fault ("load")) crash(); }
    const juce::String getName() const override { return productName; }
    void prepareToPlay (double, int) override { settle (true); quiet(); }
    void releaseResources() override {} void reset() override { quiet(); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { if (fault ("play")) crash(); while (fault ("hang")) juce::Thread::sleep (20); if (fault ("slow")) Sleep (8); if (fault ("loud") && gain->get() > -1) { if (++loud > 300) crash(); } else loud = 0; sound (b, m, juce::Decibels::decibelsToGain (gain->get())); if (fault ("nan")) { b.setSample (0, 0, NAN); b.setSample (1, b.getNumSamples() / 2, INFINITY); b.setSample (0, b.getNumSamples() - 1, 1e30f); } }
    juce::AudioProcessorEditor* createEditor() override { return new Panel (*this); }
    bool hasEditor() const override { return true; } bool producesMidi() const override { return false; } double getTailLengthSeconds() const override { return 0; } int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram (int) override {} const juce::String getProgramName (int) override { return {}; } void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& m) override { juce::MemoryOutputStream (m, false).writeFloat (gain->get()); }
    void setStateInformation (const void* d, int n) override { if (fault ("state")) crash(); *gain = juce::MemoryInputStream (d, (size_t) n, false).readFloat(); }
    juce::AudioParameterFloat* gain = nullptr; int loud = 0;
};
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Tester; }
