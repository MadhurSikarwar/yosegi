#pragma once
#include "Juce.h"

/** The project as plain values. Positions and lengths are whole frames at Project::sampleRate.
    Tracks are shared and never changed once published, so copying a project for undo or for the audio thread is cheap. */
namespace yosegi
{
using juce::int64;
using juce::String;
using juce::var;

String newId();
/** True for a name that can stand in a path, or between the colons of a curve's target, without meaning anything there. */
bool safeName (const String&);
/** The longest recording and the last position that are worked with, about a year at 192 kHz. Sums and products with these never leave the range of a number. */
constexpr int64 maxFrames = 1LL << 42; constexpr int maxChannels = 64;

struct Source
{
    String path; // interleaved float32 PCM at the project rate
    int64 frames = 0;
    int channels = 2;
    bool operator== (const Source&) const = default;
};

struct MediaInfo { String codec, container; int sampleRate = 0, channels = 0, bitDepth = 0, bitRate = 0; double duration = 0; String layout; /* what FFmpeg calls the arrangement of the channels, only known while a file is looked at */ double begins = 0; /* seconds from the beginning of the file to its first sound, only known while it is looked at */ };

struct Media
{
    enum class Kind { audio, video, stem, recording };
    String id, name, originalPath, hash, sha; /* the SHA-256 of the file, once it has been imported by a version that knows it */
    Kind kind = Kind::audio;
    Source source;
    MediaInfo info;
    String parentId, stem, model, kept; // stems only. `kept` is a copy beside the project, so that another computer has it without separating the song again
    bool timed = false; // the pauses that the file has in its timing are silence in the source, see SourceTiming
};

/** One point of a brush stroke on the spectrogram. `reach` is half the width of the brush in frames, `octaves` half its height. */
struct Dab { int64 frame = 0; double hz = 0, reach = 0, octaves = 0; bool begins = false; /* a new stroke */ bool operator== (const Dab&) const = default; };

struct SpectralEdit
{
    String id;
    int64 start = 0, end = 0; // frames in the unstretched media
    double low = 0, high = 0, gainDb = 0;
    int fftSize = 2048;
    std::vector<Dab> path; // painted with a brush. Empty for a rectangle, and otherwise start, end, low and high enclose it
    bool heal = false;     // brings the place down to the level of what surrounds it, instead of changing it by gainDb
    bool operator== (const SpectralEdit&) const = default;
};

enum class FadeCurve { linear, equalPower, smooth };

struct AutoPoint { int64 frame = 0; double value = 0; bool operator== (const AutoPoint&) const = default; };

/** One recording of a moment that was recorded more than once. `shift` is its position relative to the other takes, in media frames. */
struct Take { String mediaId, name; int64 shift = 0; std::vector<SpectralEdit> edits; bool operator== (const Take&) const = default; };

enum class FxType { synth, sampler, eq, compressor, multiband, limiter, gate, deesser, transient, saturation, reverb, delay, chorus, width, bass, clarity, hum, denoise, declick, declip, pitch, room, amp, gain, plugin };
enum class BandType { bell, lowShelf, highShelf, highPass, lowPass, bandPass, bandStop, notch };

struct Band
{
    int id = 0;
    BandType type = BandType::bell;
    double freq = 1000, gain = 0, q = 1;
    int slope = 24; // dB per octave, pass filters only
    bool on = true;
    int channel = 0; // 0 both, 1 middle, 2 sides, 3 left, 4 right
    double move = 0, threshold = -30; // a dynamic band shifts its gain by up to `move` dB while its own range is louder than the threshold
};

struct Effect
{
    String id;
    FxType type = FxType::gain;
    bool bypass = false;
    std::vector<double> params; // in the order of spec (type).params
    std::vector<Band> bands;
    std::shared_ptr<const std::vector<float>> noise; // learned profile in dB per bin
    String pluginName, plugin, state;                // description XML and base64 state of a hosted plugin
    Source impulse; String impulsePath;              // a recorded room for the room reverb, or the sound a sampler plays
    String sidechain;                                // track that drives the detector; empty means the track itself
    double get (const char* key) const;
    void set (const char* key, double v);
};

/** A note of a MIDI clip. Its start counts from where the clip's content begins. */
struct Note { int64 start = 0, length = 1; int pitch = 60, velocity = 100; bool operator== (const Note&) const = default; };
/** Pedal, bend, pressure and other controllers. */
struct Control { int64 frame = 0; juce::uint8 status = 0xb0, a = 0, b = 0; bool operator== (const Control&) const = default; };

struct Clip
{
    String id, name, mediaId;
    bool midi = false; std::vector<Note> notes; std::vector<Control> controls; // a clip holds either notes or a recording
    int64 start = 0, offset = 0, length = 0, fadeIn = 0, fadeOut = 0;
    double gainDb = 0;
    std::vector<Effect> effects;  // heard on this clip only, before its fades and volume line
    std::vector<AutoPoint> level; // volume line in dB on top of gainDb. Frames count from the start of the source, so trimming and splitting leave it in place
    FadeCurve curve = FadeCurve::equalPower;
    bool reversed = false;
    double speed = 1, semitones = 0;
    bool keepPitch = true;
    bool evenLevel = false; // stretching makes up for the level that it loses. Clips from versions that could not do that keep the sound that they had
    std::vector<SpectralEdit> edits;
    std::vector<Take> takes; // empty, or every take including the one in use
    int take = 0;
    Source source; // rendered with speed, pitch, reverse and spectral edits
    Source dry;    // same timing without spectral edits, for A/B
    String group;        // clips with the same one are chosen, moved, trimmed and cut together
    bool locked = false; // stays where it is, and cannot be cut or deleted
    int64 end() const { return start + length; }
};

/** The curve of one control. Automation.h explains the names of targets. */
struct Lane { String target; std::vector<AutoPoint> points; };
struct Send { String bus; double db = 0; bool preFader = false; };

struct Track
{
    enum class Kind { audio, bus, master, instrument };
    String id, name;
    Kind kind = Kind::audio;
    juce::uint32 colour = 0xff3aa59b;
    int height = 86;
    double inputGainDb = 0, volumeDb = 0, pan = 0;
    bool mute = false, solo = false, armed = false, monitor = false;
    int group = 0; // tracks with the same number from 1 to 8 move their faders, mutes and solos together
    int input = 0; // first hardware input; stereo pairs when stereoInput is set
    bool stereoInput = false;
    String output; // bus id; empty means master
    std::vector<Send> sends;
    std::vector<Effect> effects;
    std::vector<Clip> clips;
    std::vector<AutoPoint> volume, panning; // these add to the fader and pan control
    std::vector<Lane> lanes;                // these replace what their control is set to
};
using TrackPtr = std::shared_ptr<const Track>;

struct Marker
{
    enum class Kind { section, beat, sync };
    String id, label;
    int64 frame = 0;
    Kind kind = Kind::section;
};

struct TempoChange { int64 frame = 0; double bpm = 120; int beatsPerBar = 4; bool operator== (const TempoChange&) const = default; };

struct ExportSettings
{
    String format = "wav"; // wav flac mp3 aac opus mp4
    int sampleRate = 48000, bitDepth = 24, bitrate = 320, quality = 0, channels = 2;
    bool vbr = false, dither = true, normalise = false, strict = false; // strict: no file at all rather than one above the ceiling
    double lufs = -14, ceiling = -1, tail = 2;
    String videoSize = "1920x1080", cover;
    std::map<String, String> tags;
};

struct Project
{
    String id = newId(), name = "Untitled";
    int sampleRate = 48000;
    std::map<String, Media> media;
    std::vector<TrackPtr> tracks;
    TrackPtr master;
    std::vector<Marker> markers;
    int64 loopStart = 0, loopEnd = 0;
    bool loop = false;
    double bpm = 0;
    int64 beatOffset = 0;
    int beatsPerBar = 4;
    std::vector<TempoChange> tempos; // later changes; Tempo.h turns all of this into bars and beats
    bool crossfade = true; // clips that overlap at their ends fade into each other
    bool softCuts = true;  // a cut in the middle of a recording lets a millisecond of what lies beyond it fade in or out
    String reference; double referenceLufs = -200; // a finished song to compare the mix with
    ExportSettings exporting;

    Project();
    /** Looks up a track, a bus or the master. */
    const Track* track (const String& trackId) const;
    /** Gives a private copy of a track to change, made only while another project still shares it. Null when it does not exist. */
    Track* edit (const String& trackId);
    Track& add (Track t, int index = -1);
    int indexOf (const String& trackId) const;
    int64 end() const;
    std::pair<const Track*, const Clip*> clip (const String& clipId) const;
    std::pair<Track*, Clip*> editClip (const String& clipId);
    /** The effects of a track, a bus, the master or a clip. Null when there is no such thing. */
    const std::vector<Effect>* effectsOf (const String& owner) const; std::vector<Effect>* editEffects (const String& owner);
    /** True when routing `from` into `to` would feed a bus back into itself. */
    bool wouldLoop (const String& from, const String& to) const;
};
using ProjectPtr = std::shared_ptr<const Project>;

struct Param
{
    const char* key; const char* label;
    double min, max, def;
    const char* unit = "";
    double step = 0.1;
    bool log = false;
    std::vector<const char*> options {};
};
struct FxSpec { FxType type; const char* key; const char* label; const char* note; std::vector<Param> params; };
const FxSpec& spec (FxType);
const std::vector<FxSpec>& allSpecs();

const char* bandLabel (BandType);
const char* channelLabel (int channel);
inline bool hasGain (BandType t) { return t == BandType::bell || t == BandType::lowShelf || t == BandType::highShelf; }
Band makeBand (BandType, double freq, double gain = 0, double q = 0);
Effect makeEffect (FxType, std::initializer_list<std::pair<const char*, double>> params = {}, std::vector<Band> bands = {});
Track makeTrack (const String& name, int index, Track::Kind = Track::Kind::audio);
/** Copies with new ids, so one preset can be used on several tracks. */
std::vector<Effect> cloneEffects (std::vector<Effect>);

struct ChainPreset { String name, group; std::vector<Effect> effects; };
const std::vector<ChainPreset>& factoryPresets();

var toVar (const Project&);
var toVar (const std::vector<Effect>&);
var toVar (const ExportSettings&);
/** Throws std::runtime_error for data that is not a project. */
Project projectFrom (const var&);
std::vector<Effect> effectsFrom (const var&);
ExportSettings exportFrom (const var&);
} // namespace yosegi
