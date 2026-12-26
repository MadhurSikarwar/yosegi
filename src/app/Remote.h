#pragma once
#include "core/Engine.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <set>

namespace yosegi
{
/** A plugin that runs, in Yosegi or in a process of its own. */
class Guest : public Processor
{
public:
    /** False once it has failed, or while it hangs. */
    virtual bool usable() const = 0;
    /** True while it does not come back. Whoever waits for it waits forever. */
    virtual bool hangs() const { return false; }
    /** What is wrong with one that is not usable, to be read after its name. */
    virtual String trouble() const = 0;
    /** Its settings as they are now. False when it does not give them. Message thread. */
    virtual bool settings (juce::MemoryBlock&) = 0;
    /** Ends what is left of one that has failed. Message thread. */
    virtual void letGo() {}
    /** The number of the process that it has for itself, or 0. */
    virtual int processId() const { return 0; }
    /** Blocks that it has not answered in time. */
    virtual int late() const { return 0; }
    String name, lastState; bool told = false;
};
/** All plugins that run, in every engine. Each is in here from the end of its constructor to the start of its destructor. */
struct Running { juce::CriticalSection lock; std::set<Guest*> all; static Running& get() { static Running r; return r; } void add (Guest* g) { const juce::ScopedLock sl (lock); all.insert (g); } void remove (Guest* g) { const juce::ScopedLock sl (lock); all.erase (g); } };

/** Starts a plugin in this process. Null when it does not start, with the reason, to be read after its name. In Plugins.cpp. */
std::unique_ptr<Guest> startHere (juce::AudioPluginFormatManager&, const juce::PluginDescription&, const juce::MemoryBlock& state, double sr, String& problem);
/** Starts an effect in a process of its own, and waits until it is there. One that is `patient` is for work that nobody listens to while it is done: it waits for each block, and throws with the name of the plugin when none comes any more. */
std::unique_ptr<Guest> startApart (const juce::PluginDescription&, const juce::MemoryBlock& state, double sr, bool patient, String& problem);
/** How long a block of the sound card lasts, in seconds. A plugin has half of that for its answer. */
inline std::atomic<double> deviceBlock { 0.01 };

/** What the other process does: runs one plugin for as long as Yosegi wants it. Has to be followed by the message loop. The second argument names the handles that it was given. */
constexpr const char* pluginHostSwitch = "--plugin-host";
void hostPlugin (const String& handles);
} // namespace yosegi
