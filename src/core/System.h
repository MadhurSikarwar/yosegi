#pragma once
#include "Juce.h"

namespace yosegi
{
/** What a program gets besides its arguments. */
struct ProcessNeeds { std::vector<void*> handles; /* that it inherits, which they have to allow. It talks through those, so what it prints goes nowhere */ juce::int64 memory = 0; /* the most that it may take, in bytes */ int programs = 0; /* how many there may be at a time, itself included. 0 for no limit */ };

/** A program running without a window, together with every program it starts. Its output can be read as it arrives, and unlike juce::ChildProcess it can be held for a while. No shell is involved. */
class Process
{
public:
    /** The first argument is the full path of the program. It runs in its own folder. */
    explicit Process (const juce::StringArray& args, const ProcessNeeds& = {});
    /** Ends the program, and whatever it started, if any of it still runs. */
    ~Process();
    bool started() const { return process != nullptr; }
    /** Why it did not start. notContained means that Windows would not promise that the program and all it starts can be ended, so it was not started. */
    enum class Failure { none, notFound, notStarted, notContained }; Failure failure() const { return why; }
    /** For tests: the group cannot be made (1), not be set up (2), or does not hold the program (3). */
    static inline std::atomic<int> testFault { 0 };
    /** Waits up to `ms` for output. Returns the bytes read, 0 when there were none in time, and -1 once the program has ended and everything is read. */
    int read (char* to, int size, int ms);
    void hold (bool);
    /** Ends the program with all it started, and waits until they have let go of their files. */
    void kill();
    /** How many programs belong to this one, itself included. */
    int members() const;
    /** What Windows knows them by. */
    std::vector<int> ids() const;
    /** Waits for the end. A program that does not come to one counts as failed. */
    juce::uint32 exitCode (int ms);
    /** For waiting until it ends, together with other things. */
    void* handle() const { return process; }

private:
    void* process = nullptr; void* pipe = nullptr; void* group = nullptr; std::vector<void*> held; Failure why = Failure::notStarted;
    JUCE_DECLARE_NON_COPYABLE (Process)
};

/** SHA-256, with the instructions that the processor has for it. */
class Sha256
{
public:
    Sha256(); ~Sha256(); void add (const void*, size_t); /** 64 digits. Nothing can be added after that. */ juce::String text();

private:
    void* hash = nullptr; JUCE_DECLARE_NON_COPYABLE (Sha256)
};
/** Keeps a file as it is: others may read it, and it may be replaced or renamed, but nobody can write into it. */
struct FileGuard { explicit FileGuard (const juce::File&, bool mayBeReplaced = true /* or renamed, or deleted */); ~FileGuard(); void* handle = nullptr; juce::uint32 error = 0; JUCE_DECLARE_NON_COPYABLE (FileGuard) };
/** Held by whoever is saving a file, among all programs and computers that ask for it. */
struct SaveLock { SaveLock (const juce::File& target, int ms); ~SaveLock(); void* handle = nullptr; juce::uint32 error = 0; JUCE_DECLARE_NON_COPYABLE (SaveLock) };

/** Reads all of a file as it is at one moment. JUCE asks for its size by name, so a file that is replaced meanwhile would be cut off. Returns 0, or what Windows says is wrong; 223 (too large) above `most` bytes. */
juce::uint32 readWhole (const juce::File&, juce::MemoryBlock&, juce::int64 most);
/** Gives a file its final name, and fails when something with that name is already there. */
bool moveToNew (const juce::File& from, const juce::File& to);
/** Puts a finished file in the place of another in one step, so that there is always a whole one, whenever the program or the computer stops. Tries again while a virus scanner or a cloud folder holds it. Returns 0, or what Windows says is wrong. */
juce::uint32 moveOver (const juce::File& from, const juce::File& to, int tries = 5);
/** Gives a finished file a name that nothing else has: "name.ext", "name (2).ext" and so on. Returns no file when none can be made in that folder. */
juce::File moveToFree (const juce::File& from, const juce::File& folder, const juce::String& name, const juce::String& ext);
/** What an error of Windows about a file means, in words. */
juce::String fileProblem (juce::uint32 error);
juce::uint32 lastFileError();
} // namespace yosegi
