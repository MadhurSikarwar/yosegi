#pragma once
#include "Juce.h"

/** Small DSP building blocks. Nothing here allocates while processing. */
namespace yosegi
{
using juce::int64;
using juce::String;

inline double dbToGain (double db) { return db <= -120 ? 0.0 : std::pow (10.0, db / 20); }
inline double gainToDb (double g) { return g > 1e-12 ? 20 * std::log10 (g) : -240.0; }
/** One-pole coefficient that covers 63% of a step in the given time. */
inline double pole (double seconds, double sr) { return seconds <= 0 ? 0.0 : std::exp (-1.0 / (seconds * sr)); }
inline double flush (double v) { return std::abs (v) < 1e-25 ? 0.0 : v; }

constexpr double pi = 3.14159265358979323846;
constexpr int kBlock = 128;

/** Moves a parameter toward its target once per block; callers ramp across the samples. */
struct Smooth
{
    double cur = NAN, target = 0;
    explicit Smooth (double t = 0) : target (t) {}
    void snap() { cur = target; }
    double step (int n, double sr, double seconds = 0.012)
    {
        if (std::isnan (cur)) cur = target;
        const double next = std::abs (target - cur) < 1e-6 ? target : target + (cur - target) * std::exp (-n / (seconds * sr));
        return (next - cur) / n;
    }
    void finish (double delta, double reached) { cur = delta == 0 ? target : reached; }
};

/** Biquad in transposed direct form II, stereo, double precision. Coefficients are b0 b1 b2 a1 a2.
    The memory of this form has the coefficients in it, so new coefficients do not fit an old memory, and that is a click. For this the filter also knows its last two samples, and works out from them what its memory would be if it had always been the new filter. While the coefficients stay the same, that changes nothing, to the last bit. */
class Biquad
{
public:
    void set (const double* c)
    {
        if (b0 == c[0] && b1 == c[1] && b2 == c[2] && a1 == c[3] && a2 == c[4]) return;
        b0 = c[0]; b1 = c[1]; b2 = c[2]; a1 = c[3]; a2 = c[4]; fit();
    }
    void reset() { l1 = l2 = r1 = r2 = 0; l = r = {}; }
    /** For a filter that is switched off: this went past it unchanged. When it is switched on it goes on from there. */
    template <typename T> void passed (const T* L, const T* R, int n)
    {
        for (int i = std::max (0, n - 2); i < n; ++i) { l.add (L[i], L[i]); r.add (R[i], R[i]); }
        fit();
    }

    template <typename T> void process (T* L, T* R, int n)
    {
        for (int i = 0; i < n; ++i) { L[i] = (T) left (L[i]); R[i] = (T) right (R[i]); }
        l1 = flush (l1); l2 = flush (l2); r1 = flush (r1); r2 = flush (r2);
    }
    double left (double x) { const double y = b0 * x + l1; l1 = b1 * x - a1 * y + l2; l2 = b2 * x - a2 * y; l.add (x, y); return y; }
    double right (double x) { const double y = b0 * x + r1; r1 = b1 * x - a1 * y + r2; r2 = b2 * x - a2 * y; r.add (x, y); return y; }

private:
    /** The last two samples that went in and came out, the newest first. */
    struct Past { double x1 = 0, x2 = 0, y1 = 0, y2 = 0; void add (double x, double y) { x2 = x1; x1 = x; y2 = y1; y1 = y; } };
    void fit()
    {
        auto one = [this] (const Past& p, double& s1, double& s2) { s1 = flush (b1 * p.x1 - a1 * p.y1 + b2 * p.x2 - a2 * p.y2); s2 = flush (b2 * p.x1 - a2 * p.y1); };
        one (l, l1, l2); one (r, r1, r2);
    }
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, l1 = 0, l2 = 0, r1 = 0, r2 = 0; Past l, r;
};

class DelayLine
{
public:
    explicit DelayLine (int length) : len (length), bl ((size_t) length), br ((size_t) length) {}
    const int len;
    void reset() { std::fill (bl.begin(), bl.end(), 0.f); std::fill (br.begin(), br.end(), 0.f); w = 0; }
    /** Reads the signal `len` samples late. Works in place. */
    void process (const float* L, const float* R, float* oL, float* oR, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float l = L[i], r = R[i];
            if (len == 0) { oL[i] = l; oR[i] = r; continue; }
            oL[i] = bl[(size_t) w]; oR[i] = br[(size_t) w]; bl[(size_t) w] = l; br[(size_t) w] = r;
            if (++w == len) w = 0;
        }
    }

private:
    std::vector<float> bl, br;
    int w = 0;
};

/** In-place radix-2 complex FFT with precomputed twiddles. */
class FFT
{
public:
    explicit FFT (int n) : size (n), co ((size_t) n / 2), si ((size_t) n / 2), rev ((size_t) n)
    {
        jassert (juce::isPowerOfTwo (n));
        for (int i = 0; i < n / 2; ++i) { co[(size_t) i] = std::cos (2 * pi * i / n); si[(size_t) i] = std::sin (2 * pi * i / n); }
        for (int i = 0, j = 0; i < n; ++i) { rev[(size_t) i] = j; int b = n >> 1; while (b && (j & b)) { j ^= b; b >>= 1; } j |= b; }
    }
    const int size;
    template <typename T> void forward (T* re, T* im) const { run (re, im, -1); }
    template <typename T> void inverse (T* re, T* im) const
    {
        run (re, im, 1);
        for (int i = 0; i < size; ++i) { re[i] /= (T) size; im[i] /= (T) size; }
    }

private:
    std::vector<double> co, si;
    std::vector<int> rev;
    template <typename T> void run (T* re, T* im, int dir) const
    {
        for (int i = 0; i < size; ++i) if (const int j = rev[(size_t) i]; j > i) { std::swap (re[i], re[j]); std::swap (im[i], im[j]); }
        for (int len = 2; len <= size; len <<= 1)
        {
            const int half = len >> 1, step = size / len;
            for (int i = 0; i < size; i += len)
                for (int j = 0, k = 0; j < half; ++j, k += step)
                {
                    const T wr = (T) co[(size_t) k], wi = (T) (dir * si[(size_t) k]); const int a = i + j, b = a + half;
                    const T tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
                }
        }
    }
};

inline double bessel0 (double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; }

/** Inter-sample peak estimate from a 4x Kaiser-windowed sinc interpolator, in the manner of BS.1770. */
class TruePeak
{
public:
    static constexpr int taps = 16, delay = 8;
    TruePeak() : fir (table()) {}
    void reset() { hist.fill (0); w = 0; }
    /** Largest level at the sample `delay` ago and the three points interpolated after it. */
    double tick (double x)
    {
        hist[(size_t) w] = hist[(size_t) (w + taps)] = x; w = (w + 1) % taps;
        const double* newest = hist.data() + w + taps - 1;
        double m = std::abs (newest[-delay]);
        for (auto& f : fir) { double s = 0; for (int k = 0; k < taps; ++k) s += f[(size_t) k] * newest[-k]; m = std::max (m, std::abs (s)); }
        return m;
    }

private:
    using Table = std::array<std::array<double, taps>, 3>;
    const Table& fir;
    std::array<double, taps * 2> hist {};
    int w = 0;
    static const Table& table()
    {
        static const Table t = [] {
            Table h {};
            for (int p = 0; p < 3; ++p)
            {
                double sum = 0;
                for (int k = 0; k < taps; ++k)
                {
                    const double x = k - taps / 2 + (p + 1) / 4.0, u = x / (taps / 2);
                    sum += h[(size_t) p][(size_t) k] = std::sin (pi * x) / (pi * x) * bessel0 (4 * std::sqrt (std::max (0.0, 1 - u * u)));
                }
                for (auto& v : h[(size_t) p]) v /= sum;
            }
            return h;
        }();
        return t;
    }
};

/** The same with eight points for each sample and a filter that reaches 64 samples to each side. TruePeak can miss 0.7 dB of a sharp stroke, and this one 0.02. The other way round, short filters like that one, which most meters have, sometimes read more than there is. A ceiling should hold whoever measures it, so the higher of the two counts. It only looks closer where that one finds something above `above`, because it takes thirty times as long. */
class FinePeak
{
public:
    static constexpr int points = 8, taps = 128, delay = taps / 2; double above = 0;
    FinePeak() : fir (table()) {}
    void reset() { hist.fill (0); w = 0; quick.reset(); late.fill (0); q = 0; }
    double tick (double x)
    {
        hist[(size_t) w] = hist[(size_t) (w + taps)] = (float) x; w = (w + 1) % taps; const double near = std::exchange (late[(size_t) q], quick.tick (x)); q = (q + 1) % (int) late.size(); if (near <= above) return near;
        const float* h = hist.data() + w; float m = std::max ((float) near, std::abs (h[taps / 2 - 1])); for (auto& f : fir) { std::array<float, 8> s {}; for (size_t k = 0; k < taps; k += 8) for (size_t l = 0; l < 8; ++l) s[l] += f[k + l] * h[k + l]; m = std::max (m, std::abs (s[0] + s[1] + s[2] + s[3] + s[4] + s[5] + s[6] + s[7])); } return m;
    }

private:
    using Table = std::array<std::array<float, taps>, points - 1>; const Table& fir; std::array<float, taps * 2> hist {}; int w = 0; TruePeak quick; std::array<double, delay - TruePeak::delay> late {}; int q = 0;
    static const Table& table()
    {
        static const Table t = [] { Table h {}; for (int p = 0; p < points - 1; ++p) { std::array<double, taps> v; double sum = 0; for (int k = 0; k < taps; ++k) { const double x = k - delay + 1 - (p + 1.0) / points, u = x / delay; sum += v[(size_t) k] = std::sin (pi * x) / (pi * x) * bessel0 (5 * std::sqrt (std::max (0.0, 1 - u * u))); } for (int k = 0; k < taps; ++k) h[(size_t) p][(size_t) k] = (float) (v[(size_t) k] / sum); } return h; }(); return t;
    }
};
} // namespace yosegi
