#include <juce_audio_utils/juce_audio_utils.h>
#include <windows.h>

/** Goes wrong where the tests say, at once and in every process that it runs in: "load", "state", "play" or "hang". The word is in memory that they share with it, under the name in YOSEGI_TEST_PLUGIN_ROOM. */
static bool fault (const char* where) { static const char* const said = [] { char name[80] {}; HANDLE h = GetEnvironmentVariableA ("YOSEGI_TEST_PLUGIN_ROOM", name, sizeof (name)) > 0 ? OpenFileMappingA (FILE_MAP_READ, FALSE, name) : nullptr; return h ? static_cast<const char*> (MapViewOfFile (h, FILE_MAP_READ, 0, 0, 16)) : nullptr; }(); return said != nullptr && std::strncmp (said, where, 16) == 0; }
static void crash() { volatile int* nowhere = nullptr; *nowhere = 1; }

/** Lowers the level by 12 dB and reports 100 samples of delay. */
class Attenuator : public juce::AudioProcessor
{
public:
    Attenuator() : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())) { addParameter (gain = new juce::AudioParameterFloat ({ "gain", 1 }, "Gain", -24, 0, -12)); if (fault ("load")) crash(); }
    const juce::String getName() const override { return "Test Attenuator"; }
    void prepareToPlay (double, int) override { setLatencySamples (delay); line.setSize (2, delay); line.clear(); at = 0; }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainInputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override { if (fault ("play")) crash(); while (fault ("hang")) juce::Thread::sleep (20); const float g = juce::Decibels::decibelsToGain (gain->get()); for (int i = 0; i < b.getNumSamples(); ++i) { for (int c = 0; c < 2; ++c) { const float old = line.getSample (c, at); line.setSample (c, at, b.getSample (c, i) * g); b.setSample (c, i, old); } at = (at + 1) % delay; } }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override { return true; } bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; } double getTailLengthSeconds() const override { return 0; } int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram (int) override {} const juce::String getProgramName (int) override { return {}; } void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& m) override { juce::MemoryOutputStream (m, false).writeFloat (gain->get()); }
    void setStateInformation (const void* d, int n) override { if (fault ("state")) crash(); *gain = juce::MemoryInputStream (d, (size_t) n, false).readFloat(); }

private:
    static constexpr int delay = 100; juce::AudioParameterFloat* gain; juce::AudioBuffer<float> line; int at = 0;
};
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Attenuator; }
