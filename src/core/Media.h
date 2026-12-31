#pragma once
#include "Pcm.h"
#include "Saving.h"
#include "System.h"

namespace yosegi
{
/** Progress, pausing and cancellation for long work, checked from inside loops. */
struct Job
{
    std::function<void (double, const String&)> progress; std::function<bool()> cancelled, paused;
    void update (double p, const String& what = {}) const { check(); if (progress) progress (juce::jlimit (0.0, 1.0, p), what); }
    void check() const; // waits while paused, and throws Cancelled
    /** The same job for one step of it, which moves the progress from `lo` to `hi`. */
    Job part (double lo, double hi, const String& what = {}) const;
};

/** Folders for data that can be rebuilt, and for settings. */
struct Folders
{
    static juce::File home(); // %USERPROFILE%\.yosegi, or YOSEGI_HOME
    static juce::File cache (const char* kind) { auto f = home().getChildFile ("cache").getChildFile (kind); makeFolder (f); return f; }
    /** For files that are only needed while this run of the program lasts. No other run looks into it before this one has ended. */
    static juce::File temporary();
    static String runLock (const String& folder) { return "yosegi-" + folder; }
};

/** Deletes the temporary files of runs that have ended without doing so. Those of a run that is still going stay. */
void clearTemporary();

/** Files that are gone once the work is over, however it ends. */
struct Temps
{
    const String id = newId(); std::vector<juce::File> files; juce::File add (const juce::File& f) { files.push_back (f); return f; }
    juce::File operator() (const char* ext) { return add (Folders::temporary().getChildFile (id + ext)); } ~Temps() { for (auto& f : files) f.deleteFile(); }
};

/** Finds ffmpeg or ffprobe next to the app, then on PATH. */
String toolPath (const String& name);
/** What the FFmpeg on this computer can do. It works when it has all that Yosegi needs. */
struct FFmpegSupport { bool works = false; String version; bool old = false; /* the setup would install a newer one */ bool caged = false; /* it cannot reach other files or the network */ bool used = false; /* Yosegi works with it: it is caged, or somebody has allowed it without that */ String why; /* it is not caged */ };
/** Looks at the FFmpeg that Yosegi would use. `tested` is the version that Yosegi is tested with. Without it, the setup beside the program says that. */
FFmpegSupport ffmpegSupport (const String& tested = {});
/** Compares versions like 8.1.1. False if one of them is no such number, as with builds of a certain day. */
bool olderThan (const String& version, const String& other);
/** Why a program did not do its work. Somebody who stopped it gets Cancelled instead. */
struct ToolFailure : std::runtime_error { enum Kind { notStarted, notContained, failed, silent, tooLong, tooMuch, noFile, notIsolated } kind; String detail; juce::uint32 error; /* of Windows, if any */ ToolFailure (Kind k, const String& m, const String& more = {}, juce::uint32 e = 0) : std::runtime_error (m.toStdString()), kind (k), detail (more), error (e) {} };
/** Seconds without any progress after which a program is given up. Ten minutes, or YOSEGI_TOOL_PATIENCE. A program that gets on may take as long as it likes. */
int toolPatience();
/** Seconds after which a program is stopped whatever it says. A day, or YOSEGI_TOOL_DEADLINE. Time in which it was paused does not count. */
int toolDeadline();
/** Stricter limits for one call, in seconds. Zeros stand for those above. */
struct ToolLimits { int quiet = 0, total = 0; };
/** Bytes after which a program is stopped for talking too much, where all it says is needed. A day of packets, one line each, stays far below. */
inline size_t mostToolOutput = 256 << 20;
/** What FFmpeg and ffprobe are told in order to read one media file and nothing else. A list of other files or addresses that calls itself a recording is refused. */
juce::StringArray onlyFile (const juce::File&, bool picture = false);
/** Runs a program without a window and returns its output, or the end of it if every line went to `onLine`. Throws with the program's own message on failure. */
String runTool (const juce::StringArray& args, const Job&, const std::function<void (const String& line)>& onLine = {}, const ToolLimits& = {});
/** What happens with an FFmpeg that cannot work in the cage. */
enum class Isolation
{
    strict,     // It is not used. Nothing ever runs with more rights than somebody has agreed to
    compatible  // It works without the cage: held together and watched, but with the rights of whoever uses Yosegi. Somebody has to choose this
};
inline std::atomic<Isolation> isolation { Isolation::strict };
/** What trying the cage has shown. */
struct CageTrial
{
    enum State
    {
        works,
        unfit,  // this FFmpeg cannot do it, and will not be able to later: it has parts in other files, or a small program of the same name starts it
        failed  // it could not be tried just now, because the disk is full, or Windows did not make the cage. That says nothing about FFmpeg
    };
    State state = failed; String why;
};
/** Tries the cage once with a sound of our own, and up to three times when that goes wrong. Remembers what it has learned about this FFmpeg, and nothing that may be over in a moment. */
CageTrial tryCage();
bool mediaCaged (String* why = nullptr);
/** Runs FFmpeg or ffprobe where they read or write files: in the cage. What follows -i with its full path is read, and a full path at the end is written.
    Without a cage nothing runs, and it throws with the reason and what can be done, unless `isolation` allows it. */
String runMedia (const juce::StringArray& args, const Job&, const std::function<void (const String& line)>& onLine = {}, const ToolLimits& = {});

bool isMediaFile (const juce::File&);
/** What people call the sound of a file: "WAV", "MP3", "Opus". FFmpeg has names of its own for that, such as pcm_s24le. */
String soundName (const MediaInfo&);
/** Copies a file, or only its first `most` bytes, and stops as soon as the job does. Throws when it cannot be done. What is there then is not whole. */
void copyInto (const juce::File& from, const juce::File& to, const Job&, int64 most = -1);
/** What the list of a decoded sound says it was made from: a recording with this SHA-256. */
String madeFrom (const String& sha, int rate, int channels, bool timed = false);
/** How the name of a decoded sound says that its file's own timing was kept. */
constexpr const char* timedMark = "_timed_";
/** What a file holds. Tags leave out what only describes the old file, such as the program that made it. `cover` is the number of the stream with the front cover, or -1. */
struct Probe { MediaInfo info; bool video = false; std::map<String, String> tags; int cover = -1; double origin = 0, length = 0; /* when the file begins by its own clock, and how long it lasts, in seconds */ int width = 0, height = 0; /* of the moving picture */ };
Probe probe (const juce::File&, const Job& = {});
/** Where each channel stands, in FFmpeg's names. Files that do not say get the usual arrangement for their number of channels. Empty for one that is not known here. */
juce::StringArray placesOf (const MediaInfo&);
/** Keeps the time at which each part of a sound belongs, by the clock of its file. Sound that begins after the picture, or goes on after a gap, gets silence in front. Without it all sound follows at once.
    Only what is missing is filled in: nothing is cut, stretched or moved to make up for a clock that runs a little fast or slow, because that would be heard. A step of less than 20 ms in the middle is such a thing. A pause of more than ten minutes, or more than an hour in one file, is taken for damaged timing and left out. */
struct SourceTiming
{
    double origin = 0; // when the file begins by its own clock
    static constexpr double smallest = 0.02, longest = 600, most = 3600; // seconds
    /** What FFmpeg is told to do. */
    String filter() const;
};
/** Decodes the sound of a file to raw floats, folding more than two channels into two. The usual fold leaves out the low and the height speakers. With `everyone`, each speaker is heard on its own side or on both. */
Source decode (const juce::File&, const MediaInfo&, int rate, const juce::File& to, const Job&, bool everyone = false, const SourceTiming* = nullptr);

/** Stands for what is in a file, whatever its name and date say. */
String contentHash (const juce::File&, const Job&); String contentHash (const juce::MemoryBlock&);
/** Decodes any audio or video file to cached PCM at the project rate; the same content is decoded only once. With `timed` it keeps the file's own timing. */
Media importMedia (const juce::File&, int rate, const Job&, bool timed = false);
/** What importMedia made of the same content earlier, if it is still there. What a project says about it is not needed: its name, and the list beside it, say what it was made from, and whether it is still as it was made. `damaged` is set when it is there but not right. */
std::optional<Source> decoded (const Media&, int rate, const Job& = {}, bool* damaged = nullptr);
/** Copies the audio stream out of a file without decoding it. */
juce::File extractOriginal (const juce::File& from, const juce::File& folder, const Job&);
/** True when the cache file of a source is still there. */
bool present (const Source&);
/** True for a source in the cache of this installation. A project may name any file, but only these are played without a look at the recording they came from. */
bool ownCache (const Source&);
/** Whether a project may open this path by itself. Another computer on the network is only asked when the project itself lies there, since asking already tells it who you are. */
bool mayOpen (const String& path, const juce::File& project);
/** The file at a path from a project, or none when the project may not open it by itself. */
juce::File reachable (const String& path, const juce::File& project);
/** Remembers that somebody chose a file or folder here, so that projects may use its place on the network from now on. */
void allowPlace (const String& path);
/** The places on the network that a project names and nobody has allowed yet. */
juce::StringArray strangePlaces (const Project&, const juce::File& project);
/** Forgets sounds that a project claims to have in the cache of another installation, or anywhere else. They are made again from the recordings. */
void keepOwnCache (Project&);
/** Reads a JSON file of ours. Throws when it is damaged, or larger than such a file can be. */
var readJson (const juce::File&, int64 mostBytes, String* hash = nullptr /* the contentHash of what was read */);
/** Where the recovery copy of a project belongs. Whatever its id says, that is directly in this folder. */
juce::File recoveryFile (const juce::File& folder, const String& projectId);
/** Stable name for a cache entry built from its inputs. */
String cacheKey (const String& inputs);
} // namespace yosegi
