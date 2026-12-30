#include "Helpers.h"
#include "core/Cache.h"
#include "core/Encode.h"
#include "core/Separate.h"
#include "core/System.h"
#include "core/Spectral.h"
#include <atomic>
#include <thread>

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** What was made from a recording has to belong to it. */
namespace
{
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
String whyNot (const std::function<void()>& f) { try { f(); } catch (const Cancelled&) { return "cancelled"; } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } return {}; }
File stems() { return Folders::cache ("stems"); }
/** The stand-in for Python, and how often it has run. */
struct Fake
{
    File log = tempDir().getChildFile ("runs.txt"); Fake() { log.deleteFile(); stems().deleteRecursively(); how (""); setEnv ("YOSEGI_PYTHON", YOSEGI_FAKE_PYTHON); setEnv ("YOSEGI_FAKE_LOG", log.getFullPathName().toRawUTF8()); } ~Fake() { how (""); setEnv ("YOSEGI_PYTHON", ""); setEnv ("YOSEGI_FAKE_LOG", ""); }
    void how (const char* h) { setEnv ("YOSEGI_FAKE", h); } int runs() const { auto l = juce::StringArray::fromLines (log.loadFileAsString()); l.removeEmptyStrings(); return l.size(); }
    juce::StringArray folders() const { juce::StringArray r; for (auto& f : stems().findChildFiles (File::findDirectories, false)) r.add (f.getFileName()); return r; }
};
Separation split (const Source& s, const char* model = "htdemucs", int passes = 1, const Job& j = {}) { return separate (s, 48000, model, Device::automatic, passes, j); }
Source song (int seed, int channels = 2, int64 frames = 30000) { return makeSource (frames, channels, noise (0.4, seed)); }
}

TEST ("stems: they are kept with a list of what they are")
{
    Fake py; const auto s = song (1); auto r = split (s); CHECK (! r.cached && r.device == "cpu" && r.stems.size() == 4 && py.runs() == 1); r = split (s); CHECK (r.cached && py.runs() == 1); const auto f = PcmFile::open (s), v = PcmFile::open (r.stems[0].source); CHECK (r.stems[0].name == "vocals"); CHECK_NEAR (v->data()[777], f->data()[777] * 0.4f, 1e-6);
    const auto dir = File (r.stems[0].source.path).getParentDirectory(); const auto list = readJson (dir.getChildFile ("stems.json"), 1 << 20); CHECK (list["model"] == "htdemucs" && (int) list["rate"] == 48000 && (juce::int64) list["frames"] == s.frames && (int) list["channels"] == 2 && list["weights"] == "fake" && list["source"].toString() == fingerprint (File (s.path), {}) && list["script"].toString().length() == 64 && list["stems"]["drums"].toString().length() == 64); CHECK (dir.getNumberOfChildFiles (File::findFiles) == 5 && py.folders().size() == 1);
    // Anything that would sound different is another separation.
    CHECK (! split (s, "htdemucs_ft").cached && ! split (s, "htdemucs", 2).cached); { const auto other = song (2); CHECK (! split (other).cached); File (s.path).copyFileTo (File (other.path)); const auto again = split (other); CHECK (again.cached); } CHECK (py.runs() == 4); auto mono = s; mono.channels = 1; mono.frames *= 2; CHECK (! split (mono).cached && py.runs() == 5);
    CHECK (whyNot ([&] { split (s, "..\\..\\evil"); }).contains ("Unknown")); CHECK (whyNot ([&] { split ({ "C:\\nowhere.f32", 100, 2 }); }).contains ("missing")); CHECK (py.runs() == 5);
}
TEST ("stems: damaged ones are made again")
{
    Fake py; const auto s = song (3); const auto first = split (s); const auto dir = File (first.stems[0].source.path).getParentDirectory(); int runs = 1; auto again = [&] (const char* what) { const auto r = split (s); that (! r.cached && py.runs() == ++runs, "made again", what, __LINE__); that (split (s).cached && py.runs() == runs, "and kept", what, __LINE__); }; const auto bass = dir.getChildFile ("bass.f32");
    { juce::FileOutputStream o (bass); o.setPosition (5000); o.writeInt (12345); } again ("one number is another"); { juce::FileOutputStream o (bass); o.setPosition (100); o.truncate(); } again ("cut off"); bass.deleteFile(); again ("one is missing"); dir.getChildFile ("stems.json").deleteFile(); again ("no list"); dir.getChildFile ("stems.json").replaceWithText ("{\"version\":1"); again ("half a list"); dir.getChildFile ("stems.json").replaceWithText (dir.getChildFile ("stems.json").loadFileAsString().replace ("48000", "44100")); again ("a list of something else");
}
TEST ("stems: a run that fails leaves nothing behind")
{
    Fake py; const auto s = song (4); py.how ("crash"); CHECK (whyNot ([&] { split (s); }) == "The model went wrong"); CHECK (py.folders().isEmpty()); py.how ("short"); CHECK (whyNot ([&] { split (s); }).contains ("incomplete")); CHECK (py.folders().isEmpty()); py.how ("slow"); const auto t = juce::Time::getMillisecondCounter(); CHECK (whyNot ([&] { Job j; j.cancelled = [t] { return juce::Time::getMillisecondCounter() - t > 500; }; split (s, "htdemucs", 1, j); }) == "cancelled"); that (juce::Time::getMillisecondCounter() - t < 3000, "stops soon", {}, __LINE__); CHECK (py.folders().isEmpty()); py.how ("");
    // One that Yosegi did not survive is cleared away by the next.
    stems().getChildFile (".new-dead/drums.f32").create(); stems().getChildFile (".old-dead").createDirectory(); CHECK (! split (s).cached); const auto left = py.folders(); that (left.size() == 1 && ! left[0].startsWithChar ('.'), "left over", left.joinIntoString (", "), __LINE__);
    setEnv ("YOSEGI_PYTHON", "python.exe"); CHECK (separationPython() == File()); CHECK (separationSupport().problem.contains ("YOSEGI_PYTHON")); setEnv ("YOSEGI_PYTHON", onWindows ? "C:\\gone\\python.exe" : "/gone/python"); CHECK (separationSupport().problem.contains ("gone"));
}
TEST ("stems: the Python of the setup is found, also one that an earlier version has installed")
{
    const auto was = juce::SystemStats::getEnvironmentVariable ("YOSEGI_PYTHON", {}); setEnv ("YOSEGI_PYTHON", ""); const auto d = Folders::home().getChildFile ("python"), now = d.getChildFile (onWindows ? "python.exe" : "bin/python3"), before = d.getChildFile ("Scripts/python.exe"); CHECK (! d.exists());
    before.create(); CHECK (separationPython() == before); now.create(); CHECK (separationPython() == now); before.deleteFile(); CHECK (separationPython() == now); d.deleteRecursively(); CHECK (separationPython() != now || ! now.exists()); setEnv ("YOSEGI_PYTHON", was.toRawUTF8());
}
TEST ("stems: a model comes in its parts, and how far it is counts all of them")
{
    Fake py; const auto& four = *separationModel ("htdemucs_ft"); juce::StringArray parts; for (auto& f : four.files) parts.add (String (f.name) + ":" + String (f.size)); setEnv ("YOSEGI_FAKE_MODEL", parts.joinIntoString (" ")); CHECK (! modelIsHere (four));
    std::vector<double> far; juce::StringArray said; Job j; j.progress = [&] (double p, const String& t) { far.push_back (p); said.add (t); }; getModel (four, j); CHECK (modelIsHere (four)); that (far.size() == 13 && std::is_sorted (far.begin(), far.end()), "it never goes back", said.joinIntoString (" | "), __LINE__); if (far.size() == 13) { CHECK_NEAR (far[1], 0.125, 0.01); CHECK_NEAR (far[4], 0.375, 0.01); CHECK_NEAR (far[11], 1, 1e-9); CHECK (said[4].contains ("part 2 of 4")); }
    removeModel (four); CHECK (! modelIsHere (four)); py.how ("away htdemucs_ft"); const auto why = whyNot ([&] { getModel (four, {}); }); that (why.startsWith ("The model could not be downloaded"), "it says why", why, __LINE__);
    // The installer names the folder of the version that it has just installed.
    CHECK (whyNot ([&] { getModel (four, {}, tempDir().getChildFile ("not there")); }).contains ("not set up")); setEnv ("YOSEGI_FAKE_MODEL", "");
}
TEST ("stems: the same song twice at once is separated once")
{
    Fake py; const auto s = song (5), o = song (6); std::vector<std::thread> all; std::atomic<int> good { 0 }; for (int i = 0; i < 6; ++i) all.emplace_back ([&, i] { try { good += split (i % 2 ? s : o).stems.size() == 4; } catch (const std::exception&) {} }); for (auto& t : all) t.join(); CHECK (good == 6 && py.runs() == 2 && py.folders().size() == 2);
}
TEST ("stems: a project gets what belongs to its recording")
{
    Fake py; auto mediaOf = [] (int seed) { const auto wav = tempDir().getChildFile ("song" + String (seed) + ".wav"); runTool ({ toolPath ("ffmpeg"), "-v", "error", "-y", "-f", "f32le", "-ar", "48000", "-ac", "2", "-i", song (seed).path, "-c:a", "pcm_f32le", wav.getFullPathName() }, {}); return importMedia (wav, 48000, {}); }; const auto a = mediaOf (11), b = mediaOf (12);
    // Whatever the project says about the sound of a recording, its content decides.
    { auto m = a; m.source = b.source; const auto d = decoded (m, 48000); CHECK (d && *d == a.source); CHECK (! decoded (a, 44100)); m.hash = "..\\..\\x"; CHECK (! decoded (m, 48000)); m.hash = {}; CHECK (! decoded (m, 48000)); }
    Media drums; drums.kind = Media::Kind::stem; drums.stem = "drums"; drums.model = "htdemucs"; for (auto& t : split (a.source).stems) if (t.name == "drums") drums.source = t.source; CHECK (stemFits (drums, a, 48000) && ! stemFits (drums, b, 48000) && ! stemFits (drums, a, 44100)); { auto m = drums; m.model = "htdemucs_ft"; CHECK (! stemFits (m, a, 48000)); m = drums; m.stem = "bass"; CHECK (! stemFits (m, a, 48000)); m = drums; m.source = a.source; CHECK (! stemFits (m, a, 48000)); m = drums; m.source.frames--; CHECK (! stemFits (m, a, 48000)); }
    // Those from before there was a list are named after the recording.
    { const auto old = stems().getChildFile (cacheKey (a.source.path) + "_htdemucs_1/drums.f32"); old.getParentDirectory().createDirectory(); File (drums.source.path).copyFileTo (old); auto m = drums; m.source.path = old.getFullPathName(); CHECK (stemFits (m, a, 48000) && ! stemFits (m, b, 48000)); }
    // Edited clips: another recording, another edit, and a file that is not what it should be.
    Recipe r; r.reversed = true; r.speed = 1.25; r.edits = { { "e", 1000, 9000, 200, 2000, -30, 1024, {}, false } }; const auto x = renderRecipe (a.source, 48000, r, {}); CHECK (renderRecipe (a.source, 48000, r, {}) == x && ! (renderRecipe (b.source, 48000, r, {}).first == x.first)); { auto q = r; q.edits[0].gainDb = -20; const auto y = renderRecipe (a.source, 48000, q, {}); CHECK (! (y.first == x.first) && y.second == x.second); }
}
TEST ("stems: the cache keeps to its size")
{
    Fake py; const auto clips = Folders::cache ("clips"); clips.deleteRecursively(); clips.createDirectory(); const auto now = juce::Time::getCurrentTime(); auto put = [&] (const char* n, int kb, double days) { const auto f = clips.getChildFile (n); juce::MemoryBlock b ((size_t) kb * 1024, true); f.replaceWithData (b.getData(), b.getSize()); f.setLastModificationTime (now - juce::RelativeTime::days (days)); return f; };
    const auto oldest = put ("a.f32", 100, 9), old = put ("b.f32", 100, 5), older = put ("c.f32", 100, 7), fresh = put ("d.f32", 100, 0.1); const auto s = split (song (7)); const auto dir = File (s.stems[0].source.path).getParentDirectory(); dir.getChildFile ("stems.json").setLastModificationTime (now - juce::RelativeTime::days (6)); const auto pcm = Folders::cache ("pcm").getChildFile ("keep.f32"); pcm.create();
    trimCache (int64 (1) << 40); CHECK (oldest.exists() && dir.exists()); trimCache (350 * 1024); that (! oldest.exists() && ! older.exists() && ! dir.exists() && old.exists(), "the oldest go first", String (oldest.exists() ? "a" : "") + (older.exists() ? "c" : "") + (dir.exists() ? "stems" : "") + (old.exists() ? "b" : ""), __LINE__); trimCache (0); CHECK (! old.exists() && fresh.exists() && pcm.exists() && py.folders().isEmpty());
}
TEST ("stems: a long edit takes no more memory than a short one")
{
    // Twenty minutes in a mapped file, as clips are edited. The whole of it used to be copied, and once more in double precision.
    const int64 frames = 48000LL * 60 * 20; const auto f = tempDir().getChildFile ("long.f32"); { juce::FileOutputStream o (f); std::vector<float> x (48000 * 2); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.3f * (float) std::sin ((double) (i / 2) * 2 * pi * 1000 / 48000); for (int k = 0; k < 60 * 20; ++k) o.write (x.data(), x.size() * 4); }
    auto taken = memoryTaken; const auto before = taken(); std::atomic<bool> done { false }; std::atomic<int64> most { 0 }; std::thread watch ([&] { while (! done) { most = std::max (most.load(), taken() - before); juce::Thread::sleep (2); } });
    SpectralEdit e; e.start = 0; e.end = frames; e.low = 500; e.high = 2000; e.gainDb = -120; e.fftSize = 2048; const auto t = juce::Time::getMillisecondCounter(); { juce::MemoryMappedFile m (f, juce::MemoryMappedFile::readWrite); auto* x = static_cast<float*> (m.getData()); applyEdit (x, 2, frames, 48000, e); double left = 0; for (int64 i = frames / 2; i < frames / 2 + 48000; ++i) left = std::max (left, (double) std::abs (x[i * 2])); that (left < 1e-4, "the tone is gone", String (left), __LINE__); } done = true; watch.join(); const auto ms = juce::Time::getMillisecondCounter() - t; that (most < 32 << 20 || watchedBuild, "memory", String (most / 1048576) + " MB", __LINE__); printf ("     20 minutes edited in %.1f s with %d MB\n", ms / 1000.0, (int) (most / 1048576));
    // Somebody who stops does not wait for the rest.
    { juce::MemoryMappedFile m (f, juce::MemoryMappedFile::readWrite); e.heal = true; const auto s = juce::Time::getMillisecondCounter(); applyEdit (static_cast<float*> (m.getData()), 2, frames, 48000, e, [s] { return juce::Time::getMillisecondCounter() - s > 200; }); that (juce::Time::getMillisecondCounter() - s < 400 || watchedBuild, "stops at once", String (juce::Time::getMillisecondCounter() - s) + " ms", __LINE__);
      // Also while it still looks where there is something to do.
      const auto early = juce::Time::getMillisecondCounterHiRes(); applyEdit (static_cast<float*> (m.getData()), 2, frames, 48000, e, [] { return true; }); const auto took = juce::Time::getMillisecondCounterHiRes() - early; that (took < 50 || watchedBuild, "stops before it has begun", String (took, 1) + " ms", __LINE__); } f.deleteFile();
}
TEST ("stems: temporary files belong to one run of the program")
{
    const auto mine = Folders::temporary(), all = mine.getParentDirectory(); CHECK (mine.isDirectory() && mine == Folders::temporary() && all == Folders::cache ("bounces")); File kept; { Temps t; kept = t (".f32"); kept.create(); CHECK (kept.getParentDirectory() == mine); } CHECK (! kept.exists());
    // What another run left, what one from before there were folders left, and what a run that is still going has.
    const auto dead = all.getChildFile ("run-dead/x.f32"), loose = all.getChildFile ("loose.f32"), own = mine.getChildFile ("own.f32"), notes = all.getChildFile ("run-other/live.f32"); for (auto& f : { dead, loose, own, notes }) f.create(); loose.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::days (2)); const auto young = all.getChildFile ("young.f32"); young.create();
    std::atomic<bool> held { false }, go { false }; std::thread other ([&] { NamedLock l (Folders::runLock ("run-other")); l.enter (0); held = true; while (! go) juce::Thread::sleep (5); }); while (! held) juce::Thread::sleep (5); clearTemporary(); CHECK (! dead.getParentDirectory().exists() && ! loose.exists() && young.exists() && own.exists() && notes.exists()); go = true; other.join(); clearTemporary(); CHECK (! notes.getParentDirectory().exists() && own.exists()); young.deleteFile(); own.deleteFile();
}
/* ---------- edited clips and decoded recordings ---------- */
namespace
{
File listOf (const File& f) { return f.withFileExtension ("json"); }
/** Changes one byte in the middle, and leaves length and time as they were, as a bad disk would. */
void flip (const File& f, bool sameTime = true) { const auto t = f.getLastModificationTime(); { juce::FileOutputStream o (f); o.setPosition (f.getSize() / 2 | 1); o.writeByte ('!'); } if (sameTime) f.setLastModificationTime (t); }
Recipe slower() { Recipe r; r.speed = 1.25; r.edits = { { "e", 1000, 9000, 200, 2000, -30, 1024, {}, false } }; return r; }
Media recorded (const char* name, int seed, int64 frames = 30000) { const auto wav = tempDir().getChildFile (name); runTool ({ toolPath ("ffmpeg"), "-v", "error", "-y", "-f", "f32le", "-ar", "48000", "-ac", "2", "-i", song (seed, 2, frames).path, "-c:a", "pcm_f32le", wav.getFullPathName() }, {}); return importMedia (wav, 48000, {}); }
}
TEST ("cache: checksums are the ones everybody else gets")
{
    CHECK (fingerprint (String()) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" && fingerprint (String ("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"); const auto f = tempDir().getChildFile ("abc.txt"); f.replaceWithText ("abc"); CHECK (fingerprint (f, {}) == fingerprint (String ("abc")));
    const auto big = tempDir().getChildFile ("big.bin"); { juce::FileOutputStream o (big); std::vector<char> x (1 << 20, 'x'); for (int i = 0; i < 300; ++i) o.write (x.data(), x.size()); } const auto t = juce::Time::getMillisecondCounter(); fingerprint (big, {}); const auto ms = juce::Time::getMillisecondCounter() - t; fingerprint (big, {}); printf ("     300 MB in %u ms, and in %u ms the second time\n", ms, juce::Time::getMillisecondCounter() - t - ms); big.deleteFile();
}
TEST ("cache: an edited clip with a wrong bit is made again")
{
    Fake py; const auto a = song (21); const auto r = slower(); const auto x = renderRecipe (a, 48000, r, {}); const File f (x.first.path); const auto sha = fingerprint (f, {}); const auto time = [&] { return f.getLastModificationTime().toMilliseconds(); }; f.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::hours (1)); const auto made = time(); /* long enough ago for systems that count in seconds */ CHECK (listOf (f).existsAsFile()); juce::Thread::sleep (20); CHECK (renderRecipe (a, 48000, r, {}) == x && time() == made); // nothing was done twice
    auto again = [&] (const char* what) { const auto y = renderRecipe (a, 48000, r, {}); that (y == x && fingerprint (f, {}) == sha && time() != made && lookAtCached (f, 2, {}).state == CachedSound::good, "made again", what, __LINE__); f.setLastModificationTime (juce::Time (made)); };
    flip (f, false); again ("another byte, the same length"); { juce::FileOutputStream o (f); o.setPosition (400); o.truncate(); } again ("cut off"); f.deleteFile(); again ("only the list is there"); listOf (f).deleteFile(); again ("no list"); listOf (f).replaceWithText ("{\"version\":1,"); again ("half a list");
    { const auto t = listOf (f).loadFileAsString(); listOf (f).replaceWithText (t.replace ("\"version\"", "\"version_\"")); again ("a list of another kind"); } { auto v = juce::JSON::parse (listOf (f)); v.getDynamicObject()->setProperty ("made", fingerprint (String ("something else"))); listOf (f).replaceWithText (juce::JSON::toString (v)); again ("a list for another recipe"); } { auto v = juce::JSON::parse (listOf (f)); v.getDynamicObject()->setProperty ("sha256", String::repeatedString ("0", 64)); listOf (f).replaceWithText (juce::JSON::toString (v)); again ("another checksum"); }
    // What a program was still writing when it ended has no name yet, and stands in nobody's way.
    f.getSiblingFile (f.getFileNameWithoutExtension() + ".abcdef.part").replaceWithText ("half"); CHECK (renderRecipe (a, 48000, r, {}) == x);
    // The same place with another sound in it is another source.
    const auto b = song (22); File (b.path).copyFileTo (File (a.path)); const auto y = renderRecipe (a, 48000, r, {}); CHECK (! (y.first == x.first) && ! (y.second == x.second)); auto q = r; q.edits[0].gainDb = -20; const auto z = renderRecipe (a, 48000, q, {}); CHECK (! (z.first == y.first) && z.second == y.second);
}
TEST ("cache: a decoded recording with a wrong bit is decoded again")
{
    const auto m = recorded ("worn.wav", 31); const File f (m.source.path); const auto sha = fingerprint (f, {}); CHECK (m.sha == fingerprint (File (m.originalPath), {}) && listOf (f).existsAsFile()); bool damaged = true; CHECK (decoded (m, 48000, {}, &damaged) && ! damaged); flip (f, false); CHECK (! decoded (m, 48000, {}, &damaged) && damaged); CHECK (importMedia (File (m.originalPath), 48000, {}).source == m.source && fingerprint (f, {}) == sha && decoded (m, 48000));
    // One from before there were lists gets one, whether the recording is still there or not.
    listOf (f).deleteFile(); CHECK (decoded (m, 48000).has_value()); CHECK ((bool) juce::JSON::parse (listOf (f))["legacy"]); auto old = m; old.sha.clear(); CHECK (decoded (old, 48000).has_value()); importMedia (File (m.originalPath), 48000, {}); CHECK (! (bool) juce::JSON::parse (listOf (f))["legacy"] && fingerprint (f, {}) == sha);
    // Two recordings whose quick checksums are the same are still two.
    auto other = m; other.sha = fingerprint (String ("another recording")); CHECK (! decoded (other, 48000, {}, &damaged) && damaged); const auto back = projectFrom (juce::JSON::parse (juce::JSON::toString (toVar ([&] { Project p; p.media[m.id] = m; return p; }())))); CHECK (back.media.at (m.id).sha == m.sha);
}
TEST ("cache: what is open is neither deleted nor replaced, and one makes it for all")
{
    Fake py; const auto clips = Folders::cache ("clips"); clips.deleteRecursively(); clips.createDirectory(); const auto a = song (23, 2, 48000 * 20); std::vector<std::thread> all; std::vector<Source> got (6); std::atomic<int> bad { 0 }; for (size_t i = 0; i < got.size(); ++i) all.emplace_back ([&, i] { try { got[i] = renderRecipe (a, 48000, slower(), {}).first; } catch (const std::exception&) { ++bad; } }); for (auto& t : all) t.join(); CHECK (bad == 0); for (auto& g : got) CHECK (g == got[0]); that (clips.getNumberOfChildFiles (File::findFiles) == 6, "three sounds with their lists", String (clips.getNumberOfChildFiles (File::findFiles)), __LINE__);
    const File f (got[0].path); auto age = [&] { for (auto& x : clips.findChildFiles (File::findFiles, false)) x.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::days (3)); }; age(); { const auto open = PcmFile::open (got[0]); trimCache (0); CHECK (f.existsAsFile() && listOf (f).existsAsFile() && clips.getNumberOfChildFiles (File::findFiles) == 2); age(); flip (f, false); CHECK (f.getSize() > 0); float L[8], R[8]; open->read (0, 8, L, R); if (onWindows) CHECK (! f.deleteFile()); CHECK (! removeUnused (f) && f.exists()); }
    renderRecipe (a, 48000, slower(), {}); age(); trimCache (0, { got[0].path }); CHECK (f.existsAsFile() && clips.getNumberOfChildFiles (File::findFiles) == 2); trimCache (0); CHECK (clips.getNumberOfChildFiles (File::findFiles) == 0);
}
TEST ("cache: stems with a wrong bit do not belong to a project any more")
{
    Fake py; const auto m = recorded ("mix.wav", 41); Media drums; drums.kind = Media::Kind::stem; drums.stem = "drums"; drums.model = "htdemucs"; for (auto& t : split (m.source).stems) if (t.name == "drums") drums.source = t.source; CHECK (stemFits (drums, m, 48000)); const File f (drums.source.path), list = f.getSiblingFile ("stems.json"); flip (f, false); CHECK (! stemFits (drums, m, 48000)); CHECK (! split (m.source).cached && stemFits (drums, m, 48000));
    // A list with the quicker checksums of the version before still counts.
    auto v = juce::JSON::parse (list); v.getDynamicObject()->setProperty ("version", 1); v["stems"].getDynamicObject()->setProperty ("drums", contentHash (f, {})); list.replaceWithText (juce::JSON::toString (v)); CHECK (stemFits (drums, m, 48000)); flip (f, false); CHECK (! stemFits (drums, m, 48000));
}
TEST ("cache: a change is noticed that leaves the length and the time as they were")
{
    const auto m = recorded ("quiet change.wav", 51); const File f (m.source.path); const auto sha = fingerprint (f, {}); const auto time = f.getLastModificationTime(); const auto size = f.getSize(); flip (f, true); CHECK (f.getLastModificationTime() == time && f.getSize() == size); bool damaged = false; CHECK (fingerprint (f, {}) != sha && ! decoded (m, 48000, {}, &damaged) && damaged); CHECK (importMedia (File (m.originalPath), 48000, {}).source == m.source && fingerprint (f, {}) == sha);
    // The same for the recording itself, whose name and time say that it is the one from before.
    const File wav (m.originalPath); fingerprint (wav, {}); flip (wav, true); CHECK (importMedia (wav, 48000, {}).sha != m.sha);
    // Reading and looking change nothing, so nothing is read twice for it.
    const auto s = stateOf (f); { juce::MemoryBlock b; f.loadFileAsData (b); } f.getLastAccessTime(); CHECK (stateOf (f) == s && s.changed != 0 && s.id != 0); CHECK (! (stateOf (f.getSiblingFile ("not there")) == s));
}
TEST ("cache: everything is looked through, and what can be is mended")
{
    Fake py; for (auto* k : { "pcm", "clips", "stems" }) { Folders::cache (k).deleteRecursively(); Folders::cache (k).createDirectory(); } const auto a = recorded ("one.wav", 61), b = recorded ("two.wav", 62), c = recorded ("three.wav", 63), d = recorded ("four.wav", 64), plain = recorded ("five.wav", 65); const auto clip = renderRecipe (a.source, 48000, slower(), {}); const auto stem = split (a.source).stems; const auto stems = File (stem[0].source.path).getParentDirectory(); listOf (File (plain.source.path)).deleteFile();
    const auto all = checkCache ({}); that (all.whole > 7 && all.unlisted == 1 && all.mended + all.dropped + all.busy == 0 && all.lost.isEmpty(), "all whole", String (all.whole) + " whole, " + String (all.unlisted) + " without a list, " + String (all.dropped) + " dropped, " + String (all.busy) + " busy, lost: " + all.lost.joinIntoString (", "), __LINE__);
    // One whose recording is there, one whose recording is gone, one whose recording is another by now, and two that can be made from the others.
    const auto sha = fingerprint (File (a.source.path), {}); for (auto* m : { &a, &b, &c }) flip (File (m->source.path)); flip (File (clip.first.path)); flip (File (stem[1].source.path)); File (b.originalPath).deleteFile(); File (d.originalPath).copyFileTo (File (c.originalPath)); const auto worn = fingerprint (File (b.source.path), {});
    const auto r = checkCache ({}); that (r.mended == 1 && r.dropped == 2 && r.lost.size() == 2 && r.lost.contains ("two.wav") && r.lost.contains ("three.wav") && r.busy == 0 && r.unlisted == 1, "mended", String (r.whole) + " whole, " + String (r.mended) + " mended, " + String (r.dropped) + " dropped, " + String (r.busy) + " busy, lost: " + r.lost.joinIntoString (", "), __LINE__);
    CHECK (fingerprint (File (a.source.path), {}) == sha && decoded (a, 48000)); CHECK (fingerprint (File (b.source.path), {}) == worn && File (c.source.path).existsAsFile()); CHECK (! File (clip.first.path).exists() && ! stems.exists()); CHECK (renderRecipe (a.source, 48000, slower(), {}) == clip);
    // What is open cannot be changed by anybody, not even to mend it. A damaged one that is open stays, and is counted.
    const auto again = renderRecipe (a.source, 48000, slower(), {}); flip (File (again.first.path)); { const auto open = PcmFile::open (again.first); const auto q = checkCache ({}); that (q.busy == 1 && q.dropped == 0 && File (again.first.path).existsAsFile(), "open", String (q.busy) + " " + String (q.dropped), __LINE__); }
    Job stop; stop.cancelled = [] { return true; }; bool stopped = false; try { checkCache (stop); } catch (const Cancelled&) { stopped = true; } CHECK (stopped);
}
TEST ("cache: copies whose recordings are in their place can go")
{
    for (auto* k : { "pcm", "clips" }) { Folders::cache (k).deleteRecursively(); Folders::cache (k).createDirectory(); } const auto a = recorded ("a1.wav", 71), b = recorded ("a2.wav", 72), c = recorded ("a3.wav", 73), d = recorded ("a4.wav", 74), e = recorded ("a5.wav", 75); File (b.originalPath).deleteFile(); flip (File (c.originalPath)); const auto was = cacheSize(); CHECK (was.recordings == 5 && was.decoded == 5 * 30000 * 8);
    const auto open = PcmFile::open (d.source); const auto freed = dropDecoded ({ e.source.path }, {}); const auto now = cacheSize(); that (freed == 30000 * 8 && now.recordings == 4 && was.decoded - now.decoded == freed && ! File (a.source.path).exists() && ! listOf (File (a.source.path)).exists(), "only the one", String (freed) + ", " + String (now.recordings), __LINE__); CHECK (! decoded (a, 48000)); CHECK (importMedia (File (a.originalPath), 48000, {}).source == a.source && decoded (a, 48000));
    // Lists from before it was written down learn it when a project is opened.
    { auto v = juce::JSON::parse (listOf (File (a.source.path))); v.getDynamicObject()->removeProperty ("from"); listOf (File (a.source.path)).replaceWithText (juce::JSON::toString (v)); } CHECK (dropDecoded ({ e.source.path }, {}) == 0 && decoded (a, 48000)); CHECK (juce::JSON::parse (listOf (File (a.source.path)))["from"].toString() == a.originalPath);
    // What was being written when a program ended goes after a day.
    const auto part = File (a.source.path).withFileExtension ("abcdef.part"), young = File (a.source.path).withFileExtension ("fedcba.part"); part.replaceWithText ("half"); young.replaceWithText ("half"); part.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::days (2)); trimCache (int64 (1) << 40); CHECK (! part.exists() && young.exists() && File (a.source.path).exists()); young.deleteFile();
}
TEST ("cache: a disk without enough room is noticed before the work")
{
    struct Free { Free (int64 n) { testFree = n; } ~Free() { testFree = -1; } }; CHECK (freeRoom (tempDir()) > 0 && freeRoom (tempDir().getChildFile ("not/there/yet")) > 0); auto why = [] (const std::function<void()>& f) { try { f(); return String(); } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } };
    const auto m = recorded ("room.wav", 81); const auto wav = tempDir().getChildFile ("room2.wav"); runTool ({ toolPath ("ffmpeg"), "-v", "error", "-y", "-f", "f32le", "-ar", "48000", "-ac", "2", "-i", song (82, 2, 48000 * 10).path, "-c:a", "pcm_f32le", wav.getFullPathName() }, {});
    { const Free f (3000000); const auto w = why ([&] { importMedia (wav, 48000, {}); }); that (w.contains (onWindows ? "not enough room on drive" : "not enough room on the disk of") && w.contains ("3.7 MB") && w.contains ("2.9 MB"), "import", w, __LINE__); CHECK (why ([&] { importMedia (File (m.originalPath), 48000, {}); }).isEmpty()); /* it is there already */ CHECK (Folders::cache ("pcm").findChildFiles (File::findFiles, false, "*.part").isEmpty()); }
    { const Free f (3000000); const auto s = song (82, 2, 48000 * 10); ExportSettings e; e.format = "wav"; e.sampleRate = 48000; e.bitDepth = 24; const auto out = tempDir().getChildFile ("room.wav.out.wav"); const auto w = why ([&] { encode (s, 48000, e, out, {}, true); }); that (w.contains ("not enough room") && ! out.exists(), "export", w, __LINE__); } { const Free f (100000000); CHECK (why ([&] { importMedia (wav, 48000, {}); }).isEmpty()); }
}
