#pragma once
#include "Jobs.h"
#include "Remote.h"
#include <deque>

namespace yosegi
{
/** VST3 plugins: finding them, running them in the mix graph, showing their windows and keeping their settings.
    A plugin is a program that runs inside Yosegi. So only those are run that somebody let Yosegi find on this computer. A project says which plugin it wants, and what it says about the place of its file is not used.
    One that is faulty should not take Yosegi with it. A second Yosegi, which nobody sees, looks for plugins and starts each of them once with the settings that it is to get. Only what survives that is started here. While it runs, a fault switches it off. docs/PLUGINS.md says what that covers and what it does not. */
class Plugins : public PluginFactory
{
public:
    Plugins();
    ~Plugins() override;
    juce::KnownPluginList known;
    /** Looks through the standard folders, or those given, and returns how many plugins are known then. `refused` gets the files that could not be looked at, with the reason. */
    int scan (const Job&, juce::StringArray* refused = nullptr, const juce::FileSearchPath* folders = nullptr);
    /** Tries the plugins of a project out, before it is opened. What fails is remembered, and create then says why. */
    void tryOut (const Project&, const Job&);
    /** Settings that came out of a running plugin need no trial when they come back. */
    void trust (const std::vector<Effect>&) const;
    std::unique_ptr<Processor> create (const Effect& e, double sr) override { return make (e, sr, false); }
    std::unique_ptr<Processor> createPatient (const Effect& e, double sr) override { return make (e, sr, true); }
    void expect (const std::vector<const Effect*>& e, double sr) override { prepare (e, sr, false); }
    void expectPatient (const std::vector<const Effect*>& e, double sr) override { prepare (e, sr, true); }
    /** Whether plugins that start from now on each get a process of their own. */
    std::atomic<bool> apart { false };
    /** Where one plugin runs, whatever holds for the others. Some need the process of their host, or share one with others of the same maker. And one that is not trusted can get a process for itself while the others stay inside. */
    enum class Place { likeOthers, inside, ownProcess };
    Place placeOf (const Effect&) const; void setPlace (const Effect&, Place);
    /** All plugins that are not like the others, for the settings. They hold for this computer and are in no project. */
    juce::var places() const; void setPlaces (const juce::var&);
    static Effect effectFor (const juce::PluginDescription&);
    /** The plugin on this computer that an effect asks for. Without one, lastError says why. */
    std::optional<juce::PluginDescription> find (const Effect&);
    /** Names of the plugins in a project that are not running. lastError then says why the last of them is not. */
    juce::StringArray missing (const Project&, const Engine&);
    /** Opens or brings forward the plugin's own window. False when it could not be loaded, or lastError says why not. */
    bool showWindow (const Effect&, Processor* live);
    void closeWindow (const String& effectId);
    void closeAll();
    /** How it is doing, in a few words, or nothing while all is well. */
    static String condition (Processor* live);
    /** One that has failed too often stays off until it is started again by hand. */
    static bool isOff (Processor* live); static void startAgain (Processor* live);
    /** The settings of a running plugin. Of one that has failed, those that it had last. */
    static String stateOf (Processor* live);
    /** To be called about twenty times a second: sees to it that plugins which have failed are started again, and says what has happened since it was asked last. */
    PluginNews look();
    /** True while a plugin does not come back. Whoever waits for it waits forever. */
    bool stuck() const;
    String lastError;

private:
    std::unique_ptr<Processor> make (const Effect&, double sr, bool patient); void prepare (const std::vector<const Effect*>&, double sr, bool patient); void beginNext(); juce::AudioPluginFormatManager formats;
    struct Waiting { String id; juce::PluginDescription plugin; String state; double sr; bool patient; }; std::deque<Waiting> waiting; std::map<String, std::unique_ptr<Guest>> begun; // those that the engine is about to ask for
    std::map<String, String> why; // the effects that could not be made
    bool runsApart (const juce::PluginDescription&) const;
    mutable juce::CriticalSection lock; // for what follows. Projects are opened and folders searched on other threads
    std::map<String, bool> exceptions; // plugins that are not like the others, by their identifiers, and whether they get a process of their own
    juce::StringArray stopped; // those that Yosegi did not survive the last time
    mutable juce::StringArray tried; std::map<String, String> bad; // trials that went well, and those that did not, with the reason
    std::optional<juce::PluginDescription> find (const Effect&, String& why) const; bool survives (const juce::PluginDescription&, const Effect&, double sr, String& why, const Job&); void remember (const String& key) const;
    static juce::File listFile() { return Folders::home().getChildFile ("plugins.xml"); } static juce::File loadingFile() { return Folders::home().getChildFile ("plugin-loading.txt"); } static juce::File stoppedFile() { return Folders::home().getChildFile ("plugins-stopped.txt"); } static juce::File triedFile() { return Folders::home().getChildFile ("plugins-tried.txt"); }
};

/** What the second Yosegi does: looks at a plugin, writes down what it saw, and ends. */
constexpr const char* lookAtPluginSwitch = "--look-at-plugin";
int lookAtPlugin (const juce::File& question);
} // namespace yosegi
