#pragma once
#include "Fx.h"

namespace yosegi
{
/** Takes the clicks out of settings that an effect uses as they are: the corner of a filter, a feedback, a ceiling. When one of them jumps, the memory of the filter does not fit it any more, and that is heard. So these settings go to their new value in small steps, in about the time that all others take as well. While nothing changes, everything passes by untouched, to the last bit.
    On the audio thread it takes no memory. */
class Glide final : public Processor
{
public:
    /** `which` are numbers of settings. Those whose range is a matter of ratios move in ratios. */
    Glide (std::unique_ptr<Processor> p, FxType type, std::initializer_list<int> which, double sr) : inside (std::move (p)), part (std::exp (-step / (0.012 * sr)))
    {
        for (int i : which) { const auto& q = spec (type).params[(size_t) i]; moving[(size_t) i] = true; ratio[(size_t) i] = q.min > 0; close[(size_t) i] = (q.max - q.min) * 1e-5; }
    }
    int latency() const override { return inside->latency(); }
    void midi (const MidiBlock& m) override { inside->midi (m); }
    bool generates() const override { return inside->generates(); }
    float bandMove (int b) const override { return inside->bandMove (b); }
    void reset() override { now = goal; inside->update (now); inside->reset(); gliding = false; }
    void update (const FxParams& x) override
    {
        goal = x; if (std::exchange (first, false)) { now = goal; inside->update (now); return; }
        const auto was = now.p; now = goal; gliding = false; for (size_t i = 0; i < was.size(); ++i) if (moving[i] && was[i] != goal.p[i]) { now.p[i] = was[i]; gliding = true; }
        inside->update (now);
    }
    void process (float* L, float* R, int n, const float* sl, const float* sr) override
    {
        int at = 0; float worst = 0; for (; gliding && at < n; at += step)
        {
            gliding = false; for (size_t i = 0; i < now.p.size(); ++i) if (moving[i] && now.p[i] != goal.p[i])
            {
                double& v = now.p[i]; const double to = goal.p[i]; v = ratio[i] ? to * std::pow (v / to, part) : to + (v - to) * part;
                if (std::abs (v - to) < close[i]) v = to; else gliding = true;
            }
            inside->update (now); const int m = std::min (step, n - at); inside->process (L + at, R + at, m, sl + at, sr + at); worst = std::min (worst, inside->reduction.load());
        }
        if (at < n) { inside->process (L + at, R + at, n - at, sl + at, sr + at); worst = std::min (worst, inside->reduction.load()); }
        reduction = worst;
    }

private:
    static constexpr int step = 16; // samples between two values
    const std::unique_ptr<Processor> inside; const double part; FxParams now, goal; std::array<bool, 12> moving {}, ratio {}; std::array<double, 12> close {}; bool first = true, gliding = false;
};
} // namespace yosegi
