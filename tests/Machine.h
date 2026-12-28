#pragma once
#include "core/System.h"

/** Everything that tests ask of the system itself, so that they are the same on Windows, Linux and macOS. In machine.cpp. */
namespace yosegi::test
{
/** Sets something for this program and those that it starts. */
void setEnv (const char* name, const juce::String& value);
/** A command for the system's own shell, which is cmd.exe on Windows. */
juce::StringArray shell (const juce::String& onWindows_, const juce::String& elsewhere);
/** Says a line every second for so long, in a program that another one has started. */
juce::StringArray talker (int seconds);
/** Says nothing for so long. */
juce::StringArray sleeper (int seconds);
/** A program of the system that does little and ends. */
juce::File harmless();

/** Whether the FFmpeg here can write this. Yosegi's own one reads more kinds than it writes. */
bool ffmpegWrites (const char* encoder);
/** Seven seconds of a film in VP8 without any sound, which was made before, for when it cannot be written here. */
juce::File madeBefore();

/** Another program: this one, started again with these arguments. It does not belong to the group of this one, so that it can be ended the hard way. */
class Child
{
public:
    explicit Child (const juce::StringArray& args); ~Child();
    /** What it returned, or -1 when it has not ended in time. */
    int wait (int ms = 60000); void end();

private:
    void* process = nullptr; int id = 0, code = -1; JUCE_DECLARE_NON_COPYABLE (Child)
};
/** The number of this program. */ int ownId();
bool alive (int id);
/** How many programs this one has started that are still there and whose names begin like this, without the guard (see System.h). */
int childrenNamed (const juce::String& start);

/** Has a file open so that nobody else can replace it. Only Windows knows such a thing. */
struct HeldFile { explicit HeldFile (const juce::File&, bool others = true /* may still read it */); ~HeldFile(); void* h = nullptr; };
/** Has a file open for writing, and lets others do what they want. */
struct Writing { explicit Writing (const juce::File&); ~Writing(); void* h = nullptr; };
/** Writes into the file as it lies there, while others may read it. */
bool writeInto (const juce::File&, const juce::String& text);

/** Nobody can make, change or remove files in the folder while this lives. `made` is only about new ones. */
class Locked
{
public:
    enum What { newOnes, everything }; Locked (const juce::File&, What); ~Locked() { end(); } void end();
    /** False for an account that may do everything anyway. */
    bool works() const;

private:
    const juce::File d; const What what; bool over = false; int was = 0;
};

/** How many files and other things of the system this program has open, and how much memory it has for itself. */
int openThings(); juce::int64 memoryTaken();
/** Whether this program has loaded a file with this name as a part of itself, such as a plugin. */
bool moduleLoaded (const juce::String& name);
/** Another name for the same file: a second entry for it, or a link that leads to it. False without the right to that. */
bool makeLink (const juce::File& name, const juce::File& to, bool hard);
/** Ends a program the hard way and waits until it is gone, or lets it stand still. */
bool endHard (int id); void holdStill (int id, bool);
/** Memory with a name, which all programs see that know it. */
void* sharedRoom (const juce::String& name, size_t bytes, bool make);
/** How many threads this program has. */ int threadsNow();
/** Seconds that the processors have worked for this program, or for this thread. */
double workOfProgram(); double workOfThread();
/** This thread goes before all others, or no longer does. */
void goFirst (bool = true);
} // namespace yosegi::test
