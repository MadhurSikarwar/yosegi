#pragma once
#include "Juce.h"
#include <atomic>
#include <functional>

namespace yosegi
{
/** Everything that Yosegi asks of the system itself. System.cpp has it for Windows, and SystemPosix.cpp for Linux and macOS. Nothing else includes the headers of a system. */
#if defined (_WIN32)
inline constexpr bool onWindows = true, onMac = false;
#elif defined (__APPLE__)
inline constexpr bool onWindows = false, onMac = true;
#else
inline constexpr bool onWindows = false, onMac = false;
#endif
/** What people call the system that this runs on. */
inline constexpr const char* systemName = onWindows ? "Windows" : onMac ? "macOS" : "Linux";
/** How the file of a program is called: with .exe on Windows. */
inline juce::String programFile (const juce::String& name) { return onWindows ? name + ".exe" : name; }

/** What two processes talk through, and what a thread waits for. */
namespace os
{
/** Belongs to the system: a HANDLE on Windows, and elsewhere the number of an open file with a note of what it is. */
using Handle = void*;
void close (Handle);
/** Something with two ends: one for here, and one for the program that is started next. That one may do no more with it than it has to, and gets it through ProcessNeeds::handles. Both are null when the system has none. */
struct Ends { Handle here = nullptr, there = nullptr; };
/** Memory that both see. */
Ends memory (size_t bytes); void* look (Handle, size_t bytes); void lookAway (void*, size_t bytes);
/** Signals that are given from here, or from there. Each wakes one wait, and one that nobody waits for is kept. */
Ends signalFromHere(); Ends signalFromThere(); /** One for the threads of this program. */ Handle signal(); void give (Handle);
/** Pipes that are written from here, or from there. */
Ends pipeFromHere (int room); Ends pipeFromThere (int room);
/** Writes all of it, and waits for that. */
bool put (Handle, const void*, size_t); /** Waits until there is something. Returns how much it was, and 0 at the end. */ int get (Handle, void*, int most); /** The same without waiting: 0 when there is nothing now. */ int getNow (Handle, void*, int most);
/** An exact clock that rings once, or null if there is none. ring says after how many seconds, and returns false when it cannot be set. */
Handle clock(); bool ring (Handle, double after);
/** Waits until one of them has something to say: a signal, a clock that rings, a process that has ended. Says which one, or -1 when that takes longer. With less than nothing for the time it waits for ever. */
int wait (const Handle*, int count, int ms); inline bool wait (Handle h, int ms) { return wait (&h, 1, ms) == 0; }
/** How a handle is called on the command line of the program that gets it. */
juce::String nameOf (Handle); Handle named (const juce::String&);
/** The number that people see in a list of all processes. */
int idOf (Handle process);
/** Lets the window of another process come to the front. */
void letToFront (Handle process);
/** Ends this program at once. Nothing is put away. */
[[noreturn]] void endNow (int code);
/** From now on this program ends without a message when it crashes, because nobody is there to read one. */
void crashQuietly();
/** From now on libraries that a plugin asks for by name are not looked for in the current folder. Windows does that, and whoever opens a project by a double click works in the folder of that project, which may come from anybody. */
void forgetCurrentFolder();
/** This thread makes sound that somebody listens to, so it goes before everything else. */
void thisThreadPlays();
/** The number of this thread, for letPlay, and never 0. On Windows all have the same, because JUCE and the driver give the thread of a sound card its rank themselves. */
int thisThread();
/** Lets a thread of this program that makes sound go before everything else. False when the system does not allow that to this user. It may ask another program and take some milliseconds, so it is not for a thread that a sound card waits for. */
bool letPlay (int thread);
/** The small program that ends what Yosegi has started if Yosegi itself is ended the hard way. It stays as long as Yosegi does. 0 when there is none, as always on Windows, which does that itself. */
int guard();
/** Gives the processor a moment, for a loop that watches for something. */
void breathe();
/** Calls something that may crash. A fault in there ends in false instead of the end of the program. What it was doing stays half done. */
bool guarded (void (*f) (void*), void* with);
/** For tests: how many faults it has caught. Where no plugin does anything wrong on purpose there must be none, or something would be wrong and nobody would hear of it. */
inline std::atomic<int> testFaultsCaught { 0 };
} // namespace os

/** Where a program works that reads files of strangers. It gets the files it needs already open, and nothing else: it cannot open any by their names, reaches no network, starts no other program, and has only so much memory. So a file that takes the program over has won very little.
    Windows calls this an AppContainer. It needs no rights that a user does not have. */
class Cage
{
public:
    Cage() = default; ~Cage() { close(); }
    /** Opens a file for the program and returns its number there, or 0. What went wrong is in lastFileError. */
    int read (const juce::File&); int write (const juce::File&, bool onlyNew);
    /** Lets go of the files. The program keeps its own hold on them. */
    void close();
    /** The most that the program may use. A picture of a hundred megapixels takes less than half of it. */
    static constexpr juce::int64 memory = 4LL << 30;
    /** Takes away what Windows keeps for the cage of this user: a name and an empty folder. */
    static bool remove();
    /** Whether this program has made it, because there was none. All copies of Yosegi share one, so nobody else may take it away while they run. */
    static bool madeHere();

private:
    friend class Process; std::vector<void*> files; void* again = nullptr; JUCE_DECLARE_NON_COPYABLE (Cage)
};
/** What a program gets besides its arguments. */
struct ProcessNeeds { std::vector<void*> handles; /* that it inherits, which they have to allow. It talks through those, so what it prints goes nowhere */ juce::int64 memory = 0; /* the most that it may take, in bytes */ int programs = 0; /* how many there may be at a time, itself included. 0 for no limit */ };

/** A program running without a window, together with every program it starts. Its output can be read as it arrives, and unlike juce::ChildProcess it can be held for a while. No shell is involved. */
class Process
{
public:
    /** The first argument is the full path of the program. It runs in its own folder. */
    explicit Process (const juce::StringArray& args, const ProcessNeeds& needs = {}) { start (args, needs, nullptr); }
    /** The same in a cage, or without one if there is none. */
    Process (const juce::StringArray& args, const Cage* cage) { ProcessNeeds n; if (cage) { n.memory = Cage::memory; n.programs = 1; } start (args, n, cage); }
    /** Ends the program, and whatever it started, if any of it still runs. */
    ~Process();
    bool started() const { return process != nullptr; }
    /** Why it did not start. notContained means that Windows would not promise that the program and all it starts can be ended, so it was not started. */
    enum class Failure { none, notFound, notStarted, notContained }; Failure failure() const { return why; } /** Which step it was, and what Windows said, for whoever has to find out more. */ juce::String detail() const { return step.isEmpty() ? step : step + " (" + juce::String (code) + ")"; } juce::uint32 error() const { return code; }
    /** For tests: the group cannot be made (1), not be set up (2), or does not hold the program (3). There is no cage (4). */
    static inline std::atomic<int> testFault { 0 };
    /** For tests: how many starts go wrong like that before it is over, or -1 for all of them. */
    static inline std::atomic<int> testFaultFor { -1 };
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
    /** For os::wait: it speaks when the program has ended. */
    os::Handle handle() const { return process; }

private:
    void start (const juce::StringArray&, const ProcessNeeds&, const Cage*); void* process = nullptr; void* pipe = nullptr; void* group = nullptr; std::vector<void*> held; Failure why = Failure::notStarted; juce::String step; juce::uint32 code = 0; int leader = 0, result = -1; /* only Linux and macOS: the number of the program, and how it ended */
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
/** Removes a file that nobody has under a FileGuard, in this program or another. Windows sees to that by itself. Elsewhere a file can go while somebody plays it, so this asks first. */
bool removeUnused (const juce::File&);
/** The same question for all files of a folder. */
bool unused (const juce::File& folder);
/** A lock with a name, for all threads of all programs of this user. juce::InterProcessLock does not keep the threads of one program apart on Linux and macOS. */
class NamedLock
{
public:
    explicit NamedLock (const juce::String& name); ~NamedLock();
    /** Waits so many milliseconds at most. */
    bool enter (int ms);

private:
    struct Inside; std::unique_ptr<Inside> in; JUCE_DECLARE_NON_COPYABLE (NamedLock)
};
/** Held by whoever is saving a file, among all programs and computers that ask for it. */
struct SaveLock { SaveLock (const juce::File& target, int ms); ~SaveLock(); juce::File name; void* handle = nullptr; juce::uint32 error = 0; JUCE_DECLARE_NON_COPYABLE (SaveLock) };

/** Puts a new file in the place of the one that is held. Returns 0, what Windows says is wrong, or `replacedMeanwhile` when another file has the name by now. Then nothing has changed.
    Windows cannot replace a certain file and no other. In one step, somebody who puts another file here right between looking and replacing loses it, unseen. So where that matters (`surely`), and on drives that know no other way, there are two: the file that is held is moved to `aside`, and the new one takes the free name. Whoever takes that first is not replaced: then this returns `nameIsTaken`, and the old file stays at `aside`. It also stays there when it could not get its name back for another reason, with that as the result. If the program ends between the two, putBack gives the file its name back. */
juce::uint32 replaceHeld (const juce::File& part, const juce::File& target, const FileGuard& held, bool surely, juce::File& aside); constexpr juce::uint32 replacedMeanwhile = 1006, nameIsTaken = 183;
/** How the name of a file ends while it lies aside. Only a save that was broken off leaves one behind. */
constexpr const char* asideEnding = ".before";
/** Files that saving has left beside another: its name, a point, eight letters, and an ending such as ".part". The names are compared here. As a pattern, a name with a comma or a semicolon in it would be several, and could mean a recording of somebody. */
std::vector<juce::File> leftBeside (const juce::File&, const juce::String& ending);
/** For tests: the program ends itself at this step of saving a file (1 to 7), and Windows pretends not to know how to replace a file in one step. */
inline std::atomic<int> testStopAt { 0 }; inline std::atomic<bool> testOldDrive { false }; void saveStep (int);
/** For tests: called at each step of saving a file, on the thread that saves, so that something can go wrong right there. */
inline std::function<void (int step)> testAtStep;

/** What tells one state of a file from another without reading it. Windows itself notes when a file was changed in any way, and programs that put the usual time back to what it was leave that alone. FAT drives do not have it. */
struct FileState { juce::int64 size = -1, written = 0, changed = 0; juce::uint64 id = 0; bool operator== (const FileState&) const = default; }; FileState stateOf (const juce::File&);
/** Throws when there is not enough room for so many bytes on the drive of a folder, and says how much is missing. Asked before long work, because that would only fail at its end. */
void needRoom (const juce::File& folder, juce::int64 bytes);
/** For tests: how much is free on every drive, or less than nothing for what is really free. */
inline std::atomic<juce::int64> testFree { -1 }; juce::int64 freeRoom (const juce::File& folder);

/** Reads all of a file as it is at one moment. JUCE asks for its size by name, so a file that is replaced meanwhile would be cut off. Returns 0, or what Windows says is wrong; 223 (too large) above `most` bytes. */
juce::uint32 readWhole (const juce::File&, juce::MemoryBlock&, juce::int64 most);
/** Makes a folder that only this user can look into, or makes one that is there like that, if `alsoOld`. On Windows the folders of a user are so from the beginning. False when it could not be done, or when it belongs to somebody else. */
bool onlyMine (const juce::File& folder, bool alsoOld = true);
/** Makes a folder, and those above it that are missing. JUCE looks first and makes it afterwards, and takes it for a failure when somebody else has made the same one in between, as several files do that are converted at the same time. Here it only counts whether it is there in the end. */
inline bool makeFolder (const juce::File& d) { if (d.isDirectory()) return true; const auto above = d.getParentDirectory(); return above != d && makeFolder (above) && (d.createDirectory().wasOk() || d.isDirectory()); }
/** Gives a file its final name, and fails when something with that name is already there. */
bool moveToNew (const juce::File& from, const juce::File& to);
/** Puts a finished file in the place of another in one step, so that there is always a whole one, whenever the program or the computer stops. Tries again while a virus scanner or a cloud folder holds it. Returns 0, or what Windows says is wrong. */
juce::uint32 moveOver (const juce::File& from, const juce::File& to, int tries = 5);
/** Gives a finished file a name that nothing else has: "name.ext", "name (2).ext" and so on. Returns no file when none can be made in that folder. */
juce::File moveToFree (const juce::File& from, const juce::File& folder, const juce::String& name, const juce::String& ext);
/** Does something until it works, because a virus scanner or a cloud folder may hold a file for a moment. `works` says what is wrong in the number that it gets. Returns 0, or what was wrong the last time. */
template <typename F> juce::uint32 patiently (int tries, F&& works)
{
    juce::uint32 e = 0;
    for (int i = 0; i < std::max (1, tries); ++i)
    {
        if (i > 0) juce::Thread::sleep (100);
        if (works (e)) return 0;
    }
    return e ? e : 1;
}
/** What to say about a file that is not there. One whose path is too long for Windows only looks as if it were not there. */
inline juce::String notFound (const juce::File& f)
{
    const auto path = f.getFullPathName(); constexpr int most = 259; if (! onWindows || path.length() <= most) return "File not found: " + path;
    return f.getFileName() + " lies too deep. Its path has " + juce::String (path.length()) + " letters, and Windows opens files with up to " + juce::String (most) + ". Move it nearer to the drive, or give its folders shorter names.";
}
/** What an error of Windows about a file means, in words. */
juce::String fileProblem (juce::uint32 error);
juce::uint32 lastFileError(); /** The error for a folder that is not there. */ extern const juce::uint32 noSuchFolder;
} // namespace yosegi
