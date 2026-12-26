#include "Helpers.h"
#include "core/Media.h"
#include "core/System.h"
#include <thread>
#include <windows.h>

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** What several programs do to the same files, and what is left when one of them is ended. Each of them is this program, started again with child: as its first argument. */
namespace
{
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
File folder (const char* name) { auto d = tempDir().getChildFile (name); d.deleteRecursively(); d.createDirectory(); return d; }
juce::uint32 now() { return juce::Time::getMillisecondCounter(); }
/** A text that says of itself whether it is whole. */
String page (int who, int turn, int size) { const auto body = String (who) + "|" + String (turn) + "|" + String::repeatedString (String::charToString ((juce::juce_wchar) ('a' + (who * 7 + turn) % 26)), size); return body + "|" + cacheKey (body); }
bool whole (const String& t) { return t.containsChar ('|') && t.fromLastOccurrenceOf ("|", false, false) == cacheKey (t.upToLastOccurrenceOf ("|", false, false)); }
/** Another program that is not in the group of this one, so that it can be ended the hard way. */
struct Child
{
    PROCESS_INFORMATION p {}; explicit Child (const juce::StringArray& args) { String line ("\"" + File::getSpecialLocation (File::currentExecutableFile).getFullPathName() + "\""); for (auto& a : args) line << " \"" << a << "\""; std::vector<wchar_t> t (line.toWideCharPointer(), line.toWideCharPointer() + wcslen (line.toWideCharPointer()) + 1); STARTUPINFOW s {}; s.cb = sizeof (s); if (! CreateProcessW (nullptr, t.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &s, &p)) throw std::runtime_error ("no child"); }
    ~Child() { TerminateProcess (p.hProcess, 9); WaitForSingleObject (p.hProcess, 5000); CloseHandle (p.hThread); CloseHandle (p.hProcess); }
    int wait (int ms = 60000) { if (WaitForSingleObject (p.hProcess, (DWORD) ms) != WAIT_OBJECT_0) return -1; DWORD c = 0; GetExitCodeProcess (p.hProcess, &c); return (int) c; } void end() { TerminateProcess (p.hProcess, 9); WaitForSingleObject (p.hProcess, 5000); }
};
bool alive (int id) { auto* h = OpenProcess (SYNCHRONIZE, FALSE, (DWORD) id); if (! h) return false; const bool on = WaitForSingleObject (h, 0) != WAIT_OBJECT_0; CloseHandle (h); return on; }
String windows (const char* path) { return File::getSpecialLocation (File::windowsSystemDirectory).getChildFile (path).getFullPathName(); }
}

int child (const juce::StringArray& a)
{
    const File f (a[1]); const auto bak = f.getSiblingFile (f.getFileName() + ".bak"); const int who = a[2].getIntValue(), turns = a[3].getIntValue();
    if (a[0] == "child:save") { int bad = 0; for (int i = 0; i < turns; ++i) if (const auto r = writeSafely (f, page (who, i, 60000 + who * 1000), bak, 40); ! r.ok || ! r.backup) { ++bad; f.getSiblingFile ("said " + String (who) + ".txt").appendText (String (i) + ": " + (r.ok ? "no backup" : r.problem) + "\n"); } return bad; }
    // Counts in the file: reads it, adds one, and saves only if it is still what was read.
    if (a[0] == "child:count") { for (int i = 0; i < turns; ++i) for (;;) { const auto was = contentHash (f, {}); const auto text = f.loadFileAsString(); const auto r = writeSafely (f, String (text.getIntValue() + 1) + " " + String::repeatedString ("x", 5000), {}, 40, { Expected::content, was }); if (r.ok) break; if (! r.conflict) return 100; } return 0; }
    // The way it was before: looked at first, and then saved.
    if (a[0] == "child:countbefore") { for (int i = 0; i < turns; ++i) for (;;) { const auto was = contentHash (f, {}); const auto text = f.loadFileAsString(); if (contentHash (f, {}) != was) continue; if (writeSafely (f, String (text.getIntValue() + 1) + " " + String::repeatedString ("x", 5000), {}, 40).ok) break; } return 0; }
    if (a[0] == "child:forever") for (int i = 0;; ++i) writeSafely (f, page (who, i, 400000), bak, 40);
    // Starts a program that starts another, says which they are, and then hangs.
    if (a[0] == "child:tools") { Process p ({ windows ("cmd.exe"), "/c", "ping -n 90 127.0.0.1" }); const auto t = now(); while (p.members() < 2 && now() - t < 5000) juce::Thread::sleep (5); juce::StringArray ids; for (int id : p.ids()) ids.add (String (id)); f.replaceWithText (ids.joinIntoString (" ")); juce::Thread::sleep (60000); return 0; }
    if (a[0] == "child:lock") { const SaveLock l (f, 1000); if (! l.handle) return 5; f.getSiblingFile ("locked").create(); juce::Thread::sleep (turns); return 0; }
    // Imports a recording into the cache that YOSEGI_HOME names, and writes down what went wrong.
    if (a[0] == "child:import") { String said ("nothing"); try { importMedia (f, SR, {}); } catch (const std::exception& e) { said = String::fromUTF8 (e.what()); } f.getSiblingFile ("import said.txt").replaceWithText (said); return 0; }
    // Has little memory, may start nobody, and has one handle. Says over that what it could do all the same.
    if (a[0] == "child:limits") { auto handle = [&] (int i) { return reinterpret_cast<HANDLE> ((uintptr_t) a[i].getLargeIntValue()); }; std::cout << String::repeatedString ("nobody reads this ", 20000) << std::endl; String said; if (auto* m = VirtualAlloc (nullptr, 400 << 20, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) { said << "memory "; VirtualFree (m, 0, MEM_RELEASE); } if (auto* m = VirtualAlloc (nullptr, 50 << 20, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) { said << "little "; VirtualFree (m, 0, MEM_RELEASE); } try { Child c ({ "child:none" }); said << "program "; } catch (const std::exception&) {} if (DWORD flags = 0; GetHandleInformation (handle (2), &flags)) said << "handle "; DWORD n = 0; WriteFile (handle (1), said.toRawUTF8(), (DWORD) said.getNumBytesAsUTF8(), &n, nullptr); juce::Thread::sleep (60000); return 0; }
    return 77;
}
TEST ("processes: one with limits has only what it was given")
{
    SECURITY_ATTRIBUTES open { sizeof (open), nullptr, TRUE }; HANDLE from = nullptr, to = nullptr; CHECK (CreatePipe (&from, &to, &open, 0) != FALSE); auto* other = CreateEventW (&open, TRUE, FALSE, nullptr); auto number = [] (HANDLE h) { return String ((juce::int64) reinterpret_cast<uintptr_t> (h)); }; ProcessNeeds needs; needs.handles = { to }; needs.memory = watchedBuild ? 0 : 300 << 20; /* a watched one needs more for itself */ needs.alone = true;
    std::unique_ptr<Process> p = std::make_unique<Process> (juce::StringArray { File::getSpecialLocation (File::currentExecutableFile).getFullPathName(), "child:limits", number (to), number (other) }, needs); CloseHandle (to); CHECK (p->started() && p->handle() != nullptr && p->members() == 1); char text[200] {}; DWORD n = 0; CHECK (ReadFile (from, text, 199, &n, nullptr) != FALSE); that (String (text) == (watchedBuild ? "memory little " : "little "), "it could only do little", text, __LINE__); const int id = p->ids().empty() ? 0 : p->ids()[0]; CHECK (alive (id)); p.reset(); CHECK (! alive (id)); CloseHandle (from); CloseHandle (other);
}

TEST ("processes: nobody's change is lost when several count in one file")
{
    const auto d = folder ("counting"); const auto f = d.getChildFile ("song.yosegi"); f.replaceWithText ("0 "); std::vector<std::unique_ptr<Child>> all; const auto t = now(); for (int i = 0; i < 6; ++i) all.push_back (std::make_unique<Child> (juce::StringArray { "child:count", f.getFullPathName(), String (i), "15" })); bool fine = true; for (auto& c : all) fine &= c->wait() == 0; const int n = f.loadFileAsString().getIntValue(); that (fine && n == 90, "six programs with fifteen turns each", String (n) + " of 90, " + String (now() - t) + " ms", __LINE__); that (d.getNumberOfChildFiles (File::findFiles) == 1, "nothing is left over", {}, __LINE__);
}
TEST ("processes: one that is ended while it saves leaves a whole file")
{
    const auto d = folder ("ended"); const auto f = d.getChildFile ("song.yosegi"), bak = d.getChildFile ("song.yosegi.bak"); f.replaceWithText (page (0, 0, 1000)); juce::Random r (4); int changed = 0; String last; juce::StringArray said;
    for (int i = 0; i < 25; ++i) { { Child c ({ "child:forever", f.getFullPathName(), String (i % 5), "0" }); Sleep ((DWORD) (120 + r.nextInt (120))); c.end(); } const auto text = f.loadFileAsString(); if (! whole (text)) said.add (String (i) + ": the file, " + String (text.length()) + (f.existsAsFile() ? " letters" : " (not there)")); if (bak.existsAsFile() && ! whole (bak.loadFileAsString())) said.add (String (i) + ": the one before"); changed += text != last; last = text; if (const auto w = writeSafely (f, page (9, i, 2000), bak, 5); ! w.ok || ! w.backup) said.add (String (i) + ": the next save, " + w.problem + (w.backup ? "" : " no backup")); } // the next one can save at once, whatever the one before held
    that (said.isEmpty() && changed > 15, "whole after every end", said.joinIntoString ("; ") + ", " + String (changed) + " of 25 had saved", __LINE__);
    // What the ended ones left lies beside the file until it is an hour old.
    const auto left = d.findChildFiles (File::findFiles, false, "*"); juce::StringArray names; for (auto& p : left) names.add (p.getFileName()); for (auto& p : left) p.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::hours (2)); CHECK (writeSafely (f, page (1, 1, 10), bak).ok); that (d.getNumberOfChildFiles (File::findFiles) == 2, "cleared away", names.joinIntoString (" ").substring (0, 700) + " -> " + String (d.getNumberOfChildFiles (File::findFiles)) + " files", __LINE__);
}
TEST ("processes: many that save at once wait for each other")
{
    const auto d = folder ("saving at once"); const auto f = d.getChildFile ("song.yosegi"); std::vector<std::unique_ptr<Child>> all; for (int i = 0; i < 5; ++i) all.push_back (std::make_unique<Child> (juce::StringArray { "child:save", f.getFullPathName(), String (i), "8" })); int bad = 0, seen = 0, torn = 0; std::atomic<bool> done { false }; std::thread reader ([&] { while (! done) { juce::MemoryBlock m; if (readWhole (f, m, 1 << 24) == 0) { const auto t = m.toString(); ++seen; if (! whole (t)) { ++torn; } } juce::Thread::sleep (1); } }); for (auto& c : all) bad += c->wait() != 0; done = true; reader.join(); String said; for (auto& x : d.findChildFiles (File::findFiles, false, "said*")) said << x.loadFileAsString(); that (bad == 0 && torn == 0 && seen > 10 && whole (f.loadFileAsString()) && whole (d.getChildFile ("song.yosegi.bak").loadFileAsString()), "whole at every moment", String (torn) + " torn of " + String (seen) + "; " + said, __LINE__);
    // A lock that another program holds is waited for, and then said. One that was only left behind keeps nobody out.
    Child c ({ "child:lock", f.getFullPathName(), "0", "1500" }); const auto t = now(); while (! d.getChildFile ("locked").exists() && now() - t < 5000) Sleep (5); { const auto r = writeSafely (f, "x", {}, 1); that (! r.ok && r.problem.contains ("Another program"), "held", r.problem, __LINE__); } CHECK (writeSafely (f, "x", {}, 5).ok); c.wait(); d.getChildFile ("~song.yosegi.lock").replaceWithText ("left"); CHECK (writeSafely (f, "y", {}, 1).ok);
}
TEST ("processes: what somebody else saved is noticed and kept")
{
    const auto d = folder ("others"); const auto f = d.getChildFile ("song.yosegi"), bak = d.getChildFile ("song.yosegi.bak"); const auto first = writeSafely (f, "mine", bak, 1, { Expected::nothing, {} }); CHECK (first.ok && first.hash == contentHash (f, {})); { const auto r = writeSafely (f, "again", bak, 1, { Expected::nothing, {} }); CHECK (! r.ok && r.conflict && f.loadFileAsString() == "mine"); } f.replaceWithText ("theirs"); { const auto r = writeSafely (f, "mine too", bak, 1, { Expected::content, first.hash }); CHECK (! r.ok && r.conflict && f.loadFileAsString() == "theirs" && ! bak.exists()); }
    { const auto r = writeSafely (f, "mine too", bak, 1, { Expected::content, first.hash }, true); CHECK (r.ok && f.loadFileAsString() == "mine too" && r.other.getFileName() == "song (other version).yosegi" && r.other.loadFileAsString() == "theirs" && bak.loadFileAsString() == "theirs"); } f.deleteFile(); CHECK (writeSafely (f, "back", bak, 1, { Expected::content, first.hash }).ok); // one that is gone is made again
    // Somebody who is writing into it right now is waited for. Nobody can begin to while it is replaced.
    { auto* h = CreateFileW (f.getFullPathName().toWideCharPointer(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); const auto r = writeSafely (f, "z", bak, 2); that (! r.ok && r.problem.contains ("Another program"), "being written", r.problem, __LINE__); CloseHandle (h); } { const FileGuard g (f); auto* h = CreateFileW (f.getFullPathName().toWideCharPointer(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); CHECK (g.handle && h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION && f.loadFileAsString() == "back"); } CHECK (writeSafely (f, "z", bak, 2).ok);
}
TEST ("processes: tools end with the program that started them")
{
    const auto d = folder ("orphans"); const auto f = d.getChildFile ("ids.txt"); std::vector<int> ids; { Child c ({ "child:tools", f.getFullPathName(), "0", "0" }); const auto t = now(); while (f.loadFileAsString().isEmpty() && now() - t < 10000) Sleep (10); for (auto& s : juce::StringArray::fromTokens (f.loadFileAsString(), " ", {})) ids.push_back (s.getIntValue()); int up = 0; for (int id : ids) up += alive (id); that (ids.size() >= 2 && up == (int) ids.size(), "they run", String (up), __LINE__); c.end(); }
    const auto t = now(); int up = 1; while (up && now() - t < 3000) { up = 0; for (int id : ids) up += alive (id); Sleep (5); } that (up == 0, "none is left", String (up), __LINE__);
}
TEST ("processes: nothing is started that cannot be ended")
{
    for (int fault : { 1, 2, 3 }) { Process::testFault = fault; const auto mark = folder ("contained").getChildFile ("ran.txt"); { Process p ({ windows ("cmd.exe"), "/c", "echo x > \"" + mark.getFullPathName() + "\"" }); that (! p.started() && p.failure() == Process::Failure::notContained, "refused", String (fault), __LINE__); } auto kind = ToolFailure::failed; String said; try { runTool ({ windows ("cmd.exe"), "/c", "echo x > \"" + mark.getFullPathName() + "\"" }, {}); } catch (const ToolFailure& e) { kind = e.kind; said = e.what(); } Process::testFault = 0; Sleep (100); that (kind == ToolFailure::notContained && said.contains ("under control") && ! mark.exists(), "it never ran", String (fault) + " " + said, __LINE__); }
    CHECK (Process ({ "C:\\nowhere.exe" }).failure() == Process::Failure::notFound); { const auto text = folder ("contained").getChildFile ("no.exe"); text.replaceWithText ("not a program"); CHECK (Process ({ text.getFullPathName() }).failure() == Process::Failure::notStarted); }
    // One that crashes is over at once, and does not open a window that waits.
    { const auto t = now(); Process p ({ windows ("WindowsPowerShell\\v1.0\\powershell.exe"), "-NoProfile", "-Command", "[Environment]::FailFast('gone')" }); char b[4096]; while (p.read (b, sizeof (b), 50) >= 0 && now() - t < 15000) {} that (p.exitCode (0) != 0 && now() - t < 14000, "a crash", String (now() - t) + " ms", __LINE__); }
}
TEST ("processes: limits that belong to one call")
{
    auto kindOf = [] (const juce::StringArray& a, const Job& j, const ToolLimits& l, const std::function<void (const String&)>& f = {}) { try { runTool (a, j, f, l); } catch (const ToolFailure& e) { return e.kind; } return ToolFailure::failed; }; const String cmd = windows ("cmd.exe");
    // One that talks on and on still has an end, and what it says does not pile up when every line was already read.
    { int64 lines = 0; const auto t = now(); const auto k = kindOf ({ cmd, "/c", "for /l %i in (1,1,100000000) do @echo a line that says something new %i" }, {}, { 0, 5 } /* long enough for a busy computer to start it */, [&] (const String&) { ++lines; }); that (k == ToolFailure::tooLong && now() - t < 7000 && lines > 1000, "too long", String (now() - t) + " ms, " + String (lines) + " lines", __LINE__); }
    { const auto t = now(); const auto k = kindOf ({ cmd, "/c", "ping -n 30 127.0.0.1 >nul" }, {}, { 1, 0 }); that (k == ToolFailure::silent && now() - t < 4000, "silent", String (now() - t), __LINE__); }
    // Time in which it was paused does not count.
    { const auto t = now(); Job j; j.paused = [t] { const auto ms = now() - t; return ms > 200 && ms < 2700; }; const auto text = runTool ({ cmd, "/c", "for /l %i in (1,1,4) do @(echo line %i& ping -n 2 127.0.0.1 >nul)" }, j, {}, { 0, 6 }); that (text.contains ("line 4") && now() - t > 6100, "paused", String (now() - t) + " ms", __LINE__); }
    // One line without an end is cut into pieces, and the text that comes back is the end of it.
    { size_t longest = 0; const auto text = runTool ({ windows ("WindowsPowerShell\\v1.0\\powershell.exe"), "-NoProfile", "-Command", "$s = 'x' * 3000000; [Console]::Write($s); [Console]::Write('END')" }, {}, [&] (const String& l) { longest = std::max (longest, l.getNumBytesAsUTF8()); }); that (longest <= (1 << 20) + 1 && text.endsWith ("END") && text.length() < 1 << 19, "a line without an end", String ((int) longest) + ", " + String (text.length()), __LINE__); }
}
