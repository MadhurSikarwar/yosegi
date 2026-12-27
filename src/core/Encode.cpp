#include "Encode.h"
#include "System.h"
#include <random>

namespace yosegi
{
const std::vector<FormatSpec>& formats()
{
    static const std::vector<int> all { 44100, 48000, 88200, 96000, 192000 };
    static const std::vector<FormatSpec> f { { "wav", "WAV", "wav", all, { 16, 24, 32 }, false }, { "flac", "FLAC", "flac", all, { 16, 24 }, false }, { "mp3", "MP3", "mp3", { 44100, 48000 }, {}, true }, { "aac", "AAC (M4A)", "m4a", { 44100, 48000, 88200, 96000 }, {}, true }, { "opus", "Opus", "opus", { 48000 }, {}, true }, { "mp4", "Video (MP4)", "mp4", { 44100, 48000 }, {}, true } };
    return f;
}
const FormatSpec& format (const String& k) { for (auto& f : formats()) if (k == f.key) return f; return formats().front(); }
int maxBitrate (const ExportSettings& s) { return s.format == "mp3" ? 320 : 256 * (s.channels > 0 ? s.channels : 2); }

bool validVideoSize (const String& s) { const auto w = s.upToFirstOccurrenceOf ("x", false, false), h = s.fromFirstOccurrenceOf ("x", false, false); auto ok = [] (const String& v) { return v.isNotEmpty() && v.length() <= 4 && v.containsOnly ("0123456789") && v.getIntValue() >= 16 && v.getIntValue() % 2 == 0; }; return ok (w) && ok (h); }

ExportSettings fitted (ExportSettings s, int rate)
{
    const auto& f = format (s.format); s.format = f.key; auto has = [] (auto& v, int x) { return std::find (v.begin(), v.end(), x) != v.end(); };
    if (! has (f.rates, s.sampleRate)) s.sampleRate = has (f.rates, rate) ? rate : 48000; if (! f.depths.empty() && ! has (f.depths, s.bitDepth)) s.bitDepth = 24;
    s.channels = s.channels == 1 ? 1 : 2; s.bitrate = juce::jlimit (32, maxBitrate (s), s.bitrate); s.quality = juce::jlimit (0, 9, s.quality); return s;
}

std::optional<double> estimateSize (const ExportSettings& s, double secs)
{
    static const double vbr[] { 245, 225, 190, 175, 165, 130, 115, 100, 85, 65 }; const double pcm = secs * s.sampleRate * s.channels * (s.bitDepth / 8); if (s.format == "wav") return pcm; if (s.format == "flac") return pcm * 0.62;
    if (s.vbr && s.format == "mp3") return secs * vbr[juce::jlimit (0, 9, s.quality)] * 125 * (s.channels == 1 ? 0.6 : 1); if (s.vbr && s.format != "opus") return {}; return secs * s.bitrate * 125.0;
}

static juce::StringArray codecArgs (const ExportSettings& s)
{
    const auto br = String (s.bitrate) + "k";
    if (s.format == "wav") return { "-c:a", s.bitDepth == 16 ? "pcm_s16le" : s.bitDepth == 24 ? "pcm_s24le" : "pcm_f32le" };
    if (s.format == "flac") { juce::StringArray a { "-c:a", "flac", "-compression_level", "8" }; if (s.bitDepth == 24) a.addArray ({ "-sample_fmt", "s32", "-bits_per_raw_sample", "24" }); else a.addArray ({ "-sample_fmt", "s16" }); return a; }
    if (s.format == "mp3") return { "-c:a", "libmp3lame", "-compression_level", "0", s.vbr ? "-q:a" : "-b:a", s.vbr ? String (s.quality) : br };
    if (s.format == "opus") return { "-c:a", "libopus", "-application", "audio", "-compression_level", "10", "-b:a", br, "-vbr", s.vbr ? "on" : "off" };
    return { "-c:a", "aac", s.vbr ? "-q:a" : "-b:a", s.vbr ? String (2.0 - s.quality * 0.2, 1) : br }; // FFmpeg's AAC scale runs from 0.1 to 2, best last
}

/** What FFmpeg calls the sound in a file with these settings. */
static String codecOf (const ExportSettings& s) { return s.format == "wav" ? (s.bitDepth == 16 ? "pcm_s16le" : s.bitDepth == 24 ? "pcm_s24le" : "pcm_f32le") : s.format == "mp4" ? String ("aac") : s.format; }

static String metaEscape (const String& v) { String o; for (auto p = v.getCharPointer(); ! p.isEmpty();) { const auto c = p.getAndAdvance(); if (c == '=' || c == ';' || c == '#' || c == '\\' || c == '\n' || c == '[' /* begins a chapter */) o << '\\'; if (c != '\r') o << String::charToString (c); } return o; }

/** Width and height of a JPEG, or zeros for anything else. */
static std::pair<int, int> jpegSize (const juce::MemoryBlock& d)
{
    auto* b = static_cast<const juce::uint8*> (d.getData()); if (d.getSize() < 4 || b[0] != 0xff || b[1] != 0xd8) return {}; for (size_t i = 2; i + 9 < d.getSize() && b[i] == 0xff; i += 2u + (size_t) (b[i + 2] << 8 | b[i + 3])) if (b[i + 1] >= 0xc0 && b[i + 1] <= 0xc2) return { b[i + 7] << 8 | b[i + 8], b[i + 5] << 8 | b[i + 6] }; return {};
}
/** FLAC picture block in base64, which is how Ogg files carry artwork. */
static String pictureBlock (const juce::File& jpg)
{
    juce::MemoryBlock d; jpg.loadFileAsData (d); const auto [w, h] = jpegSize (d);
    juce::MemoryOutputStream o; auto text = [&o] (const char* t) { o.writeIntBigEndian ((int) std::strlen (t)); o.write (t, std::strlen (t)); }; o.writeIntBigEndian (3); text ("image/jpeg"); text ("Cover"); for (int v : { w, h, 24, 0, (int) d.getSize() }) o.writeIntBigEndian (v); o.write (d.getData(), d.getSize()); return juce::Base64::toBase64 (o.getData(), o.getDataSize());
}
void coverJpeg (const juce::File& from, const juce::File& jpg, const Job& job)
{
    juce::MemoryBlock d; from.loadFileAsData (d); if (const auto [w, h] = jpegSize (d); w > 0 && h > 0 && std::max (w, h) <= 1600 && jpg.replaceWithData (d.getData(), d.getSize())) return;
    try { juce::StringArray a { toolPath ("ffmpeg"), "-v", "error", "-nostdin", "-y" }; a.addArray (onlyFile (from, true)); a.addArray ({ "-frames:v", "1", "-vf", "scale='min(1600,iw)':'min(1600,ih)':force_original_aspect_ratio=decrease", "-pix_fmt", "yuvj420p", "-q:v", "2", jpg.getFullPathName() }); runMedia (a, job); } catch (const Cancelled&) { throw; } catch (...) { throw std::runtime_error ("The cover image could not be read"); }
}

void putInPlace (const juce::File& part, const juce::File& to, bool replace)
{
    juce::uint32 e = 0; if (replace) e = moveOver (part, to); else if (! moveToNew (part, to)) e = std::max (1u, lastFileError()); if (e == 0) return; if (! replace && to.exists()) throw std::runtime_error ((to.getFileName() + " is already there").toStdString()); throw std::runtime_error (("Could not write " + to.getFullPathName() + ". " + fileProblem (e) + ".").toStdString());
}
static void checkTarget (const ExportSettings& s, const juce::File& out, bool replace)
{
    if (! replace && out.exists()) throw std::runtime_error ((out.getFileName() + " is already there").toStdString());
    if (s.format == "mp4" && ! validVideoSize (s.videoSize)) throw std::runtime_error (("A video cannot be " + s.videoSize.substring (0, 40) + " large").toStdString());
    const juce::File cover (s.cover.isEmpty() ? String() : s.cover); if (s.format == "mp4" && ! cover.existsAsFile()) throw std::runtime_error ("Choose a cover image for the video"); if (s.cover.isNotEmpty() && ! cover.existsAsFile()) throw std::runtime_error (("Cover image not found: " + s.cover).toStdString()); if (! out.getParentDirectory().isDirectory()) throw std::runtime_error ("The export folder does not exist");
}
/** Follows what FFmpeg says about how far it is. With a cover that is the time of the picture at the end, which lasts no time at all, so the bar only ever goes forward. */
static std::function<void (const String&)> progressOf (const Job& job, double lo, double hi, double length, const char* what)
{
    return [&job, lo, hi, length, what, furthest = 0.0] (const String& l) mutable
    {
        if (! l.startsWith ("out_time_us=")) return;
        furthest = std::max (furthest, std::min (1.0, l.substring (12).getDoubleValue() / 1e6 / length)); job.update (lo + (hi - lo) * furthest, what);
    };
}

/** How far the length of a file may be off. What is stored as it is lasts as long as it did. Encoders work in packets of up to 60 ms, begin with a delay and fill up the last one, and not every format says so. */
static double lengthTolerance (const ExportSettings& s) { return format (s.format).lossy ? 0.15 : 0.005; }
/** What a finished file has to be, besides what the settings say. */
struct Finished { String codec; int rate = 0, channels = 0; double seconds = 0; int64 bytes = 0; /* at least */ bool more = false; /* channels than that, where silent ones were added */ bool sure = true; /* that it lasts so long. What another file says about its own length is not always so */ };
static void notWhatWasAsked (const String& what) { throw std::runtime_error (("Nothing was written, because something is wrong with the finished file: " + what + ". Try it once more. If that does not help, choose another file type, or install FFmpeg again under Set up extras.").toStdString()); }

/** Compares a finished file with what was asked for, by what its headers say. That takes no time, and a file that is not right never takes the place of one that is. Whether all of its sound can be read is seen when it is measured, see readBack. */
static void confirm (const Probe& p, int64 bytes, const ExportSettings& s, const Finished& want)
{
    static const std::map<String, const char*> containers { { "wav", "wav" }, { "flac", "flac" }, { "mp3", "mp3" }, { "aac", "mp4" }, { "opus", "ogg" }, { "mp4", "mp4" } };
    const auto& i = p.info; auto differs = [] (const String& what, const auto& is, const auto& should) { notWhatWasAsked (what + " is " + String (is) + " instead of " + String (should)); };
    if (bytes < std::max<int64> (1, want.bytes)) notWhatWasAsked ("it is too small");
    if (const auto it = containers.find (s.format); it != containers.end() && ! i.container.contains (it->second)) differs ("its type", i.container, it->second);
    if (i.codec != want.codec) differs ("the way the sound is stored", i.codec, want.codec);
    if (i.sampleRate != want.rate) differs ("the sample rate", i.sampleRate, want.rate);
    if (want.more ? i.channels < want.channels : i.channels != want.channels) differs ("the number of channels", i.channels, want.channels);
    if (want.sure ? std::abs (i.duration - want.seconds) > lengthTolerance (s) : i.duration <= 0) differs ("its length in seconds", String (i.duration, 3), String (want.seconds, 3));
    if (s.format == "mp4")
    {
        if (! p.video) notWhatWasAsked ("it has no picture"); const auto size = String (p.width) + "x" + String (p.height); if (size != s.videoSize) differs ("the size of the picture", size, s.videoSize);
        if (p.length < want.seconds - 0.15 || p.length > want.seconds + 0.5) differs ("the length of the video in seconds", String (p.length, 3), String (want.seconds, 3)); // ten pictures a second, and the last one is whole
    }
    else if (s.cover.isNotEmpty() && s.format != "wav" && p.cover < 0) notWhatWasAsked ("the cover is missing");
}

std::optional<LoudnessReport> readBack (const juce::File& f, const Encoded& made, const Job& job)
{
    LoudnessReport r;
    try { r = measureFile (f, job); }
    catch (const Cancelled&) { throw; }
    catch (const ToolFailure& e)
    {
        // Reading it back needs room for all of its sound. If there is none, or FFmpeg did not run, that says nothing about the file.
        const auto needed = (int64) (made.seconds * made.info.sampleRate * made.info.channels * 4), room = freeRoom (Folders::temporary());
        if (e.kind != ToolFailure::failed || (room >= 0 && room < needed + (64 << 20))) return {}; notWhatWasAsked ("it cannot be read back");
    }
    catch (const std::exception&) { notWhatWasAsked ("it cannot be read back"); }
    if (r.seconds > 0 && made.seconds > 0 && std::abs (r.seconds - made.seconds) > made.slack) notWhatWasAsked ("only " + String (r.seconds, 2) + " of " + String (made.seconds, 2) + " seconds can be read back");
    return r;
}

/** Puts sound, tags and artwork into a file next to the target, which is replaced once that file is whole. `sound` is what FFmpeg reads, and `codec` how it is stored. */
static Encoded pack (const juce::StringArray& sound, const juce::StringArray& codec, const ExportSettings& s, const Finished& want, const juce::File& out, Temps& temp, const Job& job, double from, bool replace)
{
    const double secs = want.seconds; Encoded r; const bool video = s.format == "mp4", opus = s.format == "opus", art = s.cover.isNotEmpty() && s.format != "wav" && ! video; juce::StringArray a { toolPath ("ffmpeg"), "-v", "error", "-nostdin", "-y", "-progress", "pipe:1", "-stats_period", "0.2" }; const auto jpg = temp (".jpg"), meta = temp (".txt");
    if (video)
    {
        // The picture is read once and gets the size of the video, instead of being read again in its own size for every moment that it is shown. With a large one that took many gigabytes.
        const auto still = temp (".rgb"); const auto w = s.videoSize.upToFirstOccurrenceOf ("x", false, false), h = s.videoSize.fromFirstOccurrenceOf ("x", false, false); juce::StringArray p { toolPath ("ffmpeg"), "-v", "error", "-nostdin", "-y" }; p.addArray (onlyFile (s.cover, true)); p.addArray ({ "-frames:v", "1", "-vf", "scale=" + w + ":" + h + ":force_original_aspect_ratio=decrease,pad=" + w + ":" + h + ":(ow-iw)/2:(oh-ih)/2,format=rgb24" /* plain colours need no note about how they are meant, which this kind of file could not hold */, "-f", "rawvideo", still.getFullPathName() });
        try { runMedia (p, job); } catch (const ToolFailure& e) { if (e.kind != ToolFailure::failed) throw; } if (still.getSize() == 0) throw std::runtime_error ("The cover image could not be read"); a.addArray ({ "-f", "rawvideo", "-video_size", s.videoSize, "-pixel_format", "rgb24", "-framerate", "10", "-stream_loop", "-1", "-i", still.getFullPathName() });
    }
    else if (art) { coverJpeg (s.cover, jpg, job); r.art = opus ? jpg.getSize() * 4 / 3 : jpg.getSize(); }
    String tags = ";FFMETADATA1\n"; for (auto& [k, v] : s.tags) if (v.isNotEmpty() && k.isNotEmpty()) tags << metaEscape (k) << "=" << metaEscape (v) << "\n"; if (art && opus) tags << "METADATA_BLOCK_PICTURE=" << metaEscape (pictureBlock (jpg)) << "\n"; meta.replaceWithText (tags, false, false, "\n");
    a.addArray (sound); a.addArray ({ "-f", "ffmetadata", "-i", meta.getFullPathName() }); const int audio = video ? 1 : 0, metaIn = audio + 1;
    if (art && ! opus) a.addArray ({ "-i", jpg.getFullPathName(), "-map", "0:a:0", "-map", String (metaIn + 1) + ":v", "-c:v", "copy", "-disposition:v", "attached_pic", "-metadata:s:v", "title=Cover", "-metadata:s:v", "comment=Cover (front)" });
    else if (video) a.addArray ({ "-map", "0:v", "-map", "1:a", "-vf", "setsar=1,format=yuv420p", "-c:v", "libx264", "-threads", "4" /* a still picture gets no faster with more, but each one takes 150 MB at the largest size */, "-preset", "veryfast", "-tune", "stillimage", "-crf", "18", "-t", String (secs, 6) });
    else a.addArray ({ "-map", "0:a:0" });
    a.addArray ({ "-map_metadata", String (metaIn) }); if (opus) a.addArray ({ "-map_metadata:s:a", String (metaIn) + ":g" }); a.addArray (codec); if (s.format == "wav") a.addArray ({ "-rf64", "auto" }); else if (s.format == "mp3") a.addArray ({ "-id3v2_version", "3" }); else if (video || s.format == "aac") a.addArray ({ "-movflags", "+faststart" });
    const auto part = temp.add (out.getSiblingFile (out.getFileNameWithoutExtension() + "." + temp.id.substring (0, 6) + ".part" + out.getFileExtension())); a.add (part.getFullPathName());
    runMedia (a, job, progressOf (job, from, 0.98, secs, "Encoding")); if (testFinished) testFinished (part);
    job.update (0.98, "Checking"); const auto p = probe (part, job); r.info = p.info; r.bytes = part.getSize(); confirm (p, r.bytes, s, want); job.check(); putInPlace (part, out, replace);
    r.file = out; if (want.sure) { r.seconds = want.seconds; r.slack = lengthTolerance (s); } if (opus && r.info.duration > 0) r.info.bitRate -= (int) ((double) r.art * 8 / r.info.duration); /* only the whole file is known, and the picture is not sound */ return r;
}

static bool allFinite (const PcmFile& f, int64 frames, const Job& job) { for (int64 i = 0, n = std::min (frames, f.frames) * f.channels; i < n; ++i) { if ((i & 0xffffff) == 0) job.check(); if (! std::isfinite (f.data()[i])) return false; } return true; }

/** Settings that a sound with this many channels can be stored with. What can be bent is bent, and the rest is refused, because a file that is not what somebody asked for is worse than none. */
static ExportSettings checked (const ExportSettings& s, int rate, int channels)
{
    const auto& f = format (s.format); auto fit = fitted (s, rate); fit.channels = channels; fit.bitrate = juce::jlimit (32, maxBitrate (fit), s.bitrate);
    if (s.format != f.key || fit.sampleRate != s.sampleRate || (! f.lossy && fit.bitDepth != s.bitDepth)) throw std::runtime_error ((String (f.label) + " cannot store these settings").toStdString()); return fit;
}

Encoded encode (const Source& src, int rate, const ExportSettings& asked, const juce::File& out, const Job& job, bool replace)
{
    // Everything here works on one or two channels. More of them go through encodeSurround.
    if (asked.channels < 1 || asked.channels > 2) throw std::runtime_error (("Sound cannot be mixed into " + String (asked.channels) + " channels").toStdString()); if (rate < 1000 || rate > 1000000 || src.frames <= 0) throw std::runtime_error ("The rendered audio is missing"); const auto s = checked (asked, rate, asked.channels);
    checkTarget (s, out, replace); const auto ffmpeg = toolPath ("ffmpeg"); Temps temp; const int ch = s.channels; auto input = PcmFile::open (src); if (! input) throw std::runtime_error ("The rendered audio is missing");
    const double secs = (double) src.frames / rate; int64 total = src.frames;
    if (s.sampleRate != rate)
    {
        // Sample by sample, a value that is no number is read as silence. The resampler would spread it over everything near it.
        auto from = src.path; if (! allFinite (*input, total, job)) { const auto clean = temp (".clean.f32"); PcmWriter w (clean); std::vector<float> L (1 << 14), R (1 << 14), x (2 << 14); for (int64 at = 0; at < total; at += 1 << 14) { job.check(); const int n = (int) std::min<int64> (1 << 14, total - at); input->read (at, n, L.data(), R.data()); if (src.channels == 1) w.write (L.data(), n); else { for (int i = 0; i < n; ++i) { x[(size_t) i * 2] = L[(size_t) i]; x[(size_t) i * 2 + 1] = R[(size_t) i]; } w.write (x.data(), n * 2); } } w.finish(); from = clean.getFullPathName(); }
        const int had = from == src.path ? src.channels : std::min (2, src.channels); const auto f = temp (".rate.f32"); runMedia ({ ffmpeg, "-v", "error", "-nostdin", "-y", "-progress", "pipe:1", "-f", "f32le", "-ar", String (rate), "-ac", String (had), "-i", from, "-af", "aresample=" + String (s.sampleRate) + ":resampler=soxr:precision=33", "-f", "f32le", f.getFullPathName() }, job, progressOf (job, 0, 0.25, secs, "Converting sample rate"));
        total = f.getSize() / (4 * had); input = PcmFile::open ({ f.getFullPathName(), total, had }); if (! input) throw std::runtime_error ("Sample rate conversion failed");
    }
    // Quantising here, once, from floating point is what keeps the dither meaningful.
    int64 clipped = 0; const int bits = format (s.format).lossy ? 32 : s.bitDepth; const auto raw = temp (".raw"); const int64 needed = total * ch * (bits == 16 ? 2 : 4), result = s.format == "wav" ? total * ch * bits / 8 : format (s.format).lossy ? (int64) (secs * s.bitrate * 125) : 0; needRoom (raw.getParentDirectory(), needed); needRoom (out.getParentDirectory(), result + (out.getFullPathName().substring (0, 2).equalsIgnoreCase (raw.getFullPathName().substring (0, 2)) ? needed : 0));
    {
        auto o = raw.createOutputStream (1 << 20); if (! o) throw std::runtime_error ("Cannot write temporary files"); std::minstd_rand gen (0x7461); std::uniform_real_distribution<double> uni (0, 1); constexpr int B = 1 << 14; std::vector<float> L (B), R (B); std::vector<juce::int32> i32 (B * 2); std::vector<juce::int16> i16 (B * 2); std::vector<float> f32 (B * 2); const double full = std::ldexp (1.0, bits - 1);
        for (int64 at = 0; at < total; at += B)
        {
            const int n = (int) std::min<int64> (B, total - at); input->read (at, n, L.data(), R.data()); size_t k = 0;
            for (int i = 0; i < n; ++i) for (int c = 0; c < ch; ++c, ++k)
            {
                const float x = ch == 1 ? (L[(size_t) i] + R[(size_t) i]) * 0.5f : c ? R[(size_t) i] : L[(size_t) i]; clipped += std::abs (x) > 1.f; if (bits == 32) { f32[k] = x; continue; }
                double y = x * full; if (s.dither) y += uni (gen) - uni (gen); const double q = juce::jlimit (-full, full - 1, std::round (y)); if (bits == 16) i16[k] = (juce::int16) q; else i32[k] = (juce::int32) q * 256;
            }
            const bool ok = bits == 32 ? o->write (f32.data(), k * 4) : bits == 16 ? o->write (i16.data(), k * 2) : o->write (i32.data(), k * 4); if (! ok) throw std::runtime_error ("The disk is full or cannot be written"); if ((at & 0xfffff) == 0) job.update (0.25 + 0.15 * (double) at / (double) total, "Preparing");
        }
    }
    auto r = pack ({ "-f", bits == 16 ? "s16le" : bits == 24 ? "s32le" : "f32le", "-ar", String (s.sampleRate), "-ac", String (ch), "-i", raw.getFullPathName() }, codecArgs (s), s, { codecOf (s), s.sampleRate, ch, secs, s.format == "wav" ? total * ch * bits / 8 : 0 }, out, temp, job, 0.4, replace); r.clipped = clipped; return r;
}
Encoded copySound (const juce::File& from, const MediaInfo& info, const ExportSettings& s, const juce::File& out, const Job& job, bool replace) { checkTarget (s, out, replace); Temps temp; return pack (onlyFile (from), { "-c:a", "copy" }, s, { info.codec, info.sampleRate, info.channels, std::max (0.01, info.duration), 0, false, false }, out, temp, job, 0, replace); }

/** Puts each channel where it belongs in the smallest arrangement the format knows, without mixing any. Side and rear speakers stand in for each other where only one kind exists. Empty when there is no room for all. */
static String placed (const String& kind, const juce::StringArray& from)
{
    using List = std::vector<std::pair<const char*, const char*>>; static const List opus { { "3.0", "FL+FR+FC" }, { "quad", "FL+FR+BL+BR" }, { "5.0", "FL+FR+FC+BL+BR" }, { "5.1", "FL+FR+FC+LFE+BL+BR" }, { "6.1", "FL+FR+FC+LFE+BC+SL+SR" }, { "7.1", "FL+FR+FC+LFE+BL+BR+SL+SR" } }, aac { { "3.0", "FL+FR+FC" }, { "4.0", "FL+FR+FC+BC" }, { "5.0", "FL+FR+FC+BL+BR" }, { "5.1", "FL+FR+FC+LFE+BL+BR" }, { "6.1", "FL+FR+FC+LFE+BC+SL+SR" }, { "7.1(wide)", "FL+FR+FC+LFE+BL+BR+FLC+FRC" }, { "7.1", "FL+FR+FC+LFE+BL+BR+SL+SR" } };
    if (from.isEmpty()) return {}; for (auto& [name, places] : kind == "opus" ? opus : aac)
    {
        const auto to = juce::StringArray::fromTokens (places, "+", {}); String f ("pan=" + String (name)); bool fits = true; for (int i = 0; i < from.size() && fits; ++i) { auto at = from[i]; if (! to.contains (at) && at.length() == 2) { const auto twin = (at[0] == 'S' ? "B" : at[0] == 'B' ? "S" : "?") + at.substring (1); if (! from.contains (twin)) at = twin; } fits = to.contains (at); f << "|" << at << "=c" << i; } if (fits) return f;
    } return {};
}

Encoded encodeSurround (const juce::File& from, const MediaInfo& info, const ExportSettings& asked, const juce::File& out, const Job& job, bool replace, double down)
{
    if (info.channels < 1 || info.channels > maxChannels) throw std::runtime_error (("Yosegi cannot store " + String (info.channels) + " channels").toStdString()); const auto s = checked (asked, info.sampleRate, info.channels); checkTarget (s, out, replace); Temps temp; juce::StringArray f; if (down > 0) f.add ("volume=" + String (-down, 3) + "dB:precision=double"); const bool fewer = ! format (s.format).lossy && s.bitDepth < 32 && s.dither; if (s.sampleRate != info.sampleRate || fewer) f.add ("aresample=" + String (s.sampleRate) + (s.sampleRate != info.sampleRate ? ":resampler=soxr:precision=28" : "") + (fewer ? String (s.bitDepth == 16 ? ":osf=s16" : ":osf=s32:output_sample_bits=24") + ":dither_method=triangular" : String())); const bool lossy = format (s.format).lossy; const auto p = lossy ? placed (s.format, placesOf (info)) : String(); if (lossy ? p.isEmpty() : s.format == "flac" && info.channels > 8) throw std::runtime_error ((String (format (s.format).label) + " has no place for some channels of this file (" + (info.layout.isEmpty() ? String (info.channels) + " channels" : info.layout) + "). Choose " + (info.channels > 8 ? "WAV" : "FLAC or WAV") + ", or Stereo as the channels.").toStdString()); if (lossy) f.add (p);
    juce::StringArray codec; if (! f.isEmpty()) codec.addArray ({ "-af", f.joinIntoString (",") }); codec.addArray (codecArgs (s)); if (s.format == "opus") codec.addArray ({ "-mapping_family", "1" }); /* the encoder leaves the channels in the wrong order unless it is told that they stand for speakers */ return pack (onlyFile (from), codec, s, { codecOf (s), s.sampleRate, info.channels, std::max (0.01, info.duration), 0, lossy, false }, out, temp, job, 0, replace);
}

double truePeakOf (const Source& s, const Job& job)
{
    const auto in = PcmFile::open (s); if (! in) throw std::runtime_error ("The sound is missing"); const auto* data = in->data(); const int channels = in->channels; const int64 n = s.frames; double best = 0;
    for (int c = 0; c < channels; ++c) { FinePeak ear; for (int64 i = 0; i < n + FinePeak::delay; ++i) { if ((i & 0xfffff) == 0) job.update ((c + (double) i / (double) n) / channels); const float v = i < n ? data[i * channels + c] : 0.f; ear.above = best * 0.6; best = std::max (best, ear.tick (std::isfinite (v) ? v : 0.f)); } } return gainToDb (best);
}

/** The loudness of more than two channels, from FFmpeg's meter. It knows what the rear channels weigh, and ours is made for stereo. The peaks are read as closely as FinePeak does, while the sound passes by, because all channels of a long recording would fill the disk. */
static LoudnessReport measureSurround (const juce::File& f, const MediaInfo& info, const Job& job)
{
    juce::StringArray a { toolPath ("ffmpeg"), "-hide_banner", "-nostdin", "-nostats", "-progress", "pipe:1", "-stats_period", "0.2" }; a.addArray (onlyFile (f)); const String fine (info.sampleRate * (info.sampleRate > 96000 ? 4 : 8));
    a.addArray ({ "-filter_complex", "[0:a:0]asplit=2[a][b];[a]ebur128=peak=true:framelog=quiet[x];[b]aresample=" + fine + ":resampler=soxr:precision=28:cutoff=0.99:osf=fltp,astats=measure_perchannel=none:measure_overall=Peak_level[y]", "-map", "[x]", "-f", "null", "-", "-map", "[y]", "-f", "null", "-" });
    const auto all = runMedia (a, job, progressOf (job, 0, 1, std::max (0.01, info.duration), "")), text = all.fromLastOccurrenceOf ("Summary:", false, false); if (! text.contains ("I:") || ! all.contains ("Peak level dB:")) throw std::runtime_error (("Could not measure " + f.getFileName()).toStdString());
    auto value = [] (const String& t, const char* name) { const auto v = t.fromLastOccurrenceOf (name, false, false).trimStart(); return v.startsWith ("-inf") ? -INFINITY : v.getDoubleValue(); }; LoudnessReport r; r.integrated = value (text.upToFirstOccurrenceOf ("Threshold:", false, false), "I:"); if (r.integrated <= -70) r.integrated = -INFINITY; r.range = value (text, "LRA:"); r.samplePeakDb = value (text, "Peak:"); r.truePeakDb = std::max (r.samplePeakDb, value (all, "Peak level dB:")); return r;
}

LoudnessReport measureFile (const juce::File& f, const Job& job)
{
    const auto info = probe (f, job).info; if (info.channels > 2) return measureSurround (f, info, job); Temps temp; const auto s = decode (f, info, info.sampleRate, temp (".f32"), job.part (0, 0.5));
    const auto pcm = PcmFile::open (s); if (! pcm) throw std::runtime_error (("Could not read " + f.getFileName() + " back").toStdString()); LoudnessMeter m (info.sampleRate); constexpr int B = 1 << 14; std::vector<float> L (B), R (B); const std::vector<float> none (B);
    for (int64 at = 0; at < pcm->frames; at += B) { const int n = (int) std::min<int64> (B, pcm->frames - at); pcm->read (at, n, L.data(), R.data()); m.process (L.data(), pcm->channels == 1 ? none.data() : R.data(), n); if ((at & 0xfffff) == 0) job.update (0.5 + 0.3 * (double) at / (double) pcm->frames); } auto r = m.report(); r.truePeakDb = truePeakOf (s, job.part (0.8, 1)); r.seconds = (double) pcm->frames / info.sampleRate; return r;
}

String Checked::note (const Ceiling& c) const
{
    if (over && loudness) return "Warning: the true peak is " + String (loudness->truePeakDb, 1) + " dBTP, which is above the ceiling of " + String (c.db, 1); if (down > 0 && ! c.limited) return "It was turned down by " + String (down, 1) + " dB, so that its peaks keep to " + String (c.db, 1) + " dBTP"; if (down > 0) return "It is " + String (down, 1) + " dB quieter than asked for, because its peaks would not keep to " + String (c.db, 1) + " dBTP otherwise";
    return lowered ? "The limiter was set to " + String (limiter, 1) + " dBTP so that the finished file keeps to " + String (c.db, 1) : String();
}
Checked underCeiling (const Ceiling& c, const std::function<Encoded (double, double, const Job&)>& make, const Job& job)
{
    Checked r; r.limiter = c.db; if (! c.limited && c.peak > c.db) { r.down = c.peak - c.db + 0.02; r.lowered = true; } const int last = c.strict ? 7 : 3;
    for (int tries = 0;; ++tries)
    {
        // Most files are right the first time, so that takes most of the bar.
        const double a = tries ? 0.7 + 0.3 * (tries - 1) / last : 0, b = 0.7 + 0.3 * tries / last; r.made = make (r.limiter, r.down, job.part (a, a + (b - a) * 0.9)); r.loudness.reset(); r.over = false;
        r.loudness = readBack (r.made.file, r.made, job.part (a + (b - a) * 0.9, b, "Checking"));
        if (! r.loudness) { if (! c.strict) return r; /* the file is good, only its loudness stays unknown */ throw std::runtime_error ("Nothing was written, because the peaks of the finished file could not be checked. Is there room on the drive for temporary files?"); }
        const double by = r.loudness->truePeakDb - c.db; r.over = ! (by <= ceilingTolerance); if (! r.over) return r;
        if (tries == last) { if (! c.strict) return r; throw std::runtime_error (("Nothing was written. After " + String (last + 1) + " tries the true peak is still " + String (r.loudness->truePeakDb, 1) + " dBTP, above the strict ceiling of " + String (c.db, 1) + ". Choose a higher bitrate, a lossless file type or a lower loudness, or switch the strict ceiling off.").toStdString()); }
        // A lower limiter keeps the loudness, but makes the sound denser, which can bring as much back again. The same sound a little quieter cannot.
        r.lowered = true; if (! c.limited) r.down += by + 0.03; else { r.limiter -= by + 0.03; if (tries >= 2) { r.down += by + 0.1; r.limiter -= 0.07; } }
    }
}
} // namespace yosegi
