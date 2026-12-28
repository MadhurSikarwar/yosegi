#include "Helpers.h"
#include "core/Encode.h"
#include "core/System.h"
#include <thread>

#if JUCE_WINDOWS
 #include <windows.h>
#else
 #include <cerrno>
 #include <fcntl.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** Programs that run beside Yosegi, and files that must survive whatever happens while they are written. */
namespace
{
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
String whyNot (const std::function<void()>& f) { try { f(); } catch (const Cancelled&) { return "cancelled"; } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } return {}; }
File folder (const char* name) { auto d = tempDir().getChildFile (name); d.deleteRecursively(); d.createDirectory(); return d; }
void ff (juce::StringArray a) { a.insert (0, toolPath ("ffmpeg")); for (auto* x : { "-y", "error", "-v" }) a.insert (1, x); runTool (a, {}); }
struct Patience { explicit Patience (const char* s) { setEnv ("YOSEGI_TOOL_PATIENCE", s); } ~Patience() { setEnv ("YOSEGI_TOOL_PATIENCE", ""); } };
juce::uint32 now() { return juce::Time::getMillisecondCounter(); }
}

TEST ("files: programs end together with everything they started")
{
    Process p (talker (60)); CHECK (p.started()); const auto t = now(); while (p.members() < 2 && now() - t < 5000) juce::Thread::sleep (10); CHECK (p.members() >= 2);
    // it says something every second, unless it is held as well.
    char b[4096]; auto said = [&] (int ms) { int n = 0; const auto s = now(); while (now() - s < (juce::uint32) ms) if (const int k = p.read (b, sizeof (b), 50); k > 0) n += k; return n; }; CHECK (said (2500) > 0); p.hold (true); said (200); CHECK (said (2500) == 0); p.hold (false); CHECK (said (2500) > 0);
    p.hold (true); const auto k = now(); p.kill(); that (p.members() == 0 && now() - k < 2000, "ends while it is held", String (now() - k) + " ms", __LINE__); CHECK (p.exitCode (0) != 0);
    { Process gone (talker (60)); } // must not wait for it
    CHECK (! Process ({ "cmd.exe", "/c", "exit" }).started()); CHECK (! Process ({ "cmd", "/c", "exit" }).started()); CHECK (! Process ({ "C:\\nowhere\\x.exe" }).started()); CHECK (! Process (juce::StringArray()).started());
}
TEST ("files: programs get nothing they were not given")
{
    const auto f = folder ("given").getChildFile ("held.txt"); f.replaceWithText ("x");
   #if JUCE_WINDOWS
    {
        SECURITY_ATTRIBUTES open { sizeof (SECURITY_ATTRIBUTES), nullptr, TRUE }; HANDLE h = CreateFileW (f.getFullPathName().toWideCharPointer(), GENERIC_WRITE, 0, &open, CREATE_ALWAYS, 0, nullptr); CHECK (h != INVALID_HANDLE_VALUE);
        Process p (talker (20)); CHECK (p.started()); CloseHandle (h); CHECK (f.deleteFile()); // a program that had inherited the file would still hold it
    }
   #else
    { const int fd = ::open (f.getFullPathName().toRawUTF8(), O_RDONLY); CHECK (fd > 2); const auto said = runTool (shell ({}, "(true <&" + String (fd) + ") 2>/dev/null && echo has it || echo has nothing"), {}); ::close (fd); that (said.trim() == "has nothing", "a file that is open here", said, __LINE__); }
   #endif
    // Arguments arrive as they were given. No shell looks at them.
    const auto odd = String::fromUTF8 ("a b\"c\\ %PATH% & echo x > y | \xe0\xa4\xa4\xe0\xa4\xac\xe0\xa4\xb2\xe0\xa4\xbe \\"); const auto d = folder ("odd names & %TEMP% (1)"); const auto wav = d.getChildFile (String::fromUTF8 ("\xe0\xa4\xa4\xe0\xa4\xac\xe0\xa4\xb2\xe0\xa4\xbe ^& $x 'y' .wav")); ff ({ "-f", "lavfi", "-i", "sine=duration=0.2", "-metadata", "title=" + odd, wav.getFullPathName() }); CHECK (probe (wav).tags["title"] == odd);
}
TEST ("files: programs that stop saying anything are given up")
{
    const Patience one ("1"); ToolFailure::Kind kind = ToolFailure::failed; auto t = now(); try { runTool (sleeper (30), {}); } catch (const ToolFailure& e) { kind = e.kind; } that (kind == ToolFailure::silent && now() - t < 5000, "silence", String (now() - t) + " ms", __LINE__);
    // Reports that say the same thing over and over are no progress, and time in which the job is paused does not count.
    kind = ToolFailure::failed; t = now(); try { runTool (shell ("for /l %i in (1,1,60) do @(echo out_time_us=5& echo progress=continue& ping -n 2 127.0.0.1 >nul)", "for i in $(seq 60); do echo out_time_us=5; echo progress=continue; sleep 1; done"), {}); } catch (const ToolFailure& e) { kind = e.kind; } that (kind == ToolFailure::silent && now() - t < 8000, "the same again", String (now() - t) + " ms", __LINE__);
    { const auto start = now(); Job j; j.paused = [start] { const auto ms = now() - start; return ms > 300 && ms < 2600; }; const auto text = runTool (shell ("for /l %i in (1,1,4) do @(echo line %i& ping -n 1 -w 400 127.0.0.1 >nul)", "for i in 1 2 3 4; do echo line $i; sleep 0.01; done"), j); CHECK (text.contains ("line 4")); }
    CHECK (whyNot ([] { Job j; const auto s = now(); j.cancelled = [s] { return now() - s > 300; }; runTool (talker (60), j); }) == "cancelled"); CHECK (whyNot ([] { runTool (shell ("echo that went wrong& exit 3", "echo that went wrong; exit 3"), {}); }) == "that went wrong"); CHECK (whyNot ([] { runTool ({ "ffmpeg", "-version" }, {}); }).contains ("Could not start"));
    const auto was = std::exchange (mostToolOutput, (size_t) 100000); kind = ToolFailure::failed; try { runTool (shell ("for /l %i in (1,1,1000000) do @echo a line that comes again and again", "while :; do echo a line that comes again and again; done"), {}); } catch (const ToolFailure& e) { kind = e.kind; } mostToolOutput = was; CHECK (kind == ToolFailure::tooMuch);
}
TEST ("files: a list of other files is no recording")
{
    const auto d = folder ("lists"); const auto wav = d.getChildFile ("secret.wav"), list = d.getChildFile ("list.wav"), song = d.getChildFile ("song.mp3"); ff ({ "-f", "lavfi", "-i", "sine=duration=0.5", wav.getFullPathName() }); list.replaceWithText ("ffconcat version 1.0\nfile 'secret.wav'\n"); song.replaceWithText ("#EXTM3U\n#EXT-X-TARGETDURATION:9\n#EXTINF:1,\nhttp://127.0.0.1:9/a.ts\n#EXT-X-ENDLIST\n");
    for (auto& f : { list, song }) { CHECK (whyNot ([&] { probe (f); }).contains ("not a readable media file")); CHECK (whyNot ([&] { importMedia (f, 48000, {}); }).contains ("not a readable media file")); } MediaInfo i; i.channels = 1; i.sampleRate = 44100; Temps t; CHECK (whyNot ([&] { decode (list, i, 48000, t (".f32"), {}); }).isNotEmpty()); CHECK (probe (wav).info.codec == "pcm_s16le");
    // Everything that could be opened before still can be.
    for (auto* e : { "mp3", "wav", "flac", "aac", "m4a", "ogg", "opus", "aif", "aiff", "wma", "mp4", "mov", "mkv", "avi", "webm", "caf", "ac3", "mka", "w64" }) { const auto f = d.getChildFile (String ("kind.") + e); juce::StringArray a { "-i", wav.getFullPathName(), "-ar", "48000" }; if (String (e) == "ogg" || String (e) == "webm") a.addArray ({ "-c:a", "libopus" }); a.add (f.getFullPathName()); ff (a); that (whyNot ([&] { importMedia (f, 48000, {}); }).isEmpty(), "still opens", String (e) + " " + whyNot ([&] { importMedia (f, 48000, {}); }), __LINE__); }
}
TEST ("files: saving leaves a whole file, whatever happens")
{
    const auto d = folder ("saving"); const auto f = d.getChildFile ("song.yosegi"), bak = d.getChildFile ("song.yosegi.bak"), theirs = d.getChildFile ("song.yosegi.part"); theirs.replaceWithText ("somebody else's"); auto only = [&] (int n) { return d.getNumberOfChildFiles (File::findFiles) == n; };
    CHECK (writeSafely (f, "one", bak).ok && ! bak.exists()); { const auto r = writeSafely (f, "two", bak); CHECK (r.ok && r.backup); } CHECK (f.loadFileAsString() == "two" && bak.loadFileAsString() == "one"); CHECK (theirs.loadFileAsString() == "somebody else's" && only (3));
    if (onWindows) /* nobody can hold a file like that elsewhere */ { const HeldFile h (f); const auto r = writeSafely (f, "three", bak, 2); that (! r.ok && r.problem.contains ("Another program"), "a file somebody holds", r.problem, __LINE__); } CHECK (f.loadFileAsString() == "two" && only (3));
    { CHECK (f.setReadOnly (true)); const auto r = writeSafely (f, "three", bak, 1); that (! r.ok && r.problem.contains ("read-only"), "a file that is read-only", r.problem, __LINE__); f.setReadOnly (false); } CHECK (f.loadFileAsString() == "two" && bak.loadFileAsString() == "one" && bak.hasWriteAccess()); // a save that failed costs nothing
    if (onWindows)
    {
        { const HeldFile h (bak); const auto r = writeSafely (f, "three", bak, 1); CHECK (r.ok && ! r.backup); } CHECK (f.loadFileAsString() == "three" && bak.loadFileAsString() == "one");
        // Without a backup the version before gets a name of its own. That is one more file, and nothing else is left over.
        const auto kept = d.getChildFile ("song (version before).yosegi"); CHECK (kept.loadFileAsString() == "two" && only (4)); kept.deleteFile();
        { const HeldFile h (bak); const auto r = writeSafely (f, "four", bak, 1, { Expected::content, contentHash (f, {}) }); that (r.ok && ! r.backup, "a project whose backup is held", r.problem, __LINE__); } CHECK (f.loadFileAsString() == "four" && bak.loadFileAsString() == "one" && kept.loadFileAsString() == "three" && only (4)); kept.deleteFile(); f.replaceWithText ("three");
    }
    { const auto r = writeSafely (d.getChildFile ("gone/song.yosegi"), "x"); that (! r.ok && r.problem.isNotEmpty(), "no folder", r.problem, __LINE__); } 
   #if JUCE_WINDOWS
    CHECK (fileProblem (ERROR_DISK_FULL) == "The disk is full" && fileProblem (ERROR_BAD_NETPATH).contains ("network") && fileProblem (362).contains ("cloud"));
   #else
    CHECK (fileProblem (ENOSPC) == "The disk is full" && fileProblem (EHOSTUNREACH).contains ("network") && fileProblem (nameIsTaken).contains ("this name") && fileProblem (4095).contains (systemName));
   #endif
    { const auto t = now(); for (int i = 0; i < 5; ++i) writeSafely (f, String::repeatedString ("x", 1000000), bak); printf ("     one save of 1 MB takes %u ms\n", (now() - t) / 5); }
    // Many at once: one of the texts is there in the end, whole, and nobody was told a lie.
    std::vector<String> texts; for (int i = 0; i < 8; ++i) texts.push_back (String::repeatedString (String (i), 200000 + i)); std::vector<std::thread> all; std::atomic<int> good { 0 }; for (int i = 0; i < 8; ++i) all.emplace_back ([&, i, f = File (f), bak = File (bak)] { for (int k = 0; k < 5; ++k) good += writeSafely (f, texts[(size_t) i], bak).ok; }); for (auto& t : all) t.join(); const auto end = f.loadFileAsString(), before = bak.loadFileAsString(); that (good == 40, "all were written", String (good.load()), __LINE__); auto whole = [&] (const String& t) { return std::find (texts.begin(), texts.end(), t) != texts.end(); }; that (whole (end) && whole (before), "the file and the one before are whole", String (end.length()) + " and " + String (before.length()), __LINE__); juce::StringArray left; for (auto& x : d.findChildFiles (File::findFiles, false)) left.add (x.getFileName()); that (only (3), "nothing is left over", left.joinIntoString (", "), __LINE__);
}
TEST ("files: two that want the same name both get one")
{
    const auto d = folder ("names"); std::vector<std::thread> all; std::vector<File> got (24); for (int i = 0; i < 24; ++i) all.emplace_back ([&, i, d = File (d)] { const auto t = d.getChildFile ("part" + String (i)); t.replaceWithText (String (i)); got[(size_t) i] = moveToFree (t, d, "Take", ".wav"); }); for (auto& t : all) t.join();
    std::set<String> names; for (int i = 0; i < 24; ++i) { names.insert (got[(size_t) i].getFullPathName()); CHECK (got[(size_t) i].loadFileAsString() == String (i)); } CHECK (names.size() == 24 && d.getChildFile ("Take.wav").existsAsFile() && d.getChildFile ("Take (24).wav").existsAsFile());
    CHECK (moveToFree (d.getChildFile ("Take.wav"), d.getChildFile ("nowhere"), "x", ".wav") == File());
    // Taking the sound out of a film several times at once.
    const auto film = d.getChildFile ("film.mp4"), old = d.getChildFile ("film (original audio).m4a"); ff ({ "-f", "lavfi", "-i", "sine=duration=3", "-c:a", "aac", film.getFullPathName() }); old.replaceWithText ("mine"); all.clear(); std::vector<File> out (4); for (int i = 0; i < 4; ++i) all.emplace_back ([&, i, film = File (film), d = File (d)] { out[(size_t) i] = extractOriginal (film, d, {}); }); for (auto& t : all) t.join(); names.clear(); for (auto& f : out) { names.insert (f.getFullPathName()); CHECK (probe (f).info.codec == "aac" && std::abs (probe (f).info.duration - 3) < 0.1); } CHECK (names.size() == 4 && old.loadFileAsString() == "mine");
    const int n = d.getNumberOfChildFiles (File::findFiles); CHECK (whyNot ([&] { Job j; j.cancelled = [] { return true; }; extractOriginal (film, d, j); }) == "cancelled"); CHECK (d.getNumberOfChildFiles (File::findFiles) == n); CHECK (whyNot ([&] { extractOriginal (film, d.getChildFile ("nowhere"), {}); }).contains ("does not exist"));
}
TEST ("files: settings nobody can have chosen")
{
    const auto d = folder ("settings"); const auto s = makeSource (48000, 2, [] (int64 i, int) { return (float) std::sin ((double) i * 0.05) * 0.5f; }); const Job job { [] (double, const String&) {}, {} }; int made = 0; auto tried = [&] (ExportSettings e, const Source& src = {}) { const auto f = d.getChildFile ("x" + String (++made) + "." + format (e.format).ext); const auto why = whyNot ([&] { encode (src.frames ? src : s, 48000, e, f, job); }); CHECK (why.isEmpty() == f.existsAsFile()); return why; };
    for (int ch : { -1, 0, 3, 6, 1000, std::numeric_limits<int>::max(), std::numeric_limits<int>::min() }) { ExportSettings e; e.channels = ch; that (tried (e).contains ("channels"), "channels", String (ch), __LINE__); } for (int ch : { 1, 2 }) { ExportSettings e; e.channels = ch; that (tried (e).isEmpty(), "channels", String (ch), __LINE__); CHECK (probe (d.getChildFile ("x" + String (made) + ".wav")).info.channels == ch); }
    { ExportSettings e; e.bitDepth = 7; CHECK (tried (e).contains ("cannot store")); e = {}; e.sampleRate = 12345; CHECK (tried (e).contains ("cannot store")); e = {}; e.format = "exe"; CHECK (tried (e).contains ("cannot store")); }
    for (int q : { -5, 99, 1 << 30 }) { ExportSettings e; e.format = "mp3"; e.vbr = true; e.quality = q; that (tried (e).isEmpty(), "quality", String (q), __LINE__); const auto n = estimateSize (e, 60); CHECK (n && *n > 100000 && *n < 10000000); e.vbr = false; e.bitrate = q; that (tried (e).isEmpty(), "bitrate", String (q), __LINE__); }
    const auto pic = d.getChildFile ("cover.png"); ff ({ "-f", "lavfi", "-i", "color=red:s=64x64", "-frames:v", "1", pic.getFullPathName() }); for (auto* z : { "", "x", "0x0", "99999x99999", "100x", "64x64,drawtext=text=a", "-2x-2", "101x100" }) { ExportSettings e; e.format = "mp4"; e.cover = pic.getFullPathName(); e.videoSize = z; that (tried (e).contains ("cannot be"), "size of a video", z, __LINE__); } { ExportSettings e; e.format = "mp4"; e.cover = pic.getFullPathName(); e.videoSize = "320x240"; const auto why = tried (e); that (why.isEmpty(), "a small video", why, __LINE__); }
    // Tags that look like the parts of FFmpeg's own list stay tags.
    { ExportSettings e; e.format = "flac"; e.tags = { { "[CHAPTER]", "a" }, { ";note", "b=c" }, { "title", "[STREAM]\nx=1" }, { "artist", "last" } }; CHECK (tried (e).isEmpty()); const auto p = probe (d.getChildFile ("x" + String (made) + ".flac")); CHECK (p.tags.contains ("artist") && p.tags.at ("artist") == "last" && p.tags.at ("title") == "[STREAM]\nx=1"); }
    // Values that are no numbers, with and without another rate.
    auto odd = makeSource (48000, 2, [] (int64 i, int c) { return i >= 20000 && i < 20010 ? (c ? INFINITY : NAN) : (float) std::sin ((double) i * 0.05) * 0.5f; }); for (int rate : { 48000, 96000 }) { ExportSettings e; e.sampleRate = rate; e.bitDepth = 32; e.dither = false; CHECK (tried (e, odd).isEmpty()); const auto f = d.getChildFile ("x" + String (made) + ".wav"); Temps t; const auto b = decode (f, probe (f).info, rate, t (".f32"), {}); const auto pcm = PcmFile::open (b); double worst = 0; bool finite = true; const int k = rate / 48000; for (int64 i = 100; i < 47900; ++i) { const float v = pcm->data()[i * k * 2]; finite &= std::isfinite (v); if (std::abs (i - 20005) > 300) worst = std::max (worst, std::abs (v - std::sin ((double) i * 0.05) * 0.5)); } that (finite && worst < 1e-3, "the rest of the sound is as it was", String (rate) + " Hz, " + String (worst, 6), __LINE__); }
    // More was read from the file before than this part of it.
    { PcmFile::open (s); auto part = s; part.frames = 24000; const auto all = PcmFile::open (s); ExportSettings e; CHECK (tried (e, part).isEmpty()); CHECK_NEAR (probe (d.getChildFile ("x" + String (made) + ".wav")).info.duration, 0.5, 0.001); }
}
TEST ("files: a file that is replaced keeps its age and its rights")
{
    const auto d = folder ("rights"); const auto f = d.getChildFile ("a.txt"), other = d.getChildFile ("b.txt"); f.replaceWithText ("one"); const auto made = juce::Time (2020, 3, 4, 5, 6); if (onWindows) f.setCreationTime (made); other.replaceWithText ("x");
   #if JUCE_WINDOWS
    const auto icacls = [&] (juce::StringArray a) { a.insert (0, File::getSpecialLocation (File::windowsSystemDirectory).getChildFile ("icacls.exe").getFullPathName()); return runTool (a, {}); }; icacls ({ f.getFullPathName(), "/grant", "*S-1-5-32-546:(R)" }); // guests may read it, which the folder does not say
    auto rights = [&] (const File& x) { return icacls ({ x.getFullPathName() }).replace (x.getFullPathName(), {}).removeCharacters (" \r\n"); };
   #else
    ::chmod (f.getFullPathName().toRawUTF8(), 0604); auto rights = [] (const File& x) { struct stat s {}; ::stat (x.getFullPathName().toRawUTF8(), &s); return "(R)" + String ((int) (s.st_mode & 07777)); }; // everybody may read it, but not its group
   #endif
    const auto own = rights (f), usual = rights (other); CHECK (own.contains ("(R)") && own != usual);
    CHECK (writeSafely (f, "two").ok && f.loadFileAsString() == "two" && (! onWindows || std::abs ((f.getCreationTime() - made).inSeconds()) < 3)); that (rights (f) == own, "rights of its own", own + " and then " + rights (f), __LINE__); CHECK (writeSafely (other, "y").ok); that (rights (other) == usual, "rights of the folder", usual + " and then " + rights (other), __LINE__);
}
TEST ("files: a copy of a long recording stops at once, and is whole or not there")
{
    const auto d = folder ("copies"); const auto a = d.getChildFile ("long.f32"), b = d.getChildFile ("copy.f32"); { juce::FileOutputStream o (a); std::vector<char> x (1 << 20); juce::Random r (4); r.fillBitsRandomly (x.data(), x.size()); for (int i = 0; i < 300; ++i) { x[0] = (char) i; o.write (x.data(), x.size()); } } copyInto (a, b, {}); CHECK (b.hasIdenticalContentTo (a)); copyInto (a, b, {}, 1000001); CHECK (b.getSize() == 1000001); auto why = [] (const std::function<void()>& f) { try { f(); return String(); } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } };
    { Job j; int asked = 0; j.cancelled = [&] { return ++asked > 5; }; CHECK (why ([&] { copyInto (a, b, j); }) == "Cancelled"); that (b.getSize() < 40 << 20, "it stops", String (b.getSize()), __LINE__); } CHECK (why ([&] { copyInto (a, b, {}, a.getSize() + 1); }).contains ("shorter")); CHECK (why ([&] { copyInto (d.getChildFile ("none"), b, {}); }).contains ("cannot be read")); CHECK (why ([&] { copyInto (a, d.getChildFile ("no folder/x"), {}); }).contains ("Could not write"));
}
