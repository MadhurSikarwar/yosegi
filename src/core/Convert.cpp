#include "Convert.h"
#include "Render.h"
#include "System.h"

namespace yosegi
{
[[noreturn]] static void fail (const String& m) { throw std::runtime_error (m.toStdString()); }

/** True when more than two channels go along as they are. MP3 has no more than two, and the limiter that sets the loudness works on a pair. */
static bool surround (const ConvertSettings& c, const MediaInfo& i) { return i.channels > 2 && ! c.treat && ! c.sound.channels && ! c.sound.normalise && c.sound.format != "mp3"; }

ExportSettings settingsFor (const ConvertSettings& c, const MediaInfo& i)
{
    auto s = c.sound; if (! s.channels) s.channels = std::min (2, i.channels); if (! s.bitDepth) s.bitDepth = i.bitDepth <= 0 ? 24 : i.bitDepth <= 16 ? 16 : i.bitDepth <= 24 ? 24 : 32;
    const auto& r = format (s.format).rates; if (! s.sampleRate && std::find (r.begin(), r.end(), i.sampleRate) == r.end() && i.sampleRate % 11025 == 0 && r.front() == 44100) s.sampleRate = 44100; // 22.05 kHz doubles without odd ratios
    s = fitted (s, i.sampleRate); if (surround (c, i)) s.channels = i.channels; return s;
}

bool canCopy (const ConvertSettings& c, const MediaInfo& i)
{
    const auto& s = c.sound; if (! c.copy || c.treat || s.normalise || (s.sampleRate && s.sampleRate != i.sampleRate) || (s.channels && s.channels != i.channels)) return false;
    if (s.format == "wav") { static const std::map<String, int> depths { { "pcm_s16le", 16 }, { "pcm_s24le", 24 }, { "pcm_f32le", 32 } }; const auto it = depths.find (i.codec); return it != depths.end() && (! s.bitDepth || s.bitDepth == it->second); }
    if (s.format != i.codec || s.format == "mp4") return false; if (s.format == "flac") return ! s.bitDepth || s.bitDepth == i.bitDepth;
    if (c.megabytes > 0) return i.bitRate > 0 && i.bitRate / 8.0 * i.duration <= c.megabytes * 1048576;
    // A second round of compression costs quality, so a few percent more than asked for are no reason for one.
    const auto e = estimateSize (s, 1); return ! e || (i.bitRate > 0 && i.bitRate <= *e * 8 * 1.15);
}

std::optional<int> bitrateFor (const ExportSettings& s, double secs, double bytes)
{
    const int most = (int) std::min ((double) maxBitrate (s), bytes / 125 / std::max (0.01, secs)); if (most < 32) return {}; if (s.format != "mp3") return most;
    int best = 32; for (int b : { 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 }) if (b <= most) best = b; return best; // MP3 knows only these
}

/** Finds out the length and bitrate of the sound alone from its packets. Films and some other containers tell only those of the whole file, and their sound may end earlier. */
static void measureSound (const juce::File& f, MediaInfo& i, const Job& job)
{
    juce::StringArray a { toolPath ("ffprobe"), "-v", "error", "-select_streams", "a:0", "-show_entries", "packet=pts_time,duration_time,size", "-of", "csv=p=0" }; a.addArray (onlyFile (f)); double bytes = 0, from = INFINITY, to = -INFINITY; for (auto& l : juce::StringArray::fromLines (runMedia (a, job)))
    {
        const auto v = juce::StringArray::fromTokens (l, ",", {}); if (v.size() < 3) continue; bytes += v[2].getDoubleValue(); if (v[0] == "N/A") continue; const double at = v[0].getDoubleValue(); from = std::min (from, at); to = std::max (to, at + (v[1] == "N/A" ? 0.0 : v[1].getDoubleValue()));
    }
    if (to > from) i.duration = to - from; if (i.duration > 0) i.bitRate = (int) (bytes * 8 / i.duration);
}

/** Brings decoded sound to the loudness target. */
static Source level (const Source& src, int rate, const ExportSettings& s, Temps& temp, const Job& job)
{
    const bool mono = s.channels == 1; const auto flat = temp (".flat.f32"), out = temp (".level.f32"); LoudnessMeter m (rate);
    {
        const auto in = PcmFile::open (src); if (! in) fail ("The decoded sound is missing"); PcmWriter w (flat); constexpr int B = 1 << 14; std::vector<float> L (B), R (B), x (B * 2); const std::vector<float> none (B);
        for (int64 at = 0; at < in->frames; at += B)
        {
            const int n = (int) std::min<int64> (B, in->frames - at); in->read (at, n, L.data(), R.data()); for (size_t i = 0; i < (size_t) n; ++i) { if (mono) L[i] = R[i] = (L[i] + R[i]) * 0.5f; x[i * 2] = L[i]; x[i * 2 + 1] = R[i]; }
            m.process (L.data(), mono ? none.data() : R.data(), n); w.write (x.data(), n * 2); if ((at & 0xfffff) == 0) job.update (0.2 * (double) at / (double) in->frames);
        }
        w.finish();
    }
    const double loud = m.report().integrated; if (! std::isfinite (loud)) fail ("This file is silent or shorter than 0.4 seconds, so its loudness cannot be set");
    levelFile (flat, src.frames, rate, loud, out, { s.lufs, s.ceiling }, mono, { [&job] (double v) { job.update (0.2 + 0.8 * v); }, [&job] { job.check(); return false; } }); return { out.getFullPathName(), src.frames, 2 };
}

Source turned (const Source& s, double db, Temps& temp, const Job& job)
{
    const auto to = temp (("." + newId().substring (0, 8) + ".turned.f32").toRawUTF8()); const auto in = PcmFile::open (s); if (! in) fail ("The sound is missing"); const float g = (float) dbToGain (db); PcmWriter w (to); std::vector<float> z (1 << 15); const int64 all = in->frames * in->channels;
    for (int64 at = 0; at < all; at += (int64) z.size()) { const auto n = (size_t) std::min<int64> ((int64) z.size(), all - at); for (size_t i = 0; i < n; ++i) z[i] = in->data()[at + (int64) i] * g; w.write (z.data(), (int64) n); if ((at & 0xfffff) == 0) job.update ((double) at / (double) all); } w.finish(); return { to.getFullPathName(), s.frames, s.channels };
}
/** Encodes at the bitrate that fits, and lower again over the first try if the file still comes out too large, since encoders only come close to what they are asked for. */
static Encoded encodeInto (double limit, double secs, ExportSettings s, const std::function<Encoded (const ExportSettings&)>& make)
{
    double extra = 4096 + (s.cover.isEmpty() ? 0.0 : (double) juce::File (s.cover).getSize() * (s.format == "opus" ? 4 / 3.0 : 1.0)); for (auto& [k, v] : s.tags) extra += (double) (k.getNumBytesAsUTF8() + v.getNumBytesAsUTF8()) * 2; s.vbr = false;
    for (auto br = bitrateFor (s, secs, (limit - extra) * 0.985);;)
    {
        if (! br) fail ("This does not fit into " + String (std::round (limit / 10485.76) / 100) + " MB. The smallest it can get is about " + String (std::ceil ((secs * 4000 * 1.04 + extra) / 104857.6) / 10, 1) + " MB."); s.bitrate = *br; const auto r = make (s); if ((double) r.bytes <= limit) return r;
        br = bitrateFor (s, secs, secs * 125 * std::min (*br * limit / (double) r.bytes * 0.99, *br - 1.0));
    }
}

Converted convert (const juce::File& from, const ConvertSettings& c, const juce::File& to, bool replace, const Job& job, const std::atomic<bool>* spare)
{
    if (! from.existsAsFile()) fail (notFound (from)); if (from == to || (to.exists() && from.getFileIdentifier() == to.getFileIdentifier())) fail ("A file cannot be converted into itself");
    if (to.exists() && ! replace) fail (to.getFileName() + " is already there"); job.update (0, "Reading"); auto p = probe (from, job); if (p.info.bitRate <= 0 && ((p.info.codec == c.sound.format && format (c.sound.format).lossy) || surround (c, p.info))) measureSound (from, p.info, job); auto s = settingsFor (c, p.info); Converted r; Temps temp;
    const auto given = std::exchange (s.tags, {}); if (c.tags != ConvertSettings::drop) s.tags = p.tags; if (c.tags == ConvertSettings::change) for (auto& [k, v] : given) if (v.trim().isNotEmpty()) s.tags[k] = v.trim();
    if (s.normalise) std::erase_if (s.tags, [] (auto& t) { return t.first.startsWithIgnoreCase ("replaygain_") || t.first.startsWithIgnoreCase ("r128_"); }); // they describe the old loudness
    if (const auto chosen = std::exchange (s.cover, {}); s.format != "wav" && c.cover != ConvertSettings::drop)
    {
        const auto jpg = temp (".cover.jpg"); if (c.cover == ConvertSettings::change && chosen.isNotEmpty()) { if (! juce::File (chosen).existsAsFile()) fail ("Cover image not found: " + chosen); coverJpeg (chosen, jpg, job); s.cover = jpg.getFullPathName(); }
        else if (p.cover >= 0) try { const auto old = temp (".cover"); juce::StringArray a { toolPath ("ffmpeg"), "-v", "error", "-nostdin", "-y" }; a.addArray (onlyFile (from)); a.addArray ({ "-map", "0:" + String (p.cover), "-c", "copy", "-frames:v", "1", "-f", "image2pipe", old.getFullPathName() }); runMedia (a, job); coverJpeg (old, jpg, job); s.cover = jpg.getFullPathName(); if (p.info.codec == "opus" && p.info.duration > 0) p.info.bitRate -= (int) ((double) old.getSize() * 4 / 3 * 8 / p.info.duration); /* Ogg only tells the rate of the whole file */ }
        catch (const Cancelled&) { throw; } catch (const std::exception&) { r.note = "The artwork could not be read, so it was left out"; }
    }
    if (const auto d = to.getParentDirectory(); ! d.isDirectory() && d.createDirectory().failed()) fail ("Could not make the folder " + d.getFullPathName());
    const auto part = temp.add (to.getSiblingFile (to.getFileNameWithoutExtension() + "." + temp.id.substring (0, 6) + ".new" + to.getFileExtension())); const double limit = format (s.format).lossy ? c.megabytes * 1048576 : 0; Encoded e;
    if (canCopy (c, p.info)) { e = copySound (from, p.info, s, part, job.part (0.05, 0.9, "Copying")); r.copied = limit <= 0 || (double) e.bytes <= limit; if (r.copied && s.strict) { r.loudness = measureFile (part, job.part (0.9, 1, "Checking")); if (! (r.loudness->truePeakDb <= s.ceiling + ceilingTolerance)) { r.copied = false; r.loudness.reset(); } } }
    if (! r.copied)
    {
        const int rate = p.info.sampleRate; const bool dither = s.dither; double down = 0; if (p.info.bitDepth > 0 && p.info.bitDepth <= s.bitDepth && s.sampleRate == rate && ! s.normalise && ! c.treat && p.info.channels <= s.channels) s.dither = false; /* every sample fits as it is */
        Source src; double secs = p.info.duration; Job show = job.part (0.05, 0.9); std::function<Encoded (const ExportSettings&)> make = [&] (const ExportSettings& x) { return encodeSurround (from, p.info, x, part, show, true, down); };
        if (! surround (c, p.info))
        {
            // Each file is decoded at its own rate, so the rate is converted at most once. The result is not kept in the cache, which would fill up with every file that was ever converted.
            src = decode (from, p.info, rate, temp (".f32"), job.part (0.05, s.normalise ? 0.2 : 0.35, "Decoding"), true); if (c.treat) src = c.treat (src, rate, temp, job.part (0.2, 0.35, "Repairing"));
            // Many channels in two add up to more than there is room for. With a loudness target the limiter takes care of that.
            if (p.info.channels > 2 && ! s.normalise) if (const double tp = truePeakOf (src, job.part (0.3, 0.33, "Measuring")); tp > 0) { const double by = s.ceiling - tp - 0.02; src = turned (src, by, temp, job.part (0.33, 0.35, "Making room")); r.note = (r.note.isEmpty() ? String() : r.note + ". ") + "The fold was turned down by " + String (-by, 1) + " dB so that nothing is cut off"; }
            
            secs = (double) src.frames / rate; show = job.part (0.35, 0.9); make = [&] (const ExportSettings& x) { return encode (src, rate, x, part, show, true); };
        }
        auto once = [&] { return limit > 0 ? encodeInto (limit, secs, s, make) : make (s); };
        Ceiling top { s.ceiling, s.strict, s.normalise && ! surround (c, p.info) }; if (top.strict && ! top.limited) { const auto look = job.part (0.35, 0.37, "Measuring"); top.peak = surround (c, p.info) ? measureFile (from, look).truePeakDb : truePeakOf (src, look); } auto told = [&] (const Checked& done) { e = done.made; r.loudness = done.loudness; if (const auto n = done.note (top); n.isNotEmpty()) r.note = (r.note.isEmpty() ? String() : r.note + ". ") + n; };
        if (top.limited) { const auto plain = src; told (underCeiling (top, [&] (double limiter, double lower, const Job& j) { auto x = s; x.ceiling = limiter; x.lufs -= lower; src = level (plain, rate, x, temp, j.part (0, 0.5, "Setting the loudness")); show = j.part (0.5, 1); return once(); }, job.part (0.2, 0.98))); }
        else if (top.strict) { const auto plain = src; told (underCeiling (top, [&] (double, double lower, const Job& j) { Temps own; down = lower; if (down > 0) { s.dither = dither; if (! surround (c, p.info)) src = turned (plain, -down, own, j.part (0, 0.2, "Turning it down")); } show = j.part (0.2, 1); return once(); }, job.part (0.37, 0.98))); }
        else e = once(); if (const int was = p.info.channels, is = e.info.channels; ! c.sound.channels && was != is && was > 2) r.note = (r.note.isEmpty() ? String() : r.note + ". ") + String (was) + (was > is ? " channels were folded into " + String (is) : " channels are stored as " + String (is) + ", and the added ones are silent");
    }
    if (! r.loudness) try { r.loudness = measureFile (part, job.part (0.9, 1, "Checking")); } catch (const Cancelled&) { throw; } catch (const std::exception&) {} // the file is good, only its loudness stays unknown
    job.check(); putInPlace (part, to, replace && ! (spare && *spare));
    r.file = to; r.bytes = e.bytes; r.clipped = e.clipped; r.info = e.info; return r;
}
} // namespace yosegi
