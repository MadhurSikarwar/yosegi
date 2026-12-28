#include "Helpers.h"
#include "core/Cache.h"
#include "core/Encode.h"
#include "core/Render.h"

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** "Preserve source timing": sound that begins after its picture or has a gap keeps its place, and everything else stays exactly as it was.
    The sound is a short beep at each full second, so it says itself where it belongs. The files are made here in the ways that phones and editors make them. No recording of a real phone is among them. */
namespace
{
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
File folder() { const auto d = tempDir().getChildFile ("timing"); d.createDirectory(); return d; }
void ff (const juce::StringArray& args) { juce::StringArray a { toolPath ("ffmpeg"), "-v", "error", "-y" }; a.addArray (args); runTool (a, {}); }

/** Beeps of 50 ms at each full second. */
File beeps (double seconds, int rate = SR)
{
    const auto f = folder().getChildFile ("beeps " + String (seconds) + " " + String (rate) + ".wav");
    if (! f.existsAsFile()) ff ({ "-f", "lavfi", "-i", "aevalsrc='0.5*sin(2*PI*1000*t)*lt(mod(t,1),0.05)':s=" + String (rate) + ":d=" + String (seconds), "-c:a", "pcm_s16le", f.getFullPathName() });
    return f;
}
const juce::StringArray picture { "-f", "lavfi", "-i", "testsrc=s=160x120:r=30:d=7" };

/** All samples of a sound, as they lie in the cache. */
std::vector<float> samples (const Source& s) { const auto f = PcmFile::open (s); return f ? std::vector<float> (f->data(), f->data() + s.frames * s.channels) : std::vector<float>(); }
/** Where each beep begins, in seconds. */
std::vector<double> beepsIn (const Source& s, int rate = SR)
{
    std::vector<double> r; const auto f = PcmFile::open (s); if (f == nullptr) return r; int64 last = -rate;
    for (int64 i = 0; i < s.frames; ++i) if (std::abs (f->data()[i * s.channels]) > 0.1f) { if (i - last > rate / 10) r.push_back ((double) i / rate); last = i; }
    return r;
}
String text (const std::vector<double>& v) { juce::StringArray a; for (auto x : v) a.add (String (x, 4)); return a.joinIntoString (" "); }
/** If a file cannot be read, FFmpeg's own words are said as well: in the cage, and outside of it. */
Media timed (const File& f, int rate = SR)
{
    try { return importMedia (f, rate, {}, true); }
    catch (const std::exception& e)
    {
        auto said = [&] (bool cage) { juce::StringArray a { toolPath ("ffprobe"), "-v", "error", "-show_entries", "stream=codec_name" }; a.addArray (onlyFile (f)); try { return "fine: " + (cage ? runMedia (a, {}) : runTool (a, {})).replaceCharacters ("\n", " ").substring (0, 80); } catch (const ToolFailure& x) { const auto w = String::fromUTF8 (x.what()) + " " + x.detail; return w.substring (std::max (0, w.length() - 110)); } };
        throw std::runtime_error ((String::fromUTF8 (e.what()).substring (0, 60) + " | caged " + said (true) + " | free " + said (false)).toStdString());
    }
}
/** Whether the beeps lie where they should, within so many seconds. */
void lie (const Media& m, const std::vector<double>& want, const String& what, int line, double within = 0.001, int rate = SR)
{
    const auto got = beepsIn (m.source, rate); bool ok = got.size() == want.size(); for (size_t i = 0; ok && i < want.size(); ++i) ok = std::abs (got[i] - want[i]) <= within;
    that (ok, what, text (got) + " instead of " + text (want), line);
}
/** Makes a video out of the picture and the beeps. */
File video (const String& name, juce::StringArray before, juce::StringArray after, double seconds = 6)
{
    const auto f = folder().getChildFile (name); juce::StringArray a (picture); a.addArray (before); a.addArray ({ "-i", beeps (seconds).getFullPathName(), "-map", "0:v", "-map", "1:a", "-c:v", "libx264", "-preset", "ultrafast" }); a.addArray (after); a.add (f.getFullPathName()); ff (a); return f;
}
const juce::StringArray hole { "-af", "aselect='not(between(t,2.5,3.5))'" };
}

TEST ("timing: sound that begins after the picture")
{
    struct Way { const char *name, *codec; }; for (auto& w : { Way { "late.mp4", "aac" }, { "late.mov", "aac" }, { "late.mkv", "pcm_s16le" } }) // AVI has no clock for its sound, so nothing can be kept there
    {
        const auto f = video (w.name, { "-itsoffset", "0.7" }, { "-c:a", w.codec }); const auto usual = importMedia (f, SR, {}), kept = timed (f);
        lie (kept, { 0.7, 1.7, 2.7, 3.7, 4.7, 5.7 }, "it keeps its place", __LINE__); lie (usual, { 0, 1, 2, 3, 4, 5 }, "and without the setting it begins at once, as before", __LINE__, 0.022);
        that (std::abs (kept.info.begins - 0.7) < 0.034, "it is known how late it begins", String (kept.info.begins, 3), __LINE__); that (kept.source.path != usual.source.path && kept.hash == usual.hash && kept.timed && ! usual.timed, "both are kept apart", kept.source.path, __LINE__);
    }
}
TEST ("timing: sound that is there before the first picture")
{
    // Nothing is cut off, and the file begins with its first sound.
    const auto f = folder().getChildFile ("early.mp4"); juce::StringArray a { "-itsoffset", "0.5" }; a.addArray (picture); a.addArray ({ "-i", beeps (6).getFullPathName(), "-map", "0:v", "-map", "1:a", "-c:v", "libx264", "-c:a", "aac", f.getFullPathName() }); ff (a);
    lie (timed (f), { 0, 1, 2, 3, 4, 5 }, "it begins with its first sound", __LINE__);
}
TEST ("timing: a gap in the middle")
{
    struct Way { const char *name, *codec; }; for (auto& w : { Way { "gap.mp4", "aac" }, { "gap.mkv", "aac" }, { "gap pcm.mkv", "pcm_s16le" }, { "gap.webm", "libopus" } })
    {
        auto after = hole; after.addArray ({ "-c:a", w.codec }); const bool webm = String (w.name).endsWith ("webm"), ready = webm && ! ffmpegWrites ("libvpx"); if (webm && ! ready) after.addArray ({ "-c:v", "libvpx", "-deadline", "realtime" });
        auto f = folder().getChildFile (w.name); if (ready) { juce::StringArray a { "-i", madeBefore().getFullPathName(), "-i", beeps (6).getFullPathName(), "-map", "0:v", "-map", "1:a", "-c:v", "copy" }; a.addArray (after); a.add (f.getFullPathName()); ff (a); } else f = video (w.name, {}, after);
        lie (timed (f), { 0, 1, 2, 4, 5 }, String (w.name) + ": what follows is where it was", __LINE__); that (beepsIn (importMedia (f, SR, {}).source)[3] < 3.1, "without the setting it follows at once, as before", "", __LINE__);
        // The gap is silent, and there is no click where it begins.
        const auto s = timed (f).source; const auto p = PcmFile::open (s); float loudest = 0; for (int64 i = (int64) (2.6 * SR); i < (int64) (3.4 * SR); ++i) loudest = std::max (loudest, std::abs (p->data()[i * s.channels])); that (loudest < 1e-4f, "it is silent", String (loudest, 6), __LINE__);
    }
}
TEST ("timing: files that do not begin at zero")
{
    // Both the picture and the sound begin at 5000 seconds, and the sound 0.7 later. Recorders and streams make such files.
    lie (timed (video ("start.mkv", { "-itsoffset", "0.7" }, { "-c:a", "pcm_s16le", "-output_ts_offset", "5000" })), { 0.7, 1.7, 2.7, 3.7, 4.7, 5.7 }, "Matroska", __LINE__);
    lie (timed (video ("start.ts", { "-itsoffset", "0.7" }, { "-c:a", "aac", "-output_ts_offset", "5000" })), { 0.7, 1.7, 2.7, 3.7, 4.7, 5.7 }, "a transport stream", __LINE__, 0.002);
    lie (timed (video ("start together.ts", {}, { "-c:a", "aac", "-output_ts_offset", "5000" })), { 0, 1, 2, 3, 4, 5 }, "and one in which both begin together", __LINE__, 0.024 /* here the delay of the encoder is in the file and nobody says so */);
}
TEST ("timing: as phones record")
{
    // Pictures at an unsteady rate, a clock of 90 kHz, sound that begins some milliseconds late, and one channel. The offset has to come out as it is, and not in whole pictures or packets.
    const auto f = video ("phone.mp4", { "-itsoffset", "0.043" }, { "-vf", "select='not(mod(n,7))+lt(mod(n,31),9)'", "-fps_mode", "vfr", "-video_track_timescale", "90000", "-c:a", "aac", "-ac", "1", "-movflags", "+faststart" });
    lie (timed (f), { 0.043, 1.043, 2.043, 3.043, 4.043, 5.043 }, "it begins 43 ms late", __LINE__, 0.0015);
    // A camera that writes its file in pieces, so that a crash costs little, and that lost a second.
    auto after = hole; after.addArray ({ "-vf", "select='not(mod(n,7))+lt(mod(n,31),9)'", "-fps_mode", "vfr", "-c:a", "aac", "-movflags", "+frag_keyframe+empty_moov" }); lie (timed (video ("pieces.mp4", { "-itsoffset", "0.25" }, after)), { 0.25, 1.25, 2.25, 4.25, 5.25 }, "a file in pieces, with a gap", __LINE__, 0.0015);
}
TEST ("timing: the delay of an encoder is no offset")
{
    // MP3, AAC and Opus begin with some samples that are not part of the sound. A file with nothing but sound has to come out the same with and without the setting, to the last bit.
    for (auto* n : { "a.mp3", "a.m4a", "a.opus", "a.ogg", "a.flac", "a.wav", "a.webm", "a.aac" })
    {
        const auto f = folder().getChildFile (n); juce::StringArray a { "-i", beeps (6).getFullPathName() }; if (f.hasFileExtension ("webm")) a.addArray ({ "-c:a", "libopus" }); a.add (f.getFullPathName()); ff (a);
        const auto x = samples (importMedia (f, SR, {}).source), y = samples (timed (f).source); that (x == y && ! x.empty(), n, String ((int) x.size()) + " and " + String ((int) y.size()), __LINE__);
    }
    const auto plain = video ("plain.mp4", {}, { "-c:a", "aac" }); that (samples (importMedia (plain, SR, {}).source) == samples (timed (plain).source), "a video in which both begin together", "", __LINE__);
}
TEST ("timing: several sounds in one file")
{
    // The first one is taken, with and without the setting, and its own offset counts.
    const auto f = folder().getChildFile ("two.mkv"); juce::StringArray a (picture); a.addArray ({ "-itsoffset", "0.3", "-i", beeps (6).getFullPathName(), "-itsoffset", "1.2", "-i", beeps (6).getFullPathName(), "-map", "0", "-map", "1", "-map", "2", "-c:v", "libx264", "-c:a", "flac", f.getFullPathName() }); ff (a);
    lie (timed (f), { 0.3, 1.3, 2.3, 3.3, 4.3, 5.3 }, "the first of two", __LINE__);
}
TEST ("timing: an hour, and a clock that runs a little slow")
{
    // A gap after 40 minutes, and the last beep has to be exact to the millisecond. So nothing adds up on the way.
    const auto f = folder().getChildFile ("hour.mkv"); ff ({ "-f", "lavfi", "-i", "aevalsrc='0.5*sin(2*PI*1000*t)*lt(mod(t,60),0.05)':s=16000:d=3600", "-af", "aselect='not(between(t,2405.5,2411.25))'", "-c:a", "aac", f.getFullPathName() });
    const auto got = beepsIn (timed (f, 44100).source, 44100); double worst = 0; for (size_t i = 0; i < got.size(); ++i) worst = std::max (worst, std::abs (got[i] - 60.0 * (double) i)); that (got.size() == 60 && worst < 0.002, "sixty beeps, each at its minute", String ((int) got.size()) + ", " + String (worst * 1000, 2) + " ms at most", __LINE__);
    // The clocks of a phone and of its microphone differ a little. Making up for that would cut into the music, so it is left alone: all samples stay, and no silence comes in between.
    const auto slow = video ("slow clock.mkv", {}, { "-af", "asetpts=PTS*1.004", "-c:a", "pcm_s16le" }); const auto x = samples (timed (slow).source), y = samples (importMedia (slow, SR, {}).source); that (x == y, "a clock that is 0.4 % slow changes nothing", String ((int) x.size()) + " and " + String ((int) y.size()), __LINE__);
    // Times that jump to and fro by a few milliseconds belong to such clocks as well.
    const auto shaky = video ("shaky.mkv", {}, { "-af", "asetpts='PTS+if(mod(floor(N/1024),2),0.008*SR,0)'", "-c:a", "pcm_s16le" }); that (std::abs (timed (shaky).source.frames - importMedia (shaky, SR, {}).source.frames) < SR / 50, "nor do times that shake", "", __LINE__);
}
TEST ("timing: times that make no sense")
{
    // Three hours of nothing before the sound, or in the middle of it, would fill the disk. Such a pause is left out, and what is there is kept.
    const auto late = video ("hours late.mp4", { "-itsoffset", "10800" }, { "-c:a", "aac" }); const auto m = timed (late); lie (m, { 0, 1, 2, 3, 4, 5 }, "a sound that begins after three hours begins at once", __LINE__, 0.022); that (m.info.begins > SourceTiming::longest, "and it is known why", String (m.info.begins), __LINE__);
    const auto gap = video ("hours between.mkv", {}, { "-af", "asetpts='PTS+gte(T,3)*10800*SR'", "-c:a", "pcm_s16le" }); lie (timed (gap), { 0, 1, 2, 3, 4, 5 }, "nor does a gap of three hours", __LINE__, 0.03);
    // A thousand pauses of nine seconds are more than an hour, so they end there.
    const auto many = video ("many gaps.mkv", {}, { "-af", "asetnsamples=480,asetpts='PTS+floor(N/480)*9*SR'", "-c:a", "pcm_s16le" }); const auto s = timed (many).source; that (s.frames <= (int64) (3600 + 10) * SR && s.frames > (int64) 3000 * SR, "all pauses together have a limit", String ((double) s.frames / SR, 1) + " s", __LINE__);
    // A clock that jumps back begins anew.
    const auto back = video ("back.mkv", {}, { "-af", "asetpts='PTS-gte(T,3)*2*SR'", "-c:a", "pcm_s16le" }); const auto b = timed (back).source; that (std::abs ((double) b.frames / SR - 6) < 2.1, "a clock that jumps back loses and adds nothing much", String ((double) b.frames / SR, 2) + " s", __LINE__);
}
TEST ("timing: what is already in a project stays as it is")
{
    const auto f = video ("kept.mkv", { "-itsoffset", "0.7" }, { "-c:a", "pcm_s16le" }); const auto usual = importMedia (f, SR, {}), kept = timed (f); Project p; p.media[usual.id] = usual; p.media[kept.id] = kept; auto t = makeTrack ("t", 0); for (auto* m : { &usual, &kept }) { auto c = clipOf (m->source); c.mediaId = m->id; t.clips.push_back (c); } p.add (t);
    const auto v = juce::JSON::parse (juce::JSON::toString (toVar (p))); const auto q = projectFrom (v); that (! q.media.at (usual.id).timed && q.media.at (kept.id).timed, "a project remembers how each one was read", "", __LINE__); that (! v["media"][0].hasProperty ("sourceTiming") || ! v["media"][1].hasProperty ("sourceTiming"), "and says nothing about those that were read as always", "", __LINE__);
    that (decoded (q.media.at (usual.id), SR) == usual.source && decoded (q.media.at (kept.id), SR) == kept.source, "each finds its own sound again", "", __LINE__);
    // The cache is gone, as on another computer. Each is made again in its own way.
    const auto before = samples (kept.source); for (auto* m : { &usual, &kept }) File (m->source.path).deleteFile(); that (! decoded (q.media.at (kept.id), SR), "it is gone", "", __LINE__); const auto again = importMedia (f, SR, {}, q.media.at (kept.id).timed); that (samples (again.source) == before && again.source == kept.source, "made again it is the same", "", __LINE__);
    // Checking the cache mends a damaged one in the way in which it was made.
    { juce::FileOutputStream o (File (kept.source.path)); o.setPosition (400000); o.writeInt (12345); } const auto c = checkCache ({}); that (c.mended == 1 && samples (kept.source) == before, "and so it is mended", String (c.mended) + " mended", __LINE__);
}
TEST ("timing: what is heard and what is exported")
{
    auto after = hole; after.addArray ({ "-c:a", "aac" }); const auto f = video ("all.mp4", { "-itsoffset", "0.7" }, { "-c:a", "aac" }); const auto m = timed (f); Project p; p.add (trackOf (m.source)); const auto s = m.source.frames; const auto mix = bounce (p, 0, s);
    const auto raw = makeSource (mix.frames(), 2, [&] (int64 i, int c) { return mix.at (i, c); }); for (auto* k : { "wav", "flac", "mp3", "aac", "opus" }) { ExportSettings e; e.format = k; e.sampleRate = SR; const auto out = folder().getChildFile (String ("all.") + (String (k) == "aac" ? "m4a" : k)); encode (raw, SR, e, out, {}, true); lie (importMedia (out, SR, {}), { 0.7, 1.7, 2.7, 3.7, 4.7, 5.7 }, String ("exported as ") + k, __LINE__, 0.002); }
    // Another rate of the project moves nothing.
    lie (timed (f, 44100), { 0.7, 1.7, 2.7, 3.7, 4.7, 5.7 }, "at 44.1 kHz", __LINE__, 0.001, 44100);
}
