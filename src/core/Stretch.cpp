#include "Stretch.h"
#include "Dsp.h"
#include "Leveller.h"
#include "Spectral.h"

namespace yosegi
{
void parallel (int64 count, const std::function<void (int64, int64)>& work)
{
    const int n = (int) std::clamp<int64> (count, 1, std::max (1, juce::SystemStats::getNumPhysicalCpus() - 1)); if (n == 1) { work (0, count); return; }
    std::vector<std::thread> pool; std::exception_ptr error; std::mutex m;
    for (int t = 0; t < n; ++t) pool.emplace_back ([&, t] { try { work (count * t / n, count * (t + 1) / n); } catch (...) { const std::lock_guard g (m); if (! error) error = std::current_exception(); } });
    for (auto& t : pool) t.join(); if (error) std::rethrow_exception (error);
}

namespace
{
constexpr int layerFft = 1024, layerHop = 256, medianHalf = 8;

/** Sustained part of [from, from + n): bins that are steady in time rather than spread over frequency. */
std::vector<float> sustained (const PcmFile& f, int64 from, int n)
{
    constexpr int N = layerFft, H = N / 2 + 1; const int ch = f.channels, lead = N + medianHalf * layerHop, frames = (n + 2 * lead) / layerHop; const FFT fft (N); static const auto win = makeWindow (Window::hann, N);
    std::vector<float> re ((size_t) (frames * N)), im ((size_t) (frames * N)), mag ((size_t) (frames * H)), L (N), R (N);
    for (int t = 0; t < frames; ++t)
    {
        float *a = re.data() + t * N, *b = im.data() + t * N; f.read (from - lead + t * layerHop, N, L.data(), R.data()); for (int i = 0; i < N; ++i) { a[i] = L[(size_t) i] * win[(size_t) i]; b[i] = ch > 1 ? R[(size_t) i] * win[(size_t) i] : 0; }
        fft.forward (a, b); for (int k = 0; k < H; ++k) { const int j = (N - k) & (N - 1); mag[(size_t) (t * H + k)] = std::sqrt ((a[k] * a[k] + b[k] * b[k] + a[j] * a[j] + b[j] * b[j]) * 0.5f); }
    }
    constexpr int M = 2 * medianHalf + 1; std::array<float, M> v; auto median = [&v] { std::nth_element (v.begin(), v.begin() + medianHalf, v.end()); return v[medianHalf]; }; std::vector<double> out ((size_t) ((n + 2 * lead) * ch));
    for (int t = medianHalf; t < frames - medianHalf; ++t)
    {
        float *a = re.data() + t * N, *b = im.data() + t * N; const float* m = mag.data() + t * H;
        for (int k = 0; k < H; ++k)
        {
            for (int i = 0; i < M; ++i) v[(size_t) i] = m[(i - medianHalf) * H + k]; const float steady = median(); for (int i = 0; i < M; ++i) v[(size_t) i] = m[std::clamp (k + i - medianHalf, 0, H - 1)]; const float broad = median();
            const float s2 = steady * steady, b2 = broad * broad, g = s2 + b2 > 1e-20f ? s2 / (s2 + b2) : 0.f; const int j = (N - k) & (N - 1); a[k] *= g; b[k] *= g; if (j != k) { a[j] *= g; b[j] *= g; }
        }
        fft.inverse (a, b); for (int i = 0; i < N; ++i) { const auto p = (size_t) ((t * layerHop + i) * ch); out[p] += a[i] * win[(size_t) i] / 1.5; if (ch > 1) out[p + 1] += b[i] * win[(size_t) i] / 1.5; }
    }
    return { out.begin() + lead * ch, out.begin() + (lead + n) * ch };
}

/** Attack positions, found as sudden rises of the percussive layer. */
std::vector<int64> attacks (const PcmFile& x, const PcmFile& steady, int rate, const Job& job)
{
    constexpr int hop = 64; const int64 n = x.frames / hop; std::vector<float> e ((size_t) n);
    parallel (n, [&] (int64 a, int64 b) { float l[hop], r[hop], sl[hop], sr[hop]; for (int64 i = a; i < b; ++i) { x.read (i * hop, hop, l, r); steady.read (i * hop, hop, sl, sr); float s = 0; for (int k = 0; k < hop; ++k) { const float p = l[k] - sl[k], q = r[k] - sr[k]; s += p * p + q * q; } e[(size_t) i] = s / hop; } }); job.check();
    const float top = n ? *std::max_element (e.begin(), e.end()) : 0; std::vector<int64> out; if (top <= 1e-9f) return out; const int before = rate / 100 / hop + 1, apart = rate / 25 / hop, reach = rate / 100 / hop + 1;
    for (int64 i = before; i + reach < n; ++i)
    {
        float past = 0; for (int k = 1; k <= before; ++k) past += e[(size_t) (i - k)]; past /= (float) before; float now = 0; for (int k = 0; k < reach; ++k) now = std::max (now, e[(size_t) (i + k)]);
        if (e[(size_t) i] < 4 * past + top * 1e-6f || now < top * 3e-5f || now < 10 * past || (! out.empty() && i * hop - out.back() < apart * hop)) continue;
        // Splitting the layers leaves a faint smear before a hit, so the attack is where the level first reaches a good part of its peak.
        const auto end = std::min (n, i + 2 * reach); float high = 0; for (int64 k = i; k < end; ++k) high = std::max (high, e[(size_t) k]); while (e[(size_t) i] < high * 0.1f) ++i; out.push_back (i * hop); i += apart / 2;
    }
    return out;
}

/** Piecewise linear map between output and input time that runs at 1:1 around every attack. */
class TimeMap
{
public:
    TimeMap (const std::vector<int64>& hits, double speed, int64 frames, int rate)
    {
        const double k = std::min (1.0, 1 / speed), sr = rate; add (0, 0); double free = 0; // `free` is the input time up to which the map is settled
        for (size_t i = 0; i < hits.size(); ++i)
        {
            const double o = (double) hits[i], next = i + 1 < hits.size() ? (double) hits[i + 1] : (double) frames, gap = (next - o) * k, back = (o - free) * k, pre = std::min (0.045 * sr, back * 0.35), post = std::min (0.03 * sr, gap * 0.3);
            if (gap < 0.004 * sr) continue; add (o / speed - pre, o - pre); add (o / speed + post, o + post); free = o + post;
        }
        add ((double) frames / speed + 1, (double) frames + 1);
    }
    double input (double t) const { const auto b = std::clamp<size_t> ((size_t) (std::upper_bound (out.begin(), out.end(), t) - out.begin()), 1, out.size() - 1); const double w = (t - out[b - 1]) / (out[b] - out[b - 1]); return in[b - 1] + w * (in[b] - in[b - 1]); }

private:
    std::vector<double> out, in; void add (double o, double i) { if (! out.empty() && (o <= out.back() + 1e-6 || i <= in.back())) return; out.push_back (o); in.push_back (i); }
};
} // namespace

void stretchTime (const PcmFile& x, double speed, int rate, int64 outFrames, const juce::File& scratch, const std::function<void (const float*, int64)>& write, const Job& job, bool even)
{
    const int ch = x.channels; struct Clean { juce::File f; ~Clean() { f.deleteFile(); } } clean { scratch };
    {
        PcmWriter w (scratch); constexpr int64 part = 1 << 17; const int64 parts = (x.frames + part - 1) / part, batch = std::max (1, juce::SystemStats::getNumPhysicalCpus() - 1); std::vector<std::vector<float>> done ((size_t) batch);
        for (int64 p = 0; p < parts; p += batch)
        {
            const int64 n = std::min (batch, parts - p); parallel (n, [&] (int64 a, int64 b) { for (int64 i = a; i < b; ++i) done[(size_t) i] = sustained (x, (p + i) * part, (int) std::min (part, x.frames - (p + i) * part)); });
            for (int64 i = 0; i < n; ++i) w.write (done[(size_t) i].data(), (int64) done[(size_t) i].size()); job.update (0.4 * (double) (p + n) / (double) parts, "Finding attacks");
        }
        w.finish();
    }
    const auto steady = PcmFile::open ({ scratch.getFullPathName(), x.frames, ch }); if (! steady) throw std::runtime_error ("Not enough memory to change the speed"); const auto hits = attacks (x, *steady, rate, job); const TimeMap map (hits, speed, x.frames, rate);

    const int N = rate > 60000 ? 8192 : 4096, hop = N / 4, H = N / 2 + 1; const FFT fft (N); const auto win = makeWindow (Window::hann, N); const auto size = (size_t) N, half = (size_t) H;
    using Reals = std::vector<float>; using Bins = std::vector<std::complex<double>>; Reals L (size), R (size), re (size), im (size); Bins a (half), b (half), pa (half), pb (half), ya (half), yb (half); std::vector<double> mag (half); std::vector<int> peaks;
    auto spectrum = [&] (const PcmFile& from, double centre, Bins& l, Bins& r)
    {
        from.read ((int64) std::llround (centre) - N / 2, N, L.data(), R.data()); for (size_t i = 0; i < size; ++i) { re[i] = L[i] * win[i]; im[i] = ch > 1 ? R[i] * win[i] : 0; } fft.forward (re.data(), im.data());
        for (size_t k = 0; k < half; ++k) { const auto j = (size - k) & (size - 1); l[k] = std::complex<double> (re[k] + re[j], im[k] - im[j]) * 0.5; r[k] = std::complex<double> (im[k] + im[j], re[j] - re[k]) * 0.5; }
    };

    // Both layers add into one window of output that starts at `origin`; the percussive one needs far shorter frames.
    constexpr int pn = 256, ph = 64; const auto pw = makeWindow (Window::hann, pn); std::vector<double> sum[2] { std::vector<double> (size * 2), std::vector<double> (size * 2) }; int64 origin = -N / 2 - pn - (even ? hop : 0), nextHit = origin; float pl[pn], pr[pn], sl[pn], sr[pn]; std::vector<float> out;
    auto add = [&] (int c, int64 at, double v) { if (at >= origin) sum[c][(size_t) (at - origin)] += v; };
    // To keep the level, the attacks stay apart from the rest until that has been raised.
    std::vector<double> hits_[2] { std::vector<double> (even ? size * 2 : 0), std::vector<double> (even ? size * 2 : 0) }; auto addHit = [&] (int c, int64 at, double v) { if (! even) add (c, at, v); else if (at >= origin) hits_[c][(size_t) (at - origin)] += v; };
    auto give = [&] (int64 at, const double* l, const double* r, size_t n) { out.clear(); for (size_t i = 0; i < n; ++i) if (const int64 k = at + (int64) i; k >= 0 && k < outFrames) { out.push_back ((float) l[i]); if (ch > 1) out.push_back ((float) r[i]); } write (out.data(), (int64) out.size()); };
    std::optional<Leveller> leveller; if (even) { float top = 0; for (int64 i = 0, all = x.frames * ch; i < all; ++i) top = std::max (top, std::abs (x.data()[i])); job.check(); leveller.emplace (rate, N, hop, std::isfinite (top) ? top : 1.0, give); }
    // The first piece reaches half into the sound. One before it is there as well when the level counts, or the first moments would be missing a part of it.
    const int64 begins = even ? -1 : 0;
    for (int64 m = begins; origin < outFrames; ++m)
    {
        const double in = map.input ((double) (m * hop)); if (leveller) { spectrum (x, in, a, b); leveller->expect (a, b); } spectrum (*steady, in - hop, pa, pb); spectrum (*steady, in, a, b); peaks.clear(); for (size_t k = 0; k < half; ++k) mag[k] = std::norm (a[k]) + std::norm (b[k]);
        for (int k = 0; k < H; ++k) { const double v = mag[(size_t) k]; bool top = v > 0; for (int d = 1; d <= 2 && top; ++d) top = (k < d || v > mag[(size_t) (k - d)]) && (k + d >= H || v >= mag[(size_t) (k + d)]); if (top) peaks.push_back (k); }
        // The phase step between two output frames equals the step the input makes over the same distance.
        // It is taken at each spectral peak and shared by the bins around it, for both channels, which keeps partials and the stereo image whole.
        for (size_t p = 0; p < peaks.size(); ++p)
        {
            const auto k = (size_t) peaks[p]; std::complex<double> turn = 1;
            // A sound that has just begun keeps the phase it was recorded with.
            if (m > begins && mag[k] < 12 * (std::norm (pa[k]) + std::norm (pb[k]))) { const auto z = std::norm (a[k]) >= std::norm (b[k]) ? ya[k] * std::conj (pa[k]) : yb[k] * std::conj (pb[k]); if (std::abs (z) > 1e-30) turn = z / std::abs (z); }
            const int from = p ? (peaks[p - 1] + peaks[p]) / 2 + 1 : 0, to = p + 1 < peaks.size() ? (peaks[p] + peaks[p + 1]) / 2 : H - 1; for (int j = from; j <= to; ++j) { a[(size_t) j] *= turn; b[(size_t) j] *= turn; }
        }
        for (size_t k : { (size_t) 0, half - 1 }) { a[k] = a[k].real(); b[k] = b[k].real(); } ya = a; yb = b;
        for (size_t k = 0; k < half; ++k) { const auto j = (size - k) & (size - 1); re[k] = (float) (a[k].real() - b[k].imag()); im[k] = (float) (a[k].imag() + b[k].real()); re[j] = (float) (a[k].real() + b[k].imag()); im[j] = (float) (b[k].real() - a[k].imag()); }
        re[half - 1] = (float) a[half - 1].real(); im[half - 1] = (float) b[half - 1].real(); re[0] = (float) a[0].real(); im[0] = (float) b[0].real(); fft.inverse (re.data(), im.data());
        for (int i = 0; i < N; ++i) { const double g = win[(size_t) i] / 1.5; add (0, m * hop - N / 2 + i, re[(size_t) i] * g); add (1, m * hop - N / 2 + i, im[(size_t) i] * g); }

        const int64 ready = (m + 1) * hop - N / 2; // nothing later adds before this frame
        for (; nextHit - pn / 2 < ready; nextHit += ph)
        {
            const auto src = (int64) std::llround (map.input ((double) nextHit)) - pn / 2; x.read (src, pn, pl, pr); steady->read (src, pn, sl, sr);
            for (int i = 0; i < pn; ++i) { const double g = pw[(size_t) i] * 0.5; addHit (0, nextHit - pn / 2 + i, (pl[i] - sl[i]) * g); addHit (1, nextHit - pn / 2 + i, (pr[i] - sr[i]) * g); }
        }
        const auto n = (size_t) (ready - origin); const double *steady_[] { sum[0].data(), sum[1].data() }, *struck[] { hits_[0].data(), hits_[1].data() };
        if (leveller) leveller->add (origin, steady_, struck, n); else give (origin, sum[0].data(), sum[1].data(), n);
        if (even) for (auto& v : hits_) { std::move (v.begin() + (long long) n, v.end(), v.begin()); std::fill (v.end() - (long long) n, v.end(), 0.0); }
        for (auto& v : sum) { std::move (v.begin() + (long long) n, v.end(), v.begin()); std::fill (v.end() - (long long) n, v.end(), 0.0); } origin = ready;
        if ((m & 31) == 0) job.update (0.4 + 0.6 * juce::jlimit (0.0, 1.0, (double) ready / (double) outFrames), "Changing speed");
    }
    if (leveller) leveller->finish();
}
} // namespace yosegi
