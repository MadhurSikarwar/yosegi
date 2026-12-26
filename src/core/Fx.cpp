#include "Fx.h"
#include "Filters.h"
#include "FxParts.h"
#include "Glide.h"

namespace yosegi
{
FxParams::FxParams (const Effect& e, double sr)
{
    if (e.type == FxType::room) impulse = impulseFor (e, sr);
    if (e.type == FxType::sampler) sample = sampleFor (e.impulse);
    std::copy_n (e.params.begin(), std::min (e.params.size(), p.size()), p.begin());
    numBands = (int) std::min<size_t> (e.bands.size(), maxBands); std::copy_n (e.bands.begin(), numBands, bands.begin());
    if (e.noise && e.noise->size() == denoiseFft / 2 + 1)
    {
        auto v = std::make_shared<std::vector<double>>(); for (float d : *e.noise) v->push_back (std::pow (10.0, d / 10.0)); noise = std::move (v);
    }
}

namespace
{
double peak (float l, float r) { return std::max (std::abs ((double) l), std::abs ((double) r)); }
Sections pass (BandType t, double f, double sr, int slope = 12, double q = 0.70710678) { return designBand (t, f, 0, q, slope, sr); }

void applyGain (Smooth& g, float* L, float* R, int n, double sr)
{
    const double d = g.step (n, sr); if (d == 0 && g.cur == 1) return;
    double v = g.cur; for (int i = 0; i < n; ++i) { v += d; L[i] = (float) (L[i] * v); R[i] = (float) (R[i] * v); }
    g.finish (d, v);
}

class Eq final : public Processor
{
public:
    explicit Eq (double r) : sr (r) {}
    void update (const FxParams& x) override
    {
        fx = x; out.target = dbToGain (x.p[0]);
        for (auto& s : states) if (s.id && ! std::any_of (fx.bands.begin(), fx.bands.begin() + fx.numBands, [&] (auto& b) { return b.id == s.id; })) s.id = 0;
    }
    void reset() override { for (auto& s : states) s.id = 0; out.snap(); }
    float bandMove (int i) const override { return i >= 0 && i < maxBands ? moves[(size_t) i].load() : 0.f; }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        // While a band is on its way to another place, its filter is worked out more often than once a block.
        for (int at = 0; at < n;) { const int m = moving() ? std::min (32, n - at) : n - at; piece (L + at, R + at, m); at += m; }
    }

private:
    bool moving() const
    {
        return std::any_of (fx.bands.begin(), fx.bands.begin() + fx.numBands, [this] (const auto& b)
        {
            const auto s = std::find_if (states.begin(), states.end(), [&] (auto& q) { return q.id == b.id; });
            return s != states.end() && (s->freq != b.freq || s->q != b.q || s->gain != (b.on ? b.gain : 0));
        });
    }
    void piece (float* L, float* R, int n)
    {
        const double k = std::exp (-n / (0.015 * sr));
        for (int i = 0; i < fx.numBands; ++i)
        {
            const auto& b = fx.bands[(size_t) i]; auto it = std::find_if (states.begin(), states.end(), [&] (auto& s) { return s.id == b.id; });
            State* s = it == states.end() ? nullptr : &*it; const double gain = b.on ? b.gain : 0;
            // A band that is switched off glides to flat before it stops running.
            if (! b.on && (! hasGain (b.type) || s == nullptr || std::abs (s->gain) < 0.01)) { if (s) s->id = 0; moves[(size_t) i] = 0; continue; }
            bool dirty = false;
            if (s == nullptr || s->type != b.type || s->slope != b.slope || s->channel != b.channel)
            {
                if (s == nullptr) { s = &*std::find_if (states.begin(), states.end(), [] (auto& q) { return q.id == 0; }); s->gain = gain; }
                s->id = b.id; s->type = b.type; s->slope = b.slope; s->channel = b.channel; s->env = 0; s->moved = 0; for (auto& q : s->ears) q.reset(); s->freq = b.freq; s->q = b.q; for (auto& q : s->run) q.reset(); dirty = true;
            }
            if (s->freq != b.freq || s->gain != gain || s->q != b.q)
            {
                auto glide = [k] (double v, double to, double eps) { return std::abs (v / to - 1) < eps ? to : to * std::pow (v / to, k); };
                s->freq = glide (s->freq, b.freq, 1e-4); s->q = glide (s->q, b.q, 1e-3); s->gain = std::abs (s->gain - gain) < 1e-3 ? gain : gain + (s->gain - gain) * k; dirty = true;
            }
            // A band can work on the middle, the sides or one channel. Its filter then sees that signal, and silence as its second channel.
            float A[kBlock], B[kBlock], other[kBlock]; float *x = L, *y = R;
            if (b.channel) { x = A; y = B; std::fill_n (B, n, 0.f); for (int j = 0; j < n; ++j) switch (b.channel) { case 1: A[j] = (L[j] + R[j]) * 0.5f; other[j] = (L[j] - R[j]) * 0.5f; break; case 2: A[j] = (L[j] - R[j]) * 0.5f; other[j] = (L[j] + R[j]) * 0.5f; break; case 3: A[j] = L[j]; break; default: A[j] = R[j]; } }
            const bool dynamic = b.on && b.move != 0 && hasGain (b.type); auto design = [&] (double g) { const auto c = designBand (b.type, s->freq, g, s->q, b.slope, sr); s->count = c.count; for (int j = 0; j < c.count; ++j) s->run[(size_t) j].set (c.c.data() + 5 * j); };
            if (! dynamic) { if (dirty || s->moved != 0) design (s->gain); s->moved = 0; for (int j = 0; j < s->count; ++j) s->run[(size_t) j].process (x, y, n); }
            else
            {
                // The band listens to its own range only. Above the threshold its gain moves by three quarters of the excess, up to the limit.
                if (dirty || s->moved == 0) { const auto c = b.type == BandType::bell ? designBand (BandType::bandPass, s->freq, 0, std::max (0.3, s->q), 12, sr) : pass (b.type == BandType::lowShelf ? BandType::lowPass : BandType::highPass, s->freq, sr); for (int j = 0; j < 2; ++j) s->ears[(size_t) j].set (j < c.count ? c.c.data() + 5 * j : unity); }
                const double up = pole (0.0003, sr), down = pole (0.12, sr), rise = std::exp (-32 / (0.004 * sr));
                for (int at = 0; at < n; at += 32)
                {
                    const int m = std::min (32, n - at);
                    for (int j = at; j < at + m; ++j) { const double p = std::abs (s->ears[1].left (s->ears[0].left (x[j]))), q = b.channel ? 0 : std::abs (s->ears[1].right (s->ears[0].right (y[j]))), v = std::max (p, q); s->env = v + (s->env - v) * (v > s->env ? up : down); }
                    const double over = std::max (0.0, gainToDb (s->env) - b.threshold) * 0.75, goal = std::copysign (std::min (std::abs (b.move), over), b.move), to = std::abs (goal) > std::abs (s->moved) ? goal + (s->moved - goal) * rise : goal; if (dirty || std::abs (to - s->moved) > 0.005 || s->moved == 0) { design (s->gain + to); s->moved = to == 0 ? 1e-9 : to; dirty = false; }
                    for (int j = 0; j < s->count; ++j) s->run[(size_t) j].process (x + at, y + at, m);
                }
                s->env = flush (s->env);
            }
            moves[(size_t) i] = (float) s->moved;
            if (b.channel) for (int j = 0; j < n; ++j) switch (b.channel) { case 1: L[j] = A[j] + other[j]; R[j] = A[j] - other[j]; break; case 2: L[j] = other[j] + A[j]; R[j] = other[j] - A[j]; break; case 3: L[j] = A[j]; break; default: R[j] = A[j]; }
        }
        applyGain (out, L, R, n, sr);
    }

    struct State { int id = 0, slope = 0, count = 0, channel = 0; BandType type {}; double freq = 0, gain = 0, q = 0, env = 0, moved = 0; std::array<Biquad, 4> run; std::array<Biquad, 2> ears; };
    static constexpr double unity[] { 1, 0, 0, 0, 0 }; std::array<std::atomic<float>, maxBands> moves {};
    double sr; FxParams fx; std::array<State, maxBands + 1> states; Smooth out { 1 };
};

/** Gain computer shared by the compressors: level in dB to gain change in dB, with a soft knee. */
double curve (double level, double threshold, double slope, double knee)
{
    const double over = level - threshold;
    if (2 * over > knee) return slope * over;
    if (knee > 0 && 2 * over > -knee) { const double t = over + knee / 2; return slope * t * t / (2 * knee); }
    return 0;
}

class Compressor final : public Processor
{
public:
    explicit Compressor (double r) : sr (r) {}
    void update (const FxParams& x) override { p = x.p; makeup.target = dbToGain (p[5]); mix.target = p[6] / 100; hp.set (pass (BandType::highPass, p[7], sr).c.data()); }
    void reset() override { gr = 0; power = 0; hp.reset(); makeup.snap(); mix.snap(); }
    void process (float* L, float* R, int n, const float* sl, const float* sr2) override
    {
        const double slope = 1 / std::max (1.0, p[1]) - 1, ka = pole (p[3] / 1000, sr), kr = pole (p[4] / 1000, sr), kp = pole (0.01, sr), dm = makeup.step (n, sr), dx = mix.step (n, sr);
        const bool filter = p[7] > 21, rms = p[8] > 0.5; double m = makeup.cur, x = mix.cur, worst = 0;
        for (int i = 0; i < n; ++i)
        {
            double a = sl[i], b = sr2[i]; if (filter) { a = hp.left (a); b = hp.right (b); }
            double level = std::max (std::abs (a), std::abs (b));
            if (rms) { power = level * level + (power - level * level) * kp; level = std::sqrt (2 * power); }
            const double t = curve (gainToDb (level), p[0], slope, p[2]); gr = t + (gr - t) * (t < gr ? ka : kr); worst = std::min (worst, gr);
            m += dm; x += dx; const double g = 1 - x + x * m * std::pow (10.0, gr / 20); L[i] = (float) (L[i] * g); R[i] = (float) (R[i] * g);
        }
        if (gr > -1e-9) gr = 0; power = flush (power); makeup.finish (dm, m); mix.finish (dx, x); reduction = (float) worst;
    }

private:
    double sr, gr = 0, power = 0; std::array<double, 12> p {}; Biquad hp; Smooth makeup { 1 }, mix { 1 };
};

/** Linkwitz-Riley crossovers; the low band runs through the upper crossover's all-pass so the three sum flat. */
class Multiband final : public Processor
{
public:
    explicit Multiband (double r) : sr (r) {}
    void update (const FxParams& x) override
    {
        p = x.p; auto set = [this] (std::array<Biquad, 2>& f, BandType t, double hz) { const auto c = pass (t, hz, sr); for (auto& b : f) b.set (c.c.data()); };
        set (lowLp, BandType::lowPass, p[0]); set (lowHp, BandType::highPass, p[0]); set (highLp, BandType::lowPass, p[1]); set (highHp, BandType::highPass, p[1]); set (apLp, BandType::lowPass, p[1]); set (apHp, BandType::highPass, p[1]);
        for (int b = 0; b < 3; ++b) trim[(size_t) b].target = p[(size_t) (8 + b)];
    }
    void reset() override { for (auto* f : { &lowLp, &lowHp, &highLp, &highHp, &apLp, &apHp }) for (auto& b : *f) b.reset(); gr.fill (0); for (auto& t : trim) t.snap(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        const double slope = 1 / std::max (1.0, p[5]) - 1, ka = pole (p[6] / 1000, sr), kr = pole (p[7] / 1000, sr); double worst = 0, d[3];
        for (int b = 0; b < 3; ++b) d[b] = trim[(size_t) b].step (n, sr);
        auto l2 = [] (std::array<Biquad, 2>& f, double x) { return f[1].left (f[0].left (x)); }; auto r2 = [] (std::array<Biquad, 2>& f, double x) { return f[1].right (f[0].right (x)); };
        for (int i = 0; i < n; ++i)
        {
            const double lo = l2 (lowLp, L[i]), hi = l2 (lowHp, L[i]), lor = r2 (lowLp, R[i]), hir = r2 (lowHp, R[i]);
            const double band[3][2] { { l2 (apLp, lo) + l2 (apHp, lo), r2 (apLp, lor) + r2 (apHp, lor) }, { l2 (highLp, hi), r2 (highLp, hir) }, { l2 (highHp, hi), r2 (highHp, hir) } }; double a = 0, c = 0;
            for (size_t b = 0; b < 3; ++b)
            {
                const double t = curve (gainToDb (std::max (std::abs (band[b][0]), std::abs (band[b][1]))), p[2 + b], slope, 6); gr[b] = t + (gr[b] - t) * (t < gr[b] ? ka : kr); worst = std::min (worst, gr[b]);
                trim[b].cur += d[b]; const double g = std::pow (10.0, (gr[b] + trim[b].cur) / 20); a += band[b][0] * g; c += band[b][1] * g;
            }
            L[i] = (float) a; R[i] = (float) c;
        }
        for (auto& g : gr) if (g > -1e-9) g = 0;
        for (size_t b = 0; b < 3; ++b) if (d[b] == 0) trim[b].cur = trim[b].target;
        reduction = (float) worst;
    }

private:
    double sr; std::array<double, 12> p {}; std::array<Biquad, 2> lowLp, lowHp, highLp, highHp, apLp, apHp; std::array<double, 3> gr {}; std::array<Smooth, 3> trim;
};

/** Look-ahead limiter: a sliding minimum of the needed gain, smoothed by an equally long average, so it never overshoots what its ear hears. */
template <typename Ear> class Limiter final : public Processor
{
public:
    explicit Limiter (double r) : sr (r), la (juce::roundToInt (0.004 * r)), N (la + 1), W (la + 2), line (la + Ear::delay), avg ((size_t) N, 1.0), sum (N), qv ((size_t) W + 1), qt ((size_t) W + 1) {}
    int latency() const override { return line.len; }
    void update (const FxParams& x) override { p = x.p; drive.target = dbToGain (p[0]); }
    void reset() override { tl.reset(); tr.reset(); line.reset(); std::fill (avg.begin(), avg.end(), 1.0); sum = N; ai = head = count = 0; t = 0; env = 1; drive.snap(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        float dl[kBlock], dr[kBlock]; applyGain (drive, L, R, n, sr); line.process (L, R, dl, dr, n);
        const double ceil = dbToGain (p[1]), kr = pole (p[2] / 1000, sr); const int cap = W + 1; double worst = 1; if constexpr (requires { tl.above; }) tl.above = tr.above = ceil * 0.6;
        for (int i = 0; i < n; ++i)
        {
            const double pk = std::max (tl.tick (L[i]), tr.tick (R[i])), need = pk > ceil ? ceil / pk : 1;
            while (count > 0 && qv[(size_t) ((head + count - 1) % cap)] >= need) --count;
            const auto tail = (size_t) ((head + count++) % cap); qv[tail] = need; qt[tail] = t;
            if (qt[(size_t) head] <= t - W) { head = (head + 1) % cap; --count; }
            ++t; const double lowest = qv[(size_t) head]; env = lowest < env ? lowest : std::min (lowest, 1 + (env - 1) * kr);
            sum += env - avg[(size_t) ai]; avg[(size_t) ai] = env;
            if (++ai == N) { ai = 0; sum = 0; for (double v : avg) sum += v; } // stops rounding from building up
            const double g = std::min (1.0, sum / N); worst = std::min (worst, g);
            L[i] = (float) juce::jlimit (-ceil, ceil, dl[i] * g); R[i] = (float) juce::jlimit (-ceil, ceil, dr[i] * g);
        }
        reduction = (float) gainToDb (worst);
    }

private:
    double sr; int la, N, W; DelayLine line; std::vector<double> avg; double sum; std::vector<double> qv; std::vector<int64> qt; int ai = 0, head = 0, count = 0; int64 t = 0; double env = 1; Ear tl, tr; std::array<double, 12> p {}; Smooth drive { 1 };
};

class Gate final : public Processor
{
public:
    explicit Gate (double r) : sr (r) {}
    void update (const FxParams& x) override { p = x.p; }
    void reset() override { open = false; hold = 0; env = 0; first = true; }
    void process (float* L, float* R, int n, const float* sl, const float* sr2) override
    {
        const double on = dbToGain (p[0]), off = dbToGain (p[0] - 4), floor = dbToGain (p[1]), ka = pole (p[2] / 2300, sr), kr = pole (p[4] / 2300, sr), kd = pole (0.004, sr); const int holdN = juce::roundToInt (p[3] / 1000 * sr);
        if (first) { g = floor; first = false; }
        for (int i = 0; i < n; ++i)
        {
            const double x = peak (sl[i], sr2[i]); env = x > env ? x : x + (env - x) * kd;
            if (env >= on) { open = true; hold = holdN; } else if (open && env < off && --hold <= 0) open = false;
            const double to = open ? 1 : floor; g = to + (g - to) * (to > g ? ka : kr); L[i] = (float) (L[i] * g); R[i] = (float) (R[i] * g);
        }
        env = flush (env); reduction = (float) gainToDb (g);
    }

private:
    double sr, env = 0, g = 1; bool open = false, first = true; int hold = 0; std::array<double, 12> p {};
};

/** A bell whose gain follows the level inside it: out = x + (g - 1) * band. At rest it passes audio untouched. */
class DeEsser final : public Processor
{
public:
    explicit DeEsser (double r) : sr (r) {}
    void update (const FxParams& x) override
    {
        p = x.p; const double w = 2 * pi * std::min (p[0], sr * 0.45) / sr, al = std::sin (w) / (2 * 0.9), a0 = 1 + al; const double c[] { al / a0, 0, -al / a0, -2 * std::cos (w) / a0, (1 - al) / a0 }; bp.set (c);
    }
    void reset() override { bp.reset(); gr = 0; }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        const double ka = pole (0.0008, sr), kr = pole (0.045, sr); double worst = 0;
        for (int i = 0; i < n; ++i)
        {
            const double a = bp.left (L[i]), b = bp.right (R[i]), t = std::max (-p[2], curve (gainToDb (std::max (std::abs (a), std::abs (b))), p[1], -0.8, 6));
            gr = t + (gr - t) * (t < gr ? ka : kr); worst = std::min (worst, gr); const double g = std::pow (10.0, gr / 20) - 1;
            if (p[3] > 0.5) { L[i] = (float) a; R[i] = (float) b; } else { L[i] = (float) (L[i] + a * g); R[i] = (float) (R[i] + b * g); }
        }
        if (gr > -1e-9) gr = 0; reduction = (float) worst;
    }

private:
    double sr, gr = 0; Biquad bp; std::array<double, 12> p {};
};

/** Attack and sustain gain from differences between envelopes, so it follows shape and not loudness. */
class TransientCore
{
public:
    explicit TransientCore (double sr) : fast (pole (0.0004, sr)), slow (pole (0.02, sr)), rel (pole (0.045, sr)), lng (pole (0.35, sr)) {}
    void reset() { ff = fs = rf = rs = g = 0; }
    double tick (double x, double attack, double sustain)
    {
        constexpr double e = 1e-4; // an -80 dB floor keeps background noise from being shaped
        auto run = [x] (double& v, double up, double down) { v = x + (v - x) * (x > v ? up : down); }; run (ff, fast, rel); run (fs, slow, rel); run (rf, fast, rel); run (rs, fast, lng); double t = 0;
        if (attack != 0) t += attack * std::min (15.0, 8.686 * std::log ((ff + e) / (fs + e)));
        if (sustain != 0) t += sustain * std::min (15.0, 8.686 * std::log ((rs + e) / (rf + e)));
        return g = t + (g - t) * fast;
    }

private:
    double fast, slow, rel, lng, ff = 0, fs = 0, rf = 0, rs = 0, g = 0;
};

class Transient final : public Processor
{
public:
    explicit Transient (double r) : sr (r), core (r) {}
    void update (const FxParams& x) override { a = x.p[0] / 100; s = x.p[1] / 100; out.target = dbToGain (x.p[2]); }
    void reset() override { core.reset(); out.snap(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        double db = 0; for (int i = 0; i < n; ++i) if ((db = core.tick (peak (L[i], R[i]), a, s)) != 0) { const double g = std::pow (10.0, db / 20); L[i] = (float) (L[i] * g); R[i] = (float) (R[i] * g); }
        reduction = (float) db; applyGain (out, L, R, n, sr);
    }

private:
    double sr, a = 0, s = 0; TransientCore core; Smooth out { 1 };
};

/** Waveshaping at four times the rate, so new harmonics do not fold back as aliasing. */
class Saturation final : public Processor
{
public:
    explicit Saturation (double r) : sr (r), dry (32)
    {
        double sum = 0; for (int i = 0; i < taps; ++i) { const double x = (i - half) / 4.0 * 0.92, u = (double) (i - half) / (half + 1); fir[(size_t) i] = (x == 0 ? 1 : std::sin (pi * x) / (pi * x)) * bessel0 (8 * std::sqrt (1 - u * u)); sum += fir[(size_t) i]; }
        for (auto& v : fir) v /= sum;
        dc.set (pass (BandType::highPass, 8, sr).c.data());
    }
    int latency() const override { return 32; }
    void update (const FxParams& x) override { drive.target = dbToGain (x.p[0]); kind = juce::roundToInt (x.p[1]); tone.set (pass (BandType::lowPass, std::min (x.p[2], sr * 0.45), sr, 12).c.data()); filter = x.p[2] < 19900; mix.target = x.p[3] / 100; out.target = dbToGain (x.p[4]); }
    void reset() override { for (auto& c : ch) c = {}; dry.reset(); tone.reset(); dc.reset(); drive.snap(); mix.snap(); out.snap(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        float dl[kBlock], dr[kBlock]; dry.process (L, R, dl, dr, n); const double dd = drive.step (n, sr), dm = mix.step (n, sr); double g = drive.cur, m = mix.cur; float* io[2] { L, R };
        for (int i = 0; i < n; ++i)
        {
            g += dd; const double comp = std::pow (g, -0.7);
            for (int c = 0; c < 2; ++c)
            {
                auto& s = ch[(size_t) c]; s.up[(size_t) s.u] = s.up[(size_t) (s.u + upLen)] = io[c][i]; const double* in = s.up.data() + s.u + upLen; s.u = (s.u + 1) % upLen;
                double y = 0;
                for (int ph = 0; ph < 4; ++ph)
                {
                    double v = 0; for (int k = 0, t = ph; t < taps; ++k, t += 4) v += fir[(size_t) t] * in[-k];
                    s.down[(size_t) s.d] = s.down[(size_t) (s.d + taps)] = shape (v * 4 * g) * comp; const double* newest = s.down.data() + s.d + taps; s.d = (s.d + 1) % taps;
                    if (ph == 0) for (int k = 0; k < taps; ++k) y += fir[(size_t) k] * newest[-k]; // both filters together delay by exactly 32 samples
                }
                io[c][i] = (float) y;
            }
        }
        drive.finish (dd, g); dc.process (L, R, n); if (filter) tone.process (L, R, n); else tone.passed (L, R, n);
        for (int i = 0; i < n; ++i) { m += dm; L[i] = (float) (dl[i] + (L[i] - dl[i]) * m); R[i] = (float) (dr[i] + (R[i] - dr[i]) * m); }
        mix.finish (dm, m); applyGain (out, L, R, n, sr);
    }

private:
    static constexpr int half = 64, taps = 2 * half + 1, upLen = 33;
    struct Ch { std::array<double, upLen * 2> up {}; std::array<double, taps * 2> down {}; int u = 0, d = 0; };
    double shape (double x) const
    {
        if (kind == 1) { constexpr double b = 0.3; static const double o = std::tanh (b), k = 1 / (1 - o * o); return (std::tanh (x + b) - o) * k; }
        if (kind == 2) { const double c = juce::jlimit (-1.5, 1.5, x); return c - c * c * c * 4 / 27; }
        return std::tanh (x);
    }
    double sr; DelayLine dry; std::array<double, taps> fir {}; std::array<Ch, 2> ch; Biquad tone, dc; bool filter = false; int kind = 0; Smooth drive { 1 }, mix { 1 }, out { 1 };
};

/** Fractional read from a circular buffer with four-point Hermite interpolation. */
struct Tape
{
    std::vector<float> b; int w = 0;
    explicit Tape (int n) : b ((size_t) juce::nextPowerOfTwo (n + 8)) {}
    void reset() { std::fill (b.begin(), b.end(), 0.f); }
    void write (double v) { b[(size_t) w] = std::abs (v) < 1e-20 ? 0.f : (float) v; w = (w + 1) & ((int) b.size() - 1); }
    double read (double d) const
    {
        const int i = (int) d, mask = (int) b.size() - 1; const double f = d - i; auto at = [&] (int k) { return (double) b[(size_t) ((w - 1 - i - k) & mask)]; }; const double a = at (-1), x = at (0), y = at (1), z = at (2);
        const double c1 = (y - a) / 2, c2 = a - 2.5 * x + 2 * y - z / 2, c3 = (z - a) / 2 + 1.5 * (x - y); return ((c3 * f + c2) * f + c1) * f + x;
    }
};

class Delay final : public Processor
{
public:
    explicit Delay (double r) : sr (r), l (juce::roundToInt (4.1 * r)), rr (juce::roundToInt (4.1 * r)) {}
    void update (const FxParams& x) override { time.target = std::min (4.0, x.p[0] / 1000) * sr; fb = x.p[1] / 100; mix.target = x.p[2] / 100; hp.set (pass (BandType::highPass, x.p[3], sr).c.data()); lp.set (pass (BandType::lowPass, x.p[4], sr).c.data()); cross = x.p[5] > 0.5; }
    void reset() override { l.reset(); rr.reset(); hp.reset(); lp.reset(); time.snap(); mix.snap(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        const double dt = time.step (n, sr, 0.12), dm = mix.step (n, sr); double t = time.cur, m = mix.cur;
        for (int i = 0; i < n; ++i)
        {
            t += dt; m += dm; const double d = std::max (2.0, t), a = l.read (d), b = rr.read (d), fa = lp.left (hp.left (a)), fbk = lp.right (hp.right (b));
            if (cross) { l.write ((L[i] + R[i]) * 0.5 + fbk * fb); rr.write (fa); } else { l.write (L[i] + fa * fb); rr.write (R[i] + fbk * fb); }
            const double dry = std::min (1.0, 2 - 2 * m), wet = std::min (1.0, 2 * m); L[i] = (float) (L[i] * dry + fa * wet); R[i] = (float) (R[i] * dry + fbk * wet);
        }
        time.finish (dt, t); mix.finish (dm, m);
    }

private:
    double sr, fb = 0; bool cross = false; Tape l, rr; Biquad hp, lp; Smooth time, mix;
};

class Chorus final : public Processor
{
public:
    explicit Chorus (double r) : sr (r), l (juce::roundToInt (0.07 * r)), rr (juce::roundToInt (0.07 * r)) {}
    void update (const FxParams& x) override { rate = x.p[0]; depth.target = x.p[1] / 100 * x.p[2] * 0.9 / 1000 * sr; base.target = x.p[2] / 1000 * sr; fb = x.p[3] / 100; mix.target = x.p[4] / 100; }
    void reset() override { l.reset(); rr.reset(); phase = 0; la = ra = 0; depth.snap(); base.snap(); mix.snap(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        const double dd = depth.step (n, sr, 0.05), db = base.step (n, sr, 0.05), dm = mix.step (n, sr); double d = depth.cur, b = base.cur, m = mix.cur;
        for (int i = 0; i < n; ++i)
        {
            d += dd; b += db; m += dm; l.write (L[i] + la * fb); rr.write (R[i] + ra * fb); la = l.read (std::max (2.0, b + d * std::sin (2 * pi * phase))); ra = rr.read (std::max (2.0, b + d * std::cos (2 * pi * phase))); phase += rate / sr; if (phase >= 1) phase -= 1;
            L[i] = (float) (L[i] * (1 - m * 0.5) + la * m); R[i] = (float) (R[i] * (1 - m * 0.5) + ra * m);
        }
        depth.finish (dd, d); base.finish (db, b); mix.finish (dm, m);
    }

private:
    double sr, rate = 1, fb = 0, phase = 0, la = 0, ra = 0; Tape l, rr; Smooth depth, base, mix;
};

class Width final : public Processor
{
public:
    explicit Width (double r) : sr (r) {}
    void update (const FxParams& x) override { w.target = x.p[0] / 100; mono = x.p[1] >= 1; if (mono) hp.set (pass (BandType::highPass, x.p[1], sr).c.data()); }
    void reset() override { w.snap(); hp.reset(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        const double d = w.step (n, sr); double v = w.cur;
        for (int i = 0; i < n; ++i) { v += d; const double m = ((double) L[i] + R[i]) * 0.5; double s = ((double) L[i] - R[i]) * 0.5; if (mono) s = hp.left (s); s *= v; L[i] = (float) (m + s); R[i] = (float) (m - s); }
        w.finish (d, v);
    }

private:
    double sr; bool mono = false; Smooth w { 1 }; Biquad hp;
};

class BassEnhancer final : public Processor
{
public:
    explicit BassEnhancer (double r) : sr (r), kr (pole (0.03, r)) {}
    void update (const FxParams& x) override
    {
        const double f = x.p[0]; bell.set (designBand (BandType::bell, f, x.p[1], 0.8, 12, sr).c.data()); amt.target = x.p[2] / 100; sub.set (pass (BandType::highPass, x.p[3], sr).c.data());
        const auto c = pass (BandType::lowPass, f * 1.7, sr, 24); lp[0].set (c.c.data()); lp[1].set (c.c.data() + 5); hp.set (pass (BandType::highPass, f * 1.4, sr).c.data()); top.set (pass (BandType::lowPass, f * 8, sr).c.data());
    }
    void reset() override { for (auto* b : { &bell, &sub, &lp[0], &lp[1], &hp, &top }) b->reset(); el = er = 0; amt.snap(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        const double d = amt.step (n, sr); double m = amt.cur;
        // Chebyshev polynomials of the normalised low band add second and third harmonics in a fixed proportion at any level.
        auto harmonics = [this] (double x, double& e) { const double a = std::abs (x); e = a > e ? a : a + (e - a) * kr; const double u = e > 1e-7 ? x / e : 0; return e * (0.6 * (2 * u * u - 1) + 0.4 * (4 * u * u * u - 3 * u)); };
        for (int i = 0; i < n; ++i)
        {
            const double l = sub.left (L[i]), r = sub.right (R[i]), a = top.left (hp.left (harmonics (lp[1].left (lp[0].left (l)), el))), b = top.right (hp.right (harmonics (lp[1].right (lp[0].right (r)), er)));
            m += d; L[i] = (float) (bell.left (l) + a * m); R[i] = (float) (bell.right (r) + b * m);
        }
        el = flush (el); er = flush (er); amt.finish (d, m);
    }

private:
    double sr, kr, el = 0, er = 0; Biquad bell, sub, hp, top; std::array<Biquad, 2> lp; Smooth amt;
};

/** Works on x minus its low-pass, so neutral settings pass audio through exactly. */
class Clarity final : public Processor
{
public:
    explicit Clarity (double r) : sr (r), core (r) {}
    void update (const FxParams& x) override { lp.set (pass (BandType::lowPass, x.p[0], sr, 12, 0.6).c.data()); att = x.p[1] / 100; pres.target = dbToGain (x.p[2]); edge.target = x.p[3] / 100; }
    void reset() override { lp.reset(); core.reset(); pres.snap(); edge.snap(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        const double dp = pres.step (n, sr), de = edge.step (n, sr); double p = pres.cur, h = edge.cur, db = 0;
        for (int i = 0; i < n; ++i)
        {
            const double a = L[i] - lp.left (L[i]), b = R[i] - lp.right (R[i]); db = core.tick (std::max (std::abs (a), std::abs (b)), att, 0); p += dp; h += de; const double g = p * std::pow (10.0, db / 20) - 1;
            L[i] = (float) (L[i] + a * g + h * 0.5 * (std::tanh (4 * a) - a)); R[i] = (float) (R[i] + b * g + h * 0.5 * (std::tanh (4 * b) - b));
        }
        pres.finish (dp, p); edge.finish (de, h); reduction = (float) db;
    }

private:
    double sr, att = 0; Biquad lp; TransientCore core; Smooth pres { 1 }, edge;
};

class Hum final : public Processor
{
public:
    explicit Hum (double r) : sr (r) {}
    void update (const FxParams& x) override
    {
        p = x.p; many.target = std::min (juce::roundToInt (p[1]), (int) (sr * 0.45 / p[0])); if (std::isnan (many.cur)) many.snap();
        design();
    }
    void reset() override { many.snap(); design(); for (auto& b : s) b.reset(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        for (int at = 0; at < n;)
        {
            // When the number of harmonics changes, the filters come and go one after the other, each from nothing to its full depth.
            const bool moving = many.cur != many.target; const int m = moving ? std::min (32, n - at) : n - at;
            for (int i = 0; i < count; ++i) s[(size_t) i].process (L + at, R + at, m);
            if (moving) { const double d = many.step (m, sr, 0.04); many.finish (d, many.cur + d * m); if (std::abs (many.cur - many.target) < 0.001) many.snap(); design(); }
            at += m;
        }
    }

private:
    void design()
    {
        const double f = p[0]; count = std::min ((int) std::ceil (many.cur), (int) s.size());
        for (int i = 0; i < count; ++i)
        {
            // The bell's bandwidth is defined at half depth; this makes `width` the -3 dB width of the notch.
            const double depth = p[2] * std::min (1.0, many.cur - i);
            s[(size_t) i].set (designBand (BandType::bell, f * (i + 1), depth, f * (i + 1) / p[3] * std::pow (10.0, -depth / 40), 12, sr).c.data());
        }
        for (int i = count; i < (int) s.size(); ++i) s[(size_t) i].reset();
    }
    double sr; std::array<double, 12> p {}; int count = 0; Smooth many; std::array<Biquad, 16> s;
};

class Gain final : public Processor
{
public:
    explicit Gain (double r) : sr (r) {}
    void update (const FxParams& x) override { g.target = dbToGain (x.p[0]) * (x.p[1] > 0.5 ? -1 : 1); swap = x.p[2] > 0.5; mono = x.p[3] > 0.5; }
    void reset() override { g.snap(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        applyGain (g, L, R, n, sr); if (swap) for (int i = 0; i < n; ++i) std::swap (L[i], R[i]);
        if (mono) for (int i = 0; i < n; ++i) L[i] = R[i] = (L[i] + R[i]) * 0.5f;
    }

private:
    double sr; bool swap = false, mono = false; Smooth g { 1 };
};

/** Eight-line feedback delay network with a Householder matrix and frequency-dependent decay. */
class Reverb final : public Processor
{
public:
    explicit Reverb (double r) : sr (r), pre { std::vector<float> ((size_t) (0.2 * r) + 2), std::vector<float> ((size_t) (0.2 * r) + 2) }
    {
        for (size_t i = 0; i < 8; ++i) bufs[i].resize ((size_t) std::ceil (lines[i] * 1.5 * sr) + 2);
        static constexpr double diff[2][4] { { 0.0047, 0.0036, 0.0127, 0.0093 }, { 0.0051, 0.0033, 0.0121, 0.0099 } };
        for (size_t c = 0; c < 2; ++c) for (size_t k = 0; k < 4; ++k) ap[c][k].b.resize ((size_t) std::max (1, juce::roundToInt (diff[c][k] * sr)));
    }
    void update (const FxParams& x) override
    {
        const auto& p = x.p; mix.target = p[0] / 100; wantPd = juce::roundToInt (p[3] / 1000 * sr); decay = p[1]; damp = std::exp (-2 * pi * std::min (p[4], sr * 0.45) / sr); hp.set (pass (BandType::highPass, p[5], sr).c.data()); width.target = p[6] / 100;
        for (size_t i = 0; i < 8; ++i) wantLen[i] = std::max (1, juce::roundToInt (lines[i] * p[2] * sr)); if (len[0] == 0) settle(); else for (size_t i = 0; i < 8; ++i) fb[i] = std::pow (10.0, -3 * len[i] / (sr * decay));
    }
    void reset() override { for (auto& b : bufs) std::fill (b.begin(), b.end(), 0.f); for (auto& b : pre) std::fill (b.begin(), b.end(), 0.f); for (auto& c : ap) for (auto& a : c) std::fill (a.b.begin(), a.b.end(), 0.f); lp.fill (0); hp.reset(); mix.snap(); width.snap(); settle(); open.target = 1; open.snap(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        // Another size is another room. The sound of it dips for a moment, and the lengths change where nothing is heard.
        const bool moved = pd != wantPd || len != wantLen; if (moved && open.cur < 0.002) settle(); open.target = moved && open.cur >= 0.002 ? 0 : 1; const double dop = open.step (n, sr, open.target > 0 ? 0.012 : 0.004); double op = open.cur;
        const double dm = mix.step (n, sr), dw = width.step (n, sr); double m = mix.cur, wd = width.cur; const int P = (int) pre[0].size();
        for (int i = 0; i < n; ++i)
        {
            pre[0][(size_t) pw] = L[i]; pre[1][(size_t) pw] = R[i]; const auto rd = (size_t) ((pw - pd + P) % P); double a = hp.left (pre[0][rd]), b = hp.right (pre[1][rd]); pw = (pw + 1) % P;
            for (size_t k = 0; k < 4; ++k) { a = ap[0][k].tick (a); b = ap[1][k].tick (b); }
            double x[8], sum = 0;
            for (size_t k = 0; k < 8; ++k) { auto& bf = bufs[k]; const int cap = (int) bf.size(); int r = pos[k] - len[k]; if (r < 0) r += cap; const double v = bf[(size_t) r]; lp[k] = flush (v + (lp[k] - v) * damp); sum += x[k] = lp[k] * fb[k]; }
            const double wl = (x[0] - x[2] + x[4] - x[6]) * 0.5, wr = (x[1] - x[3] + x[5] - x[7]) * 0.5; sum *= 0.25;
            for (size_t k = 0; k < 8; ++k) { const double v = (k & 1 ? b : a) * 0.5 + x[k] - sum; bufs[k][(size_t) pos[k]] = std::abs (v) < 1e-20 ? 0.f : (float) v; if (++pos[k] == (int) bufs[k].size()) pos[k] = 0; }
            m += dm; wd += dw; op += dop; const double mid = (wl + wr) * 0.5 * op, side = (wl - wr) * 0.5 * wd * op, dry = std::min (1.0, 2 - 2 * m);
            L[i] = (float) (L[i] * dry + (mid + side) * m * 1.4); R[i] = (float) (R[i] * dry + (mid - side) * m * 1.4);
        }
        mix.finish (dm, m); width.finish (dw, wd); open.finish (dop, op);
    }

private:
    void settle() { len = wantLen; pd = wantPd; for (size_t i = 0; i < 8; ++i) fb[i] = std::pow (10.0, -3 * len[i] / (sr * decay)); }
    struct Allpass { std::vector<float> b; size_t i = 0; double tick (double x) { const double d = b[i], v = x - 0.62 * d; b[i] = std::abs (v) < 1e-20 ? 0.f : (float) v; if (++i == b.size()) i = 0; return d + 0.62 * v; } };
    static constexpr std::array<double, 8> lines { 0.0297, 0.0371, 0.0411, 0.0437, 0.0533, 0.0617, 0.0719, 0.0833 };
    double sr; std::array<std::vector<float>, 8> bufs; std::array<int, 8> len {}, pos {}; std::array<double, 8> fb {}, lp {}; std::array<std::vector<float>, 2> pre; int pw = 0, pd = 0, wantPd = 0; std::array<int, 8> wantLen {}; double damp = 0, decay = 1; Smooth open { 1 }; Biquad hp; std::array<std::array<Allpass, 4>, 2> ap; Smooth mix, width { 1 };
};

const std::array<double, denoiseFft>& denoiseWindow()
{
    static const auto w = [] { std::array<double, denoiseFft> a; for (int i = 0; i < denoiseFft; ++i) a[(size_t) i] = std::sqrt (0.5 - 0.5 * std::cos (2 * pi * i / denoiseFft)); return a; }(); return w;
}

/** STFT noise reduction with decision-directed Wiener gains. Left and right share one complex transform. */
class Denoise final : public Processor
{
public:
    int latency() const override { return N; }
    void update (const FxParams& x) override { p = x.p; noise = x.noise; }
    void reset() override { for (auto* a : { &inL, &inR, &ovL, &ovR }) a->fill (0); prev.fill (0); w = hold = 0; last = 0; }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        for (int i = 0; i < n; ++i)
        {
            const auto k = (size_t) w; const double a = ovL[k], b = ovR[k]; ovL[k] = ovR[k] = 0; inL[k] = L[i]; inR[k] = R[i]; L[i] = (float) a; R[i] = (float) b;
            w = (w + 1) & (N - 1); if ((w & (N / 4 - 1)) == 0) frame();
        }
    }

private:
    static constexpr int N = denoiseFft, H = N / 2 + 1; using Buf = std::array<double, N>;
    void frame()
    {
        const auto& win = denoiseWindow(); for (int i = 0; i < N; ++i) { const auto j = (size_t) ((w + i) & (N - 1)); re[(size_t) i] = inL[j] * win[(size_t) i]; im[(size_t) i] = inR[j] * win[(size_t) i]; }
        if (noise)
        {
            fft.forward (re.data(), im.data()); const double over = std::pow (10.0, p[1] / 10), floor = dbToGain (-p[0]); double e = 0, total = 0;
            for (int k = 0; k < H; ++k)
            {
                const auto a = (size_t) k, j = (size_t) ((N - k) & (N - 1)); const double P = (re[a] * re[a] + im[a] * im[a] + re[j] * re[j] + im[j] * im[j]) / 2; e += P;
                const double post = P / ((*noise)[a] * over + 1e-20), inst = std::max (0.0, post - 1), xi = std::max (0.94 * prev[a] + 0.06 * inst, 0.35 * inst), x = xi / (1 + xi); prev[a] = x * x * post; g[a] = x;
            }
            // An onset raises energy sharply; the gains are held open for the four frames that overlap it.
            if (e > 2.5 * last && e > 1e-9) hold = 4;
            last = e; const double keep = hold > 0 ? p[2] / 100 : 0; if (hold > 0) --hold; double a = g[0], b = g[0];
            for (int k = 0; k < H; ++k)
            {
                const double c = k + 1 < H ? g[(size_t) k + 1] : g[(size_t) k], s = juce::jlimit (floor, 1.0, 0.25 * a + 0.5 * b + 0.25 * c), v = s + (1 - s) * keep; a = b; b = c; total += v;
                re[(size_t) k] *= v; im[(size_t) k] *= v; if (k > 0 && k < N / 2) { re[(size_t) (N - k)] *= v; im[(size_t) (N - k)] *= v; }
            }
            reduction = (float) gainToDb (total / H); fft.inverse (re.data(), im.data());
        }
        else reduction = 0;
        for (int i = 0; i < N; ++i) { const auto j = (size_t) ((w + i) & (N - 1)); ovL[j] += 0.5 * re[(size_t) i] * win[(size_t) i]; ovR[j] += 0.5 * im[(size_t) i] * win[(size_t) i]; }
    }
    FFT fft { N }; Buf inL {}, inR {}, ovL {}, ovR {}, re {}, im {}; std::array<double, H> prev {}, g {}; int w = 0, hold = 0; double last = 0; std::array<double, 12> p {}; std::shared_ptr<const std::vector<double>> noise;
};
} // namespace

std::unique_ptr<Processor> makeFineLimiter (double sr) { return std::make_unique<Limiter<FinePeak>> (sr); }
static std::unique_ptr<Processor> makePlain (FxType, double sr);
std::unique_ptr<Processor> makeProcessor (FxType t, double sr)
{
    // These settings go straight into filters and feedback, so they have to be moved in small steps.
    auto glide = [&] (std::initializer_list<int> which) -> std::unique_ptr<Processor> { return std::make_unique<Glide> (makePlain (t, sr), t, which, sr); };
    switch (t)
    {
        case FxType::multiband:  return glide ({ 0, 1 });       // the two splits
        case FxType::limiter:    return glide ({ 1 });          // ceiling
        case FxType::deesser:    return glide ({ 0 });          // frequency
        case FxType::saturation: return glide ({ 2 });          // tone
        case FxType::reverb:     return glide ({ 1, 4, 5 });    // decay, damping, low cut
        case FxType::delay:      return glide ({ 1, 3, 4 });    // feedback, low cut, high cut
        case FxType::chorus:     return glide ({ 3 });          // feedback
        case FxType::bass:       return glide ({ 0, 1, 3 });    // centre, boost, sub cut
        case FxType::clarity:    return glide ({ 0 });          // split
        case FxType::amp:        return glide ({ 1, 2, 3, 4, 5, 7 }); // gain, the tone controls and where the microphone is
        case FxType::room:       return glide ({ 4, 5 });       // low cut, high cut
        default: return makePlain (t, sr);
    }
}
static std::unique_ptr<Processor> makePlain (FxType t, double sr)
{
    switch (t)
    {
        case FxType::eq: return std::make_unique<Eq> (sr);
        case FxType::compressor: return std::make_unique<Compressor> (sr);
        case FxType::multiband: return std::make_unique<Multiband> (sr);
        case FxType::limiter: return std::make_unique<Limiter<TruePeak>> (sr);
        case FxType::gate: return std::make_unique<Gate> (sr);
        case FxType::deesser: return std::make_unique<DeEsser> (sr);
        case FxType::transient: return std::make_unique<Transient> (sr);
        case FxType::saturation: return std::make_unique<Saturation> (sr);
        case FxType::reverb: return std::make_unique<Reverb> (sr);
        case FxType::delay: return std::make_unique<Delay> (sr);
        case FxType::chorus: return std::make_unique<Chorus> (sr);
        case FxType::width: return std::make_unique<Width> (sr);
        case FxType::bass: return std::make_unique<BassEnhancer> (sr);
        case FxType::clarity: return std::make_unique<Clarity> (sr);
        case FxType::hum: return std::make_unique<Hum> (sr);
        case FxType::denoise: return std::make_unique<Denoise>();
        case FxType::declick: return makeDeclick (sr);
        case FxType::declip: return makeDeclip (sr);
        case FxType::pitch: return makePitch (sr);
        case FxType::synth: return makeSynth (sr);
        case FxType::sampler: return makeSampler (sr);
        case FxType::room: return makeRoom (sr);
        case FxType::amp: return makeAmp (sr);
        case FxType::gain: return std::make_unique<Gain> (sr);
        case FxType::plugin: break;
    }
    return nullptr;
}

std::vector<float> learnNoise (const float* L, const float* R, int64 frames, bool quietest)
{
    constexpr int N = denoiseFft, H = N / 2 + 1; std::vector<std::pair<double, int64>> use;
    for (int64 s = 0; s + N <= frames; s += N / 4) { double e = 0; for (int64 i = s; i < s + N; i += 2) e += (double) L[i] * L[i] + (double) R[i] * R[i]; use.emplace_back (e, s); }
    if (use.empty()) throw std::runtime_error ("Select a longer stretch of noise");
    if (quietest)
    {
        std::erase_if (use, [] (auto& v) { return v.first <= 1e-12; }); // digital silence says nothing about the room
        if (use.empty()) throw std::runtime_error ("The audio is silent, so there is no noise to learn");
        std::sort (use.begin(), use.end()); use.resize (std::min (use.size(), std::max<size_t> (4, use.size() / 10)));
    }
    FFT fft (N); std::vector<double> re (N), im (N), acc (H); const auto& win = denoiseWindow();
    for (auto& [e, s] : use)
    {
        for (int i = 0; i < N; ++i) { re[(size_t) i] = L[s + i] * win[(size_t) i]; im[(size_t) i] = R[s + i] * win[(size_t) i]; }
        fft.forward (re.data(), im.data()); for (int k = 0; k < H; ++k) { const auto a = (size_t) k, j = (size_t) ((N - k) % N); acc[a] += (re[a] * re[a] + im[a] * im[a] + re[j] * re[j] + im[j] * im[j]) / 2; }
    }
    std::vector<float> out; for (double v : acc) out.push_back ((float) (10 * std::log10 (v / (double) use.size() + 1e-20))); return out;
}
} // namespace yosegi
