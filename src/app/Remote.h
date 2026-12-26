#pragma once
#include "core/Engine.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <set>

namespace yosegi
{
/** What has happened to plugins, in whole sentences, and whether somebody has changed the settings of one in its window. */
struct PluginNews { juce::StringArray said; bool edited = false; };

/** A plugin that runs, in Yosegi or in a process of its own. What is said about threads: what has none said belongs to the message thread, apart from what Processor has for the audio thread. */
class Guest : public Processor
{
public:
    /** False once it has failed, or while it hangs or is being started again. */
    virtual bool usable() const = 0; bool works() const override { return usable(); }
    /** True while it does not come back. Whoever waits for it waits forever. */
    virtual bool hangs() const { return false; }
    /** Its settings as they are now, or the last that it gave, as text for a project. Takes a second at most. */
    virtual String settings() = 0; /** The same without a detour, for the process that the plugin runs in. */ virtual bool state (juce::MemoryBlock&) { return false; }
    /** To be called about twenty times a second. Never waits. */
    virtual void look (PluginNews&) = 0;
    /** Opens its own window or brings it to the front. False when it has none to show now. */
    virtual bool showWindow (const String& title) = 0; virtual void closeWindow() = 0; virtual bool windowOpen() const = 0;
    /** True when it has failed too often and stays off until startAgain. */
    virtual bool stopped() const { return false; } virtual void startAgain() {}
    /** True for one that is started again by itself after it has failed. */
    virtual bool comesBack() const { return false; }
    /** The number of the process that it has for itself, or 0. */
    virtual int processId() const { return 0; }
    /** Blocks that it has not answered in time. */
    virtual int late() const { return 0; }
    /** Hears when somebody moves a control or changes something else in the plugin. On any thread. */
    struct Ear { virtual ~Ear() = default; virtual void moved (int index, float value) = 0; virtual void changed() = 0; }; std::atomic<Ear*> ear { nullptr };
    /** Blocks that had values which are no sound. They have been silenced. */
    std::atomic<juce::uint32> odd { 0 };
    /** Which effect it stands for, what it is called, and who started it and looks after it. */
    String id, name; const void* owner = nullptr;
};
/** All plugins that play, in every engine. Each is in here from the end of its constructor to the start of its destructor. */
struct Running { juce::CriticalSection lock; std::set<Guest*> all; static Running& get() { static Running r; return r; } void add (Guest* g) { const juce::ScopedLock sl (lock); all.insert (g); } void remove (Guest* g) { const juce::ScopedLock sl (lock); all.erase (g); } };

/** Starts a plugin in this process. Null when it does not start, with the reason, to be read after its name. It is told when it works `offline`, for something that nobody listens to while it is made: then one that reads its sounds from the disk waits for them instead of leaving them out. In Plugins.cpp. */
std::unique_ptr<Guest> startHere (juce::AudioPluginFormatManager&, const juce::PluginDescription&, const juce::MemoryBlock& state, double sr, String& problem, bool offline = false);
/** Begins to start a plugin in a process of its own, and does not wait for it. One that is `patient` is for work that nobody listens to while it is done: it waits for each block, and throws with the name of the plugin when none comes any more. Nothing else may be done with it before awaitApart has said that it is there. */
std::unique_ptr<Guest> beginApart (const juce::PluginDescription&, const String& state, double sr, bool patient);
bool awaitApart (Guest&, String& problem);
/** Waits until every process that was told to end has done so, but not longer than this. */
void waitForLeaving (int ms);

/** Whether plugins in processes of their own get one block of the sound card more. Then nobody waits for them, and all of them work at the same time, but each adds that much delay. */
inline std::atomic<bool> oneBlockLater { false };

/** For tests: the timer that ends the waiting for a plugin cannot be made (1), cannot be set (2), or never rings (3). */
inline std::atomic<int> testTimerFault { 0 };

/** What the other process does: runs one plugin for as long as Yosegi wants it. Has to be followed by the message loop. The second argument names the handles that it was given. In PluginHost.cpp. */
constexpr const char* pluginHostSwitch = "--plugin-host";
void hostPlugin (const String& handles);
} // namespace yosegi
