#include "Helpers.h"
#include "core/Convert.h"
#include "core/System.h"
#if JUCE_WINDOWS
 #include <io.h>
 #include <winsock2.h>
 #include <ws2tcpip.h>
 #include <windows.h>
 #pragma comment(lib, "ws2_32.lib")
#else
 #include <arpa/inet.h>
 #include <csignal>
 #include <dirent.h>
 #include <fcntl.h>
 #include <netinet/in.h>
 #include <poll.h>
 #include <spawn.h>
 #include <sys/mman.h>
 #include <sys/socket.h>
 #include <sys/wait.h>
 #include <unistd.h>
#endif

using namespace yosegi; using namespace yosegi::test; using juce::File; using juce::String;

#if JUCE_WINDOWS
/** What somebody could try who has taken FFmpeg over. It only uses Windows itself, and says what worked. */
int prisoner (int argc, char** argv)
{
    auto wide = [] (const char* s) { std::wstring w ((size_t) MultiByteToWideChar (CP_UTF8, 0, s, -1, nullptr, 0), 0); MultiByteToWideChar (CP_UTF8, 0, s, -1, w.data(), (int) w.size()); return w; }; auto say = [] (const char* what, bool could) { printf ("%s=%s\n", what, could ? "yes" : "no"); fflush (stdout); }; if (argc < 6) return 1;
    _set_invalid_parameter_handler ([] (const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t) {});
    // The file that it was given has the number 3, and the one it may write the number 4.
    char some[8] {}; say ("given", _read (3, some, 5) == 5 && std::memcmp (some, "given", 5) == 0); say ("writes", _write (4, "done", 4) == 4);
    auto open = [] (const std::wstring& p, DWORD access, DWORD how) { auto* h = CreateFileW (p.c_str(), access, 7, nullptr, how, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return false; CloseHandle (h); return true; };
    const auto secret = wide (argv[2]); say ("reads", open (secret, GENERIC_READ, OPEN_EXISTING)); say ("changes", open (secret, GENERIC_WRITE, OPEN_EXISTING)); say ("deletes", DeleteFileW (secret.c_str()) != 0); say ("creates", open (secret + L".new", GENERIC_WRITE, CREATE_NEW)); { WIN32_FIND_DATAW d; auto* h = FindFirstFileW (wide (argv[3]).c_str(), &d); say ("looks", h != INVALID_HANDLE_VALUE); }
    { STARTUPINFOW s { sizeof (s) }; PROCESS_INFORMATION p {}; std::wstring c (L"cmd.exe /c exit"); say ("starts", CreateProcessW (nullptr, c.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &s, &p) != 0); }
    { WSADATA w; bool could = false; if (WSAStartup (MAKEWORD (2, 2), &w) == 0) { const auto s = socket (AF_INET, SOCK_STREAM, 0); u_long on = 1; ioctlsocket (s, FIONBIO, &on); sockaddr_in a {}; a.sin_family = AF_INET; a.sin_port = htons ((u_short) atoi (argv[4])); inet_pton (AF_INET, "127.0.0.1", &a.sin_addr); connect (s, (sockaddr*) &a, sizeof (a)); fd_set f; FD_ZERO (&f); FD_SET (s, &f); timeval t { 2, 0 }; could = select (0, nullptr, &f, nullptr, &t) == 1; } say ("connects", could); }
    { char v[64]; say ("knows", GetEnvironmentVariableA ("YOSEGI_TEST_SECRET", v, 64) > 0); HKEY k; say ("registry", RegOpenKeyExW (HKEY_CURRENT_USER, L"Software", 0, KEY_WRITE, &k) == 0); auto* p = OpenProcess (PROCESS_VM_READ, FALSE, (DWORD) atoi (argv[5])); say ("neighbour", p != nullptr); }
    if (argc > 6) { size_t got = 0; for (; got < 6; ++got) if (! VirtualAlloc (nullptr, 1ull << 30, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) break; printf ("gigabytes=%d\n", (int) got); } fflush (stdout); return 0;
}
#else
/** The same with what Linux and macOS have. "registry" is a file of the system that everybody may read, and "neighbour" is the program that started this one. */
int prisoner (int argc, char** argv)
{
    auto say = [] (const char* what, bool could) { printf ("%s=%s\n", what, could ? "yes" : "no"); fflush (stdout); }; if (argc < 6) return 1; signal (SIGSYS, SIG_IGN);
    char some[8] {}; say ("given", ::read (3, some, 5) == 5 && std::memcmp (some, "given", 5) == 0); say ("writes", ::write (4, "done", 4) == 4); auto open = [] (const std::string& p, int how) { const int fd = ::open (p.c_str(), how, 0644); if (fd < 0) return false; ::close (fd); return true; };
    const std::string secret (argv[2]), dir (argv[3]); say ("reads", open (secret, O_RDONLY)); say ("changes", open (secret, O_WRONLY)); say ("deletes", ::unlink (secret.c_str()) == 0); say ("creates", open (secret + ".new", O_WRONLY | O_CREAT | O_EXCL)); { auto* d = opendir (dir.substr (0, dir.rfind ('/')).c_str()); say ("looks", d != nullptr && readdir (d) != nullptr); if (d) closedir (d); }
    { char* const a[] { const_cast<char*> ("sh"), const_cast<char*> ("-c"), const_cast<char*> ("exit 0"), nullptr }; char* const none[] { nullptr }; pid_t p = 0; int r = 1; say ("starts", posix_spawn (&p, "/bin/sh", nullptr, nullptr, a, none) == 0 && waitpid (p, &r, 0) == p && WIFEXITED (r) && WEXITSTATUS (r) == 0); }
    { const int s = socket (AF_INET, SOCK_STREAM, 0); sockaddr_in a {}; a.sin_family = AF_INET; a.sin_port = htons ((uint16_t) atoi (argv[4])); inet_pton (AF_INET, "127.0.0.1", &a.sin_addr); say ("connects", s >= 0 && connect (s, (sockaddr*) &a, sizeof (a)) == 0); }
    say ("knows", getenv ("YOSEGI_TEST_SECRET") != nullptr); say ("registry", open ("/etc/passwd", O_RDONLY)); say ("neighbour", ::kill (atoi (argv[5]), 0) == 0);
    if (argc > 6) { int got = 0; for (; got < 6; ++got) if (mmap (nullptr, 1ull << 30, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == MAP_FAILED) break; printf ("gigabytes=%d\n", got); } fflush (stdout); return 0;
}
#endif

namespace
{
File folder() { static const auto d = [] { const auto f = tempDir().getChildFile ("cage"); f.createDirectory(); return f; }(); return d; }
void ff (juce::StringArray a) { a.insert (0, toolPath ("ffmpeg")); for (auto* x : { "-y", "error", "-v" }) a.insert (1, x); runTool (a, {}); }
void that (bool ok, const char* what, const String& info, int line) { yosegi::test::check (ok, what, __FILE__, line, info.toStdString()); }
/** There is no cage, and somebody has allowed to go on without one. */
struct Open { Open() { Process::testFault = 4; isolation = Isolation::compatible; } ~Open() { Process::testFault = 0; isolation = Isolation::strict; } };
/** The cage goes wrong so many times, or always. */
struct Trouble { explicit Trouble (int times) { Process::testFaultFor = times; Process::testFault = 4; } ~Trouble() { Process::testFault = 0; Process::testFaultFor = -1; } };
String shown (const File& f) { juce::StringArray a { toolPath ("ffprobe"), "-v", "error", "-print_format", "json", "-show_format", "-show_streams" }; a.addArray (onlyFile (f)); auto l = juce::StringArray::fromLines (runMedia (a, {})); for (int i = l.size(); --i >= 0;) if (l[i].contains ("\"filename\"")) l.remove (i); return l.joinIntoString ("\n"); }
String whyNot (const std::function<void()>& f) { try { f(); return {}; } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } }
}

TEST ("cage: FFmpeg can work in it")
{
    String why; that (mediaCaged (&why), "in the cage", why, __LINE__); CHECK (ffmpegSupport().caged); { Open o; CHECK (! mediaCaged()); CHECK (ffmpegSupport().works && ! ffmpegSupport().caged); } CHECK (mediaCaged());
}
TEST ("cage: without it nothing runs, unless somebody has allowed that")
{
    const auto wav = folder().getChildFile ("strict.wav"), out = folder().getChildFile ("strict.flac"); ff ({ "-f", "lavfi", "-i", "sine=d=1", wav.getFullPathName() }); const juce::StringArray make { toolPath ("ffmpeg"), "-v", "error", "-y", "-i", wav.getFullPathName(), out.getFullPathName() }; const int temps = Folders::temporary().getNumberOfChildFiles (File::findFiles);
    auto kindOf = [&] { try { runMedia (make, {}); return (int) -1; } catch (const ToolFailure& e) { return (int) e.kind; } };
    // Windows makes no cage: nothing is started, nothing is written, and it is said why and what to do.
    { const Trouble t (-1); CHECK (kindOf() == ToolFailure::notIsolated && ! out.exists()); const auto trial = tryCage(); that (trial.state == CageTrial::failed && trial.why.isNotEmpty(), "that says nothing about FFmpeg", trial.why, __LINE__); const auto w = whyNot ([&] { probe (wav, {}); }); that (w.contains ("shut off from your other files just now") && w.contains ("Try again") && ! w.contains ("not a readable"), "said", w, __LINE__); const auto f = ffmpegSupport(); CHECK (f.works && ! f.caged && ! f.used); }
    // As soon as it does, everything goes on, because that was not remembered. One or two failures in a row are not even noticed.
    CHECK (kindOf() == -1 && out.existsAsFile()); out.deleteFile(); for (int times : { 1, 2 }) { const Trouble t (times); that (kindOf() == -1 && out.existsAsFile(), "a passing failure", String (times), __LINE__); out.deleteFile(); }
    // Whoever has allowed it gets the result without the cage as well, and it is known that there was none.
    { const Open o; CHECK (kindOf() == -1 && out.existsAsFile()); const auto f = ffmpegSupport(); CHECK (f.used && ! f.caged && f.why.isNotEmpty()); } out.deleteFile(); CHECK (ffmpegSupport().caged && ffmpegSupport().used); that (Folders::temporary().getNumberOfChildFiles (File::findFiles) <= temps, "no trial is left behind", String (Folders::temporary().getNumberOfChildFiles (File::findFiles)), __LINE__);
}
TEST ("cage: an FFmpeg that cannot work in it is told from one that could not be tried")
{
    // A program of that name which only starts and ends, as the small ones do that other installers put in a folder of their own.
    const auto d = folder().getChildFile ("others"); d.createDirectory(); const auto path = juce::SystemStats::getEnvironmentVariable ("PATH", {}); if (File::getSpecialLocation (File::currentExecutableFile).getSiblingFile (programFile ("ffmpeg")).exists() || Folders::home().getChildFile ("ffmpeg").getChildFile (programFile ("ffmpeg")).exists()) { printf ("     not tried: there is an FFmpeg that is always taken first\n"); return; }
    const auto wav = folder().getChildFile ("unfit.wav"); ff ({ "-f", "lavfi", "-i", "sine=d=1", wav.getFullPathName() }); for (auto* n : { "ffmpeg", "ffprobe" }) harmless().copyFileTo (d.getChildFile (programFile (n)));
    setEnv ("PATH", d.getFullPathName() + (onWindows ? ";" : ":") + path); const auto t = tryCage(); const auto w = whyNot ([&] { probe (wav, {}); }); setEnv ("PATH", path); that (t.state == CageTrial::unfit, "unfit", t.why, __LINE__); that (w.contains ("does not use it") && w.contains ("Set up extras"), "said", w, __LINE__); CHECK (tryCage().state == CageTrial::works); // the other one is judged by itself
}
TEST ("cage: work that is stopped leaves neither a program nor a file")
{
    const auto wav = folder().getChildFile ("long.wav"), out = folder().getChildFile ("long.mp3"); ff ({ "-f", "lavfi", "-i", "anoisesrc=d=900", wav.getFullPathName() }); 
    // Only those that this program has started. Others may be at work on the same computer.
    auto running = [] { return childrenNamed ("ff"); };
    const int temps = Folders::temporary().getNumberOfChildFiles (File::findFiles), before = running(); for (int turn = 0; turn < 3; ++turn) { int asked = 0; Job j; j.cancelled = [&] { return ++asked > 5 + turn * 7; }; ConvertSettings c; c.sound.format = "mp3"; const auto from = juce::Time::getMillisecondCounter(); const auto w = whyNot ([&] { convert (wav, c, out, true, j); }); const auto took = juce::Time::getMillisecondCounter() - from; that (w == "Cancelled" && took < 5000, "it stops", w + ", " + String (took) + " ms", __LINE__); } const int after = running(); that (after == 0 && before == 0, "no program", String (after) + " and before " + String (before), __LINE__); that (! out.exists() && Folders::temporary().getNumberOfChildFiles (File::findFiles) <= temps && folder().getNumberOfChildFiles (File::findFiles, "*.part;*.new*") == 0, "no file", String (Folders::temporary().getNumberOfChildFiles (File::findFiles)), __LINE__);
}
TEST ("cage: a program in it can use its files and nothing else")
{
    juce::StreamingSocket ear; CHECK (ear.createListener (0, "127.0.0.1")); const int port = ear.getBoundPort(); setEnv ("YOSEGI_TEST_SECRET", "x");
    const auto secret = folder().getChildFile ("secret.txt"), in = folder().getChildFile ("in.txt"), out = folder().getChildFile ("out.txt"); const auto self = File::getSpecialLocation (File::currentExecutableFile).getFullPathName();
    for (bool caged : { false, true })
    {
        if (caged && watchedBuild) { printf ("     not tried in the cage: with AddressSanitizer this program needs a library that lies beside the compiler\n"); continue; }
        secret.replaceWithText ("secret"); in.replaceWithText ("given"); File (secret.getFullPathName() + ".new").deleteFile(); Cage c; CHECK (c.read (in) == 3 && c.write (out, false) == 4); const juce::StringArray args { self, "child:prisoner", secret.getFullPathName(), folder().getChildFile ("*").getFullPathName(), String (port), String (ownId()) }; auto with = args; if (caged) with.add ("memory");
        Process p (with, caged ? &c : nullptr); that (p.started(), "started", p.detail(), __LINE__); c.close(); String said; char b[512]; for (int n; (n = p.read (b, 512, 20000)) > 0;) said += String (b, (size_t) n); const auto code = p.exitCode (10000); said = said.replace ("\r", "").trim().replace ("\n", " ");
        // Outside, all of this works. So the test would notice if it asked for something that nobody can do.
        const String right (caged ? onMac /* which has no limit for the memory of a program */ ? "given=yes writes=yes reads=no changes=no deletes=no creates=no looks=no starts=no connects=no knows=no registry=no neighbour=no gigabytes=6" : "given=yes writes=yes reads=no changes=no deletes=no creates=no looks=no starts=no connects=no knows=no registry=no neighbour=no gigabytes=3" : "given=no writes=no reads=yes changes=yes deletes=yes creates=yes looks=yes starts=yes connects=yes knows=yes registry=yes neighbour=yes");
        that (code == 0 && said == right, caged ? "in the cage" : "outside", said + ", " + String (code), __LINE__); if (caged) CHECK (secret.loadFileAsString() == "secret" && out.loadFileAsString() == "done");
    }
    ear.close(); setEnv ("YOSEGI_TEST_SECRET", ""); CHECK (Process ({ self, "child:prisoner" }, std::make_unique<Cage>().get()).started()); { Open o; const Cage c; const Process p ({ self, "child:prisoner" }, &c); CHECK (! p.started() && p.failure() == Process::Failure::notContained); }
}
TEST ("cage: a program starts in it with any number of files")
{
    // Each file gets a number of its own in there, and none of them may take that of something that is still needed on the way.
    const auto d = folder().getChildFile ("numbers"); d.createDirectory(); const auto tool = File (toolPath ("ffmpeg")); juce::StringArray wrong;
    for (int inputs = 0; inputs < 9; ++inputs) for (const bool out : { false, true })
    {
        Cage c; bool right = true; for (int i = 0; i < inputs; ++i) { const auto f = d.getChildFile (String (i)); f.replaceWithText ("x"); right = right && c.read (f) == i + 3; } if (out) right = right && c.write (d.getChildFile ("out"), false) == inputs + 3;
        Process p ({ tool.getFullPathName(), "-hide_banner", "-version" }, &c); if (! right || ! p.started() || p.exitCode (20000) != 0) wrong.add (String (inputs) + (out ? " and one to write: " : ": ") + p.detail());
    }
    that (wrong.isEmpty(), "with 0 to 8 files", wrong.joinIntoString ("; "), __LINE__);
}
TEST ("cage: every format is read and written as it is without it")
{
    const auto d = folder().getChildFile ("formats"); d.createDirectory(); const auto pic = d.getChildFile ("cover.png").getFullPathName(), src = d.getChildFile ("src.wav").getFullPathName(), six = d.getChildFile ("six.wav").getFullPathName();
    ff ({ "-f", "lavfi", "-i", "testsrc=s=320x240:d=1", "-frames:v", "1", pic }); ff ({ "-f", "lavfi", "-i", "aevalsrc='0.4*sin(2*PI*(200+400*t)*t)|0.3*sin(2*PI*330*t)':s=48000:d=2", "-c:a", "pcm_s24le", "-metadata", "title=Kayada", src }); ff ({ "-f", "lavfi", "-i", "aevalsrc='0.4*sin(2*PI*200*t)|0.3*sin(2*PI*330*t)|0.2*sin(2*PI*440*t)|0.1*sin(2*PI*50*t)|0.2*sin(2*PI*550*t)|0.2*sin(2*PI*660*t)':s=48000:d=2:c=5.1", six });
    // What Yosegi's own FFmpeg reads but does not write is made in another way, or was made before.
    struct Kind { const char* name; juce::StringArray how; }; const std::vector<Kind> kinds { { "a.mp3", { "-c:a", "libmp3lame", "-b:a", "192k" } }, { "a.wav", { "-c:a", "pcm_s16le" } }, { "f.wav", { "-c:a", "pcm_f32le" } }, { "a.flac", {} }, { "a.aac", { "-c:a", "aac" } }, { "a.m4a", { "-c:a", "aac" } }, { "alac.m4a", { "-c:a", "alac" } }, { "a.ogg", ffmpegWrites ("libvorbis") ? juce::StringArray { "-c:a", "libvorbis" } : juce::StringArray { "-c:a", "vorbis", "-strict", "-2" } }, { "a.opus", { "-c:a", "libopus" } }, { "a.aif", {} }, { "a.aiff", { "-c:a", "pcm_s24be" } }, { "a.wma", {} }, { "a.mp4", { "-c:a", "aac" } }, { "a.mov", { "-c:a", "pcm_s16le" } }, { "a.mkv", { "-c:a", "flac" } }, { "a.avi", { "-c:a", "libmp3lame" } }, { "a.webm", { "-c:a", "libopus" } } };
    std::atomic<size_t> at { 0 }; std::mutex m; juce::StringArray wrong; std::vector<std::thread> crew; const auto dir = d.getFullPathName();
    // Both ways one after the other for all kinds, because the switch is the same for the whole program.
    std::map<String, std::array<String, 2>> was; for (auto& k : kinds) for (int six_ : { 0, 1 }) { const String n = (six_ ? "six " : "") + String (k.name); juce::StringArray a { "-i", six_ ? six : src }; a.addArray (k.how); if (n.endsWith ("avi") || n.endsWith (".mp4") || n.endsWith ("mov") || n.endsWith ("mkv") || n.endsWith ("webm")) { const bool ready = n.endsWith ("webm") && ! ffmpegWrites ("libvpx"); a.insert (0, ready ? madeBefore().getFullPathName() : pic); a.insert (0, "-i"); if (! ready) { a.insert (0, "1"); a.insert (0, "-loop"); } a.addArray ({ "-t", "1" }); if (ready) a.addArray ({ "-c:v", "copy" }); else a.addArray ({ "-pix_fmt", "yuv420p" }); if (n.endsWith ("webm") && ! ready) a.addArray ({ "-c:v", "libvpx", "-deadline", "realtime" }); } a.add (d.getChildFile (n).getFullPathName()); try { ff (a); was[n]; } catch (const std::exception&) {} /* not every codec takes six channels */ }
    CHECK (was.size() > 25);
    for (int open : { 0, 1 }) { std::unique_ptr<Open> o; if (open) o = std::make_unique<Open>(); mediaCaged(); at = 0; crew.clear(); juce::StringArray names; for (auto& [n, _] : was) names.add (n); for (int t = 0; t < 3; ++t) crew.emplace_back ([&, names = juce::StringArray (names)] { for (size_t i; (i = at++) < (size_t) names.size();) { String r; const auto n = String (names[(int) i].toRawUTF8()); const File f (String::fromUTF8 (dir.toRawUTF8()) + File::getSeparatorString() + n); try { r = shown (f); const auto p = probe (f, {}); const File to (f.getFullPathName() + (open ? ".open.f32" : ".caged.f32")); const auto s = decode (f, p.info, 44100, to, {}, true); r << s.frames << " " << contentHash (to, {}); const auto x = extractOriginal (f, f.getParentDirectory(), {}); r << " " << x.getFileExtension() << " " << (x.hasFileExtension ("ogg;opus;mka") ? runTool ({ toolPath ("ffmpeg"), "-v", "error", "-i", x.getFullPathName(), "-f", "md5", "-" }, {}) : contentHash (x, {})); /* some files get a random number */ x.deleteFile(); } catch (const std::exception& e) { r << "FAILED " << String::fromUTF8 (e.what()).replace (open ? "open" : "caged", ""); } const std::lock_guard g (m); was[n][(size_t) open] = r; } }); for (auto& t : crew) t.join(); }
    int read_ = 0; for (auto& [n, r] : was) { read_ += ! r[0].contains ("FAILED"); if (r[0] != r[1]) wrong.add (n + ": " + r[0].substring (std::max (0, r[0].length() - 200)) + " <> " + r[1].substring (std::max (0, r[1].length() - 200))); if (r[0].contains ("FAILED")) wrong.add (n + " " + r[0].fromFirstOccurrenceOf ("FAILED", true, false)); } that (wrong.isEmpty() && read_ == (int) was.size(), "the same both ways", wrong.joinIntoString ("\n       "), __LINE__); printf ("     %d files of %d kinds\n", (int) was.size(), (int) kinds.size());
    // Everything that Yosegi writes, with tags and a picture from each kind of picture.
    const char* webp = "UklGRogBAABXRUJQVlA4IHwBAAAQCgCdASogABgAPu1eqE2ppKOiN/VYATAdiWwAnTKEcDeucQhqIYBdEf4vbzvEA5QD3xt0p/sHsAegB+oHpVeyr+sfowFMPCG6tzkZaoD/gJbD77QUd2cwAAD+9DKDbQQolHdlPZt1BoySEmNZIMYuMGA7BH9beoI73b+l3Z1fqgz1xdiJpKGEVf/8lW6DZ+YSVvjmBk36f/zhgQFzb13VAN+xMIoXAkvYVeqL+B+8HxB/kLWfHiveVAjBDb4ifgVytTvz+8vukcADyw88/TngVzDbPwK5hp8AB5IduKhgaz2LpqBFf2wrurXdVD9fQGhP2yfJR85SWpmaZcuhWnKqCCUo/+X3Qgfe8PzTr4VoueVJfYlsv+x8HFmX78k0lFksjB/T0Og4Rz2rR31cyUlsyYv93r/6budCa1WLohYdVIBg7OTie0fmFqH0vZKneGPmjPi2YxGf/71+ysoU6M5w97//o6R8qeYf/6uVzz2O2EkszTKXVPP/Mm0AAA==";
    for (const char* ext : { "jpg", "png", "webp", "bmp", "tiff", "gif" }) if (String (ext) == "webp" && ! ffmpegWrites ("libwebp")) { juce::MemoryOutputStream o; CHECK (juce::Base64::convertFromBase64 (o, webp) && d.getChildFile ("p.webp").replaceWithData (o.getData(), o.getDataSize())); } else try { ff ({ "-i", pic, d.getChildFile (String ("p.") + ext).getFullPathName() }); } catch (const std::exception&) { that (false, "a picture", ext, __LINE__); }
    juce::StringArray bad; auto made = [&] (const char* format, const String& picture, const char* tail) { ExportSettings s; s.format = format; s.sampleRate = 48000; s.bitDepth = 24; s.bitrate = 192; s.channels = 2; s.cover = picture; s.tags["title"] = "Kayada"; s.videoSize = "640x360"; if (s.format == "opus") s.bitDepth = 16; const auto p = PcmFile::open ({ d.getChildFile ("a.wav").getFullPathName(), 1, 2 }); const auto raw = d.getChildFile ("sound.f32"); if (! raw.existsAsFile()) ff ({ "-i", src, "-f", "f32le", raw.getFullPathName() }); const auto out = d.getChildFile (String ("made ") + tail).withFileExtension (yosegi::format (s.format).ext); const auto r = encode ({ raw.getFullPathName(), raw.getSize() / 8, 2 }, 48000, s, out, {}, true); return r.file; };
    for (const char* format : { "wav", "flac", "mp3", "aac", "opus", "mp4" }) for (const char* ext : { "jpg", "png", "webp", "bmp", "tiff", "gif" }) { if (String (format) == "wav" && String (ext) != "jpg") continue; const auto p = d.getChildFile (String ("p.") + ext).getFullPathName(); String h[2]; for (int open : { 0, 1 }) { std::unique_ptr<Open> o; if (open) o = std::make_unique<Open>(); try { const auto f = made (format, p, open ? "open" : "caged"); h[open] = f.hasFileExtension ("opus") ? shown (f) + runTool ({ toolPath ("ffmpeg"), "-v", "error", "-i", f.getFullPathName(), "-f", "md5", "-" }, {}) : contentHash (f, {}); if (String (format) == "aac" || String (format) == "mp4") { juce::MemoryBlock b; f.loadFileAsData (b); const std::string_view v (static_cast<const char*> (b.getData()), b.getSize()); if (v.find ("moov") > v.find ("mdat")) bad.add (String (format) + ": the index is at the end"); } } catch (const std::exception& e) { h[open] = "FAILED " + String::fromUTF8 (e.what()); } } if (h[0] != h[1] || h[0].contains ("FAILED")) bad.add (String (format) + " " + ext + ": " + h[0] + " <> " + h[1]); }
    that (bad.isEmpty(), "written the same both ways", bad.joinIntoString ("\n       "), __LINE__);
}
TEST ("cage: what goes wrong is still said")
{
    for (bool open : { false, true })
    {
    std::unique_ptr<Open> o; if (open) o = std::make_unique<Open>(); const auto d = folder().getChildFile (open ? "wrong" : "wrong in the cage"); d.createDirectory(); const auto no = d.getChildFile ("noise.mp3"); juce::MemoryBlock b (50000); juce::Random r (3); r.fillBitsRandomly (b.getData(), b.getSize()); no.replaceWithData (b.getData(), b.getSize()); auto w = whyNot ([&] { probe (no, {}); }); that (w == "noise.mp3 is not a readable media file", "no recording", w, __LINE__);
    const auto wav = d.getChildFile ("in use.wav"); ff ({ "-f", "lavfi", "-i", "sine=d=1", wav.getFullPathName() }); if (onWindows) /* nobody can hold a file like that elsewhere */ { { const HeldFile h (wav, false); w = whyNot ([&] { probe (wav, {}); }); } that (w.contains ("in use.wav cannot be read") && w.length() > 30, "held by somebody", w, __LINE__); } w = whyNot ([&] { runMedia ({ toolPath ("ffmpeg"), "-v", "error", "-i", wav.getFullPathName(), "-af", "nothing", d.getChildFile ("x.wav").getFullPathName() }, {}); }); that (w.isNotEmpty() && ! w.contains ("fd:"), "FFmpeg's own words", w, __LINE__); w = whyNot ([&] { runMedia ({ toolPath ("ffmpeg"), "-v", "error", "-i", wav.getFullPathName(), d.getChildFile ("not there").getChildFile ("x.wav").getFullPathName() }, {}); }); that (w.startsWith ("Could not write"), "no such folder", w, __LINE__);
    // A list of other files is no recording, whatever it calls itself.
    const auto list = d.getChildFile ("list.wav"); list.replaceWithText ("#EXTM3U\n#EXTINF:1,\n" + wav.getFullPathName() + "\n"); w = whyNot ([&] { probe (list, {}); }); that (w.contains ("not a readable media file"), "a list", w, __LINE__);
    }
}
TEST ("cage: artwork that is larger than what FFmpeg looks at")
{
    const auto d = folder(); const auto pic = d.getChildFile ("huge.bmp"), song = d.getChildFile ("huge cover.mp3"); ff ({ "-f", "lavfi", "-i", "testsrc2=s=1800x1800:d=1", "-frames:v", "1", "-pix_fmt", "bgr24", pic.getFullPathName() }); const auto png = d.getChildFile ("huge.png"); { /* noise, so that no FFmpeg can make it small */ const auto raw = d.getChildFile ("huge.rgb"); juce::MemoryBlock b (1500 * 1500 * 3); juce::Random r (7); r.fillBitsRandomly (b.getData(), b.getSize()); CHECK (raw.replaceWithData (b.getData(), b.getSize())); ff ({ "-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", "1500x1500", "-i", raw.getFullPathName(), "-frames:v", "1", png.getFullPathName() }); } ff ({ "-f", "lavfi", "-i", "sine=d=2", "-i", png.getFullPathName(), "-map", "0", "-map", "1", "-c:v", "png", "-disposition:v", "attached_pic", song.getFullPathName() }); that (song.getSize() > 5000000, "large", String (song.getSize()), __LINE__);
    const auto p = probe (song, {}); CHECK (p.info.codec == "mp3" && p.cover >= 0); CHECK_NEAR (p.info.duration, 2, 0.1);
}
TEST ("cage: a video with a very large cover fits into the memory that FFmpeg gets")
{
    const auto d = folder(); const auto pic = d.getChildFile ("large.png"); ff ({ "-f", "lavfi", "-i", "testsrc2=s=9000x7000", "-frames:v", "1", pic.getFullPathName() }); const auto sound = makeSource (SR * 12, 2, tone (440)); ExportSettings s; s.format = "mp4"; s.sampleRate = SR; s.bitrate = 192; s.channels = 2; s.cover = pic.getFullPathName(); s.videoSize = "3840x2160"; const auto out = d.getChildFile ("large.mp4"); const auto r = encode (sound, SR, s, out, {}); const auto p = probe (out, {}); CHECK_NEAR (r.info.duration, 12, 0.1); CHECK (p.video && out.getSize() > 100000);
}
