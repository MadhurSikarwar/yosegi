#pragma once
#include "Dsp.h"
#include "Midi.h"
#include "Room.h"
#include "SongTime.h"

namespace yosegi
{
constexpr int maxBands = 24, denoiseFft = 2048;

/** Settings in a form the audio thread can copy without allocating. */
struct FxParams
{
    std::array<double, 12> p {};
    std::array<Band, maxBands> bands {};
    int numBands = 0;
    std::shared_ptr<const std::vector<double>> noise; // power per bin
    std::shared_ptr<const Impulse> impulse;
    std::shared_ptr<const std::vector<float>> sample; // interleaved stereo, for the sampler
    FxParams() = default;
    explicit FxParams (const Effect&, double sr = 48000);
};

/** One effect. Constructed off the audio thread; update, process and reset never allocate. */
class Processor
{
public:
    virtual ~Processor() = default;
    virtual void update (const FxParams&) = 0;
    /** scL and scR feed the detector of dynamics effects; they are the input itself without a sidechain. */
    virtual void process (float* L, float* R, int n, const float* scL, const float* scR) = 0;
    virtual void reset() = 0;
    /** Notes for the coming block. Called before process on tracks that play notes. */
    virtual void midi (const MidiBlock&) {}
    /** Which moment of the song the coming block belongs to. Only plugins are told. Called before process, on the same thread. */
    virtual void song (const SongTime&) {}
    /** True for instruments, which make sound rather than change it. */
    virtual bool generates() const { return false; }
    /** The delay that the engine is to count with. It stays the same until settle says otherwise. */
    virtual int latency() const { return 0; }
    /** False once it has failed, so that the sound passes it unchanged. */
    virtual bool works() const { return true; }
    /** For plugins, whose delay can change while they run: takes note of it. True when latency gives another value now. With `onlyLonger` one that is shorter is left for later. Never on the audio thread. */
    virtual bool settle (bool /*onlyLonger*/) { return false; }
    /** The engine counts with this delay from the coming block on. Audio thread. */
    virtual void planned (int /*delay*/) {}
    /** Parameters of hosted plugins, all from 0 to 1. Built-in effects are automated through update. */
    virtual void automate (int /*index*/, double /*value*/) {}
    virtual int paramCount() const { return 0; }
    /** How far a dynamic EQ band has moved, in dB, for the interface. */
    virtual float bandMove (int /*band*/) const { return 0; }
    virtual String paramName (int) const { return {}; }
    virtual double paramValue (int) const { return 0; }
    std::atomic<float> reduction { 0 }; // dB, for meters
};

/** Null for hosted plugins, which the plugin host creates. */
std::unique_ptr<Processor> makeProcessor (FxType, double sr);
/** A limiter that hears as closely as finished files are measured, for work that nobody waits for block by block. */
std::unique_ptr<Processor> makeFineLimiter (double sr);

/** Noise power per bin in dB. With `quietest`, only the lowest tenth of frames counts. Throws when there is nothing to learn. */
std::vector<float> learnNoise (const float* L, const float* R, int64 frames, bool quietest);
} // namespace yosegi
