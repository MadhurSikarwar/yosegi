#include "Room.h"
#include "FxParts.h"
#include "Filters.h"
#include "Pcm.h"

namespace yosegi
{
namespace
{
constexpr int bands = 7; // octaves from 125 Hz to 8 kHz
using Bands = std::array<double, bands>;
/** Share of the energy each material takes from a sound that meets it. */
const Bands plaster { 0.14, 0.10, 0.06, 0.05, 0.04, 0.04, 0.04 }, wood { 0.18, 0.12, 0.10, 0.09, 0.08, 0.08, 0.09 }, carpet { 0.05, 0.10, 0.22, 0.38, 0.55, 0.65, 0.70 }, stone { 0.02, 0.02, 0.03, 0.03, 0.04, 0.05, 0.06 }, seats { 0.22, 0.32, 0.42, 0.50, 0.54, 0.56, 0.58 }, foam { 0.35, 0.60, 0.85, 0.95, 0.97, 0.97, 0.97 }, curtain { 0.10, 0.25, 0.45, 0.60, 0.65, 0.65, 0.65 };
const Bands air { 0.0001, 0.0003, 0.0006, 0.0010, 0.0019, 0.0058, 0.0203 }; // per metre
struct Room { double x, y, z; const Bands *side, *end, *floor, *ceiling; double distance; };
const Room rooms[] {
    { 2.6, 2.1, 2.3, &foam, &foam, &carpet, &foam, 0.5 },      // vocal booth
    { 7.4, 5.6, 3.2, &wood, &curtain, &wood, &plaster, 1.8 },     // studio
    { 11, 8.2, 4.6, &plaster, &wood, &wood, &plaster, 3.0 },      // chamber
    { 27, 15, 11, &wood, &plaster, &seats, &plaster, 7.5 },       // wooden hall
    { 46, 25, 18, &plaster, &wood, &seats, &plaster, 13 },        // concert hall
    { 58, 23, 24, &stone, &stone, &stone, &plaster, 12 },         // church
    { 3.4, 5.2, 14, &stone, &stone, &stone, &stone, 3.0 },        // stairwell
};
constexpr double speed = 343;

/** Splits a stereo response into octaves and puts it together again with its own gain per band already in place. */
void combine (std::array<std::vector<double>, bands>& L, std::array<std::vector<double>, bands>& R, double sr, Response& out)
{
    const int n = (int) L[0].size(); FFT fft (n); std::vector<double> re ((size_t) n), im ((size_t) n);
    for (int b = 0; b < bands; ++b)
    {
        fft.forward (L[(size_t) b].data(), R[(size_t) b].data()); const double centre = 125 * std::pow (2, b);
        for (int k = 0; k <= n / 2; ++k)
        {
            // Raised-cosine bands that overlap and add up to one. The outer bands keep everything beyond them.
            const double o = k ? std::log2 (k * sr / n / centre) : -99; double w = std::abs (o) >= 1 ? 0 : 0.5 + 0.5 * std::cos (pi * o); if ((b == 0 && o < 0) || (b == bands - 1 && o > 0)) w = 1;
            for (int i : { k, (n - k) % n }) { re[(size_t) i] += w * L[(size_t) b][(size_t) i]; im[(size_t) i] += w * R[(size_t) b][(size_t) i]; if (k == 0 || k == n / 2) break; }
        }
    }
    fft.inverse (re.data(), im.data()); out.l.resize ((size_t) n); out.r.resize ((size_t) n); for (int i = 0; i < n; ++i) { out.l[(size_t) i] = (float) re[(size_t) i]; out.r[(size_t) i] = (float) im[(size_t) i]; }
}

Response compute (const Room& q, double sr)
{
    const double volume = q.x * q.y * q.z, a1 = 2 * q.x * q.z, a2 = 2 * q.y * q.z, a3 = q.x * q.y, area = a1 + a2 + 2 * a3; Bands fall; // seconds for 60 dB in each band
    for (size_t b = 0; b < bands; ++b) { const double mean = (a1 * (*q.side)[b] + a2 * (*q.end)[b] + a3 * ((*q.floor)[b] + (*q.ceiling)[b])) / area; fall[b] = std::min (7.0, 0.161 * volume / (-area * std::log (1 - mean) + 4 * air[b] * volume)); }
    Response out; out.seconds = (fall[2] + fall[3]) / 2; const int n = juce::nextPowerOfTwo ((int) (std::min (6.0, *std::max_element (fall.begin(), fall.end()) * 1.1 + 0.1) * sr)); std::array<std::vector<double>, bands> L, R; for (auto* v : { &L, &R }) for (auto& x : *v) x.assign ((size_t) n, 0.0);
    // Each wall mirrors the source. Every mirror image, and every image of an image, is one echo with its own time, level and colour.
    const double sx = q.x * 0.5 - q.distance / 2 * 0.94, sy = q.y * 0.46, sz = std::min (1.5, q.z * 0.6), mx = q.x * 0.5 + q.distance / 2 * 0.94, my = q.y * 0.55, mz = std::min (1.8, q.z * 0.7), spread = std::min (0.6, q.y * 0.12), first = std::sqrt (juce::square (mx - sx) + juce::square (my - sy) + juce::square (mz - sz)) / speed;
    const double mix = std::clamp (0.0024 * std::sqrt (volume), 0.012, 0.11), reach = (first + mix * 1.6) * speed; const int nx = (int) (reach / q.x / 2) + 1, ny = (int) (reach / q.y / 2) + 1, nz = (int) (reach / q.z / 2) + 1; juce::Random random (17);
    for (int i = -nx; i <= nx; ++i) for (int j = -ny; j <= ny; ++j) for (int k = -nz; k <= nz; ++k) for (int m = 0; m < 8; ++m)
    {
        const int u = m & 1, v = (m >> 1) & 1, w = m >> 2; const double x = (1 - 2 * u) * sx + 2 * i * q.x, y = (1 - 2 * v) * sy + 2 * j * q.y, z = (1 - 2 * w) * sz + 2 * k * q.z; const int hx = std::abs (i - u) + std::abs (i), hy = std::abs (j - v) + std::abs (j), low = std::abs (k - w), high = std::abs (k);
        for (int c = 0; c < 2; ++c)
        {
            const double d = std::sqrt (juce::square (x - mx) + juce::square (y - my - (c ? spread : -spread)) + juce::square (z - mz)), t = d / speed - first + 0.0005; if (t < 0 || t > mix * 1.5 || (hx + hy + low + high == 0)) continue;
            const double fade = t < mix ? 1 : 0.5 + 0.5 * std::cos (pi * (t - mix) / (mix * 0.5)), place = t * sr; const int at = (int) place; const double f = place - at; if (at + 1 >= n) continue;
            for (size_t b = 0; b < bands; ++b) { const double g = fade * first * speed / d * std::pow (1 - (*q.end)[b], hx * 0.5) * std::pow (1 - (*q.side)[b], hy * 0.5) * std::pow (1 - (*q.floor)[b], low * 0.5) * std::pow (1 - (*q.ceiling)[b], high * 0.5) * std::exp (-air[b] * d / 2); auto& to = (c ? R : L)[b]; to[(size_t) at] += g * (1 - f); to[(size_t) at + 1] += g * f; }
        }
    }
    // Later on the echoes are too many to count. They behave like noise that fades at the rate the materials allow, starting at the level the echoes left off.
    for (size_t b = 0; b < bands; ++b)
    {
        const int a = (int) (mix * 0.5 * sr), e = (int) (mix * 1.0 * sr); double power = 0; for (int i = a; i < e; ++i) power += juce::square (L[b][(size_t) i]) + juce::square (R[b][(size_t) i]); power /= 2.0 * std::max (1, e - a); const double level = std::sqrt (power) * std::pow (10.0, 3 * mix * 0.75 / fall[b]);
        for (int i = (int) (mix * sr); i < n; ++i) { const double t = i / sr, in = t < mix * 1.5 ? 0.5 - 0.5 * std::cos (pi * (t - mix) / (mix * 0.5)) : 1, g = level * in * std::pow (10.0, -3 * t / fall[b]); if (g < 1e-9 && t > mix * 1.5) break; auto gauss = [&] { return std::sqrt (-2 * std::log (std::max (1e-12, random.nextDouble()))) * std::cos (2 * pi * random.nextDouble()); }; L[b][(size_t) i] += g * gauss(); R[b][(size_t) i] += g * gauss(); }
    }
    combine (L, R, sr, out); return out;
}

/** Steel plate: no single echoes, but highs that arrive before lows. */
Response plate (double sr)
{
    Response r; r.seconds = 2.2; const int n = juce::nextPowerOfTwo ((int) (3.2 * sr)); std::array<std::vector<double>, bands> L, R; for (auto* v : { &L, &R }) for (auto& x : *v) x.assign ((size_t) n, 0.0); juce::Random q (5); const double fall[] { 3.4, 3.0, 2.5, 2.1, 1.7, 1.2, 0.8 };
    for (size_t b = 0; b < bands; ++b) for (int i = 0; i < n; ++i) { const double t = i / sr, start = 0.012 / std::sqrt (std::pow (2.0, (double) b)), g = t < start ? 0 : std::min (1.0, (t - start) / 0.002) * std::pow (10.0, -3 * t / fall[b]); if (t > 0.1 && g < 1e-6) break; L[b][(size_t) i] = g * (q.nextDouble() * 2 - 1); R[b][(size_t) i] = g * (q.nextDouble() * 2 - 1); }
    combine (L, R, sr, r); return r;
}

/** Convolution in blocks. Most of the work for the coming block only needs sound from the past, so it is spread over the blocks before it. */
class RoomReverb final : public Processor
{
public:
    static constexpr int B = Impulse::block, H = Impulse::bins, most = 8 * 192000 / B / 2;
    explicit RoomReverb (double r) : sr (r), longest ((int) (6.2 * r) / B + 2), dry (B), pre (juce::roundToInt (0.25 * r) + 2) { for (size_t c = 0; c < 2; ++c) { hr[c].assign ((size_t) longest * H, 0.f); hi[c].assign ((size_t) longest * H, 0.f); } }
    int latency() const override { return B; }
    void update (const FxParams& x) override
    {
        const auto& p = x.p; mix.target = p[1] / 100; wantPd = juce::jlimit (0, pre.len - 1, juce::roundToInt (p[3] / 1000 * sr)); if (! now && ! next) pd = wantPd; hp.set (designBand (BandType::highPass, p[4], 0, 0.707, 12, sr).c.data()); lp.set (designBand (BandType::lowPass, std::min (p[5], sr * 0.45), 0, 0.707, 12, sr).c.data()); width.target = p[6] / 100; if (x.impulse != now) next = x.impulse;
    }
    void reset() override { for (size_t c = 0; c < 2; ++c) { std::fill (hr[c].begin(), hr[c].end(), 0.f); std::fill (hi[c].begin(), hi[c].end(), 0.f); in[c].fill (0); last[c].fill (0); out[c].fill (0); sr_[c].fill (0); si[c].fill (0); } dry.reset(); pre.reset(); hp.reset(); lp.reset(); at = 0; head = 0; done = 1; now = next ? next : now; next = nullptr; pd = wantPd; open.target = 1; open.snap(); mix.snap(); width.snap(); }
    void process (float* L, float* R, int n, const float*, const float*) override
    {
        float dl[kBlock], dr[kBlock]; dry.process (L, R, dl, dr, n);
        // Another room, or another way to it, takes the place of the one before where nothing is heard of either.
        const bool moved = (now && next) || pd != wantPd; if (open.cur < 0.002) pd = wantPd; open.target = moved && now ? 0 : 1; const double dop = open.step (n, sr, open.target > 0 ? 0.012 : 0.004); double op = open.cur;
        const double dm = mix.step (n, sr), dw = width.step (n, sr); double m = mix.cur, w = width.cur;
        for (int i = 0; i < n; ++i)
        {
            float a, b; pre.tick (L[i], R[i], pd, a, b); in[0][(size_t) at] = (float) lp.left (hp.left (a)); in[1][(size_t) at] = (float) lp.right (hp.right (b)); const double x = out[0][(size_t) at], y = out[1][(size_t) at]; m += dm; w += dw; op += dop; const double mid = (x + y) * 0.5 * op, side = (x - y) * 0.5 * w * op, d = std::min (1.0, 2 - 2 * m), g = std::min (1.0, 2 * m);
            L[i] = (float) (dl[i] * d + (mid + side) * g); R[i] = (float) (dr[i] * d + (mid - side) * g); if (++at == B) { at = 0; turn(); }
        }
        mix.finish (dm, m); width.finish (dw, w); open.finish (dop, op); if (now) ahead (1 + (int) ((int64) (now->pieces - 1) * (at + kBlock) / B));
    }

private:
    /** Sums the parts of the next block that come from sound already heard, up to piece `to`. */
    void ahead (int to)
    {
        to = std::min (to, now->pieces); for (; done < to; ++done)
        {
            const int k = ((head - done) % longest + longest) % longest; // head is where the block being collected will go
            for (size_t c = 0; c < 2; ++c) { const float *__restrict ar = hr[c].data() + (size_t) k * H, *__restrict ai = hi[c].data() + (size_t) k * H, *__restrict br = now->re[c].data() + (size_t) done * H, *__restrict bi = now->im[c].data() + (size_t) done * H; float *__restrict yr = sr_[c].data(), *__restrict yi = si[c].data(); for (int i = 0; i < H; ++i) { yr[i] += ar[i] * br[i] - ai[i] * bi[i]; yi[i] += ar[i] * bi[i] + ai[i] * br[i]; } }
        }
    }
    void turn()
    {
        for (int i = 0; i < B; ++i) { re[(size_t) i] = last[0][(size_t) i]; im[(size_t) i] = last[1][(size_t) i]; re[(size_t) (B + i)] = in[0][(size_t) i]; im[(size_t) (B + i)] = in[1][(size_t) i]; } last = in; fft.forward (re.data(), im.data());
        // Left and right share one transform and are told apart by symmetry.
        float *lr = hr[0].data() + (size_t) head * H, *li = hi[0].data() + (size_t) head * H, *rr = hr[1].data() + (size_t) head * H, *ri = hi[1].data() + (size_t) head * H; for (int k = 0; k < H; ++k) { const auto a = (size_t) k, b = (size_t) ((2 * B - k) % (2 * B)); lr[k] = (re[a] + re[b]) * 0.5f; li[k] = (im[a] - im[b]) * 0.5f; rr[k] = (im[a] + im[b]) * 0.5f; ri[k] = (re[b] - re[a]) * 0.5f; }
        if (next && (! now || open.cur < 0.002)) { now = next; next = nullptr; done = 1; for (size_t c = 0; c < 2; ++c) { sr_[c].fill (0); si[c].fill (0); } }
        if (! now) { for (auto& o : out) o.fill (0); head = (head + 1) % longest; return; }
        ahead (now->pieces); done = 0; ahead (1);
        for (int k = 0; k < H; ++k) { const auto a = (size_t) k, b = (size_t) ((2 * B - k) % (2 * B)); const float x = sr_[0][a], xi = si[0][a], y = sr_[1][a], yi = si[1][a]; re[a] = x - yi; im[a] = xi + y; re[b] = x + yi; im[b] = y - xi; } fft.inverse (re.data(), im.data());
        for (int i = 0; i < B; ++i) { out[0][(size_t) i] = re[(size_t) (B + i)]; out[1][(size_t) i] = im[(size_t) (B + i)]; } for (size_t c = 0; c < 2; ++c) { sr_[c].fill (0); si[c].fill (0); } done = 1; head = (head + 1) % longest;
    }
    struct Pre { std::vector<float> l, r; int w = 0; const int len; explicit Pre (int n) : l ((size_t) n), r ((size_t) n), len (n) {} void reset() { std::fill (l.begin(), l.end(), 0.f); std::fill (r.begin(), r.end(), 0.f); } void tick (float a, float b, int d, float& x, float& y) { l[(size_t) w] = a; r[(size_t) w] = b; const auto k = (size_t) ((w - d + len) % len); x = l[k]; y = r[k]; w = (w + 1) % len; } };
    double sr; int longest; FFT fft { 2 * B }; std::array<std::vector<float>, 2> hr, hi; std::array<std::array<float, B>, 2> in {}, last {}, out {}; std::array<std::array<float, H>, 2> sr_ {}, si {}; std::array<float, 2 * B> re {}, im {}; std::shared_ptr<const Impulse> now, next; DelayLine dry; Pre pre; Biquad hp, lp; Smooth mix { 0 }, width { 1 }; Smooth open { 1 }; int at = 0, head = 0, done = 1, pd = 0, wantPd = 0;
};
} // namespace

std::shared_ptr<const Response> roomResponse (int room, double sr)
{
    static juce::CriticalSection lock; static std::map<std::pair<int, int>, std::shared_ptr<const Response>> made; const juce::ScopedLock sl (lock); auto& r = made[{ room, (int) sr }];
    if (! r) r = std::make_shared<const Response> (room == 7 ? plate (sr) : compute (rooms[juce::jlimit (0, 6, room)], sr)); return r;
}

std::shared_ptr<const Impulse> impulseFor (const Effect& e, double sr)
{
    const int room = juce::roundToInt (e.params[0]); const double decay = e.params[2] / 100; const bool own = room == 8 && e.impulse.frames > 0;
    static juce::CriticalSection lock; static std::vector<std::pair<String, std::shared_ptr<const Impulse>>> kept; const auto key = String (room) + "|" + String (decay, 3) + "|" + String (sr) + "|" + (own ? e.impulse.path : String()); { const juce::ScopedLock sl (lock); for (auto& k : kept) if (k.first == key) return k.second; }
    std::vector<float> l, r; double seconds = 1;
    if (own) { const auto f = PcmFile::open (e.impulse); if (! f) return nullptr; const int n = (int) std::min<int64> (f->frames, (int64) (6 * sr)); l.resize ((size_t) n); r.resize ((size_t) n); f->read (0, n, l.data(), r.data()); double total = 0; for (int i = 0; i < n; ++i) total += (double) l[(size_t) i] * l[(size_t) i]; double sum = 0; int at = 0; while (at < n && sum < total * 0.999) { sum += (double) l[(size_t) at] * l[(size_t) at]; ++at; } seconds = std::max (0.1, at / sr * 2); }
    else { const auto a = roomResponse (std::min (room, 7), sr); l = a->l; r = a->r; seconds = a->seconds; }
    // A longer or shorter decay tilts the whole response. What has faded to nothing is left out.
    const double tilt = 6.907755 / sr / seconds * (1 - 1 / decay); double energy = 0, top = 0; for (size_t i = 0; i < l.size(); ++i) { const float g = (float) std::exp (tilt * (double) i); l[i] *= g; r[i] *= g; energy += (double) l[i] * l[i] + (double) r[i] * r[i]; top = std::max ({ top, (double) std::abs (l[i]), (double) std::abs (r[i]) }); }
    size_t n = l.size(); while (n > 1 && std::max (std::abs (l[n - 1]), std::abs (r[n - 1])) < top * 3e-5) --n; n = std::min (n, (size_t) (6 * sr)); const float g = (float) (1 / std::sqrt (energy / 2 + 1e-20)); const bool cut = n == l.size() || n == (size_t) (6 * sr); if (cut) for (size_t i = n - std::min<size_t> (n, (size_t) (0.02 * sr)); i < n; ++i) { const float f = (float) (n - i) / (float) std::min<size_t> (n, (size_t) (0.02 * sr)); l[i] *= f; r[i] *= f; }
    auto out = std::make_shared<Impulse>(); constexpr int B = Impulse::block, H = Impulse::bins; out->pieces = (int) ((n + B - 1) / B); for (size_t c = 0; c < 2; ++c) { out->re[c].resize ((size_t) out->pieces * H); out->im[c].resize ((size_t) out->pieces * H); } FFT fft (2 * B); std::vector<float> re (2 * B), im (2 * B);
    for (int p = 0; p < out->pieces; ++p) { std::fill (re.begin(), re.end(), 0.f); std::fill (im.begin(), im.end(), 0.f); for (size_t i = 0; i < B; ++i) if (const size_t k = (size_t) p * B + i; k < n) { re[i] = l[k] * g; im[i] = r[k] * g; } fft.forward (re.data(), im.data()); for (int k = 0; k < H; ++k) { const auto a = (size_t) k, b = (size_t) ((2 * B - k) % (2 * B)), q = (size_t) p * H + a; out->re[0][q] = (re[a] + re[b]) * 0.5f; out->im[0][q] = (im[a] - im[b]) * 0.5f; out->re[1][q] = (im[a] + im[b]) * 0.5f; out->im[1][q] = (re[b] - re[a]) * 0.5f; } }
    const juce::ScopedLock sl (lock); kept.emplace_back (key, out); if (kept.size() > 12) kept.erase (kept.begin()); return out;
}

std::unique_ptr<Processor> makeRoom (double sr) { return std::make_unique<RoomReverb> (sr); }
} // namespace yosegi
