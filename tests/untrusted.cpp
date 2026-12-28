#include "Helpers.h"
#include "core/Automation.h"
#include "core/Media.h"

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** Projects and caches as somebody might send them, by accident or on purpose. */
namespace
{
String text (const Project& p) { return juce::JSON::toString (toVar (p), true).replace ("\": ", "\":").replace (".0,", ",").replace (".0}", "}"); }
/** Reads a project after something in its text was exchanged. */
Project with (const Project& p, const String& what, const String& by) { const auto t = text (p); if (! t.contains (what)) throw std::runtime_error (("not in the project: " + what).toStdString()); return projectFrom (juce::JSON::parse (t.replace (what, by))); }
String whyNot (const std::function<void()>& f) { try { f(); } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } return {}; }
void that (bool ok, const char* what, const String& info, int line) { yosegi::test::check (ok, what, __FILE__, line, info.toStdString()); }
Project sample() { Project p; p.id = "PROJECT"; Media m; m.id = "MEDIA"; m.name = "m"; m.source = { "C:\\x.f32", 1000, 2 }; p.media[m.id] = m; auto t = makeTrack ("one", 0); t.id = "TRACK"; Clip c; c.id = "CLIP"; c.mediaId = m.id; c.source = c.dry = m.source; c.length = 1000; c.edits = { { "e", 10, 20, 100, 200, -6, 2048, {}, false } }; t.clips = { c }; auto e = makeEffect (FxType::eq); e.id = "EFFECT"; t.effects = { e }; t.lanes = { { "fx:EFFECT:output", { { 0, 1 }, { 500, 2 } } } }; p.add (t); auto b = makeTrack ("bus", 1, Track::Kind::bus); b.id = "BUS"; p.add (b); p.edit ("TRACK")->sends = { { "BUS", -6, false } }; return p; }
bool safe (const String& id) { return id.isNotEmpty() && id.length() <= 64 && id.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_"); }
}

TEST ("untrusted: names in a project cannot lead anywhere")
{
    const auto folder = tempDir().getChildFile ("recovery"); folder.createDirectory(); for (auto* id : { "..\\\\..\\\\evil", "../../evil", "C:\\\\evil", "\\\\\\\\server\\\\share\\\\evil", "a:b", "con/x", "", "x\\u0001y", ".", "..", "a b", "nul*" })
    {
        const auto p = with (sample(), "\"PROJECT\"", String ("\"") + id + "\""); that (safe (p.id), "a project gets a safe name", String (id) + " became " + p.id, __LINE__); const auto q = with (sample(), "\"TRACK\"", String ("\"") + id + "\""); that (q.tracks.size() == 2 && safe (q.tracks[0]->id) && q.tracks[0]->sends.size() == 1 && q.track (q.tracks[0]->sends[0].bus), "so does a track", q.tracks.empty() ? String() : q.tracks[0]->id, __LINE__);
        const auto f = recoveryFile (folder, juce::JSON::parse (String ("[\"") + id + "\"]")[0].toString()); that (f.getParentDirectory() == folder && f.hasFileExtension ("json") && f.getFileName().length() < 90, "a recovery copy stays in its folder", f.getFullPathName(), __LINE__);
    }
    CHECK (recoveryFile (folder, "abc") == folder.getChildFile ("abc.json") && recoveryFile (folder, "a/b") != recoveryFile (folder, "a/c")); CHECK (with (sample(), "PROJECT", "PROJECT").id == "PROJECT"); // good names stay
    // What refers to something that had to be renamed still finds it.
    const auto b = with (sample(), "\"BUS\"", "\"b/u:s\""); CHECK (safe (b.tracks[1]->id) && b.tracks[0]->sends.size() == 1 && b.tracks[0]->sends[0].bus == b.tracks[1]->id); const auto m = with (sample(), "\"MEDIA\"", "\"m e\""); CHECK (m.media.size() == 1 && m.tracks[0]->clips[0].mediaId == m.media.begin()->first); const auto e = with (sample(), "EFFECT", "e f"); CHECK (safe (e.tracks[0]->effects[0].id)); that (e.tracks[0]->lanes.size() == 1 && e.tracks[0]->lanes[0].target == "fx:" + e.tracks[0]->effects[0].id + ":output", "curves stay with their effect", String ((int) e.tracks[0]->lanes.size()), __LINE__);
}
TEST ("untrusted: the same name twice, and names that lead nowhere")
{
    auto p = sample(); auto two = *p.track ("TRACK"); p.tracks.push_back (std::make_shared<Track> (two)); const auto q = projectFrom (juce::JSON::parse (text (p))); std::set<String> ids; int n = 0; for (auto& t : q.tracks) { ids.insert (t->id); ++n; for (auto& c : t->clips) { ids.insert (c.id); ++n; } for (auto& e : t->effects) { ids.insert (e.id); ++n; } } that ((int) ids.size() == n && n == 7, "every name is there once", String ((int) ids.size()) + " of " + String (n), __LINE__);
    CHECK (with (sample(), "\"bus\":\"BUS\"", "\"bus\":\"nobody\"").tracks[0]->sends.empty()); CHECK (with (sample(), "\"TRACK\"", "\"master\"").tracks[0]->id != "master"); auto s = sample(); s.edit ("TRACK")->effects[0].sidechain = "nobody"; CHECK (projectFrom (juce::JSON::parse (text (s))).tracks[0]->effects[0].sidechain.isEmpty());
    // Buses that all feed each other have more ways through them than anybody could walk.
    Project w; std::vector<String> bus; for (int i = 0; i < 60; ++i) bus.push_back (w.add (makeTrack ("b", i, Track::Kind::bus)).id); for (size_t i = 0; i < bus.size(); ++i) for (size_t k = i + 1; k < bus.size(); ++k) w.edit (bus[i])->sends.push_back ({ bus[k], -20, false }); w.edit (bus.back())->sends = { { bus.front(), 0, false } }; const auto tangled = juce::JSON::parse (juce::JSON::toString (toVar (w))); const auto t = juce::Time::getMillisecondCounter(); const auto r = projectFrom (tangled); Engine e (48000); e.setProject (r); that (juce::Time::getMillisecondCounter() - t < 1000, "many paths take no time", String (juce::Time::getMillisecondCounter() - t) + " ms", __LINE__); CHECK (r.tracks.back()->sends.empty() || r.tracks.front()->sends.empty() || ! r.wouldLoop (bus.back(), bus.front()));
}
TEST ("untrusted: numbers are held to what can be worked with")
{
    const auto big = String ("9223372036854775807"); for (auto* bad : { "1e300", "-1e300", "9223372036854775807", "-9223372036854775808", "\"many\"", "null", "{}", "[1]", "true" })
    {
        const auto p = with (sample(), "\"length\":1000", String ("\"length\":") + bad); const auto& c = p.tracks[0]->clips[0]; that (c.length >= 0 && c.length <= maxFrames && c.fadeIn >= 0 && c.fadeOut >= 0, "length", bad, __LINE__); const auto o = with (sample(), "\"offset\":0", String ("\"offset\":") + bad); that (std::abs (o.tracks[0]->clips[0].offset) <= maxFrames, "offset", bad, __LINE__); const auto s = with (sample(), "\"frames\":1000", String ("\"frames\":") + bad); const auto& src = s.tracks[0]->clips[0].source; that (src.frames >= 0 && src.frames <= maxFrames && ! PcmFile::open (src) && ! present (src), "frames", bad, __LINE__);
        const auto g = with (sample(), "\"gainDb\":-6", String ("\"gainDb\":") + bad); const auto& e = g.tracks[0]->clips[0].edits[0]; that (std::isfinite (e.gainDb) && std::abs (e.gainDb) <= 240, "gain of an edit", bad, __LINE__); const auto f = with (sample(), "\"fft\":2048", String ("\"fft\":") + bad); const int n = f.tracks[0]->clips[0].edits[0].fftSize; that (n >= 256 && n <= 32768 && juce::isPowerOfTwo (n), "size of a transform", String (bad) + " became " + String (n), __LINE__); const auto v = with (sample(), "\"value\":2", String ("\"value\":") + bad); for (auto& q : v.tracks[0]->lanes[0].points) that (q.value >= -24 && q.value <= 24, "a point of a curve", bad, __LINE__);
    }
    CHECK (with (sample(), "\"channels\":2", "\"channels\":1000000").tracks[0]->clips[0].source.channels <= 2); CHECK (with (sample(), "\"fft\":2048", "\"fft\":3000").tracks[0]->clips[0].edits[0].fftSize == 4096); { Engine e (48000); auto p = with (sample(), "\"length\":1000", "\"length\":" + big); e.setProject (p); float L[kBlock], R[kBlock]; for (int64 at : { (int64) 0, maxFrames, maxFrames * 2 }) e.process (at, kBlock, L, R); CHECK (std::isfinite (L[0])); }
    auto p = sample(); p.exporting.channels = 99; p.exporting.bitrate = -5; p.exporting.videoSize = "99999999x-1"; p.exporting.format = "exe"; const auto x = projectFrom (juce::JSON::parse (text (p))).exporting; CHECK (x.channels == 2 && x.bitrate >= 32 && x.format == "wav" && x.videoSize == ExportSettings().videoSize);
}
TEST ("untrusted: a project that is far too large is turned away")
{
    auto much = [] (const String& what, int n, const String& one) { juce::MemoryOutputStream o; o << "{\"app\":\"Yosegi\",\"version\":1,\"tracks\":[" << (what == "tracks" ? String() : "{\"id\":\"t\",\"" + what + "\":["); for (int i = 0; i < n; ++i) { if (i) o << ","; o << one; } o << (what == "tracks" ? "" : "]}") << "]}"; return o.toString(); };
    for (auto& [what, n, one] : { std::tuple { "tracks", 5000, "{}" }, { "effects", 2000, "{\"type\":\"gain\"}" }, { "sends", 5000, "{}" }, { "lanes", 20000, "{}" } }) { const auto why = whyNot ([&, w = what, k = n, o = one] { projectFrom (juce::JSON::parse (much (w, k, o))); }); that (why.contains ("more") && why.contains ("than Yosegi can open"), what, why, __LINE__); }
    const auto deep = tempDir().getChildFile ("deep.yosegi"), large = tempDir().getChildFile ("large.yosegi"), cut = tempDir().getChildFile ("cut.yosegi"); deep.replaceWithText (String::repeatedString ("[", 100000)); CHECK (whyNot ([&] { readJson (deep, 1 << 20); }).contains ("damaged")); { juce::FileOutputStream o (large); o.setPosition ((1 << 20) + 1); o.writeByte (32); } CHECK (whyNot ([&] { readJson (large, 1 << 20); }).contains ("too large")); cut.replaceWithText (text (sample()).substring (0, 300)); CHECK (whyNot ([&] { readJson (cut, 1 << 20); }).contains ("damaged")); cut.replaceWithText (text (sample())); CHECK (projectFrom (readJson (cut, 1 << 20)).tracks.size() == 2);
}
TEST ("untrusted: sound files that are not what the project says")
{
    const auto s = makeSource (1000, 2, [] (int64 i, int c) { return (float) i + 0.25f * (float) c; }); float L[64], R[64]; auto quiet = [&] (int n) { for (int i = 0; i < n; ++i) if (L[i] != 0 || R[i] != 0) return false; return true; };
    // Products that wrap around to something small must not pass for the size of the file.
    for (int64 n : { (int64) 1 << 61, ((int64) 1 << 61) + 1, (int64) 1 << 62, std::numeric_limits<int64>::max(), (int64) -1, (int64) 0, (int64) 1001 }) { auto q = s; q.frames = n; that (! PcmFile::open (q) && ! present (q), "too many frames", String (n), __LINE__); } for (int ch : { 0, -1, -2, 65, std::numeric_limits<int>::max(), std::numeric_limits<int>::min() }) { auto q = s; q.channels = ch; that (! PcmFile::open (q) && ! present (q), "channels", String (ch), __LINE__); }
    const auto f = PcmFile::open (s); for (int64 at : { std::numeric_limits<int64>::min(), std::numeric_limits<int64>::min() + 5, (int64) -64, (int64) 1000, (int64) 1 << 62, std::numeric_limits<int64>::max() - 10, std::numeric_limits<int64>::max() }) { std::fill_n (L, 64, 7.f); std::fill_n (R, 64, 7.f); f->read (at, 64, L, R); that (quiet (64), "silence outside the file", String (at), __LINE__); f->touch (at, 64); f->touch (0, at); } f->read (-3, 6, L, R); CHECK (L[2] == 0 && L[3] == 0 && L[4] == 1 && R[5] == 2.25f); f->read (998, 6, L, R); CHECK (L[1] == 999 && L[2] == 0 && R[5] == 0); f->read (0, 0, L, R); f->read (0, -5, L, R);
    // The same file with another number of channels is another recording.
    auto mono = s; mono.channels = 1; mono.frames = 2000; const auto g = PcmFile::open (mono); CHECK (g && g->channels == 1 && g->frames == 2000 && f->channels == 2); g->read (1, 1, L, R); CHECK (L[0] == 0.25f && R[0] == 0.25f);
    // Numbers that are none would spread through every filter they reach.
    const auto odd = makeSource (100, 1, [] (int64 i, int) { return i == 10 ? NAN : i == 11 ? INFINITY : i == 12 ? -INFINITY : 0.5f; }); PcmFile::open (odd)->read (8, 8, L, R); bool fine = true; for (int i = 0; i < 8; ++i) fine &= std::isfinite (L[i]) && std::isfinite (R[i]); CHECK (fine && L[0] == 0.5f && L[7] == 0.5f);
}
TEST ("untrusted: a project does not reach into the network or other folders by itself")
{
    if (! onWindows)
    {
        // A place on a computer with Windows is none here. A network drive is a folder that somebody has connected, so nothing has to be asked.
        const File song ("/music/song.yosegi"); for (auto* p : { "C:\\x\\a.wav", "\\\\evil\\share\\a.wav", "a.wav", "", "~/a.wav" }) { that (! mayOpen (p, song), "not from another system", p, __LINE__); CHECK (reachable (p, song) == File()); } CHECK (mayOpen ("/takes/a.wav", song) && reachable ("/takes/a.wav", song) == File ("/takes/a.wav"));
        CHECK (! ownCache ({ "/etc/passwd", 1, 1 }) && ! ownCache ({ Folders::home().getFullPathName() + "/cache/../prefs.json", 1, 1 }) && ownCache ({ Folders::cache ("pcm").getChildFile ("x.f32").getFullPathName(), 1, 1 })); return;
    }
    const File here ("C:\\music\\song.yosegi"), nas ("\\\\nas\\music\\song.yosegi"); for (auto* p : { "\\\\evil\\share\\a.wav", "//evil/share/a.wav", "\\\\?\\UNC\\evil\\share\\a.wav", "\\\\.\\pipe\\x", "a.wav", "" }) that (! mayOpen (p, here), "not without being asked", p, __LINE__); CHECK (mayOpen ("D:\\takes\\a.wav", here) && mayOpen ("\\\\nas\\music\\a.wav", nas) && mayOpen ("\\\\NAS\\music\\sub\\a.wav", nas) && ! mayOpen ("\\\\nas\\other\\a.wav", nas) && ! mayOpen ("\\\\evil\\music\\a.wav", nas)); 
    CHECK (reachable ("\\\\evil\\share\\a.wav", here) == File() && reachable ("D:\\takes\\a.wav", here) == File ("D:\\takes\\a.wav")); Project p; Media m; m.id = "m"; m.originalPath = "\\\\Studio\\Takes\\a.wav"; m.source = { "C:\\elsewhere\\a.f32", 1000, 2 }; p.media["m"] = m; p.exporting.cover = "//studio/takes/cover.jpg"; CHECK (strangePlaces (p, here).joinIntoString (";") == "\\\\studio\\takes"); CHECK (strangePlaces (p, File ("\\\\studio\\takes\\x.yosegi")).isEmpty());
    allowPlace ("C:\\music\\a.wav"); allowPlace ("\\\\studio\\takes\\b.wav"); allowPlace ("\\\\STUDIO\\takes\\c.wav"); CHECK (mayOpen (m.originalPath, here) && strangePlaces (p, here).isEmpty() && ! mayOpen ("\\\\studio\\other\\a.wav", here)); CHECK (Folders::home().getChildFile ("places.txt").loadFileAsString().trim() == "studio\\takes"); Folders::home().getChildFile ("places.txt").deleteFile(); keepOwnCache (p); CHECK (p.media["m"].source.path.isEmpty() && p.media["m"].source.frames == 1000);
    const auto in = Folders::cache ("pcm").getChildFile ("x.f32"); CHECK (ownCache ({ in.getFullPathName(), 1, 1 }) && ! ownCache ({ "C:\\Windows\\win.ini", 1, 1 }) && ! ownCache ({ Folders::home().getChildFile ("cache\\..\\prefs.json").getFullPathName(), 1, 1 }) && ! ownCache ({ "\\\\evil\\share\\x.f32", 1, 1 }) && ! ownCache ({ "", 1, 1 }));
}
TEST ("untrusted: the settings of a plugin say how much room they need")
{
    juce::MemoryBlock m; for (int n : { 1, 2, 3, 4, 5, 6, 7, 100, 4096, 100001 }) { juce::MemoryBlock a; for (int i = 0; i < n; ++i) { const auto b = (juce::uint8) (i * 37 + 11); a.append (&b, 1); } CHECK (pluginState (a.toBase64Encoding(), m) && m == a); }
    for (auto* bad : { "", ".", "abc", "2000000000.A", "-1.A", "5", "5.", "5.A", "99999999999999.AAAA", "3.!!!!!!!!!!!!!!!!!!!!", "1 .A" }) that (! pluginState (bad, m), "damaged settings", bad, __LINE__); CHECK (! pluginState (String ((64 << 20) + 1) + ".A", m));
}
