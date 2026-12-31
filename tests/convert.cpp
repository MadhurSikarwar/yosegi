#include "Helpers.h"
#include "core/Convert.h"
#include "core/Inspect.h"
#include "core/System.h"

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

namespace
{
using Tags = std::map<String, String>;
void ff (juce::StringArray a) { for (auto* x : { "error", "-v" }) a.insert (0, x); a.insert (0, "-y"); a.insert (0, toolPath ("ffmpeg")); runTool (a, {}); }
File folder (const char* name) { const auto d = tempDir().getChildFile (name); d.createDirectory(); return d; }
/** Two tones, a cover and tags as they are found in the wild, in the format of the file name. */
File tagged (const File& to, const juce::StringArray& codec, double secs = 4, const char* depth = "s16", bool cover = true, const char* sound = "sine")
{
    const auto jpg = tempDir().getChildFile ("front.jpg"); if (! jpg.existsAsFile()) ff ({ "-f", "lavfi", "-i", "testsrc=s=500x400", "-frames:v", "1", "-pix_fmt", "yuvj420p", jpg.getFullPathName() });
    juce::StringArray a; if (String (sound) == "sine") a.addArray ({ "-f", "lavfi", "-i", "aevalsrc=0.3*sin(880*PI*t)|0.3*sin(1320*PI*t):s=44100:d=" + String (secs) }); else a.addArray ({ "-f", "lavfi", "-i", "anoisesrc=r=44100:a=0.3:c=pink:seed=3:d=" + String (secs) + ",aformat=channel_layouts=stereo" }); if (cover) a.addArray ({ "-i", jpg.getFullPathName(), "-map", "0:a", "-map", "1:v", "-c:v", "copy", "-disposition:v", "attached_pic", "-metadata:s:v", "comment=Cover (front)" });
    for (auto* t : { "title=A = B; #1 \\ é", "artist=Me", "album=Records", "album_artist=The Band", "composer=Someone", "genre=Jazz", "date=1999", "comment=Hello", "track=3/12", "disc=1/2", "lyrics=one\ntwo", "MY-KEY_2=mine", "REPLAYGAIN_TRACK_GAIN=-3.00 dB" }) a.addArray ({ "-metadata", String::fromUTF8 (t) }); a.addArray ({ "-sample_fmt:a", depth }); a.addArray (codec); a.add (to.getFullPathName()); ff (a); return to;
}
ConvertSettings into (const char* f) { ConvertSettings c; c.sound.format = f; c.sound.sampleRate = c.sound.bitDepth = c.sound.channels = 0; return c; }
/** The decoded samples of a file, as a checksum. */
String soundOf (const File& f, const char* as = "s32le") { return runTool ({ toolPath ("ffmpeg"), "-v", "error", "-i", f.getFullPathName(), "-map", "0:a:0", "-c:a", String ("pcm_") + as, "-f", "md5", "-" }, {}).trim(); }
juce::MemoryBlock coverOf (const File& f) { const auto p = probe (f); juce::MemoryBlock b; if (p.cover < 0) return b; const auto t = tempDir().getChildFile ("cover-" + newId() + ".jpg"); ff ({ "-i", f.getFullPathName(), "-map", "0:" + String (p.cover), "-c", "copy", "-frames:v", "1", "-update", "1", "-f", "image2", t.getFullPathName() }); t.loadFileAsData (b); return b; }
String whyNot (const std::function<void()>& f) { try { f(); } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } return {}; }
void that (bool ok, const char* what, const String& info, int line) { yosegi::test::check (ok, what, __FILE__, line, info.toStdString()); }
}

TEST ("convert: many at once make the same new folder")
{
    // Three files are converted at a time, and all of them may be the first in a folder that is not there yet. Each has to come out of this with the folder, also when those above it are new as well.
    const auto top = folder ("made at once"); const int threads = 8, rounds = 300; std::atomic<int> without { 0 }, ready { 0 }; std::atomic<int> turn { -1 }; std::vector<std::thread> all;
    for (int t = 0; t < threads; ++t) all.emplace_back ([&, t] { for (int k = 0; k < rounds; ++k) { const auto d = top.getChildFile (String (k)).getChildFile ("Album").getChildFile (t % 2 ? "CD 1" : "CD 2"); ++ready; while (turn < k) std::this_thread::yield(); if (! makeFolder (d) || ! d.isDirectory()) ++without; } });
    for (int k = 0; k < rounds; ++k) { while (ready < threads * (k + 1)) std::this_thread::yield(); turn = k; } for (auto& t : all) t.join();
    that (without == 0, "everybody has the folder", String (without.load()) + " of " + String (threads * rounds) + " do not", __LINE__); CHECK (makeFolder (top)); // one that is there is fine
    const auto file = top.getChildFile ("a file"); file.replaceWithText ("x"); CHECK (! makeFolder (file) && ! makeFolder (file.getChildFile ("below")) && file.loadFileAsString() == "x"); // what cannot be made still says so
}
TEST ("convert: tags and artwork go along to every format")
{
    const auto d = folder ("tags"), src = tagged (d.getChildFile ("in ü.mp3"), { "-c:a", "libmp3lame", "-b:a", "192k" }, 4, "s16p"); const auto was = probe (src).tags; const auto art = coverOf (src); CHECK (was.at ("title") == String::fromUTF8 ("A = B; #1 \\ é") && ! was.contains ("encoder") && art.getSize() > 1000);
    std::map<String, File> made; for (auto* f : { "wav", "flac", "mp3", "aac", "opus" })
    {
        const auto r = convert (src, into (f), d.getChildFile (String ("out.") + format (f).ext), false, {}); made[f] = r.file; const auto p = probe (r.file); const bool wav = String (f) == "wav", mp4 = String (f) == "aac"; juce::StringArray want { "title", "artist", "album", "genre", "date", "comment", "track" }; if (! wav) want.addArray ({ "album_artist", "composer", "disc", "lyrics" }); if (! wav && ! mp4) want.add ("MY-KEY_2");
        for (auto& k : want) { const auto it = p.tags.find (k); that (it != p.tags.end() && it->second == was.at (k), "tag stays", String (f) + " " + k + " is " + (it == p.tags.end() ? String ("missing") : it->second), __LINE__); } that (wav ? p.cover < 0 : coverOf (r.file) == art, "the cover is the same picture", f, __LINE__); CHECK (r.note.isEmpty());
    }
    // Opus keeps tags and cover in a place of its own, so they have to be found there again.
    const auto back = convert (made["opus"], into ("flac"), d.getChildFile ("back.flac"), false, {}); const auto p = probe (back.file); CHECK (p.tags.at ("title") == was.at ("title") && p.tags.at ("lyrics") == "one\ntwo" && p.tags.at ("MY-KEY_2") == "mine"); CHECK (coverOf (back.file) == art);
    // A picture that cannot be read costs the picture, not the file.
    juce::MemoryBlock b; made["flac"].loadFileAsData (b); auto* x = static_cast<char*> (b.getData()); const auto at = std::search (x, x + b.getSize(), static_cast<const char*> (art.getData()), static_cast<const char*> (art.getData()) + 16); CHECK (at != x + b.getSize()); std::memset (at, 0, 400); const auto broken = d.getChildFile ("broken.flac"); broken.replaceWithData (b.getData(), b.getSize()); const auto r = convert (broken, into ("mp3"), d.getChildFile ("broken.mp3"), false, {}); CHECK (r.note.contains ("artwork")); CHECK (probe (r.file).cover < 0 && probe (r.file).tags.at ("artist") == "Me");
}
TEST ("convert: tags and artwork can be changed or left out")
{
    const auto d = folder ("change"), src = tagged (d.getChildFile ("in.flac"), { "-c:a", "flac" }), png = d.getChildFile ("new.png"); ff ({ "-f", "lavfi", "-i", "color=c=red:s=2000x1000", "-frames:v", "1", png.getFullPathName() });
    for (auto* f : { "flac", "mp3" }) // one is copied and the other encoded
    {
        auto c = into (f); const String ext = format (f).ext; c.tags = ConvertSettings::change; c.cover = ConvertSettings::change; c.sound.tags = { { "artist", " Other " }, { "album", "" } }; c.sound.cover = png.getFullPathName(); const auto a = convert (src, c, d.getChildFile ("a." + ext), false, {}); auto p = probe (a.file); that (p.tags.at ("artist") == "Other" && p.tags.at ("album") == "Records" && p.tags.at ("composer") == "Someone", "only what was filled in changes", f, __LINE__);
        const auto t = d.getChildFile ("seen.jpg"); const auto pic = coverOf (a.file); t.replaceWithData (pic.getData(), pic.getSize()); const auto size = runTool ({ toolPath ("ffprobe"), "-v", "error", "-show_entries", "stream=width,height", "-of", "csv=p=0", t.getFullPathName() }, {}).trim(); that (size == "1600,800", "the new cover is there, made smaller", size, __LINE__); CHECK (a.copied == (ext == "flac"));
        c.tags = c.cover = ConvertSettings::drop; const auto b = convert (src, c, d.getChildFile ("b." + ext), false, {}); p = probe (b.file); that (p.tags.empty() && p.cover < 0, "nothing is left", String ((int) p.tags.size()), __LINE__);
    }
    auto c = into ("mp3"); c.cover = ConvertSettings::change; c.sound.cover = "C:\\no such\\cover.jpg"; CHECK (whyNot ([&] { convert (src, c, d.getChildFile ("c.mp3"), false, {}); }).contains ("Cover image not found")); CHECK (! d.getChildFile ("c.mp3").exists());
    c = into ("mp3"); c.sound.normalise = true; CHECK (! probe (convert (src, c, d.getChildFile ("e.mp3"), false, {}).file).tags.contains ("REPLAYGAIN_TRACK_GAIN"));
}
TEST ("convert: sound that would not change is copied")
{
    const auto d = folder ("copy"); struct Case { const char *format, *ext; juce::StringArray codec; const char* sample; };
    for (auto& [f, ext, codec, sample] : { Case { "mp3", "mp3", { "-c:a", "libmp3lame", "-b:a", "192k" }, "s16p" }, { "aac", "m4a", { "-c:a", "aac", "-b:a", "160k" }, "fltp" }, { "opus", "opus", { "-ar", "48000", "-c:a", "libopus", "-b:a", "96k" }, "s16" }, { "flac", "flac", { "-c:a", "flac" }, "s16" }, { "wav", "wav", { "-c:a", "pcm_s24le" }, "s32" } })
    {
        const auto src = tagged (d.getChildFile (String ("in.") + ext), codec, 4, sample, String (f) != "opus" && String (f) != "wav"); auto to = [&, n = 0, ext = ext]() mutable { return d.getChildFile ("out" + String (n++) + "." + ext); }; auto same = [&] (const ConvertSettings& c) { const auto r = convert (src, c, to(), false, {}); const bool twin = soundOf (r.file) == soundOf (src); return r.copied && twin && r.loudness && std::isfinite (r.loudness->integrated); };
        that (same (into (f)), "copied, and the same sound", f, __LINE__); auto c = into (f); c.copy = false; that (! convert (src, c, to(), false, {}).copied, "unless it is switched off", f, __LINE__); c = into (f); c.sound.channels = 1; that (! canCopy (c, probe (src).info), "mono", f, __LINE__); c = into (f); c.sound.normalise = true; that (! canCopy (c, probe (src).info), "loudness", f, __LINE__); if (String (f) != "opus") { c = into (f); c.sound.sampleRate = 48000; that (! canCopy (c, probe (src).info), "rate", f, __LINE__); }
        if (! format (f).lossy) { c = into (f); c.sound.bitDepth = String (f) == "wav" ? 16 : 24; that (! canCopy (c, probe (src).info), "depth", f, __LINE__); } else { c = into (f); c.sound.bitrate = 64; that (! canCopy (c, probe (src).info), "a lower bitrate", f + String (probe (src).info.bitRate), __LINE__); }
    }
    // A bitrate just above the chosen one is not worth a second round of compression. AAC also comes out of plain streams and videos.
    auto c = into ("mp3"); c.sound.bitrate = 170; CHECK (canCopy (c, probe (d.getChildFile ("in.mp3")).info)); const auto adts = d.getChildFile ("plain.aac"), film = d.getChildFile ("film.mp4"); ff ({ "-i", d.getChildFile ("in.m4a").getFullPathName(), "-map", "0:a", "-c", "copy", adts.getFullPathName() }); ff ({ "-f", "lavfi", "-i", "testsrc=s=64x64:r=5:d=4", "-i", adts.getFullPathName(), "-c:a", "copy", film.getFullPathName() });
    for (auto& f : { adts, film }) { const auto r = convert (f, into ("aac"), d.getChildFile (f.getFileNameWithoutExtension() + ".m4a"), false, {}); that (r.copied && ! probe (r.file).video && r.info.codec == "aac", "taken out of its container", f.getFileName(), __LINE__); }
    // A film in Matroska does not say how much its sound takes. An unknown rate is no reason to copy, and here it can be found out.
    const auto quiet = d.getChildFile ("quiet.mkv"); ff ({ "-i", film.getFullPathName(), "-c", "copy", quiet.getFullPathName() }); auto info = probe (quiet).info; CHECK (info.bitRate == 0 && info.codec == "aac"); for (int kbps : { 64, 192 }) { auto a = into ("aac"); a.sound.bitrate = kbps; CHECK (! canCopy (a, info)); const auto r = convert (quiet, a, d.getChildFile ("quiet" + String (kbps) + ".m4a"), false, {}); that (r.copied == (kbps == 192) && r.info.bitRate < kbps * (r.copied ? 1100 : 1250) /* the encoder of FFmpeg 9.1 takes 72.7 for 64 in four seconds. The original has far more */, "an unknown rate", String (kbps) + " kbps gave " + String (r.info.bitRate) + (r.copied ? ", copied" : ""), __LINE__); }
    auto a = into ("aac"); a.sound.vbr = true; CHECK (canCopy (a, info)); a.megabytes = 5; CHECK (! canCopy (a, info));
}
TEST ("convert: a film whose sound ends early does not hide its bitrate")
{
    const auto d = folder ("early"), film = d.getChildFile ("film.mkv"); ff ({ "-f", "lavfi", "-i", "testsrc=s=64x64:r=5:d=20", "-f", "lavfi", "-i", "anoisesrc=r=48000:a=0.3:c=pink:seed=3:d=4,aformat=channel_layouts=stereo", "-c:a", "aac", "-b:a", "192k", film.getFullPathName() });
    for (int kbps : { 64, 192 }) { auto c = into ("aac"); c.sound.bitrate = kbps; const auto r = convert (film, c, d.getChildFile (String (kbps) + ".m4a"), false, {}); that (r.copied == (kbps == 192) && r.info.bitRate < kbps * 1100, "the rate of the sound itself counts", String (kbps) + " kbps gave " + String (r.info.bitRate) + (r.copied ? ", copied" : ""), __LINE__); CHECK_NEAR (r.info.duration, 4, 0.1); }
    auto c = into ("aac"); c.megabytes = 0.05; CHECK ((double) convert (film, c, d.getChildFile ("small.m4a"), false, {}).bytes <= 0.05 * 1048576);
}
TEST ("convert: surround sound stays surround")
{
    // Every channel has a tone of its own, in the layout that films use.
    const double hz[] { 200, 300, 400, 50, 500, 600 }; const auto d = folder ("surround"), src = d.getChildFile ("in.wav"); { juce::StringArray t; for (double f : hz) t.add ("0.2*sin(2*PI*" + String (f) + "*t)"); ff ({ "-f", "lavfi", "-i", "aevalsrc=" + t.joinIntoString ("|") + ":s=48000:d=3:c=5.1(side)", "-c:a", "pcm_s24le", src.getFullPathName() }); }
    auto level = [&] (const File& f, int ch) { const auto raw = tempDir().getChildFile ("ch-" + newId() + ".f32"); ff ({ "-i", f.getFullPathName(), "-map", "0:a:0", "-af", "pan=mono|c0=c" + String (ch), "-f", "f32le", raw.getFullPathName() }); juce::MemoryBlock b; raw.loadFileAsData (b); Audio a; auto* x = static_cast<const float*> (b.getData()); for (size_t i = 0; i < b.getSize() / 4; ++i) { a.x.push_back (x[i]); a.x.push_back (x[i]); } return a.toneDb (hz[ch], SR, SR * 2); };
    for (auto* f : { "flac", "wav", "aac", "opus" }) { auto c = into (f); c.copy = false; const auto r = convert (src, c, d.getChildFile (String ("same.") + format (f).ext), false, {}); that (r.info.channels == 6 && ! r.copied && r.note.isEmpty(), "all six channels", String (f) + " has " + String (r.info.channels) + ". " + r.note, __LINE__); if (r.info.channels == 6) for (int ch = 0; ch < 6; ++ch) { const double v = level (r.file, ch); that (std::abs (v - gainToDb (0.2)) < 0.7, "each in its place", String (f) + " " + String (ch) + ": " + String (v, 2), __LINE__); } if (! format (f).lossy) { CHECK (r.info.bitDepth == 24); that (soundOf (r.file) == soundOf (src), "to the last bit", f, __LINE__); } }
    CHECK (convert (src, into ("wav"), d.getChildFile ("copy.wav"), false, {}).copied); auto c = into ("flac"); c.sound.bitDepth = 16; c.sound.sampleRate = 44100; const auto less = convert (src, c, d.getChildFile ("less.flac"), false, {}); CHECK (less.info.channels == 6 && less.info.bitDepth == 16 && less.info.sampleRate == 44100); c = into ("aac"); c.megabytes = 0.1; const auto small = convert (src, c, d.getChildFile ("small.m4a"), false, {}); CHECK (small.info.channels == 6 && (double) small.bytes <= 0.1 * 1048576);
    // The loudness of six channels is not that of a stereo fold, so it is compared with FFmpeg's own meter.
    { const auto r = convert (src, into ("flac"), d.getChildFile ("loud.flac"), false, {}); juce::ChildProcess p; p.start (juce::StringArray { toolPath ("ffmpeg"), "-hide_banner", "-nostdin", "-nostats", "-i", src.getFullPathName(), "-af", "ebur128=peak=true:framelog=quiet", "-f", "null", "-" }); const auto s = p.readAllProcessOutput().fromLastOccurrenceOf ("Summary", false, false); CHECK (r.loudness.has_value() && s.contains ("I:")); CHECK_NEAR (r.loudness->integrated, s.fromFirstOccurrenceOf ("I:", false, false).getDoubleValue(), 0.15); CHECK_NEAR (r.loudness->truePeakDb, s.fromFirstOccurrenceOf ("Peak:", false, false).getDoubleValue(), 0.2); }
    // Where six channels cannot be kept, the file says so. Nobody has to be told about a stereo file they asked for.
    { const auto r = convert (src, into ("mp3"), d.getChildFile ("fold.mp3"), false, {}); that (r.info.channels == 2 && r.note.contains ("6 channels were folded into 2"), "MP3 has two", r.note, __LINE__); auto n = into ("flac"); n.sound.normalise = true; const auto q = convert (src, n, d.getChildFile ("fold.flac"), false, {}); that (q.info.channels == 2 && q.note.contains ("folded"), "so has the limiter", q.note, __LINE__); n = into ("flac"); n.sound.channels = 2; const auto t = convert (src, n, d.getChildFile ("stereo.flac"), false, {}); CHECK (t.info.channels == 2 && t.note.isEmpty()); }
}
/** Files in which every speaker has a tone of its own, the low frequency one a low tone, and a way to find out where each tone comes out. */
struct Speakers
{
    File dir; juce::StringArray names; static double hz (const String& speaker, int i) { return speaker.startsWith ("LFE") ? 50.0 : 313.0 + 110 * i; /* no multiples of the low tone, whose overtones a codec adds */ }
    File make (const String& layout, const String& list, const String& only = {}) { names = juce::StringArray::fromTokens (list, " ", {}); const auto f = dir.getChildFile (File::createLegalFileName (layout) + only + ".wav"); juce::StringArray t; for (int i = 0; i < names.size(); ++i) t.add (only.isNotEmpty() && names[i] != only ? String ("0") : "0.1*sin(2*PI*" + String (hz (names[i], i)) + "*t)"); ff ({ "-f", "lavfi", "-i", "aevalsrc=" + t.joinIntoString ("|") + ":s=48000:d=1.5:c=" + layout, "-c:a", "pcm_s24le", f.getFullPathName() }); return f; }
    /** Every channel of a file on its own. */ static std::vector<Audio> hear (const File& f) { const auto raw = tempDir().getChildFile ("all.f32"); ff ({ "-i", f.getFullPathName(), "-map", "0:a:0", "-f", "f32le", "-c:a", "pcm_f32le", raw.getFullPathName() }); std::vector<Audio> r ((size_t) probe (f).info.channels); juce::MemoryBlock b; raw.loadFileAsData (b); auto* x = static_cast<const float*> (b.getData()); for (size_t i = 0; i < b.getSize() / 4; ++i) { auto& a = r[i % r.size()].x; a.push_back (x[i]); a.push_back (0); } return r; }
    static double tone (const Audio& a, double f) { return a.toneDb (f, SR / 2, SR * 3 / 4); } static String side (const String& s) { return s.endsWith ("L") || s == "FLC" ? "L" : s.endsWith ("R") || s == "FRC" ? "R" : "both"; }
    /** Each speaker's tone has to come out of that speaker and no other, and a speaker without one has to be silent. Side and rear stand in for each other where a format has only one kind. */
    void inPlace (const File& f, const String& what, int line) const
    {
        const auto all = hear (f); const auto to = placesOf (probe (f).info); that (to.size() == (int) all.size(), "the file says where its channels are", what, line); if (to.size() != (int) all.size()) return; juce::StringArray used;
        for (int i = 0; i < names.size(); ++i) { auto at = names[i]; if (! to.contains (at)) at = (at[0] == 'S' ? "B" : "S") + at.substring (1); used.add (at); for (int c = 0; c < to.size(); ++c) { const double v = tone (all[(size_t) c], hz (names[i], i)); that (to[c] == at ? std::abs (v - gainToDb (0.1)) < 1 : v < -50, "a speaker is where it belongs, and only there", what + ": " + names[i] + " in " + to[c] + " at " + String (v, 1) + " dB", line); } }
        for (int c = 0; c < to.size(); ++c) if (! used.contains (to[c])) that (all[(size_t) c].level (SR / 2, SR) < -70, "an added channel is silent", what + ": " + to[c] + " at " + String (all[(size_t) c].level (SR / 2, SR), 1) + " dB", line);
    }
    /** In a stereo file each speaker is heard on its own side, or on both. */
    void folded (const File& f, const String& what, int line) const { const auto all = hear (f); that (all.size() == 2, "two channels", what, line); if (all.size() == 2) for (int i = 0; i < names.size(); ++i) { const double l = tone (all[0], hz (names[i], i)), r = tone (all[1], hz (names[i], i)), floor = gainToDb (0.1) - 7; const auto s = side (names[i]); that ((s == "R" || l > floor) && (s == "L" || r > floor), "heard in stereo", what + ": " + names[i] + " at " + String (l, 1) + " and " + String (r, 1) + " dB", line); } }
};
TEST ("convert: every speaker keeps its place, whatever the layout")
{
    Speakers k { folder ("layouts"), {} }; const auto& d = k.dir; struct Case { const char *layout, *speakers; int aac, opus; }; // how many channels hold it, with the silent ones
    for (auto [layout, list, aac, opus] : { Case { "2.1", "FL FR LFE", 6, 6 }, { "3.0", "FL FR FC", 3, 3 }, { "3.0(back)", "FL FR BC", 4, 7 }, { "quad", "FL FR BL BR", 5, 4 }, { "4.0", "FL FR FC BC", 4, 7 }, { "3.1", "FL FR FC LFE", 6, 6 }, { "5.0(side)", "FL FR FC SL SR", 5, 5 }, { "4.1", "FL FR FC LFE BC", 7, 7 }, { "5.1", "FL FR FC LFE BL BR", 6, 6 }, { "6.1", "FL FR FC LFE BC SL SR", 7, 7 }, { "7.1", "FL FR FC LFE BL BR SL SR", 8, 8 } })
    {
        const auto src = k.make (layout, list); const auto name = File::createLegalFileName (layout); for (auto [f, want] : { std::pair { "aac", aac }, { "opus", opus }, { "flac", k.names.size() } }) { auto c = into (f); c.sound.bitrate = 384; const auto r = convert (src, c, d.getChildFile (name + "." + format (f).ext), false, {}); const auto what = String (layout) + " in " + f; that (r.info.channels == want, "channels", what + " has " + String (r.info.channels), __LINE__); that (r.note.contains ("silent") == (want > k.names.size()), "it says when channels were added", r.note, __LINE__); k.inPlace (r.file, what, __LINE__); }
    }
    // What cannot be kept is refused with a way out, rather than mixed together unasked.
    const auto wide = k.make ("7.1(wide)", "FL FR FC LFE BL BR FLC FRC"); const auto why = whyNot ([&] { convert (wide, into ("opus"), d.getChildFile ("wide.opus"), false, {}); }); that (why.contains ("7.1(wide)") && why.contains ("Stereo") && ! d.getChildFile ("wide.opus").exists(), "a layout that does not fit", why, __LINE__); auto c = into ("opus"); c.sound.channels = 2; k.folded (convert (wide, c, d.getChildFile ("wide two.opus"), false, {}).file, "7.1(wide) as stereo", __LINE__);
}
TEST ("convert: a stereo fold leaves room for what it adds up")
{
    // Six channels with the same loud sound add up to far more than one can hold.
    const auto d = folder ("fold"); auto six = [&] (const char* name, const char* level, const char* codec) { const auto f = d.getChildFile (name); const auto one = String (level) + "*sin(2*PI*220*t)*(0.7+0.3*sin(2*PI*1.5*t))"; ff ({ "-f", "lavfi", "-i", "aevalsrc=" + (one + "|") + one + "|" + one + "|" + one + "|" + one + "|" + one + ":s=48000:d=4:c=5.1", "-c:a", codec, f.getFullPathName() }); return f; };
    for (auto* codec : { "pcm_s16le", "pcm_s24le", "pcm_f32le" }) { const auto src = six ((String (codec) + ".wav").toRawUTF8(), "0.8", codec); CHECK (inspect (src, {}).clipped == 0);
        for (auto* f : { "wav", "flac", "mp3" }) for (int ch : { 2, 1 }) { auto c = into (f); c.sound.channels = ch; const auto r = convert (src, c, d.getChildFile (String (codec) + String (ch) + "." + format (f).ext), false, {}); const auto i = inspect (r.file, {}); that (i.clipped == 0 && r.clipped == 0 && i.loudness.truePeakDb < -0.5 && i.loudness.truePeakDb > -6, "nothing is cut off", String (codec) + " to " + f + " with " + String (ch) + ": " + String (i.clipped) + " clipped, peak " + String (i.loudness.truePeakDb, 2), __LINE__); that (r.note.contains ("turned down by"), "it says so", r.note, __LINE__); }
        auto c = into ("wav"); c.sound.channels = 2; c.sound.normalise = true; c.sound.lufs = -16; const auto r = convert (src, c, d.getChildFile (String (codec) + " loud.wav"), false, {}); const auto i = inspect (r.file, {}); that (i.clipped == 0 && std::abs (i.loudness.integrated + 16) < 0.2, "with a loudness as well", String (i.clipped) + " clipped, " + String (i.loudness.integrated, 1) + " LUFS", __LINE__); }
    // What fits is left as loud as it is.
    auto c = into ("wav"); c.sound.channels = 2; const auto r = convert (six ("quiet.wav", "0.1", "pcm_s24le"), c, d.getChildFile ("quiet two.wav"), false, {}); CHECK_NEAR (r.loudness->samplePeakDb, gainToDb (0.1 * (1 + 3 * 0.7071)), 0.1); CHECK (r.note.isEmpty());
}
TEST ("convert: height speakers and more than eight channels")
{
    Speakers k { folder ("heights"), {} }; const auto& d = k.dir; for (auto [layout, list] : { std::pair { "5.1.2", "FL FR FC LFE SL SR TFL TFR" }, { "5.1.4", "FL FR FC LFE SL SR TFL TFR TBL TBR" }, { "7.1.2", "FL FR FC LFE BL BR SL SR TFL TFR" }, { "7.1.4", "FL FR FC LFE BL BR SL SR TFL TFR TBL TBR" } })
    {
        const auto src = k.make (layout, list); const int n = k.names.size(); const auto is = [&, layout = String (layout)] (const char* f) { return layout + " in " + f; }; { const auto r = convert (src, into ("wav"), d.getChildFile (String (layout) + " copy.wav"), false, {}); that (r.copied && r.info.channels == n, "copied", String (r.info.channels), __LINE__); } auto w = into ("wav"); w.sound.bitDepth = 16; const auto r = convert (src, w, d.getChildFile (String (layout) + " 16.wav"), false, {}); that (r.info.channels == n && r.info.bitDepth == 16 && r.note.isEmpty(), "WAV holds them all", is ("wav") + " has " + String (r.info.channels) + ". " + r.note, __LINE__); k.inPlace (r.file, is ("wav"), __LINE__); CHECK (r.loudness && std::isfinite (r.loudness->integrated));
        for (auto* f : { "flac", "aac", "opus" }) { const auto to = d.getChildFile (String (layout) + "." + format (f).ext); if (n <= 8 && String (f) == "flac") { k.inPlace (convert (src, into (f), to, false, {}).file, is (f), __LINE__); continue; } const auto why = whyNot ([&] { convert (src, into (f), to, false, {}); }); that (why.contains (layout) && why.contains ("WAV") && why.contains ("Stereo") && why.contains ("FLAC or WAV") == (n <= 8) && ! to.exists(), "refused, with a way out", is (f) + ": " + why, __LINE__); }
        // In stereo nobody is left out, whether it is asked for, comes with the format, or with a loudness.
        auto c = into ("flac"); c.sound.channels = 2; k.folded (convert (src, c, d.getChildFile (String (layout) + " two.flac"), false, {}).file, is ("stereo FLAC"), __LINE__); const auto m = convert (src, into ("mp3"), d.getChildFile (String (layout) + ".mp3"), false, {}); k.folded (m.file, is ("mp3"), __LINE__); CHECK (m.note.contains (String (n) + " channels were folded into 2")); c = into ("flac"); c.sound.normalise = true; c.sound.lufs = -14; k.folded (convert (src, c, d.getChildFile (String (layout) + " loud.flac"), false, {}).file, is ("a loud FLAC"), __LINE__);
    }
    // Sound that is only in one speaker, which nobody would miss in a full mix.
    for (auto [layout, list, only] : { std::tuple { "5.1.4", "FL FR FC LFE SL SR TFL TFR TBL TBR", "TBR" }, { "2.1", "FL FR LFE", "LFE" }, { "7.1", "FL FR FC LFE BL BR SL SR", "SL" } }) { const auto src = k.make (layout, list, only); const int i = k.names.indexOf (only); const auto all = Speakers::hear (convert (src, into ("mp3"), d.getChildFile (String (only) + ".mp3"), false, {}).file); const double v = std::max (Speakers::tone (all[0], Speakers::hz (only, i)), Speakers::tone (all[1], Speakers::hz (only, i))); that (v > gainToDb (0.1) - 4, "one speaker alone", String (layout) + " " + only + ": " + String (v, 1) + " dB", __LINE__); }
    // Channels that nobody named cannot be placed, only kept.
    const auto odd = d.getChildFile ("odd.wav"); ff ({ "-f", "lavfi", "-i", "aevalsrc=" + String::repeatedString ("0.1*sin(2000*t)|", 10) + "0.1*sin(2000*t):s=48000:d=1", "-c:a", "pcm_s16le", odd.getFullPathName() }); CHECK (convert (odd, into ("wav"), d.getChildFile ("odd copy.wav"), false, {}).info.channels == 11); const auto why = whyNot ([&] { convert (odd, into ("mp3"), d.getChildFile ("odd.mp3"), false, {}); }); that (why.contains ("11 channels") && why.contains ("WAV") && ! d.getChildFile ("odd.mp3").exists(), "unnamed channels", why, __LINE__);
}
TEST ("convert: lossless sound stays the same to the last bit")
{
    const auto d = folder ("lossless"); int n = 0; for (auto [sample, codec, bits] : { std::tuple { "s16", "pcm_s16le", 16 }, { "s32", "pcm_s24le", 24 } })
    {
        const auto wav = tagged (d.getChildFile (String (bits) + ".wav"), { "-c:a", codec }, 3, sample, false, "noise"), aiff = d.getChildFile (String (bits) + ".aiff"); ff ({ "-i", wav.getFullPathName(), "-c:a", bits == 16 ? "pcm_s16be" : "pcm_s24be", aiff.getFullPathName() }); const auto flac = convert (wav, into ("flac"), d.getChildFile (String (bits) + ".flac"), false, {}).file; CHECK (probe (flac).info.bitDepth == bits); that (soundOf (flac) == soundOf (wav), "WAV to FLAC", String (bits), __LINE__);
        for (auto& f : { flac, aiff }) { const auto r = convert (f, into ("wav"), d.getChildFile ("back" + String (n++) + ".wav"), false, {}); that (! r.copied && r.info.bitDepth == bits && soundOf (r.file) == soundOf (wav), "back to WAV", f.getFileName(), __LINE__); }
    }
    const auto r = convert (d.getChildFile ("24.wav"), [] { auto c = into ("wav"); c.sound.bitDepth = 16; c.sound.sampleRate = 48000; return c; }(), d.getChildFile ("less.wav"), false, {}); CHECK (r.info.sampleRate == 48000 && r.info.bitDepth == 16); CHECK_NEAR (r.info.duration, 3, 0.001);
}
TEST ("convert: a file stays under the size it may have")
{
    const auto d = folder ("size"), src = tagged (d.getChildFile ("in.wav"), { "-c:a", "pcm_s16le" }, 20, "s16", false, "noise"), art = tagged (d.getChildFile ("art.flac"), { "-c:a", "flac" }, 20, "s16", true, "noise");
    for (auto* f : { "mp3", "aac", "opus" }) for (double mb : { 0.2, 0.45 }) for (auto& from : { src, art }) { auto c = into (f); c.megabytes = mb; const auto r = convert (from, c, d.getChildFile (String (f) + String (mb) + from.getFileNameWithoutExtension() + "." + format (f).ext), false, {}); const double full = (double) r.bytes / (mb * 1048576); that (full <= 1 && full > (String (f) == "mp3" ? 0.72 : 0.9), "it fits, and uses the room", String (f) + " " + String (mb) + " MB is " + String (full * 100, 1) + " % full at " + String (r.info.bitRate / 1000) + " kbps", __LINE__); }
    auto c = into ("mp3"); c.megabytes = 0.05; const auto why = whyNot ([&] { convert (src, c, d.getChildFile ("no.mp3"), false, {}); }); that (why.contains ("does not fit into 0.05 MB") && why.contains ("about 0.1 MB"), "it says what is possible", why, __LINE__); CHECK (! d.getChildFile ("no.mp3").exists());
    c.megabytes = 50; const auto big = convert (src, c, d.getChildFile ("big.mp3"), false, {}); CHECK_NEAR (big.info.bitRate / 1000.0, 320, 2); c.megabytes = 0.8; const auto again = convert (big.file, c, d.getChildFile ("again.mp3"), false, {}); CHECK (again.copied); c.megabytes = 0.5; CHECK (! convert (big.file, c, d.getChildFile ("smaller.mp3"), false, {}).copied);
    ExportSettings s; s.format = "mp3"; CHECK (bitrateFor (s, 100, 100 * 125 * 200) == 192 && bitrateFor (s, 100, 1e9) == 320 && ! bitrateFor (s, 100, 100 * 125 * 31)); s.format = "aac"; CHECK (bitrateFor (s, 100, 100 * 125 * 200) == 200);
}
TEST ("convert: loudness targets, and what is reported about a file")
{
    const auto d = folder ("loud"), src = tagged (d.getChildFile ("in.wav"), { "-c:a", "pcm_s16le" }, 6, "s16", false, "noise"); for (int ch : { 2, 1 }) for (auto* f : { "wav", "mp3" }) { auto c = into (f); c.sound.normalise = true; c.sound.lufs = -16; c.sound.ceiling = -2; c.sound.channels = ch; const auto r = convert (src, c, d.getChildFile (String (ch) + "." + f), false, {}); CHECK (r.loudness.has_value()); CHECK_NEAR (r.loudness->integrated, -16, 0.15); that (r.loudness->truePeakDb < -1.5 && r.info.channels == ch, "peak and channels", String (r.loudness->truePeakDb), __LINE__); const auto again = measureFile (r.file, {}); CHECK_NEAR (again.integrated, r.loudness->integrated, 1e-9); CHECK_NEAR (r.info.duration, 6, 0.08); CHECK (r.bytes == r.file.getSize() && r.info.bitRate > 100000); }
    const auto quiet = d.getChildFile ("silent.wav"); ff ({ "-f", "lavfi", "-i", "anullsrc=r=44100:d=2", quiet.getFullPathName() }); auto c = into ("mp3"); c.sound.normalise = true; CHECK (whyNot ([&] { convert (quiet, c, d.getChildFile ("s.mp3"), false, {}); }).contains ("silent")); CHECK (! std::isfinite (convert (quiet, into ("mp3"), d.getChildFile ("s.mp3"), false, {}).loudness->integrated));
    // Loudness is measured over at least 0.4 seconds. A sound just above that still reaches its target.
    for (double secs : { 0.3, 0.6 }) { const auto f = tagged (d.getChildFile ("brief" + String (secs) + ".wav"), { "-c:a", "pcm_s16le" }, secs, "s16", false, "noise"); auto k = into ("flac"); k.sound.normalise = true; k.sound.lufs = -20; const auto to = d.getChildFile ("brief" + String (secs) + ".flac"); if (secs < 0.4) { CHECK (whyNot ([&] { convert (f, k, to, false, {}); }).contains ("shorter than 0.4 seconds")); continue; } CHECK_NEAR (convert (f, k, to, false, {}).loudness->integrated, -20, 0.15); }
    // Rates a format cannot hold go to the nearest sensible one.
    CHECK (settingsFor (into ("mp3"), { "x", "x", 22050, 1, 16 }).sampleRate == 44100 && settingsFor (into ("mp3"), { "x", "x", 96000, 1, 16 }).sampleRate == 48000 && settingsFor (into ("opus"), { "x", "x", 44100, 6, 16 }).sampleRate == 48000 && settingsFor (into ("opus"), { "x", "x", 44100, 6, 16 }).channels == 6 && settingsFor (into ("mp3"), { "x", "x", 44100, 6, 16 }).channels == 2 && settingsFor (into ("flac"), { "x", "x", 96000, 1, 0 }).bitDepth == 24);
}
TEST ("convert: nothing is written over unasked, and nothing is left behind")
{
    const auto d = folder ("care"), src = tagged (d.getChildFile ("in.wav"), { "-c:a", "pcm_s16le" }, 90, "s16", false, "noise"), out = d.getChildFile ("sub/deep/out.opus"); auto left = [&] { return d.getChildFile ("sub").findChildFiles (File::findFiles, true).size(); }; auto c = into ("opus");
    out.getParentDirectory().createDirectory(); out.replaceWithText ("mine"); CHECK (whyNot ([&] { convert (src, c, out, false, {}); }).contains ("already there")); CHECK (out.loadFileAsString() == "mine"); CHECK (whyNot ([&] { convert (src, into ("wav"), src, true, {}); }).contains ("into itself"));
    // The same when it turns up while the work is going on, and when the work is stopped.
    out.deleteFile(); CHECK (whyNot ([&] { convert (src, c, out, false, { [&] (double p, const String&) { if (p > 0.6 && ! out.exists()) out.replaceWithText ("late"); }, {} }); }).contains ("already there")); CHECK (out.loadFileAsString() == "late" && left() == 1); bool stop = false; CHECK (whyNot ([&] { convert (src, c, out, true, { [&] (double p, const String&) { stop = p > 0.6; }, [&] { return stop; } }); }) == "Cancelled"); CHECK (out.loadFileAsString() == "late" && left() == 1);
    const auto bad = d.getChildFile ("bad.mp3"); bad.replaceWithText ("not sound"); CHECK (whyNot ([&] { convert (bad, c, out, true, {}); }) == "bad.mp3 is not a readable media file"); CHECK (convert (src, c, out, true, {}).bytes > 100000 && left() == 1 && Folders::temporary().findChildFiles (File::findFiles, false).isEmpty());
}
TEST ("convert: a paused file stands still, and goes on or stops from there")
{
    const auto d = folder ("pause"), src = tagged (d.getChildFile ("in.wav"), { "-c:a", "pcm_s16le" }, 240, "s16", false, "noise"), dir = folder ("pause/out"); for (bool goOn : { true, false })
    {
        std::atomic<bool> paused { false }, stop { false }, ended { false }; std::atomic<int> reports { 0 }; std::atomic<double> at { 0 }; String error; std::thread work ([&, src = File (src), dir = File (dir)] { bool once = false; error = whyNot ([&] { convert (src, into ("opus"), dir.getChildFile (goOn ? "a.opus" : "b.opus"), false, { [&] (double p, const String& m) { ++reports; at = p; if (m == "Encoding" && ! once) { once = true; paused = true; } }, [&] { return stop.load(); }, [&] { return paused.load(); } }); }); ended = true; });
        const auto end = juce::Time::getMillisecondCounter() + 60000; while (! paused && juce::Time::getMillisecondCounter() < end) juce::Thread::sleep (5); juce::Thread::sleep (300); auto size = [&] { int64 n = 0; for (auto& f : dir.findChildFiles (File::findFiles, false)) n += f.getSize(); return n; }; const int before = reports; const auto was = size(); const double where = at; juce::Thread::sleep (700);
        that (reports == before && size() == was && ! ended, "nothing happens while it is paused", String (before) + " to " + String (reports.load()), __LINE__); if (! goOn) { const auto t = juce::Time::getMillisecondCounter(); stop = true; work.join(); that (juce::Time::getMillisecondCounter() - t < 1500 && error == "Cancelled", "it stops at once", error, __LINE__); CHECK (dir.getNumberOfChildFiles (File::findFiles) == 1); continue; } paused = false; work.join(); that (error.isEmpty() && at > where, "it goes on from there", error, __LINE__); CHECK_NEAR (probe (dir.getChildFile ("a.opus")).info.duration, 240, 0.1);
    }
}
