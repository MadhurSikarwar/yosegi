#pragma once
#include <set>
#include "Fx.h"
#include "Loudness.h"
#include "Pcm.h"

namespace yosegi
{
/** Reads the settings of a plugin from a project. False when they are damaged or take more than 64 MB, before any room is made for them. */
bool pluginState (const String& base64, juce::MemoryBlock&);

/** Creates hosted plugins. Called on the message thread only. */
struct PluginFactory
{
    virtual ~PluginFactory() = default;
    /** Null when it cannot be made. The effect then lets the sound through as it is. */
    virtual std::unique_ptr<Processor> create (const Effect&, double sr) = 0;
    /** The same for work that nobody listens to while it is done. Such a plugin may take its time, and when it ends, its next block throws with its name. */
    virtual std::unique_ptr<Processor> createPatient (const Effect& e, double sr) { return create (e, sr); }
    /** These will be asked for next, one after the other. Whoever takes long to make them can begin with all of them now. */
    virtual void expect (const std::vector<const Effect*>&, double /*sr*/) {}
    virtual void expectPatient (const std::vector<const Effect*>& e, double sr) { expect (e, sr); }
};

/** Several numbers that belong together, handed from one thread to others without either waiting. A reader gets all of them from the same call of set, never some from one and some from another. Only one thread may set. */
template <typename T> class Published
{
public:
    static_assert (std::is_trivially_copyable_v<T>); Published() { set (T {}); }
    void set (const T& v)
    {
        std::array<juce::uint32, words> w {}; std::memcpy (w.data(), &v, sizeof (T)); const auto n = turn.load (std::memory_order_relaxed);
        turn.store (n + 1, std::memory_order_relaxed); std::atomic_thread_fence (std::memory_order_release); for (size_t i = 0; i < words; ++i) data[i].store (w[i], std::memory_order_relaxed); turn.store (n + 2, std::memory_order_release);
    }
    /** Replaces `v`, unless it is being set right now for longer than a few tries. Then `v` stays what it was, which is right for the audio thread: it must not wait. */
    bool get (T& v) const
    {
        for (int tries = 0; tries < 16; ++tries)
        {
            const auto n = turn.load (std::memory_order_acquire); if (n & 1) continue; std::array<juce::uint32, words> w; for (size_t i = 0; i < words; ++i) w[i] = data[i].load (std::memory_order_relaxed);
            std::atomic_thread_fence (std::memory_order_acquire); if (turn.load (std::memory_order_relaxed) == n) { std::memcpy (&v, w.data(), sizeof (T)); return true; }
        } return false;
    }

private:
    static constexpr size_t words = (sizeof (T) + 3) / 4; std::array<std::atomic<juce::uint32>, words> data {}; std::atomic<juce::uint32> turn { 0 };
};

/** Level of one channel strip, written by the audio thread and read by the interface. */
struct Meter
{
    std::array<std::atomic<float>, 2> peak { 0.f, 0.f }, rms { 0.f, 0.f };
    std::atomic<bool> clipped { false };
    void add (const float* L, const float* R, int n, double sr);
    void silence() { for (auto& p : peak) p = 0; for (auto& r : rms) r = 0; }
};

/** The most recent output of one strip, for spectrum displays. The samples are atomic, since the audio thread goes on writing while somebody looks. That costs nothing here, and the oldest of them may already be new ones. */
struct Tap
{
    static constexpr int size = 1 << 16;
    std::vector<std::atomic<float>> data = std::vector<std::atomic<float>> (size); std::atomic<int64> written { 0 };
    void add (const float* L, const float* R, int n);
    void latest (float* dest, int n) const;
};

/** How the two channels relate: +1 is mono, 0 unrelated, and below 0 parts cancel when played in mono. */
struct StereoMeter
{
    static constexpr int size = 4096; std::vector<std::atomic<float>> l = std::vector<std::atomic<float>> (size), r = std::vector<std::atomic<float>> (size); std::atomic<int64> written { 0 }; std::atomic<float> correlation { 0 }; std::atomic<bool> silent { true };
    void add (const float* L, const float* R, int n, double sr);
    /** The latest `n` frames, oldest first. */
    void latest (float* left, float* right, int n) const;

private:
    double lr = 0, ll = 0, rr = 0;
};

/** Gain of a clip at a frame counted from its start, including fades but not gainDb. */
double fadeGain (const Clip&, int64 frame);

/** What arrives from the sound card and the keyboard for one block. Not inside Engine, because a class cannot use the defaults of one within it before it is complete, and only some compilers let that pass. */
struct EngineInput
{
    const float* const* channels = nullptr; int count = 0;
    const MidiMessage* midi = nullptr; int midiCount = 0, midiBase = 0; /* added to offsets that count from an earlier point */
    /** What plugins are told besides the position: whether something is being recorded, and the loop that is played, in frames of the timeline. */
    bool recording = false, looping = false; int64 loopStart = 0, loopEnd = 0;
};

/** The mix graph: clips to tracks to buses to the master, with sends, sidechains and latency compensation.
    setProject may be called at any time from one thread while another calls process. */
class Engine
{
public:
    Engine (double sampleRate, PluginFactory* = nullptr);
    ~Engine();

    /** Renders this strip instead of the master, even if it is muted. Set before setProject. */
    void setTarget (const String& id) { target = id; }
    void setProject (const Project&);
    /** Lets the next setProject try again to make the plugins that could not be made. */
    void retryPlugins();
    /** True when an effect has another delay now than the engine counts with. Everything is in time again after the next setProject. Same thread as setProject. */
    bool settle (bool onlyLonger = false);
    /** Thread of the window. Frees what the sound thread has let go of, such as plugins that were taken away. Every new plan does that as well, but nobody knows when the next one comes. */
    void tidy() { collect(); }
    /** Sound thread, instead of process, while nothing plays. Goes on to the newest plan all the same. Otherwise plugins of a project that was closed would stay until something is played again. */
    void rest() { takePlan(); }
    /** Delay in samples between timeline position and output. */
    int latency() const { return totalLatency; }

    using Input = EngineInput;
    /** Renders n <= kBlock frames from pos. With rolling false only live inputs and tails are heard. */
    void process (int64 pos, int n, float* L, float* R, bool rolling = true, Input in = {});
    /** Clears tails and jumps parameters to their targets. Audio thread. */
    void reset();
    /** Loads audio ahead of a position. Any thread except the audio thread. */
    void prefetch (int64 pos, int64 n) const;

    std::atomic<bool> original { false }; // unprocessed audio with the same timing
    LoudnessMeter loudness;
    Tap masterTap, trackTap;
    std::atomic<juce::uint32> tapHash { 0 }; // which strip feeds trackTap
    std::atomic<juce::uint32> midiHash { 0 }; // which instrument hears the keyboard, besides those that are armed
    static juce::uint32 hash (const String& id) { return (juce::uint32) id.hashCode(); }

    /** For the interface. Null when the strip or effect does not exist. */
    Meter* meter (const String& stripId) const;
    float reduction (const String& effectId) const;
    Processor* processor (const String& effectId) const;
    /** False for an effect on a strip that the target does not hear. If it is a plugin, it was not started. Same thread as setProject. */
    bool hears (const String& effectId) const { return ! unheard.contains (effectId); }
    const double sr;

private:
    struct Slot; struct Node; struct Plan; struct Edge; struct ClipPlan; struct SlotPlan; struct NodePlan;
    PluginFactory* factory; String target = "master"; std::set<String> unheard;
    std::map<String, std::shared_ptr<Slot>> slots; std::map<String, std::shared_ptr<Node>> nodes; std::map<String, std::shared_ptr<DelayLine>> delays; std::map<String, std::shared_ptr<bool>> running;
    std::atomic<Plan*> pending { nullptr }; Plan* current = nullptr; std::array<std::atomic<Plan*>, 8> retired {}; std::atomic<int> totalLatency { 0 };
    std::shared_ptr<const std::vector<ClipPlan>> clipsForPrefetch; mutable juce::CriticalSection prefetchLock;
    /** Of the sound thread: which moment of the song went in when. */ SongPast past;
    void collect(); void takePlan(); void run (NodePlan&, int64 pos, int n, bool rolling, bool dry, Input);
    void playClips (NodePlan&, int n, bool dry); void playPlain (const ClipPlan&, int64 out, int n, float* L, float* R, bool dry) const; void playTreated (ClipPlan&, int64 ago, int64 out, int n, float* L, float* R, bool dry);
    SongTime timeOf (int64 frame, bool rolling) const; Input given; /* with the block that is being made */
    void gather (NodePlan&, int64 pos, int n, bool rolling, Input);
    std::shared_ptr<DelayLine> delayFor (const String& key, int length, std::map<String, std::shared_ptr<DelayLine>>& keep);
};
} // namespace yosegi
