#include "Helpers.h"
#include "core/Cache.h"
#include "core/Convert.h"
#include "core/Separate.h"
#include "core/System.h"
#include <atomic>
#include <thread>
#include <windows.h>
#include <psapi.h>

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** What happens on a computer that is full, locked or busy. */
namespace
{
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
String whyNot (const std::function<void()>& f) { try { f(); } catch (const Cancelled&) { return "cancelled"; } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } return {}; }
File folder (const char* name) { auto d = tempDir().getChildFile ("hard").getChildFile (name); d.createDirectory(); return d; }
File windows (const char* name) { return File::getSpecialLocation (File::windowsSystemDirectory).getChildFile (name); }
File wavOf (const File& f, const Source& s) { runTool ({ toolPath ("ffmpeg"), "-v", "error", "-y", "-f", "f32le", "-ar", "48000", "-ac", String (s.channels), "-i", s.path, "-c:a", "pcm_s24le", f.getFullPathName() }, {}); return f; }
String names (const File& d) { juce::StringArray r; for (auto& f : d.findChildFiles (File::findFilesAndDirectories, false)) r.add (f.getFileName()); r.sort (true); return r.joinIntoString (", "); }
bool whole (const File& f, int64 frames) { const auto p = probe (f).info; return std::abs (p.duration * p.sampleRate - (double) frames) < 3000; }
}

TEST ("hard: several that write one file at once")
{
    const auto d = folder ("once"); const auto a = wavOf (d.getChildFile ("a.wav"), makeSource (SR * 3, 2, tone (300))), b = wavOf (d.getChildFile ("b.wav"), makeSource (SR * 5, 2, tone (500))); ConvertSettings c; c.sound.format = "flac"; c.sound.bitDepth = 24; const auto to = d.getChildFile ("one.flac");
    // Without leave to replace, one of them gets the name and the others are told.
    std::atomic<int> good { 0 }, told { 0 }; auto run = [&] (bool replace) { std::vector<std::thread> all; for (int i = 0; i < 6; ++i) all.emplace_back ([&, i, a = File (a), b = File (b), to = File (to)] { const auto w = whyNot ([&] { convert (i % 2 ? a : b, c, to, replace, {}); }); if (w.isEmpty()) ++good; else if (w.contains ("already there")) ++told; }); for (auto& t : all) t.join(); }; run (false); that (good == 1 && told == 5, "one wins", String (good) + " and " + String (told), __LINE__); CHECK (whole (to, SR * 3) || whole (to, SR * 5));
    good = told = 0; run (true); that (good == 6, "all may replace it", String (good), __LINE__); CHECK (whole (to, SR * 3) || whole (to, SR * 5)); that (names (d) == "a.wav, b.wav, one.flac", "nothing else is left", names (d), __LINE__);
}
TEST ("hard: folders that may only be read")
{
    const auto d = folder ("locked"); const auto from = wavOf (folder ("free").getChildFile ("in.wav"), makeSource (SR, 2, tone (300))), project = d.getChildFile ("song.yosegi"); project.replaceWithText ("the project"); struct Lock { File d; void set (const char* how) const { runTool ({ windows ("icacls.exe").getFullPathName(), d.getFullPathName(), how, juce::SystemStats::getEnvironmentVariable ("USERNAME", {}) + (String (how) == "/deny" ? ":(OI)(CI)(WD,AD,WEA,WA,DE,DC)" : "") }, {}); } explicit Lock (const File& f) : d (f) { set ("/deny"); } ~Lock() { set ("/remove:d"); } };
    {
        const Lock lock (d); if (d.getChildFile ("try.txt").replaceWithText ("x")) { printf ("     this account may write anywhere, so this cannot be tried\n"); return; }
        ConvertSettings c; c.sound.format = "mp3"; const auto w = whyNot ([&] { convert (from, c, d.getChildFile ("out.mp3"), true, {}); }); that (w.isNotEmpty() && ! d.getChildFile ("out.mp3").exists(), "converting says so", w, __LINE__); const auto s = writeSafely (project, "a new one", {}, 1); that (! s.ok && s.problem.isNotEmpty(), "saving says so", s.problem, __LINE__); CHECK (project.loadFileAsString() == "the project"); ExportSettings e; const auto x = whyNot ([&] { encode (makeSource (SR, 2, tone (300)), SR, e, d.getChildFile ("out.wav"), {}); }); that (x.isNotEmpty(), "exporting says so", x, __LINE__);
    }
    that (names (d) == "song.yosegi", "nothing is left behind", names (d), __LINE__); CHECK (writeSafely (project, "a new one").ok);
}
TEST ("hard: a disk that is full")
{
    // Only a real disk shows this. CI makes one of 40 MB and says where it is.
    const auto place = juce::SystemStats::getEnvironmentVariable ("YOSEGI_SMALL_DISK", {}); if (place.isEmpty()) { printf ("     not tried: YOSEGI_SMALL_DISK names no small disk\n"); return; }
    const auto d = File (place).getChildFile ("full"); d.createDirectory(); struct Away { File d; ~Away() { d.deleteRecursively(); } } away { d }; const auto project = d.getChildFile ("song.yosegi"); project.replaceWithText ("the project"); const auto big = makeSource (SR * 200, 2, noise (0.3)); const auto wav = wavOf (folder ("free").getChildFile ("big.wav"), big);
    // More than fits: the file does not appear, and what was there is still there.
    ExportSettings e; e.bitDepth = 32; const auto target = d.getChildFile ("mix.wav"); target.replaceWithText ("the mix before"); const auto w = whyNot ([&] { encode (big, SR, e, target, {}, true); }); that (w.isNotEmpty() && target.loadFileAsString() == "the mix before", "exporting says so", w, __LINE__); ConvertSettings c; c.sound.format = "wav"; c.sound.bitDepth = 32; c.copy = false; const auto x = whyNot ([&] { convert (wav, c, d.getChildFile ("copy.wav"), false, {}); }); that (x.isNotEmpty() && ! d.getChildFile ("copy.wav").exists(), "converting says so", x, __LINE__); that (names (d) == "mix.wav, song.yosegi", "no half files", names (d), __LINE__);
    // Room for the new version, but not for a copy of the old one. Then the old one itself becomes the backup.
    {
        const auto song = d.getChildFile ("large.yosegi"), bak = d.getChildFile ("large.yosegi.bak"), wall = d.getChildFile ("wall.bin"); const auto old = String::repeatedString ("an old project. ", 300000), next = String::repeatedString ("a newer project. ", 300000); song.replaceWithText (old, false, false, "\n"); const auto hash = contentHash (song, {});
        { juce::FileOutputStream o (wall); std::vector<char> z (1 << 16, 'x'); for (auto left = freeRoom (d) - (8 << 20); left > 0; left -= (int64) z.size()) o.write (z.data(), z.size()); } const auto r = writeSafely (song, next, bak, 1, { Expected::content, hash }); const auto where = r.problem + "; " + names (d) + ", " + String (freeRoom (d) >> 10) + " KB free";
        that (r.ok && r.backup && song.loadFileAsString() == next && bak.loadFileAsString() == old, "the old version becomes the backup without room for a copy", where, __LINE__); that (names (d) == "large.yosegi, large.yosegi.bak, mix.wav, song.yosegi, wall.bin", "nothing else is left", where, __LINE__); for (auto& f : { song, bak, wall }) f.deleteFile();
    }
    // Not a byte left.
    const auto fill = d.getChildFile ("fill.bin"); { juce::FileOutputStream o (fill); std::vector<char> z (1 << 16, 'x'); while (o.write (z.data(), z.size())) {} } { for (size_t n = 4096; n > 0; n /= 2) { juce::FileOutputStream o (fill); std::vector<char> z (n, 'x'); while (o.write (z.data(), n) && (o.flush(), o.getStatus().wasOk())) {} } } String text; for (int i = 0; i < 40000; ++i) text << "a project that needs room. "; const auto s = writeSafely (project, text, {}, 1); that (! s.ok && s.problem.containsIgnoreCase ("full"), "saving says so", s.problem, __LINE__); that (project.loadFileAsString() == "the project", "and keeps the version before", project.loadFileAsString().substring (0, 60), __LINE__);
    fill.deleteFile(); CHECK (writeSafely (project, text).ok && project.loadFileAsString() == text);
    // The cache of somebody who has little room. The recording is not taken for whole.
    // A program keeps its first home folder, so this takes one of its own.
    const auto home = juce::SystemStats::getEnvironmentVariable ("YOSEGI_HOME", {}); const auto cache = d.getChildFile ("home/cache/pcm"); auto import = [&] { _putenv_s ("YOSEGI_HOME", d.getChildFile ("home").getFullPathName().toRawUTF8()); runTool ({ File::getSpecialLocation (File::currentExecutableFile).getFullPathName(), "child:import", wav.getFullPathName(), "0", "0" }, {}); _putenv_s ("YOSEGI_HOME", home.toRawUTF8()); return wav.getSiblingFile ("import said.txt").loadFileAsString(); };
    const auto y = import(); that (y.isNotEmpty() && y != "nothing" && cache.getNumberOfChildFiles (File::findFiles, "*.f32") == 0, "importing says so", y + ", left: " + names (cache), __LINE__); wavOf (wav, makeSource (SR * 5, 2, noise (0.3))); const auto z = import(); that (z == "nothing" && cache.getNumberOfChildFiles (File::findFiles, "*.f32") == 1, "a short one still fits", z + ", " + names (cache), __LINE__);
}
TEST ("hard: over and over again")
{
    // What grows with every round shows after a few. The first rounds fill what is kept on purpose.
    const auto d = folder ("rounds"), wav = wavOf (d.getChildFile ("in.wav"), makeSource (SR * 2, 2, noise (0.3))); auto handles = [] { DWORD n = 0; GetProcessHandleCount (GetCurrentProcess(), &n); return (int) n; }; auto memory = [] { PROCESS_MEMORY_COUNTERS_EX c {}; c.cb = sizeof (c); GetProcessMemoryInfo (GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&c), sizeof (c)); return (int64) c.PrivateUsage; }; int h = 0; int64 m = 0; const int temps = Folders::temporary().getNumberOfChildFiles (File::findFiles);
    for (int i = 0; i < 24; ++i) { if (i == 8) { h = handles(); m = memory(); } const auto media = importMedia (wav, SR, {}); Project p; auto t = trackOf (media.source); t.effects = { makeEffect (FxType::reverb), makeEffect (FxType::compressor) }; p.add (t); { Render r (p, "master", nullptr); bounceToFile (r, 0, SR * 2, d.getChildFile ("mix.f32"), std::pair { -14.0, -1.0 }, {}); } ConvertSettings c; c.sound.format = i % 2 ? "mp3" : "flac"; convert (wav, c, d.getChildFile (i % 2 ? "out.mp3" : "out.flac"), true, {}); }
    const int moreHandles = handles() - h; const auto moreMemory = (memory() - m) >> 20; printf ("     16 rounds: %d more handles, %lld MB more memory\n", moreHandles, (long long) moreMemory); that (moreHandles <= 4, "handles", String (moreHandles), __LINE__); that (moreMemory < 12 || watchedBuild, "memory", String (moreMemory) + " MB", __LINE__); that (Folders::temporary().getNumberOfChildFiles (File::findFiles) <= temps, "temporary files", names (Folders::temporary()), __LINE__);
}
TEST ("hard: old versions are known as such")
{
    CHECK (olderThan ("8.1.1", "9.1") && olderThan ("9.1", "9.1.1") && olderThan ("9.0.10", "9.1") && olderThan ("2.6.0", "2.14.1")); CHECK (! olderThan ("9.1", "9.1") && ! olderThan ("9.1.0", "9.1") && ! olderThan ("10.0", "9.1") && ! olderThan ("N-113007", "9.1") && ! olderThan ("", "9.1") && ! olderThan ("9.1", {})); const auto f = ffmpegSupport(); that (f.works && f.version.containsOnly ("0123456789.") && f.version.isNotEmpty(), "this one", f.version, __LINE__); CHECK (helperFile ("setup.ps1").loadFileAsString().contains ("$version = '"));
}
TEST ("hard: without FFmpeg or Python")
{
    const auto path = juce::SystemStats::getEnvironmentVariable ("PATH", {}), local = juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {}); const auto wav = wavOf (folder ("free").getChildFile ("tool.wav"), makeSource (SR, 2, tone (300))); if (File::getSpecialLocation (File::windowsLocalAppData).getChildFile ("Microsoft/WinGet/Links/ffmpeg.exe").existsAsFile()) { printf ("     not tried: winget has put an FFmpeg where Yosegi always finds it\n"); return; }
    _putenv_s ("PATH", "C:\\Windows"); CHECK (! ffmpegSupport().works); const auto w = whyNot ([&] { importMedia (wav, SR, {}); }); _putenv_s ("PATH", path.toRawUTF8()); that (w.contains ("was not found") && w.contains ("Set up extras"), "it says what to do", w, __LINE__); CHECK (ffmpegSupport().works);
}
