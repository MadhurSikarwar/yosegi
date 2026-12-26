#include "FxParts.h"

namespace yosegi
{
namespace
{
/** Finds damaged samples and fills them in from what is around them.
    The sound is modelled as a resonating filter fed by noise (an autoregressive model). Missing samples are those that need the least noise. */
class Repair : public Processor
{
public:
    static constexpr int hop = 2048, side = 1024, size = hop + 2 * side, order = 32;
    explicit Repair (double r) : sr (r) { ch[1].at = hop / 2; for (auto& c : ch) { c.work.assign (size, 0.0); c.next.assign (hop, 0.f); c.out.assign (hop, 0.f); c.raw.assign (size, 0.f); } }
    int latency() const override { return hop + side; }
    void reset() override { for (auto& c : ch) { std::fill (c.work.begin(), c.work.end(), 0.0); std::fill (c.next.begin(), c.next.end(), 0.f); std::fill (c.out.begin(), c.out.end(), 0.f); std::fill (c.raw.begin(), c.raw.end(), 0.f); c.top = 0; } ch[0].at = 0; ch[1].at = hop / 2; }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        float* io[] { L, R };
        for (int i = 0; i < n; ++i)
        {
            // The channels work half a frame apart, so that their work never falls into the same moment.
            for (size_t k = 0; k < 2; ++k) { auto& c = ch[k]; c.next[(size_t) c.at] = io[k][i]; io[k][i] = c.out[(size_t) c.at]; if (++c.at == hop) { c.at = 0; frame (c); } }
        }
    }

protected:
    struct Channel { std::vector<double> work; std::vector<float> next, out, raw; double top = 0; int at = 0; };
    static double dot (const double* a, const double* b, int n) { double s[4] {}; int i = 0; for (; i + 3 < n; i += 4) for (int k = 0; k < 4; ++k) s[k] += a[i + k] * b[i + k]; for (; i < n; ++i) s[0] += a[i] * b[i]; return s[0] + s[1] + s[2] + s[3]; }
    /** Marks damaged samples in `bad` and repairs x. */
    virtual void repair (Channel&, double* x) = 0;
    virtual float result (float repaired, float original) const { juce::ignoreUnused (original); return repaired; }

    /** Filter that predicts each sample from the ones before it. a[0] is 1. */
    bool model (const double* x)
    {
        std::array<double, order + 1> r {}; for (int i = 0; i < size; ++i) shaped[(size_t) i] = x[i] * (0.5 - 0.5 * std::cos (2 * pi * (i + 0.5) / size));
        for (int k = 0; k <= order; ++k) r[(size_t) k] = dot (shaped.data() + k, shaped.data(), size - k);
        if (r[0] < 1e-9) return false; r[0] *= 1 + 1e-9; a.fill (0); a[0] = 1; double e = r[0];
        for (int i = 1; i <= order; ++i)
        {
            double k = r[(size_t) i]; for (int j = 1; j < i; ++j) k += a[(size_t) j] * r[(size_t) (i - j)]; k /= -e; auto b = a; for (int j = 1; j < i; ++j) b[(size_t) j] += k * a[(size_t) (i - j)]; b[(size_t) i] = k; a = b; e *= 1 - k * k; if (e <= 0) return false;
        }
        for (int d = 0; d <= order; ++d) { double s = 0; for (int k = 0; k + d <= order; ++k) s += a[(size_t) k] * a[(size_t) (k + d)]; corr[(size_t) d] = s; } for (int k = 0; k <= order; ++k) back[(size_t) k] = a[(size_t) (order - k)]; return true;
    }

    /** Replaces the samples listed in `bad`, in rising order. Only neighbours within the filter's length interact, so the equations form a narrow band. */
    void fill (double* x, int count)
    {
        constexpr int w = order + 1;
        for (int i = 0; i < count; ++i)
        {
            const int t = bad[(size_t) i]; double rhs = 0; for (int d = -order; d <= order; ++d) if (const int k = t + d; k >= 0 && k < size && ! broken[(size_t) k]) rhs -= corr[(size_t) std::abs (d)] * x[k];
            auto* row = band.data() + (size_t) i * w; std::fill_n (row, w, 0.0); for (int j = std::max (0, i - order); j <= i; ++j) if (const int d = t - bad[(size_t) j]; d <= order) row[j - i + order] = corr[(size_t) d];
            // Cholesky factorisation of one row, and forward substitution.
            for (int j = std::max (0, i - order); j <= i; ++j)
            {
                double s = row[j - i + order]; const auto* other = band.data() + (size_t) j * w; for (int k = std::max ({ 0, i - order, j - order }); k < j; ++k) s -= row[k - i + order] * other[k - j + order];
                row[j - i + order] = j == i ? std::sqrt (std::max (1e-12, s)) : s / other[order];
            }
            for (int k = std::max (0, i - order); k < i; ++k) rhs -= row[k - i + order] * y[(size_t) k]; y[(size_t) i] = rhs / row[order];
        }
        for (int i = count; --i >= 0;)
        {
            double s = y[(size_t) i]; for (int k = i + 1; k < std::min (count, i + order + 1); ++k) s -= band[(size_t) k * w + (size_t) (i - k + order)] * y[(size_t) k]; y[(size_t) i] = s / band[(size_t) i * w + order];
        }
        for (int i = 0; i < count; ++i) x[bad[(size_t) i]] = y[(size_t) i];
    }

    double sr; std::array<double, 12> p {}; std::array<double, order + 1> a {}, back {}, corr {}; std::vector<int> bad = std::vector<int> (size); std::vector<char> broken = std::vector<char> (size); int fixed = 0;

private:
    void frame (Channel& c)
    {
        std::copy (c.work.begin() + hop, c.work.end(), c.work.begin()); std::copy (c.raw.begin() + hop, c.raw.end(), c.raw.begin()); for (int i = 0; i < hop; ++i) { c.raw[(size_t) (size - hop + i)] = c.next[(size_t) i]; c.work[(size_t) (size - hop + i)] = c.next[(size_t) i]; }
        // What lies ahead has no neighbours on its far side yet. It is repaired again in the next round, from the original.
        std::copy (c.work.begin(), c.work.end(), whole.begin()); repair (c, whole.data()); std::copy_n (whole.begin() + side, hop, c.work.begin() + side);
        for (int i = 0; i < hop; ++i) c.out[(size_t) i] = result ((float) c.work[(size_t) (side + i)], c.raw[(size_t) (side + i)]);
    }
    std::array<Channel, 2> ch; std::vector<double> shaped = std::vector<double> (size), whole = std::vector<double> (size), y = std::vector<double> (size), band = std::vector<double> ((size_t) size * (order + 1));
};

class Declick final : public Repair
{
public:
    using Repair::Repair;
    void update (const FxParams& x) override { p = x.p; }

private:
    float result (float now, float was) const override { return p[2] > 0.5 ? was - now : now; }
    void repair (Channel&, double* x) override
    {
        // Clicks spoil the model of the sound they sit in. It is made again from the first result, which then finds and fills them more exactly.
        std::copy_n (x, size, first.begin()); int count = 0;
        for (int round = 0; round < 3; ++round) { if (! model (x)) return; std::copy (first.begin(), first.end(), x); count = search (x); if (count == 0) break; fill (x, count); }
        reduction = (float) -fixed;
    }
    /** Lists the damaged samples and returns how many there are. */
    int search (const double* x)
    {
        // A click cannot be predicted from either side. Taking the smaller of both errors keeps its edges sharp.
        for (int i = 0; i < size; ++i) { const double f = i >= order ? dot (back.data(), x + i - order, order + 1) : 0, b = i + order < size ? dot (a.data(), x + i, order + 1) : 0; err[(size_t) i] = i < order ? std::abs (b) : i + order >= size ? std::abs (f) : std::min (std::abs (f), std::abs (b)); }
        std::copy (err.begin(), err.end(), mid.begin()); std::nth_element (mid.begin(), mid.begin() + size / 2, mid.end()); const double typical = mid[size / 2] + 1e-7, cap = typical * 12; sum[0] = 0; for (int i = 0; i < size; ++i) sum[(size_t) i + 1] = sum[(size_t) i] + std::min (err[(size_t) i], cap);
        // Around the start of a note the error stays high afterwards; after a click it falls back. The louder side sets the threshold.
        const double k = 40 * std::pow (0.1, p[0] / 100); const int longest = std::max (2, juce::roundToInt (p[1] / 1000 * sr)), near_ = longest / 2 + 24, far_ = near_ + 480; auto mean = [&] (int from, int to) { from = std::clamp (from, 0, size); to = std::clamp (to, 0, size); return to - from < 32 ? 0.0 : (sum[(size_t) to] - sum[(size_t) from]) / (to - from); };
        int count = 0; std::fill (broken.begin(), broken.end(), char (0)); fixed = 0;
        for (int i = order; i < size - order; ++i)
        {
            const double limit = k * std::max ({ typical, mean (i - far_, i - near_), mean (i + near_, i + far_) }); if (err[(size_t) i] < limit) continue;
            int end = i; for (int j = i + 1; j < std::min (size - order, end + 12); ++j) if (err[(size_t) j] > limit * 0.25) end = j; if (end - i + 1 > longest) { i = end; continue; }
            for (int j = std::max (order, i - 2); j <= std::min (size - order - 1, end + 2); ++j) if (! broken[(size_t) j]) { broken[(size_t) j] = 1; bad[(size_t) count++] = j; } ++fixed; i = end + 2;
        }
        return count;
    }
    std::vector<double> first = std::vector<double> (size);
    std::vector<double> err = std::vector<double> (size), mid = std::vector<double> (size), sum = std::vector<double> (size + 1);
};

class Declip final : public Repair
{
public:
    using Repair::Repair;
    void update (const FxParams& x) override { p = x.p; out.target = dbToGain (p[1]); }
    void reset() override { Repair::reset(); out.snap(); }
    void process (float* L, float* R, int n, const float* sl, const float* sr_) override
    {
        Repair::process (L, R, n, sl, sr_);
        const double d = out.step (n, sr); double v = out.cur; for (int i = 0; i < n; ++i) { v += d; L[i] *= (float) v; R[i] *= (float) v; } out.finish (d, v);
    }

private:
    Smooth out { 1 };
    void repair (Channel& c, double* x) override
    {
        // Clipping leaves flat tops at the loudest level there is. That level is remembered for some seconds.
        double top = 0; for (int i = 0; i < size; ++i) top = std::max (top, std::abs ((double) c.raw[(size_t) i])); c.top = std::max (top, c.top * std::pow (10.0, -(double) hop / sr / 20)); if (c.top < 0.02) { reduction = 0; return; }
        const double level = c.top * (1 - 0.0005 * std::pow (100.0, p[0] / 100)); int count = 0; std::fill (broken.begin(), broken.end(), char (0));
        for (int i = side / 2; i < size - order;) { if (std::abs (c.raw[(size_t) i]) < level) { ++i; continue; } int j = i; while (j < size - order && std::abs (c.raw[(size_t) j]) >= level && (c.raw[(size_t) j] > 0) == (c.raw[(size_t) i] > 0)) ++j; if (j - i >= 3) for (int k = i; k < j; ++k) { broken[(size_t) k] = 1; bad[(size_t) count++] = k; } i = j; }
        if (count == 0 || count > size / 2) { reduction = 0; return; } double most = 1;
        // The first model is spoilt by the flat tops, so it is made again from each result.
        for (int round = 0; round < 4; ++round) { if (! model (x)) return; fill (x, count); for (int i = 0; i < count; ++i) { const int k = bad[(size_t) i]; const double s = c.raw[(size_t) k] > 0 ? 1 : -1, was = std::abs ((double) c.raw[(size_t) k]); x[k] = s * juce::jlimit (was, c.top * 4, s * x[k]); most = std::max (most, std::abs (x[k]) / c.top); } }
        reduction = (float) -gainToDb (most);
    }
};
} // namespace

std::unique_ptr<Processor> makeDeclick (double sr) { return std::make_unique<Declick> (sr); }
std::unique_ptr<Processor> makeDeclip (double sr) { return std::make_unique<Declip> (sr); }
} // namespace yosegi
