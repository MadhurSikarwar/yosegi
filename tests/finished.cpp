#include "Helpers.h"
#include "core/Convert.h"
#include "core/Encode.h"
#include "core/System.h"

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** A finished file is compared with what was asked for before it takes its place. Here it is spoilt right after FFmpeg has finished it, in every way that comes to mind. What was there before has to stay, nothing may be left behind, and it has to be said. */
namespace
{
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
File folder() { const auto d = tempDir().getChildFile ("finished"); d.createDirectory(); return d; }
void ff (const juce::StringArray& args) { juce::StringArray a { toolPath ("ffmpeg"), "-v", "error", "-y" }; a.addArray (args); runTool (a, {}); }
String whyNot (const std::function<void()>& f) { try { f(); } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } return {}; }
File picture (int w = 800, int h = 600) { const auto f = folder().getChildFile ("cover " + String (w) + ".png"); if (! f.existsAsFile()) ff ({ "-f", "lavfi", "-i", "testsrc=s=" + String (w) + "x" + String (h), "-frames:v", "1", f.getFullPathName() }); return f; }
ExportSettings kind (const String& format, bool cover = false)
{
    ExportSettings s; s.format = format; s.sampleRate = 48000; s.bitrate = format == "mp3" ? 320 : 192; s.videoSize = "640x360"; s.tags["title"] = "Finished"; if (cover || format == "mp4") s.cover = picture().getFullPathName(); return s;
}
Source sound (double seconds, int channels = 2) { return makeSource ((int64) std::llround (seconds * SR), channels, [] (int64 i, int c) { return (float) (0.4 * std::sin (2 * pi * (c ? 660 : 440) * (double) i / SR) * (0.6 + 0.4 * std::sin (0.0002 * (double) i))); }); }
/** Everything beside the files that belong there. */
juce::StringArray others (const File& d, const juce::StringArray& known) { juce::StringArray r; for (auto& f : d.findChildFiles (File::findFiles, false)) if (! known.contains (f.getFileName())) r.add (f.getFileName()); return r; }
struct Spoil { explicit Spoil (std::function<void (const File&)> f) { testFinished = std::move (f); } ~Spoil() { testFinished = {}; } };
/** Puts what FFmpeg makes with these arguments in the place of a file. */
std::function<void (const File&)> instead (const juce::StringArray& args) { return [args] (const File& f) { const auto other = f.getSiblingFile ("spoilt" + f.getFileExtension()); auto a = args; a.add (other.getFullPathName()); ff (a); f.deleteFile(); other.moveFileTo (f); }; }
void cut (const File& f, double part) { juce::MemoryBlock m; f.loadFileAsData (m); m.setSize ((size_t) ((double) m.getSize() * part)); f.replaceWithData (m.getData(), m.getSize()); }
const String hum ("aevalsrc='0.3*sin(2*PI*440*t)|0.3*sin(2*PI*660*t)':s=48000:d=3");
}

TEST ("finished: every kind of file passes when it is right, whatever its length")
{
    const auto d = folder().getChildFile ("right"); d.createDirectory(); for (auto& f : formats()) for (double secs : { 0.001, 0.02, 0.1, 1.0, 7.3337 }) for (int channels : { 1, 2 }) for (int rate : f.rates)
    {
        if ((secs > 0.1 && secs < 7) || (channels == 1 && secs != 7.3337) || (rate != 48000 && secs != 0.1)) continue; auto s = kind (f.key); s.sampleRate = rate; s.channels = channels; const auto to = d.getChildFile (String (f.key) + "." + f.ext); Encoded e; std::optional<LoudnessReport> r;
        const auto w = whyNot ([&] { e = encode (sound (secs), SR, s, to, {}, true); r = readBack (to, e, {}); }); that (w.isEmpty() && r && std::abs (r->seconds - secs) < 0.1, "it passes", String (f.key) + ", " + String (secs, 4) + " s, " + String (channels) + " channels, " + String (rate) + " Hz: " + w + (r ? String (r->seconds, 4) : String()), __LINE__);
    }
    // With a cover, tags, a name in another script, and every depth.
    for (auto& f : formats()) { const auto to = d.getChildFile (String::fromUTF8 ("\xe0\xa4\xa4\xe0\xa4\xac\xe0\xa4\xb2\xe0\xa4\xbe \xf0\x9f\xa5\x81.") + f.ext); const auto w = whyNot ([&] { encode (sound (1), SR, kind (f.key, true), to, {}, true); }); const auto p = w.isEmpty() ? probe (to) : Probe(); that (w.isEmpty() && (String (f.key) == "wav" ? p.cover < 0 : String (f.key) == "mp4" ? p.video && p.width == 640 && p.height == 360 : p.cover >= 0), "with a cover", String (f.key) + ": " + w, __LINE__); }
    for (auto* k : { "wav", "flac" }) for (int bits : format (k).depths) { auto s = kind (k); s.bitDepth = bits; const auto to = d.getChildFile ("depth." + String (k)); Encoded e; const auto w = whyNot ([&] { e = encode (sound (1), SR, s, to, {}, true); }); that (w.isEmpty() && e.info.bitDepth == bits, "each depth", String (k) + " " + String (bits) + ": " + w + " " + String (e.info.bitDepth), __LINE__); }
    // A large picture, and ten minutes.
    { auto s = kind ("mp4"); s.cover = picture (6000, 4000).getFullPathName(); s.videoSize = "1920x1080"; const auto w = whyNot ([&] { encode (sound (2), SR, s, d.getChildFile ("large.mp4"), {}, true); }); that (w.isEmpty(), "a cover of 24 megapixels", w, __LINE__); } for (auto* k : { "mp3", "aac", "opus" }) { const auto long_ = makeSource ((int64) SR * 600, 1, [] (int64 i, int) { return i / 100 % 2 ? 0.1f : -0.1f; }); const auto to = d.getChildFile (String ("long.") + format (k).ext); Encoded e; std::optional<LoudnessReport> r; const auto w = whyNot ([&] { e = encode (long_, SR, kind (k), to, {}, true); r = readBack (to, e, {}); }); that (w.isEmpty() && r && std::abs (r->seconds - 600) < 0.1, "ten minutes", String (k) + ": " + w, __LINE__); }
}
TEST ("finished: a file that is not what was asked for never takes the place of another")
{
    const auto d = folder().getChildFile ("wrong"); d.createDirectory(); struct Way { const char *format, *what; bool cover; std::function<void (const File&)> spoil; const char* says; };
    const juce::StringArray three { "-f", "lavfi", "-i", hum }; auto with = [&] (std::initializer_list<const char*> more) { auto a = three; for (auto* m : more) a.add (m); return a; };
    const Way ways[] {
        { "wav", "nothing", false, [] (const File& f) { f.replaceWithText ({}); }, "" }, { "wav", "half of it", false, [] (const File& f) { cut (f, 0.5); }, "too small" }, { "wav", "another depth", false, instead (with ({ "-c:a", "pcm_s16le" })), "" }, { "wav", "one channel", false, instead (with ({ "-c:a", "pcm_s24le", "-ac", "1" })), "" },
        { "wav", "another rate", false, instead (with ({ "-c:a", "pcm_s24le", "-ar", "96000" })), "sample rate" }, { "wav", "a second less", false, instead (with ({ "-c:a", "pcm_s24le", "-t", "2" })), "" }, { "flac", "a second less", false, instead (with ({ "-sample_fmt", "s32", "-t", "2" })), "length" }, { "flac", "one channel", false, instead (with ({ "-ac", "1" })), "channels" },
        { "mp3", "a second more", false, instead ({ "-f", "lavfi", "-i", hum.replace ("d=3", "d=4"), "-b:a", "320k" }), "length" }, { "mp3", "no cover", true, instead (with ({ "-b:a", "320k" })), "cover" }, { "aac", "no cover", true, instead (with ({ "-b:a", "192k" })), "cover" }, { "opus", "no cover", true, instead (with ({ "-b:a", "192k" })), "cover" }, { "flac", "no cover", true, instead (with ({ "-sample_fmt", "s32" })), "cover" },
        { "aac", "another codec", false, instead (with ({ "-c:a", "alac" })), "stored" }, { "mp4", "no picture", false, instead (with ({ "-c:a", "aac" })), "no picture" }, { "mp4", "a smaller picture", false, instead ({ "-f", "lavfi", "-i", "testsrc=s=320x180:r=10:d=3", "-f", "lavfi", "-i", hum, "-c:v", "libx264", "-c:a", "aac" }), "size of the picture" }, { "mp4", "a picture that goes on", false, instead ({ "-f", "lavfi", "-i", "testsrc=s=640x360:r=10:d=9", "-f", "lavfi", "-i", hum, "-c:v", "libx264", "-c:a", "aac" }), "length of the video" },
        { "mp4", "no sound", false, instead ({ "-f", "lavfi", "-i", "testsrc=s=640x360:r=10:d=3", "-c:v", "libx264" }), "" }, { "mp3", "a page of text", false, [] (const File& f) { f.replaceWithText ("this is no sound"); }, "" } };
    for (auto& w : ways)
    {
        const auto to = d.getChildFile (String ("song.") + format (w.format).ext); to.replaceWithText ("the one before"); String said; { const Spoil s (w.spoil); said = whyNot ([&] { encode (sound (3), SR, kind (w.format, w.cover), to, {}, true); }); }
        that (said.isNotEmpty() && (*w.says == 0 || (said.contains ("Nothing was written") && said.contains (w.says))), "it is refused, and said why", String (w.format) + ", " + w.what + ": " + said, __LINE__); that (to.loadFileAsString() == "the one before", "the one before stays", String (w.format) + ", " + w.what, __LINE__); that (others (d, { to.getFileName() }).isEmpty(), "nothing is left behind", others (d, { to.getFileName() }).joinIntoString (", "), __LINE__); to.deleteFile();
    }
}
TEST ("finished: sound that is missing inside of a file is noticed when it is read back")
{
    // The headers still say that all of it is there. An export measures its result anyway, and that is when it shows.
    const auto d = folder().getChildFile ("torn"); d.createDirectory(); for (auto* k : { "flac", "mp3", "aac", "opus", "mp4" })
    {
        const auto to = d.getChildFile (String ("torn.") + format (k).ext); const auto e = encode (sound (6), SR, kind (k), to, {}, true); that (readBack (to, e, {}).has_value(), "whole, it can be read", k, __LINE__); cut (to, 0.6); const auto w = whyNot ([&] { readBack (to, e, {}); }); that (w.contains ("Nothing was written"), "torn, it is refused", String (k) + ": " + w, __LINE__);
    }
    // No room for reading it back says nothing about the file.
    const auto to = d.getChildFile ("room.flac"); const auto e = encode (sound (3), SR, kind ("flac"), to, {}, true); cut (to, 0.6); testFree = 1000; std::optional<LoudnessReport> r; const auto w = whyNot ([&] { r = readBack (to, e, {}); }); testFree = -1; that (w.isEmpty() || w.contains ("seconds can be read back"), "a full disk is not blamed on the file", w, __LINE__);
}
TEST ("finished: converting keeps to the same")
{
    // The same through the converter, which also copies sound as it is. A file that says too much about its own length is no reason to refuse the copy.
    const auto d = folder().getChildFile ("convert"); d.createDirectory(); const auto in = d.getChildFile ("in.wav"), to = d.getChildFile ("out.mp3"); ff ({ "-f", "lavfi", "-i", hum, "-c:a", "pcm_s24le", in.getFullPathName() }); ConvertSettings c; c.sound.format = "mp3"; c.sound.bitrate = 192; to.replaceWithText ("the one before");
    { const Spoil s (instead ({ "-f", "lavfi", "-i", hum, "-t", "1", "-b:a", "192k" })); const auto w = whyNot ([&] { convert (in, c, to, true, {}); }); that (w.contains ("Nothing was written") && to.loadFileAsString() == "the one before" && others (d, { "in.wav", "out.mp3" }).isEmpty(), "a short one is refused", w, __LINE__); }
    { bool stopped = false; int k = 0; try { convert (in, c, to, true, { {}, [&] { return ++k > 6; } }); } catch (const Cancelled&) { stopped = true; } that (stopped && to.loadFileAsString() == "the one before" && others (d, { "in.wav", "out.mp3" }).isEmpty(), "one that is stopped leaves the one before", others (d, { "in.wav", "out.mp3" }).joinIntoString (", "), __LINE__); }
    const auto w = whyNot ([&] { convert (in, c, to, true, {}); }); that (w.isEmpty() && probe (to).info.codec == "mp3", "and a good one takes its place", w, __LINE__);
}
