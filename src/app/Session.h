#pragma once
#include "Audio.h"
#include "Batch.h"
#include "core/Analysis.h"
#include "core/Automation.h"
#include "core/Edit.h"
#include "core/Encode.h"
#include "core/Midi.h"
#include "core/Render.h"
#include "core/Separate.h"
#include "core/Spectral.h"
#include <set>

namespace yosegi
{
/** What a listener is told has changed. */
enum Change : int { projectChange = 1, selectionChange = 2, viewChange = 4, spectroChange = 8, jobsChange = 16, playChange = 32, toolChange = 64, noticeChange = 128, saveChange = 256, hintChange = 512, everything = 0xffff };

struct View { double start = 0, fpp = 1200; };
struct Range { int64 start = 0, end = 0; };
struct Region { int64 start = 0, end = 0; double low = 0, high = 0; std::vector<Dab> path; /* painted with the brush, in frames of the timeline. Empty for a box */ void paint (const Dab&); };
struct SpectroSettings { enum Mode { clip, track, master, live } mode = clip; int fft = 2048, overlap = 4; Window window = Window::hann; bool log = true; double min = -90, max = -10, low = 30, high = 20000; int channel = 0; bool brush = false; /* paints a region instead of drawing a box */ double size = 14; /* radius of the brush in pixels */ };
struct Notice { int id; String text; bool error; String action; std::function<void()> run; juce::uint32 until; };

struct ExportScope { enum Kind { mix, range, tracks, media } kind = mix; std::vector<String> ids; };
/** Throws when a plugin of the project has failed while the engine rendered it. */
void mustHaveWorked (const Project&, const Engine&);
/** Plugins that are wanted but not there, by name. */
juce::StringArray notRunning (const Project&, const Engine&);
struct Exported { juce::File file; int64 bytes = 0, clipped = 0; MediaInfo info; std::optional<LoudnessReport> loudness; String note; };
struct SeparateOptions { String mediaId, model = "htdemucs_ft"; juce::StringArray stems; /* that go onto tracks. All when it is empty. The others are only under Media */ Device device = Device::automatic; int passes = 1; double drumsDb = 0; bool place = true; };
struct Autosaved { juce::File file; String name, path; juce::Time saved; };

/** Position of a timeline frame inside the unprocessed media of a clip, and back. */
double toMedia (const Clip&, int64 mediaFrames, double timelineFrame);
double fromMedia (const Clip&, int64 mediaFrames, double mediaFrame);
/** Factor by which speed and pitch move frequencies of a clip. */
double pitchFactor (const Clip&);

/** Settings for removing silence or splitting at strokes, and what they would do to each chosen clip. The timeline shows it before anything is cut. */
struct Slicing
{
    enum Mode { silence, strokes } mode = silence; double threshold = -45, gap = 0.25, before = 0.02, after = 0.12, sensitivity = 50, shortest = 0.06; bool close = false, picked = false; /* picked: the threshold was chosen by hand */
    /** A clip, or the selected part of one. `offset` counts frames of its source, `kept` and `cuts` count from there. */
    struct Part { String clip; Source source; int64 offset = 0, length = 0; double gain = 0; std::shared_ptr<const SoundMap> map; std::vector<Stretch> kept; std::vector<int64> cuts; Jobs::Ptr job; int64 start = 0; String group; /* where it lies in the song, and the group that is cut along with it */ }; std::vector<Part> parts;
    std::map<String, Stretch> only; std::optional<Range> range; std::set<String> tracks; // the sound that was selected, in frames of each source and as it was on the timeline
    bool ready() const { return ! parts.empty() && std::all_of (parts.begin(), parts.end(), [] (auto& p) { return p.map != nullptr; }); }
    const Part* of (const String& clip) const { for (auto& p : parts) if (p.clip == clip) return &p; return nullptr; } /** What is planned for a clip, which may be the plan of its group. */ const Part* over (const Clip& c) const { if (auto* p = of (c.id)) return p; if (c.group.isNotEmpty() && ! c.midi) for (auto& p : parts) if (p.group == c.group) return &p; return nullptr; }
    int pieces() const { size_t n = 0; for (auto& p : parts) n += mode == silence ? p.kept.size() : p.cuts.size() + 1; return (int) n; } int64 removed() const { int64 n = 0; for (auto& p : parts) { n += p.length; for (auto& k : p.kept) n -= k.second - k.first; } return n; }
    void work (Part&) const;
};

/** The open project and everything the interface can do with it. Lives on the message thread. */
class Session : private juce::Timer
{
public:
    Session(); ~Session() override;
    struct Listener { virtual ~Listener() = default; virtual void sessionChanged (int what) = 0; };
    void add (Listener* l) { listeners.add (l); } void remove (Listener* l) { listeners.remove (l); } void notify (int what);

    /* ---------- state ---------- */
    Plugins plugins; Audio audio { plugins }; Jobs jobs; /** Files that are converted without a project. */ Batch batch { jobs };
    const Project& project() const { return *current; } /** Bars and beats of the project. */ const TempoMap& tempo() const { return bars; } ProjectPtr snapshot() const { return current; }
    juce::File file; std::vector<String> clips; String track = "master"; std::optional<Range> range; std::set<String> rangeTracks; /* empty when the selection was made on the ruler and means every track */ std::optional<Region> region; View view; SpectroSettings spectro; bool splitTool = false, snap = true, follow = true; double tall = 0; /* dB by which waveforms are drawn taller; the sound stays as it is */ void setTall (double db) { tall = juce::jlimit (0.0, 36.0, db); notify (viewChange); } std::map<String, String> lanes; /* the automation shown on each track, named as in Automation.h */ std::vector<Notice> notices; int viewWidth = 1000; juce::Time savedAt;
    std::function<void (const String& name, const String& arg)> openDialog;
    /** Runs something that replaces the open project, once unsaved work has been saved or given up. The window asks; without one it runs at once. */
    std::function<void (std::function<void()>)> whenSafe; void safely (std::function<void()> f) { if (whenSafe) whenSafe (std::move (f)); else f(); }

    /** Applies an undoable change. Edits with the same key become one step while a drag lasts, or within a second. */
    void edit (const std::function<void (Project&)>&, const String& key = {});
    void undo(); void redo(); bool canUndo() const { return ! past.empty(); } bool canRedo() const { return ! future.empty(); }
    bool dirty() const { return current != saved; }
    void selectTrack (const String&); void selectClips (std::vector<String>); void setRange (std::optional<Range>, std::set<String> onTracks = {}); /** The sound that editing a time selection acts on. */ Selection selection() const; bool hasSound() const { return range && touches (*current, selection()); } void setRegion (std::optional<Region>); void setView (View); void setSpectro (const std::function<void (SpectroSettings&)>&); bool selected (const String& clipId) const;
    const Track* selectedTrack() const { return current->track (track); } const Clip* selectedClip() const { return clips.empty() ? nullptr : current->clip (clips.front()).second; }
    void say (const String& text, bool error = false, const String& action = {}, std::function<void()> run = {}); void dismiss (int id);

    /* ---------- transport ---------- */
    /** Brings the settings that plugins have now into the project, before anything is copied that has plugins in it. That is no change of its own. */
    void askPlugins();
    /** Sounds of the cache that the project, or a step back or forward, may still play. */
    std::set<String> inUse() const; /** Says so when a drive that Yosegi writes to is nearly full. */ void checkRoom();
    /** Says so when the FFmpeg that is used has faults that are known. Nothing is changed without being asked for. */ void checkExtras(); void tellOld (const FFmpegSupport&); /** Whether an FFmpeg is used that cannot be shut off from other files. Somebody has to say so, and it stays like that until they take it back. */ void setOpenMedia (bool); bool openMedia() const { return isolation == Isolation::compatible; } /** What was seen of FFmpeg last, for the menu. */ FFmpegSupport ffmpeg;
    bool playing() const { return audio.player().playing(); } void togglePlay(); void play (bool wholeSong = false); void stop(); void seek (int64); void toggleLoop(); void toggleRecord(); /** Bars clicked before recording starts, and whether only the time selection is recorded. */ int countBars = 0; bool punch = false; double cacheGB = 20; /* room for stems and edited clips, which can be made again. Set in prefs.json */ void savePrefs() const; bool counting() const { return audio.beatsLeft() > 0; } void setOriginal (bool); bool original() const { return audio.engine().original; } /** Compares with another song, played as loud as the mix. */ void setReference (const String& mediaId); void compareReference (bool); bool comparing() const { return referenceOn; } double referenceDb = 0; void preview (const String& mediaId); String previewing;

    /* ---------- media and tracks ---------- */
    /** Whether files that are imported from now on keep their own timing (SourceTiming). */ bool sourceTiming = false; void setSourceTiming (bool);
    void importFiles (const juce::StringArray&, std::optional<int64> placeAt = {}, const String& trackId = {}); void place (const String& mediaId, int64 frame, const String& trackId = {}); void removeMedia (const String&); void extract (const String& mediaId, const juce::File& folder);
    void addTrack (Track::Kind = Track::Kind::audio); void editTrack (const String& id, const std::function<void (Track&)>&, const String& key = {}); /** Like editTrack, but changes of volume, mute and solo also reach the other tracks of its group, unless Ctrl is held. */ void mixTrack (const String& id, const std::function<void (Track&)>&, const String& key = {}); void removeTrack (const String&); void moveTrack (const String&, int by); void duplicateTrack (const String&); void setArmed (const String&, bool);

    /* ---------- clips ---------- */
    void editClip (const String& id, const std::function<void (Clip&)>&, const String& key = {}); void split (int64 frame, const String& only = {}); void deleteSelection(); void clearRange(); void rippleDelete(); /** Edits of the selected stretch of sound. */ void fadeSelected (bool in); void volumeSelected (double db, const String& key = {}); void normaliseSelected (double peakDb); void reverseSelected(); void isolateSelected(); void pasteClips (bool makeRoom); void insertSilence(); void nudge (int64 frames); void cropToRange(); void useTake (const String& clipId, int index); void stepTake (int by); void keepTake (const String& clipId); void duplicateClips(); void copyClips(); static void trim (Clip&, int64 from, int64 to);
    void changeRecipe (const String& clipId, const std::function<void (Recipe&)>&, bool keepEnd = false); void applyRegion (double gainDb, bool heal = false); void matchLoudness (const String& clipId, double lufs); void findBeats (const String& clipId, bool follow = false); void align (const String& clipId, const String& referenceId); void separate (const SeparateOptions&);

    /* ---------- notes ---------- */
    void findPlugins(); /** Whether plugins start in processes of their own, and whether nobody waits for those. */ void setPluginsApart (bool); void setPluginsLater (bool); /** The same for one plugin, on this computer and in every project. */ void setPluginPlace (const Effect&, Plugins::Place); /** A new track with an instrument. */ void addInstrument (Effect); /** An empty clip of four bars, or as much as fits. */ void addMidiClip (const String& trackId, int64 at); void importMidi (const juce::File&); void exportMidi (const juce::File&);
    /** Renders an instrument track to a recording on a new track, and mutes the original. */ void bounceTrack (const String& trackId); const Clip* selectedNotes() const { const auto* c = selectedClip(); return c && c->midi ? c : nullptr; }
    /** While on, letter keys play notes instead of running commands. */ bool typing = false;

    /* ---------- handling ---------- */
    /** The next or previous place worth stopping at on the chosen track: the edge of a clip, or a stroke, syllable or note inside one. */ std::optional<int64> placeNear (int64 from, int direction); void jump (int direction, bool select);
    /** Changes the speed of a clip so that it fills another length, from the end that stays. */ void stretchClip (const String& id, double speed, bool keepEnd); void lockSelected(); void groupSelected (bool together);
    /** What the pointer is over, for the status bar. */ String hint; void setHint (const String& t) { if (hint != t) { hint = t; notify (hintChange); } }

    /* ---------- cutting up ---------- */
    std::optional<Slicing> slicing; /** Listens to the chosen clips, or the selected sound, and shows where it would cut. */ void startSlicing (Slicing::Mode); void changeSlicing (const std::function<void (Slicing&)>&); void applySlicing(); void stopSlicing(); std::function<void()> onShowClip;

    /* ---------- effects ---------- */
    /** Effects belong to a track, a bus, the master or a clip. Here "trackId" may name any of them. */
    void editChain (const String& owner, const std::function<void (std::vector<Effect>&)>&, const String& key = {}); /** Whether the effects panel shows the chosen clip rather than its track. */ bool clipScope = false; const Clip* scopedClip() const { const auto* c = selectedClip(); return clipScope && c && ! c->midi ? c : nullptr; } String effectOwner() const { const auto* c = scopedClip(); return c ? c->id : track; } void showEffects (bool ofClip); std::function<void()> onShowEffects; /** Makes the selected sound a clip of its own, ready for effects. */ void effectsOnSelected();
    void editEffect (const String& trackId, const String& fxId, const std::function<void (Effect&)>&, const String& key = {}); void addEffect (const String& trackId, Effect); void removeEffect (const String& trackId, const String& fxId); void moveEffect (const String& trackId, const String& fxId, int to); void loadChain (const String& trackId, const std::vector<Effect>&); void learnNoise (const String& trackId, const String& fxId); /** Uses a recorded impulse response in a Room effect. */ void loadRoom (const String& trackId, const String& fxId, const juce::File&);

    /* ---------- automation ---------- */
    /** What a lane moves, with the names and values of plugin parameters filled in. */
    std::optional<LaneInfo> lane (const String& trackId, const String& lane) const;
    void showLane (const String& trackId, const String& lane); bool automated (const String& trackId, const String& lane) const { auto* t = current->track (trackId); return t && yosegi::automated (*t, lane); }
    /** Puts a point at the playhead. While playing, moving a control this way draws its curve. */
    void writeLane (const String& trackId, const String& lane, double value, const String& key); void clearLane (const String& trackId, const String& lane);

    /* ---------- markers ---------- */
    void addMarker (Marker::Kind, int64 frame); void editMarker (const String&, const std::function<void (Marker&)>&, const String& key = {}); void removeMarker (const String&); void tapTempo(); /** Sets the tempo that applies at the playhead. */ void setTempoHere (double bpm, int beatsPerBar, const String& key = {}); void addTempo (int64 frame); void removeTempo (int index); void moveTempo (int index, int64 frame, const String& key);

    /* ---------- files ---------- */
    void newProject(); void open (const juce::File&); /** Asks first when the file is not as it was opened or saved last, unless `anyway`. */ bool save (const juce::File&, bool anyway = false); juce::StringArray recent() const; std::vector<Autosaved> autosaves() const; void recover (const Autosaved&); void discard (const Autosaved&); void clearAutosave(); void collect();
    /** Recordings whose audio is neither where it was nor in the cache. */
    std::vector<String> missing() const; bool lost (const Media&) const;
    /** Uses this file for a missing recording, and looks for the others in the same folder. */
    void locate (const String& mediaId, const juce::File&);
    /** Looks for every missing recording by name in a folder and the folders inside it. */
    void searchFolder (const juce::File&);
    Range exportRange (const ExportScope&, double tail) const; double exportSeconds (const ExportScope&, double tail) const;
    Jobs::Ptr runExport (const ExportScope&, const ExportSettings&, const std::vector<Target>& targets, std::function<void (std::vector<Exported>)> done, std::function<void (const String&)> ended);
    std::vector<ChainPreset> chainPresets() const; void saveChainPreset (const String& name, const std::vector<Effect>&); void deletePreset (const char* kind, const String& name); void keepPreset (const char* kind, const String& name, const juce::var&); std::vector<std::pair<String, ExportSettings>> exportPresets() const; void saveExportPreset (const String& name, const ExportSettings&);

    /* ---------- view ---------- */
    void fit(); void zoom (double factor, double anchorPx = -1); void zoomToRange(); std::shared_ptr<const Peaks> peaks (const Source&);
    /** The computer goes to sleep in a moment: ends a recording, stops, and writes a recovery copy at once. */ void sleeps(); /** It is awake again, and the sound card may need to be opened anew. */ void wakes();
    static juce::File recordings(); // a folder in Music, or YOSEGI_RECORDINGS
    /** Says so when Yosegi ended in the middle of a recording the last time, and offers what there is of it. */
    void tellUnfinishedRecording();

private:
    /** Long work asks this when it is done. Somebody may have opened another project meanwhile, and what comes of the work has no place in that one. */
    bool stillOpen (const String& projectId) const { return current->id == projectId; }
    /** Says on the disk where a recording is written to, until it is in the project. */
    static juce::File recordingNote(); void noteRecording(); void leaveRecording(); void tellTiming (const Media&);
    juce::ListenerList<Listener> listeners; ProjectPtr current, saved, autosaved; std::vector<ProjectPtr> past, future; String lastKey; juce::uint32 lastEdit = 0; bool referenceOn = false; TempoMap bars; int noticeId = 0; int64 lastWrite = -1; String writing; String toldOld; bool wasPlaying = false, toldFull = false, autosaveFails = false, toldLost = false; std::vector<juce::int64> taps; int ticks = 0;
    std::map<String, Recipe> wanted; std::map<String, std::shared_ptr<const Peaks>> peakCache; size_t peakBytes = 0, peaksKept = 0, peakBytesKept = 0; /* all together, and what was left the last time that some were let go */ void keepPeaks (const String& path, std::shared_ptr<const Peaks>); std::set<String> peakPending, chosen; /* the same as `clips`, to look one up quickly */ Copied clipboard;
    int openings = 0; Jobs::Ptr opening; // the project that is being read, and how many were asked for
    static constexpr int64 lowRoom = 2LL << 30; void timerCallback() override; void followSlicing(); void endSlicing(); Slicing lastSlicing; bool held = false, pluginsEdited = false; String heldKey; /* locked clips stood in the way of the last change */ std::map<std::pair<String, int64>, std::vector<int64>> strokes; const std::vector<int64>& strokesAt (const Source&, int64 part); void publish (int extra = 0); void replace (Project, const juce::File&, bool asUnsaved); void restore (Project, const juce::File& path, bool asUnsaved, const String& onDisk, const juce::File& copy = {}); juce::File recovered; /* the copy that the open project came from */ String onDisk; /* what the file held when it was read or written last */ std::set<String> ownCopies; /* recovery copies that belong to what was open since the start. Any other is somebody's only copy */ void dropCopy(); void tidyCache(); void relink (const std::map<String, juce::File>&, bool lookAround); Project withPluginState() const; void tellMissingPlugins(); void refresh (const String& clipId); void askForPlaces (const juce::StringArray&, std::function<void()> then); void finishRecording(); void followCard(); bool writeCopy(); std::optional<Range> punchRange, loopRange; void remember (const juce::File&); void sayNotSaved (const Written&, const juce::File&); void tellKept (const Written&, const juce::File&); juce::File autosaveFile (const String& id) const; static juce::File presetFile (const char* kind);
};
} // namespace yosegi
