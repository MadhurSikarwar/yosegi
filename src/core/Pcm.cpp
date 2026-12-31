#include "Pcm.h"
#include "System.h"

namespace yosegi
{
std::optional<int64> pcmBytes (const Source& s) { if (s.frames <= 0 || s.frames > maxFrames || s.channels < 1 || s.channels > maxChannels || s.path.isEmpty()) return {}; return s.frames * s.channels * (int64) sizeof (float); }

std::shared_ptr<const PcmFile> PcmFile::open (const Source& s)
{
    // The same bytes with another number of channels are another recording, so both are part of the name.
    const auto bytes = pcmBytes (s); if (! bytes) return nullptr; // These two stay to the very end, because a sound that is closed then still comes back here.
    static auto& lock = *new juce::CriticalSection; static auto& cache = *new std::map<String, std::weak_ptr<const PcmFile>>; const auto key = String (s.channels) + "|" + s.path;
    const juce::ScopedLock sl (lock);
    if (const auto i = cache.find (key); i != cache.end()) if (auto p = i->second.lock(); p && p->frames >= s.frames) return p;
    const juce::File f (s.path); auto kept = keepInPlace (f); if (f.getSize() < *bytes) return nullptr;
    auto m = std::make_unique<juce::MemoryMappedFile> (f, juce::MemoryMappedFile::readOnly);
    if (m->getData() == nullptr || (int64) m->getSize() < *bytes || reinterpret_cast<std::uintptr_t> (m->getData()) % alignof (float) != 0) return nullptr;
    // Whoever lets go of it last takes its name out as well. Every edit makes another file, and their names would add up.
    std::shared_ptr<const PcmFile> p (new PcmFile (std::move (m), s.frames, s.channels, std::move (kept)), [key] (const PcmFile* q) { delete q; const juce::ScopedLock l (lock); if (const auto i = cache.find (key); i != cache.end() && i->second.expired()) cache.erase (i); }); cache[key] = p; return p;
}

void PcmFile::read (int64 start, int n, float* L, float* R) const
{
    if (n <= 0) return; if (start >= frames || start <= -(int64) n) { std::fill_n (L, n, 0.f); std::fill_n (R, n, 0.f); return; }
    // From here on the numbers are small enough to add, and the pointer lies inside the file.
    int i = 0; for (; start + i < 0; ++i) L[i] = R[i] = 0; const int end = (int) std::min<int64> (n, frames - start); const float* p = samples + (start + i) * channels; auto sound = [] (float v) { return std::isfinite (v) ? v : 0.f; };
    if (channels == 1) for (; i < end; ++i) L[i] = R[i] = sound (*p++); else for (; i < end; ++i, p += channels) { L[i] = sound (p[0]); R[i] = sound (p[1]); }
    for (; i < n; ++i) L[i] = R[i] = 0;
}

void PcmFile::touch (int64 start, int64 n) const
{
    const int64 a = std::clamp<int64> (start, 0, frames), b = a + std::clamp<int64> (n, 0, frames - a); volatile float sink = 0;
    for (int64 i = a * channels; i < b * channels; i += 1024) sink = samples[i]; // one read per page
    juce::ignoreUnused (sink);
}

PcmWriter::PcmWriter (const juce::File& t) : target (t), temp (t.getSiblingFile (t.getFileNameWithoutExtension() + "." + newId().substring (0, 8) + ".part"))
{
    makeFolder (target.getParentDirectory()); out = temp.createOutputStream (1 << 20);
    if (out == nullptr) throw std::runtime_error (("Cannot write to " + target.getParentDirectory().getFullPathName()).toStdString());
}
PcmWriter::~PcmWriter() { if (out) { out.reset(); temp.deleteFile(); } }
void PcmWriter::write (const float* x, int64 n) { if (n > 0 && ! out->write (x, (size_t) n * sizeof (float))) throw std::runtime_error ("The disk is full or cannot be written"); }
void PcmWriter::finish()
{
    out->flush(); const bool ok = out->getStatus().wasOk(); out.reset();
    if (! ok || ! temp.moveFileTo (target)) { temp.deleteFile(); if (! target.existsAsFile()) throw std::runtime_error (("Could not save " + target.getFullPathName()).toStdString()); }
}

std::shared_ptr<const Peaks> Peaks::build (const PcmFile& f, const std::function<bool()>& cancelled)
{
    auto p = std::make_shared<Peaks>(); const int ch = p->channels = f.channels; const auto stride = (size_t) ch * 2;
    Level base { factors[0], {} }; base.v.resize ((size_t) ((f.frames + factors[0] - 1) / factors[0]) * stride);
    for (int64 b = 0, count = (int64) (base.v.size() / stride); b < count; ++b)
    {
        if ((b & 0xffff) == 0 && cancelled && cancelled()) return nullptr;
        const int64 s = b * factors[0], e = std::min (f.frames, s + factors[0]);
        for (int c = 0; c < ch; ++c)
        {
            float lo = f.data()[s * ch + c], hi = lo; for (int64 i = s + 1; i < e; ++i) { const float v = f.data()[i * ch + c]; lo = std::min (lo, v); hi = std::max (hi, v); }
            base.v[(size_t) b * stride + (size_t) c * 2] = lo; base.v[(size_t) b * stride + (size_t) c * 2 + 1] = hi;
        }
    }
    p->levels.push_back (std::move (base));
    for (size_t l = 1; l < factors.size(); ++l)
    {
        const auto& from = p->levels.back(); const auto k = (size_t) (factors[l] / factors[l - 1]), n = from.v.size() / stride; Level next { factors[l], {} }; next.v.resize ((n + k - 1) / k * stride);
        for (size_t i = 0; i < n; ++i) for (size_t c = 0; c < stride; ++c) { auto& t = next.v[i / k * stride + c]; const float v = from.v[i * stride + c]; t = i % k == 0 ? v : c & 1 ? std::max (t, v) : std::min (t, v); }
        p->levels.push_back (std::move (next));
    }
    return p;
}

std::pair<float, float> Peaks::range (int channel, double a, double b) const
{
    const Level* l = &levels.front(); for (auto& x : levels) if (x.factor * 2 <= b - a) l = &x;
    const auto stride = (size_t) channels * 2; const auto n = (int64) (l->v.size() / stride); if (n == 0) return { 0.f, 0.f };
    const int64 i0 = std::clamp<int64> ((int64) (a / l->factor), 0, n - 1), i1 = std::clamp<int64> ((int64) std::ceil (b / l->factor), i0 + 1, n); float lo = 1e9f, hi = -1e9f;
    for (int64 i = i0; i < i1; ++i) { const float* v = l->v.data() + (size_t) i * stride + channel * 2; lo = std::min (lo, v[0]); hi = std::max (hi, v[1]); }
    return { lo, hi };
}
std::pair<float, float> Peaks::exact (const PcmFile* f, int channel, double a, double b) const
{
    if (f == nullptr || b - a >= factors[0] * 2) return range (channel, a, b);
    const int64 i0 = std::clamp<int64> ((int64) std::floor (a), 0, std::max<int64> (0, f->frames - 1)), i1 = std::clamp<int64> ((int64) std::ceil (b) + 1, i0 + 1, std::max (i0 + 1, f->frames)); if (f->frames == 0) return { 0.f, 0.f };
    const float* v = f->data() + i0 * f->channels + std::min (channel, f->channels - 1); float lo = *v, hi = *v; for (int64 i = i0; i < i1; ++i, v += f->channels) { lo = std::min (lo, *v); hi = std::max (hi, *v); } return { lo, hi };
}
} // namespace yosegi
