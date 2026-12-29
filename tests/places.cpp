#include "Helpers.h"
#include "core/Media.h"
#include "core/Places.h"
#include "core/System.h"

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** Projects that come from another computer. Each system runs these with the paths of all three. */
namespace
{
File folder (const char* name) { auto d = tempDir().getChildFile (name); d.deleteRecursively(); d.createDirectory(); return d; }
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
/** What a project says about one recording, a room and a cover. */
var project (const String& media, const String& relative, const String& hash = "none", const String& room = {}, const String& cover = {})
{
    auto quoted = [] (const String& s) { return juce::JSON::toString (var (s)); };
    return juce::JSON::parse ("{\"media\":[{\"id\":\"m\",\"originalPath\":" + quoted (media) + ",\"relativePath\":" + quoted (relative) + ",\"hash\":" + quoted (hash) + "}],\"tracks\":[{\"effects\":[{\"type\":\"room\",\"impulsePath\":" + quoted (room) + "}],\"clips\":[{\"effects\":[{\"impulsePath\":" + quoted (room) + "}]}]}],\"export\":{\"cover\":" + quoted (cover) + "}}");
}
String mediaIn (const var& v) { return v["media"][0]["originalPath"].toString(); }
/** Folders of people on the three systems. */
const char* const homes[] { "C:\\Users\\Asha\\Music\\", "/home/asha/Music/", "/Users/asha/Music/", "\\\\server\\music\\", "D:/Takes/" };
}

TEST ("places: the name in a path of any system")
{
    for (auto* h : homes) { const auto n = nameInPath (String (h) + "take 1.wav"); that (n == "take 1.wav", h, n, __LINE__); }
    CHECK (nameInPath ("alone.wav") == "alone.wav"); CHECK (nameInPath ({}).isEmpty());
    if (! onWindows) CHECK (nameInPath ("/home/asha/odd\\name.wav") == "odd\\name.wav"); // there it is a letter like any other
}
TEST ("places: a project that comes from another system finds what lies with it")
{
    const auto d = folder ("moved"); const auto f = d.getChildFile ("Song.yosegi"); const auto room = d.getChildFile ("Song media/hall.wav"), cover = d.getChildFile ("cover.png"), deep = d.getChildFile ("takes/old/one.wav");
    // The names are written as UTF-8 above, so that no compiler has to know about them.
    const auto name = String::fromUTF8 ("Tabla \xe0\xa4\xa4\xe0\xa4\xac\xe0\xa4\xb2\xe0\xa4\xbe.wav"); const auto real = d.getChildFile ("Song media").getChildFile (name); for (auto& x : { real, room, cover, deep }) { x.create(); x.replaceWithText ("sound"); }
    for (auto* h : homes)
    {
        auto v = project (String (h) + name, "Song media\\" + name, "none", String (h) + "Rooms\\hall.wav", String (h) + "cover.png"); followPaths (v, f); that (File (mediaIn (v)) == real, h, mediaIn (v), __LINE__);
        that (File (v["export"]["cover"].toString()) == cover, String (h) + " cover", v["export"]["cover"].toString(), __LINE__); if (String (h).containsChar ('\\')) { that (File (v["tracks"][0]["effects"][0]["impulsePath"].toString()) == room && File (v["tracks"][0]["clips"][0]["effects"][0]["impulsePath"].toString()) == room, String (h) + " room", v["tracks"][0]["effects"][0]["impulsePath"].toString(), __LINE__); }
        for (auto* way : { "takes\\old\\one.wav", "takes/old/one.wav" }) { auto w = project (String (h) + "takes/old/one.wav", way); followPaths (w, f); that (File (mediaIn (w)) == deep, String (h) + way, mediaIn (w), __LINE__); }
        // Without a way there is still its name.
        auto w = project (String (h) + name, {}); followPaths (w, f); that (File (mediaIn (w)) == real, String (h) + " by its name", mediaIn (w), __LINE__);
    }
}
TEST ("places: large and small letters, and accents that are written in two ways")
{
    const auto d = folder ("letters"); const auto f = d.getChildFile ("Song.yosegi"), other = d.getChildFile ("Song media/another.wav"); const auto upper = d.getChildFile ("Song media/Take.WAV"), apart = d.getChildFile ("Song media").getChildFile (String::fromUTF8 ("Cafe\xcc\x81.wav")); other.create(); other.replaceWithText ("something else"); upper.create(); upper.replaceWithText ("take"); apart.replaceWithText ("coffee");
    { auto v = project ("C:\\x\\take.wav", "Song media\\take.wav"); followPaths (v, f); that (File (mediaIn (v)).existsAsFile() && File (mediaIn (v)).loadFileAsString() == "take", "another size of letters", mediaIn (v), __LINE__); }
    const auto together = String::fromUTF8 ("Caf\xc3\xa9.wav"); { auto v = project ("/Users/a/" + together, "Song media/" + together, contentHash (apart, {})); followPaths (v, f); that (File (mediaIn (v)).existsAsFile() && File (mediaIn (v)).loadFileAsString() == "coffee", "an accent that is a letter of its own", mediaIn (v), __LINE__); }
    // A file of the same kind that is not the right one is not taken for it.
    { auto v = project ("/Users/a/gone.wav", "Song media/gone.wav", "0123456789"); followPaths (v, f); CHECK (mediaIn (v) == "/Users/a/gone.wav"); }
}
TEST ("places: what is not found keeps where it was")
{
    const auto d = folder ("kept"); const auto f = d.getChildFile ("Song.yosegi"); for (auto* h : homes) { auto v = project (String (h) + "a.wav", "a.wav", "none", String (h) + "r.wav", String (h) + "c.png"); followPaths (v, f); addRelativePaths (v, f); CHECK (mediaIn (v) == String (h) + "a.wav" && v["tracks"][0]["effects"][0]["impulsePath"] == String (h) + "r.wav" && v["export"]["cover"] == String (h) + "c.png" && v["media"][0]["relativePath"] == "a.wav"); }
    // A way from the project that is none is not gone.
    const auto secret = tempDir().getChildFile ("secret.wav"); secret.replaceWithText ("x"); auto v = project ("/nowhere/other.wav", secret.getFullPathName()); followPaths (v, f); CHECK (mediaIn (v) == "/nowhere/other.wav");
}
TEST ("places: a saved project says where its files lie in a way that every system reads")
{
    const auto d = folder ("saved"); const auto f = d.getChildFile ("Song.yosegi"), a = d.getChildFile ("Song media/deep/a.wav"); a.create(); auto v = project (a.getFullPathName(), {}, "none", a.getFullPathName(), a.getFullPathName()); addRelativePaths (v, f);
    CHECK (v["media"][0]["relativePath"] == "Song media/deep/a.wav" && v["tracks"][0]["effects"][0]["impulseRelative"] == "Song media/deep/a.wav" && v["export"]["coverRelative"] == "Song media/deep/a.wav");
    // The folder goes somewhere else, and the first place is gone.
    const auto there = folder ("somewhere else").getChildFile ("New"); CHECK (d.moveFileTo (there)); followPaths (v, there.getChildFile ("Song.yosegi")); CHECK (File (mediaIn (v)) == there.getChildFile ("Song media/deep/a.wav") && File (v["export"]["cover"].toString()) == there.getChildFile ("Song media/deep/a.wav"));
    // Nor does a project lose anything by being read and written, wherever a plugin or a file is missing.
    Project p; Media m; m.id = "stem"; m.kind = Media::Kind::stem; m.kept = "C:\\a\\drums.wav"; m.originalPath = "C:\\a\\song.wav"; m.model = "scnet_xl"; m.stem = "drums"; p.media["stem"] = m; Effect e; e.id = "e"; e.type = FxType::plugin; e.pluginName = "Only on Windows"; e.plugin = "<PLUGIN name=\"Only on Windows\" format=\"VST3\" file=\"C:\\Program Files\\Common Files\\VST3\\x.vst3\" uniqueId=\"1f\"/>"; e.state = "c3RhdGU="; auto t = makeTrack ("t", 0); t.effects = { e }; p.add (t); const auto q = projectFrom (juce::JSON::parse (juce::JSON::toString (toVar (p))));
    CHECK (q.media.at ("stem").kept == m.kept && q.media.at ("stem").model == "scnet_xl" && q.tracks[0]->effects.size() == 1 && q.tracks[0]->effects[0].plugin == e.plugin && q.tracks[0]->effects[0].state == e.state);
}
