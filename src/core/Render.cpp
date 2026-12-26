#include "Render.h"

namespace yosegi
{
Render::Render (const Project& p, const String& target, PluginFactory* f, bool original) : patient (f), project (p), engine (p.sampleRate, &patient) { engine.setTarget (target); engine.original = original; engine.setProject (p); engine.reset(); }

/** A mono file has one channel, so its loudness is half of what the same sound measures on two. */
static void measure (LoudnessMeter& m, const float* L, const float* R, int n, bool mono) { static constexpr float none[kBlock] {}; m.process (L, mono ? none : R, n); }

LoudnessReport Render::run (int64 start, int64 end, const Writer& write, const Hooks& h)
{
    if (end <= start) throw std::runtime_error ("There is nothing to render in this range");
    // A run-up lets gates, compressors and reverbs settle before a region in the middle of a song.
    const int64 preroll = std::min<int64> (start, (int64) std::ceil (engine.sr * 2 / kBlock) * kBlock), total = end - start; int64 skip = preroll + engine.latency(), done = 0;
    std::vector<float> out (kBlock * 2 * 32); size_t fill = 0; float L[kBlock], R[kBlock]; auto meter = std::make_unique<LoudnessMeter> (engine.sr); int begun = 1;
    for (int64 i = 0, blocks = 0; done < total; i += kBlock)
    {
        engine.process (start - preroll + i, kBlock, L, R);
        // Each time the delay is longer than ever before, so this comes to an end. One that goes on growing is not waited for.
        if (h.again && begun < 6 && engine.settle (true)) { ++begun; h.again(); engine.setProject (project); engine.reset(); skip = preroll + engine.latency(); done = 0; fill = 0; meter = std::make_unique<LoudnessMeter> (engine.sr); i = -kBlock; continue; }
        if (mono) for (int k = 0; k < kBlock; ++k) L[k] = R[k] = (L[k] + R[k]) * 0.5f; const int from = (int) std::clamp<int64> (skip - i, 0, kBlock); if (from == kBlock) continue;
        const int n = (int) std::min<int64> (kBlock - from, total - done); measure (*meter, L + from, R + from, n, mono);
        for (int k = from; k < from + n; ++k) { out[fill++] = L[k]; out[fill++] = R[k]; } done += n;
        if (fill > out.size() - kBlock * 2 || done == total) { write (out.data(), (int64) fill); fill = 0; }
        if ((++blocks & 127) == 0) { if (h.cancelled && h.cancelled()) throw Cancelled(); if (h.progress) h.progress ((double) done / (double) total); }
    }
    return meter->report();
}

Normaliser::Normaliser (double sr, double gainDb, double ceilingDb, bool one) : meter (sr), limiter (makeFineLimiter (sr)), gain (dbToGain (gainDb)), skip (limiter->latency()), mono (one)
{
    limiter->update (FxParams (makeEffect (FxType::limiter, { { "ceiling", ceilingDb } }))); limiter->reset();
}
std::pair<const float*, int64> Normaliser::process (float* x, int64 frames)
{
    float L[kBlock], R[kBlock];
    for (int64 i = 0; i < frames; i += kBlock)
    {
        const int n = (int) std::min<int64> (kBlock, frames - i); for (int k = 0; k < n; ++k) { L[k] = (float) (x[(i + k) * 2] * gain); R[k] = (float) (x[(i + k) * 2 + 1] * gain); }
        limiter->process (L, R, n, L, R); for (int k = 0; k < n; ++k) { x[(i + k) * 2] = L[k]; x[(i + k) * 2 + 1] = R[k]; }
        if (const int s = (int) std::clamp<int64> (skip - i, 0, n); s < n) measure (meter, L + s, R + s, n - s, mono);
    }
    const auto s = std::min (skip, frames); skip -= s; return { x + s * 2, (frames - s) * 2 };
}

LoudnessReport levelFile (const juce::File& from, int64 frames, double sr, double loudness, const juce::File& out, std::pair<double, double> target, bool mono, const Render::Hooks& h)
{
    PcmWriter w (out); std::vector<float> buf (1 << 16);
    auto pass = [&] (double gain, bool store)
    {
        Normaliser n (sr, gain, target.second, mono); juce::FileInputStream in (from);
        // Silence follows only until the limiter has let go of the last sample. More of it would be measured as if it were in the file.
        for (int64 left = frames + n.latency(); left > 0;)
        {
            if (h.cancelled && h.cancelled()) throw Cancelled();
            const int64 now = std::min (left, (int64) buf.size() / 2); std::fill (buf.begin(), buf.end(), 0.f); in.read (buf.data(), (int) (now * 2 * (int64) sizeof (float)));
            const auto [x, count] = n.process (buf.data(), now); if (store) w.write (x, count); left -= now;
        }
        return n.meter.report();
    };
    // The limiter takes some loudness away, so each trial measures how much is missing before the file is written.
    double gain = target.first - loudness;
    for (int i = 0; i < 6; ++i) { const double miss = target.first - pass (gain, false).integrated; if (h.progress) h.progress ((i + 1) / 8.0); if (std::abs (miss) < 0.05) break; gain += juce::jlimit (-3.0, 6.0, miss * 1.3); }
    const auto rep = pass (gain, true);
    w.finish(); return rep;
}

LoudnessReport bounceToFile (Render& r, int64 start, int64 end, const juce::File& out, std::optional<std::pair<double, double>> target, const Render::Hooks& h)
{
    if (! target) { std::optional<PcmWriter> w (out); auto hooks = h; hooks.again = [&] { w.emplace (out); if (h.again) h.again(); }; const auto rep = r.run (start, end, [&] (auto* x, int64 n) { w->write (x, n); }, hooks); w->finish(); return rep; }
    const auto temp = out.getSiblingFile (out.getFileNameWithoutExtension() + ".pre.f32"); struct Remove { juce::File f; ~Remove() { f.deleteFile(); } } remove { temp }; LoudnessReport first;
    { std::optional<PcmWriter> t (temp); first = r.run (start, end, [&] (auto* x, int64 n) { t->write (x, n); }, { h.progress ? [&] (double p) { h.progress (p * 0.85); } : std::function<void (double)>(), h.cancelled, [&] { t.emplace (temp); } }); t->finish(); }
    if (! std::isfinite (first.integrated)) throw std::runtime_error ("The mix is silent or shorter than 0.4 seconds, so its loudness cannot be set");
    return levelFile (temp, end - start, r.engine.sr, first.integrated, out, *target, r.mono, { h.progress ? [&] (double p) { h.progress (0.85 + 0.15 * p); } : std::function<void (double)>(), h.cancelled });
}
} // namespace yosegi
