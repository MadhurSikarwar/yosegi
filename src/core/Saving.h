#pragma once
#include "Juce.h"

/** Writing a file so that there is always a whole one of it, and putting things right when that was broken off. docs/ARCHITECTURE.md lists the steps of a save and what lies on the disk after each. */
namespace yosegi
{
/** What became of a file whose last save was broken off while the old version lay aside. */
struct Recovery
{
    enum class State
    {
        notNeeded, // the file is where it belongs, or there never was one
        done,      // the version that lay aside has its name back
        failed     // it lies aside and could not get its name back. Nothing was changed, and nothing may be saved over that
    };
    State state = State::notNeeded;
    juce::File version;     // when it failed: where the newest version lies
    juce::uint32 error = 0; // and what Windows said
    explicit operator bool() const { return state == State::done; }
    /** When it failed: what happened, where the version is, and what to do. */
    juce::String problem (const juce::File& target) const;
};
/** Gives a file its name back, when a program ended while that was aside. Of several versions the newest whole one gets it, and the others stay where they are until the next save gives them names of their own. Waits for somebody who is saving the file right now, unless whoever asks holds the lock for that already. */
Recovery putBack (const juce::File& target, bool locked = false);
/** True when the file is not there, but a version of it that putBack could bring back. Changes nothing. */
bool liesAside (const juce::File& target);

/** What has to be in a file that is to be replaced: anything, nothing, or what has this contentHash. */
struct Expected { enum Kind { anything, nothing, content } kind = anything; juce::String hash; };

/** How a save went. */
struct Written
{
    bool ok = false;
    juce::String problem;          // why not
    bool conflict = false;         // because the file is not what was expected. It was left alone
    bool backup = true;            // false when the version before did not become the backup
    juce::String hash;             // the contentHash of what was written
    juce::File other;              // where the version of somebody else is now
    std::vector<juce::File> kept;  // versions from before that would otherwise be nowhere, and have names of their own now
    juce::File survivor;           // when it failed and the version before could not get its name back: where that lies. putBack can bring it back
    explicit operator bool() const { return ok; }
};
/** Writes a file so that the old one stays whole until the new one is complete, on the disk and read back. With an expected content, nothing that somebody else puts there is ever replaced unseen. For that the old file lies beside its name for less than a millisecond (replaceHeld). The version before can be kept in `backup`.
    What is there is compared with what was `expected` while nobody else can save or write into it. If it is something else, nothing is written, or with `keepOther` it gets a name of its own first.
    No version is deleted before its content is known to be somewhere else. */
Written writeSafely (const juce::File& target, const juce::String& text, const juce::File& backup = {}, int tries = 5, const Expected& = {}, bool keepOther = false);
} // namespace yosegi
