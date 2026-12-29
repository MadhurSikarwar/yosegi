#include "Helpers.h"
#include "core/Media.h"
#include "core/System.h"
#include <thread>
#if JUCE_WINDOWS
 #include <windows.h>
#else
 #include <sched.h>
 #include <sys/mman.h>
 #include <sys/resource.h>
 #include <sys/stat.h>
#endif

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
/** One that crashes, and one that writes three million letters without an end of the line. */
#if JUCE_WINDOWS
juce::StringArray power (const char* what) { return { File::getSpecialLocation (File::windowsSystemDirectory).getChildFile ("WindowsPowerShell\\v1.0\\powershell.exe").getFullPathName(), "-NoProfile", "-Command", what }; }
juce::StringArray crasher() { return power ("[Environment]::FailFast('gone')"); } juce::StringArray longLine() { return power ("$s = 'x' * 3000000; [Console]::Write($s); [Console]::Write('END')"); }
#else
juce::StringArray crasher() { return shell ({}, "kill -SEGV $$"); } juce::StringArray longLine() { return shell ({}, "head -c 3000000 /dev/zero | tr '\\0' x; printf END"); }
#endif

/** Says that one side has saved as often as it was asked to, and tells whether both have. Each side goes on until then, so that neither runs out of turns because the computer is slow. */
struct BothSaved
{
    File mine, other; int wanted; juce::uint32 end;
    BothSaved (const File& f, const char* me, const char* them, int saves, int mostMs) : mine (f.getSiblingFile (String (me) + " is done")), other (f.getSiblingFile (String (them) + " is done")), wanted (saves), end (now() + (juce::uint32) mostMs) {}
    /** True while there is still something to do. The time only keeps a side that never gets a turn from going on for ever. */
    bool goOn (int saved)
    {
        if (saved >= wanted && ! mine.exists()) mine.create();
        return now() < end && ! (saved >= wanted && other.exists());
    }
};

/** The first word of the file, which says which version it is. While somebody saves, there may be no file for a moment, and a slow computer needs long for that. So it is looked for until it is there. */
String versionIn (const File& f)
{
    for (const auto start = now(); now() - start < 10000;)
        if (juce::MemoryBlock b; readWhole (f, b, 1 << 24) == 0 && ! b.isEmpty()) return b.toString().upToFirstOccurrenceOf (" ", false, false);
    return "nothing";
}

/** How a stranger saves, and how long it rests after that. Over a network everybody needs longer, so there it leaves longer pauses. */
enum Stranger { writesInto, putsAnother, writesIntoSlowly, putsAnotherSlowly };
int restOf (int how, juce::Random& r)
{
    switch (how)
    {
        case writesInto:  return r.nextInt (40);
        case putsAnother: return r.nextInt (60);
        case putsAnotherSlowly: return 200 + r.nextInt (300);
        default: return 700 + r.nextInt (700);
    }
}

/** Somebody who knows nothing of Yosegi and saves the same file. Says what was there right before, and what it wrote. */
int stranger (const File& f, int how, int saves, int mostMs)
{
    juce::Random r (juce::Time::getHighResolutionTicks()); BothSaved both (f, "stranger", "saver", saves, mostMs); String said; int saved = 0;
    for (int i = 0; both.goOn (saved); ++i)
    {
        const auto mine = "S" + String (i) + String::repeatedString (" x", 3000); const auto was = versionIn (f); bool ok = false;
        if (how == writesInto || how == writesIntoSlowly) ok = writeInto (f, mine);
        else { const auto t = f.getSiblingFile ("stranger.tmp"); t.replaceWithText (mine, false, false, "\n"); ok = moveOver (t, f, 1) == 0; }
        if (ok) { ++saved; said << "S" << i << " after " << was << "\n"; } else said << "not S" << i << "\n";
        juce::Thread::sleep (restOf (how, r));
    }
    f.getSiblingFile ("stranger.txt").replaceWithText (said);
    return 0;
}

/** Yosegi, saving only what is still as it was read. Says which version it replaced. */
int saver (const File& f, const File& bak, int who, int saves, int mostMs)
{
    BothSaved both (f, "saver", "stranger", saves, mostMs); String said; int n = 0;
    while (both.goOn (n))
    {
        juce::MemoryBlock b;
        if (readWhole (f, b, 1 << 24) != 0 || b.isEmpty()) continue;
        const auto was = b.toString().upToFirstOccurrenceOf (" ", false, false), mine = "Y" + String (who) + "." + String (n) + String::repeatedString (" y", 3000);
        const auto w = writeSafely (f, mine, bak, 3, { Expected::content, contentHash (b) });
        if (w.ok) said << "Y" << who << "." << n++ << " after " << was << "\n";
        else said << "not Y" << who << "." << n << ", it saw " << was << ": " << w.problem << (w.conflict ? " (conflict)" : "") << (w.survivor != File() ? ", survivor " + w.survivor.getFileName() : String()) << "\n";
        for (auto& k : w.kept) said << "    kept " << k.getFileName() << ": " << versionIn (k) << "\n";
    }
    f.getSiblingFile ("saver" + String (who) + ".txt").replaceWithText (said);
    return n > 0 ? 0 : 3;
}
}

int child (const juce::StringArray& a)
{
    const File f (a[1]); const auto bak = f.getSiblingFile (f.getFileName() + ".bak"); const int who = a[2].getIntValue(), turns = a[3].getIntValue();
    if (a[0] == "child:save") { int bad = 0; for (int i = 0; i < turns; ++i) if (const auto r = writeSafely (f, page (who, i, 60000 + who * 1000), bak, 40); ! r.ok || ! r.backup) { ++bad; f.getSiblingFile ("said " + String (who) + ".txt").appendText (String (i) + ": " + (r.ok ? "no backup" : r.problem) + "\n"); } return bad; }
    // Counts in the file: reads it, adds one, and saves only if it is still what was read.
    if (a[0] == "child:count") { for (int i = 0; i < turns; ++i) for (;;) { putBack (f); String was; try { was = contentHash (f, {}); } catch (const std::exception&) { continue; } /* somebody is saving it */ const auto text = f.loadFileAsString(); const auto r = writeSafely (f, String (text.getIntValue() + 1) + " " + String::repeatedString ("x", 5000), {}, 40, { Expected::content, was }); if (r.ok) break; if (! r.conflict) return 100; } return 0; }
    // The way it was before: looked at first, and then saved.
    if (a[0] == "child:countbefore") { for (int i = 0; i < turns; ++i) for (;;) { const auto was = contentHash (f, {}); const auto text = f.loadFileAsString(); if (contentHash (f, {}) != was) continue; if (writeSafely (f, String (text.getIntValue() + 1) + " " + String::repeatedString ("x", 5000), {}, 40).ok) break; } return 0; }
    if (a[0] == "child:foreverseen") for (int i = 0;; ++i) writeSafely (f, page (who, i, 400000), bak, 40, { Expected::content, contentHash (f, {}) });
    if (a[0] == "child:forever") for (int i = 0;; ++i) writeSafely (f, page (who, i, 400000), bak, 40);
    // Starts a program that starts another, says which they are, and then hangs.
    if (a[0] == "child:tools") { Process p (talker (90)); const auto t = now(); while (p.members() < 2 && now() - t < 5000) juce::Thread::sleep (5); juce::StringArray ids; for (int id : p.ids()) ids.add (String (id)); f.replaceWithText (ids.joinIntoString (" ")); juce::Thread::sleep (60000); return 0; }
    if (a[0] == "child:lock") { const SaveLock l (f, 1000); if (! l.handle) return 5; f.getSiblingFile ("locked").create(); juce::Thread::sleep (turns); return 0; }
    // Another program and Yosegi, saving the same file. The third number is how often each has to save, and the fourth how long it may take at most.
    if (a[0] == "child:stranger") return stranger (f, who, turns, a[4].getIntValue());
    if (a[0] == "child:saver") return saver (f, bak, who, turns, a[4].getIntValue());
    // Saves once and ends itself at a certain step of it: who is the step, and turns says how it is replaced: in one step (0), in two (1), or in two because the drive knows no other way (2).
    if (a[0] == "child:stopat") { testStopAt = who; testOldDrive = turns == 2; const Expected e { turns == 1 ? Expected::content : Expected::anything, turns == 1 ? contentHash (f, {}) : String() }; return writeSafely (f, page (1, 1, 50000), bak, 3, e).ok ? 0 : 1; }
    // Imports a recording into the cache that YOSEGI_HOME names, and writes down what went wrong.
    if (a[0] == "child:import") { String said ("nothing"); try { importMedia (f, SR, {}); } catch (const std::exception& e) { said = String::fromUTF8 (e.what()); } f.getSiblingFile ("import said.txt").replaceWithText (said); return 0; }
    // Has little memory, may start nobody, and has one handle. Says over that what it could do all the same, and signals the event whose number it was told. Whether that event has the number here as well only shows at the other end: something of its own may have the same one.
    if (a[0] == "child:limits")
    {
        std::cout << String::repeatedString ("nobody reads this ", 20000) << std::endl; String said; auto room = [] (size_t mb)
        {
           #if JUCE_WINDOWS
            auto* m = VirtualAlloc (nullptr, mb << 20, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (m) VirtualFree (m, 0, MEM_RELEASE); return m != nullptr;
           #else
            auto* m = mmap (nullptr, mb << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (m != MAP_FAILED) munmap (m, mb << 20); return m != MAP_FAILED;
           #endif
        };
        if (room (400)) said << "memory "; if (room (50)) said << "little "; if (onWindows) try { Child c ({ "child:none" }); said << "program "; } catch (const std::exception&) {}
        os::give (os::named (a[2])); os::put (os::named (a[1]), said.toRawUTF8(), said.getNumBytesAsUTF8()); juce::Thread::sleep (60000); return 0;
    }
    return 77;
}
TEST ("processes: one with limits has only what it was given")
{
    // Once without the event, and once with it, so that it is certain that it would be noticed.
    for (const bool given : { false, true })
    {
        const auto pipe = os::pipeFromThere (1 << 16); const auto event = os::signalFromThere(); CHECK (pipe.here && pipe.there && event.here && event.there);
        ProcessNeeds needs; needs.handles = { pipe.there }; if (given) needs.handles.push_back (event.there); needs.memory = watchedBuild ? 0 : 300 << 20; /* a watched one needs more for itself */ needs.programs = 1;
        std::unique_ptr<Process> p = std::make_unique<Process> (juce::StringArray { File::getSpecialLocation (File::currentExecutableFile).getFullPathName(), "child:limits", os::nameOf (pipe.there), os::nameOf (event.there) }, needs); os::close (pipe.there); CHECK (p->started() && p->handle() != nullptr && p->members() == 1);
        char text[200] {}; CHECK (os::get (pipe.here, text, 199) > 0); that (String (text) == (watchedBuild || onMac /* which has no such limit */ ? "memory little " : "little "), "it could only do little", text, __LINE__); that (os::wait (event.here, 0) == given, given ? "a handle that is given is there" : "one that is not given is not there", {}, __LINE__);
        const int id = p->ids().empty() ? 0 : p->ids()[0]; CHECK (alive (id)); p.reset(); CHECK (! alive (id)); os::close (pipe.here); os::close (event.here); os::close (event.there);
    }
}

TEST ("processes: nobody's change is lost when several count in one file")
{
    const auto d = folder ("counting"); const auto f = d.getChildFile ("song.yosegi"); f.replaceWithText ("0 "); std::vector<std::unique_ptr<Child>> all; const auto t = now(); for (int i = 0; i < 6; ++i) all.push_back (std::make_unique<Child> (juce::StringArray { "child:count", f.getFullPathName(), String (i), "15" })); bool fine = true; for (auto& c : all) fine &= c->wait() == 0; const int n = f.loadFileAsString().getIntValue(); that (fine && n == 90, "six programs with fifteen turns each", String (n) + " of 90, " + String (now() - t) + " ms", __LINE__); that (d.getNumberOfChildFiles (File::findFiles) == 1, "nothing is left over", {}, __LINE__);
}
TEST ("processes: one that is ended while it saves leaves a whole file")
{
    const auto d = folder ("ended"); const auto f = d.getChildFile ("song.yosegi"), bak = d.getChildFile ("song.yosegi.bak"); f.replaceWithText (page (0, 0, 1000)); juce::Random r (4); int changed = 0; String last; juce::StringArray said;
    for (int i = 0; i < 25; ++i) { { Child c ({ i % 2 ? "child:foreverseen" : "child:forever", f.getFullPathName(), String (i % 5), "0" }); juce::Thread::sleep (120 + r.nextInt (120)); c.end(); } putBack (f); /* as Yosegi does when it opens a project */ const auto text = f.loadFileAsString(); if (! whole (text)) said.add (String (i) + ": the file, " + String (text.length()) + (f.existsAsFile() ? " letters" : " (not there)")); if (bak.existsAsFile() && ! whole (bak.loadFileAsString())) said.add (String (i) + ": the one before"); changed += text != last; last = text; if (const auto w = writeSafely (f, page (9, i, 2000), bak, 5); ! w.ok || ! w.backup) said.add (String (i) + ": the next save, " + w.problem + (w.backup ? "" : " no backup")); } // the next one can save at once, whatever the one before held
    that (said.isEmpty() && changed > 15, "whole after every end", said.joinIntoString ("; ") + ", " + String (changed) + " of 25 had saved", __LINE__);
    // What the ended ones left lies beside the file until it is an hour old.
    const auto left = d.findChildFiles (File::findFiles, false, "*"); juce::StringArray names; for (auto& p : left) names.add (p.getFileName()); for (auto& p : left) p.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::hours (2)); CHECK (writeSafely (f, page (1, 1, 10), bak).ok);
    // Half files go. A whole version that would be nowhere else has a name of its own instead.
    juce::StringArray rest, torn; for (auto& x : d.findChildFiles (File::findFiles, false)) { if (x.getFileName().startsWith ("song (version before)")) { if (! whole (x.loadFileAsString())) torn.add (x.getFileName()); } else if (x != f && x != bak) rest.add (x.getFileName()); } that (rest.isEmpty() && torn.isEmpty(), "cleared away", names.joinIntoString (" ").substring (0, 700) + " -> " + rest.joinIntoString (" ") + "; not whole: " + torn.joinIntoString (" "), __LINE__);
}
TEST ("processes: many that save at once wait for each other")
{
    const auto d = folder ("saving at once"); const auto f = d.getChildFile ("song.yosegi"); std::vector<std::unique_ptr<Child>> all; for (int i = 0; i < 5; ++i) all.push_back (std::make_unique<Child> (juce::StringArray { "child:save", f.getFullPathName(), String (i), "8" })); int bad = 0, seen = 0, torn = 0; std::atomic<bool> done { false }; std::thread reader ([&] { while (! done) { juce::MemoryBlock m; if (readWhole (f, m, 1 << 24) == 0) { const auto t = m.toString(); ++seen; if (! whole (t)) { ++torn; } } juce::Thread::sleep (1); } }); for (auto& c : all) bad += c->wait() != 0; done = true; reader.join(); String said; for (auto& x : d.findChildFiles (File::findFiles, false, "said*")) said << x.loadFileAsString(); that (bad == 0 && torn == 0 && seen > 10 && whole (f.loadFileAsString()) && whole (d.getChildFile ("song.yosegi.bak").loadFileAsString()), "whole at every moment", String (torn) + " torn of " + String (seen) + "; " + said, __LINE__);
    // A lock that another program holds is waited for, and then said. One that was only left behind keeps nobody out.
    Child c ({ "child:lock", f.getFullPathName(), "0", "1500" }); const auto t = now(); while (! d.getChildFile ("locked").exists() && now() - t < 5000) juce::Thread::sleep (5); { const auto r = writeSafely (f, "x", {}, 1); that (! r.ok && r.problem.contains ("Another program"), "held", r.problem, __LINE__); } CHECK (writeSafely (f, "x", {}, 5).ok); c.wait(); d.getChildFile (onWindows ? "~song.yosegi.lock" : ".~song.yosegi.lock").replaceWithText ("left"); CHECK (writeSafely (f, "y", {}, 1).ok);
}
TEST ("processes: what somebody else saved is noticed and kept")
{
    const auto d = folder ("others"); const auto f = d.getChildFile ("song.yosegi"), bak = d.getChildFile ("song.yosegi.bak"); const auto first = writeSafely (f, "mine", bak, 1, { Expected::nothing, {} }); CHECK (first.ok && first.hash == contentHash (f, {})); { const auto r = writeSafely (f, "again", bak, 1, { Expected::nothing, {} }); CHECK (! r.ok && r.conflict && f.loadFileAsString() == "mine"); } f.replaceWithText ("theirs"); { const auto r = writeSafely (f, "mine too", bak, 1, { Expected::content, first.hash }); CHECK (! r.ok && r.conflict && f.loadFileAsString() == "theirs" && ! bak.exists()); }
    { const auto r = writeSafely (f, "mine too", bak, 1, { Expected::content, first.hash }, true); CHECK (r.ok && f.loadFileAsString() == "mine too" && r.other.getFileName() == "song (other version).yosegi" && r.other.loadFileAsString() == "theirs" && bak.loadFileAsString() == "theirs"); } f.deleteFile(); CHECK (writeSafely (f, "back", bak, 1, { Expected::content, first.hash }).ok); // one that is gone is made again
    // Somebody who is writing into it right now is waited for. Nobody can begin to while it is replaced.
    if (onWindows) { { const Writing h (f); const auto r = writeSafely (f, "z", bak, 2); that (! r.ok && r.problem.contains ("Another program"), "being written", r.problem, __LINE__); } { const FileGuard g (f); const Writing h (f); CHECK (g.handle && h.h == nullptr && f.loadFileAsString() == "back"); } } CHECK (writeSafely (f, "z", bak, 2).ok);
}
/** What somebody saves who does not know Yosegi may be replaced only by whoever has seen it. */
static void withStranger (const File& d, int how, const String& where, int saves)
{
    d.deleteRecursively(); d.createDirectory(); const auto f = d.getChildFile ("song.yosegi"); f.replaceWithText ("S-1 x", false, false, "\n"); const int most = 180000;
    { Child save ({ "child:saver", f.getFullPathName(), "0", String (saves), String (most) }), other ({ "child:stranger", f.getFullPathName(), String (how), String (saves), String (most) }); that (other.wait (most + 30000) == 0 && save.wait (most + 30000) == 0, "both came to an end", where, __LINE__); }
    // Each version says which one came before it. What the stranger wrote last before each of our saves has to be what we replaced.
    std::map<String, String> before; for (auto* n : { "saver0.txt", "stranger.txt" }) for (auto& l : juce::StringArray::fromLines (d.getChildFile (n).loadFileAsString())) if (l.contains (" after ")) before[l.upToFirstOccurrenceOf (" after ", false, false)] = l.fromFirstOccurrenceOf (" after ", false, false); int lost = 0, ours = 0, theirs = 0; String last;
    for (auto& [n, was] : before) { n.startsWithChar ('Y') ? ++ours : ++theirs; } for (int i = 1; i < 20000; ++i) { const auto me = "S" + String (i); if (! before.contains (me)) continue; auto at = before[me]; int steps = 0; while (at.startsWithChar ('Y') && before.contains (at) && steps++ < 10000) at = before[at]; const auto prev = [&] { for (int k = i - 1; k >= 0; --k) if (before.contains ("S" + String (k))) return "S" + String (k); return String ("S-1"); }(); if (at != prev) { ++lost; if (lost <= 3) printf ("     %s came after %s, by way of %s, and not after %s\n", me.toRawUTF8(), before[me].toRawUTF8(), at.toRawUTF8(), prev.toRawUTF8()); } }
    if (lost > 0) for (auto* n : { "saver0.txt", "stranger.txt" }) printf ("----- %s\n%s", n, d.getChildFile (n).loadFileAsString().toRawUTF8());
    printf ("     %s: %d saves of ours, %d of the stranger, %d of those lost\n", where.toRawUTF8(), ours, theirs, lost); fflush (stdout); that (ours >= saves && theirs >= saves, "both could save", where + ": " + String (ours) + " and " + String (theirs), __LINE__); that (lost == 0, "nothing of the stranger is lost", where + ": " + String (lost), __LINE__);
}
TEST ("processes: somebody else who saves the same file")
{
    const auto d = folder ("stranger"); if (onWindows) /* elsewhere nobody can be kept from writing into a file while it is replaced */ withStranger (d.getChildFile ("into"), writesInto, "writes into it", 40); withStranger (d.getChildFile ("over"), putsAnother, "puts another in its place", 40);
}
TEST ("processes: saving that ends at any of its steps")
{
    for (int way : { 0, 1, 2 }) for (int step = 0; step <= 7; ++step)
    {
        const bool twoSteps = way != 0; const auto where = "way " + String (way) + ", step " + String (step), old = page (0, 0, 40000), older = page (2, 2, 100), next = page (1, 1, 50000); const auto d = folder ("stopped"), f = d.getChildFile (step % 2 ? "Kayada, take 2; Ravi's [best] song.yosegi" : "song.yosegi"), bak = f.getSiblingFile (f.getFileName() + ".bak"); f.replaceWithText (old, false, false, "\n"); bak.replaceWithText (older, false, false, "\n");
        int code = 0; { Child c ({ "child:stopat", f.getFullPathName(), String (step), String (way) }); code = c.wait(); } that (code == (step == 0 || (step == 5 && ! twoSteps) ? 0 : 42), "it ended there", where + ": " + String (code), __LINE__); const bool gone = ! f.existsAsFile(); that (gone == (twoSteps && step == 5), "the name is only free between the two steps", where, __LINE__); that (bool (putBack (f)) == gone, "and is given back", where, __LINE__);
        const auto now_ = f.loadFileAsString(), before = bak.loadFileAsString(); that (now_ == (step >= 1 && step <= 5 && ! (step == 5 && ! twoSteps) ? old : next), "a whole version", where + ", " + String (now_.length()), __LINE__); that (before == older || before == old, "and a whole one before it", where, __LINE__); const auto r = writeSafely (f, "after", bak, 3, { Expected::content, contentHash (f, {}) }); that (r.ok && f.loadFileAsString() == "after" && bak.loadFileAsString() == now_, "it can be saved again", where + ": " + r.problem, __LINE__);
    }
    // Not over one that may only be read, whichever way.
    const auto f = folder ("stopped").getChildFile ("fixed.yosegi"); f.replaceWithText ("fixed"); f.setReadOnly (true); for (bool two : { false, true }) CHECK (! writeSafely (f, "x", {}, 1, two ? Expected { Expected::content, contentHash (f, {}) } : Expected()).ok); f.setReadOnly (false); CHECK (f.loadFileAsString() == "fixed" && f.getParentDirectory().getNumberOfChildFiles (File::findFiles) == 1);
}
/** JUCE takes a pattern apart at each comma and semicolon, so a name must never become one. */
TEST ("processes: a name with a comma in it touches nothing else")
{
    const auto d = folder ("commas"); const auto old = juce::Time::getCurrentTime() - juce::RelativeTime::hours (3); juce::StringArray names { "take.wav", "Kayada", "song.yosegi.12345678.part", "notes.txt" }; for (auto& n : names) { const auto f = d.getChildFile (n); f.replaceWithText ("mine"); f.setLastModificationTime (old); }
    for (auto* n : { "take.wav, edited.yosegi", "Kayada; take 2.yosegi", "notes.txt,song.yosegi" }) { const auto f = d.getChildFile (n), bak = f.getSiblingFile (f.getFileName() + ".bak"); const auto left = f.getSiblingFile (f.getFileName() + ".abcdef01.part"); left.replaceWithText ("half"); left.setLastModificationTime (old); CHECK (writeSafely (f, "one", bak).ok && writeSafely (f, "two", bak).ok && bak.loadFileAsString() == "one"); that (! left.exists(), "its own leftovers go", n, __LINE__); } for (auto& n : names) that (d.getChildFile (n).loadFileAsString() == "mine", "a file beside it is still there", n, __LINE__);
}
/** Where the drives of other people are: a share, a memory stick. */
TEST ("processes: drives of other kinds")
{
    juce::StringArray places; places.addTokens (juce::SystemStats::getEnvironmentVariable ("YOSEGI_OTHER_DRIVES", {}), ";", {}); const auto here = folder ("other drives"); if (onWindows) if (const auto share = "\\\\localhost\\" + here.getFullPathName().replaceFirstOccurrenceOf (":", "$"); File (share).isDirectory()) places.add (share); places.removeEmptyStrings(); if (places.isEmpty()) { printf ("     not tried: there is no other drive\n"); return; }
    for (auto& p : places)
    {
        const auto d = File (p).getChildFile ("yosegi drive test"); d.deleteRecursively(); if (d.createDirectory().failed()) { that (false, "a folder", p, __LINE__); continue; } const auto f = d.getChildFile ("song.yosegi"), bak = d.getChildFile ("song.yosegi.bak"); CHECK (writeSafely (f, "one", bak).ok); const auto hash = contentHash (f, {}); { const auto r = writeSafely (f, "two", bak, 3, { Expected::content, hash }); that (r.ok && r.backup && f.loadFileAsString() == "two" && bak.loadFileAsString() == "one", "saves", p + ": " + r.problem, __LINE__); } { const auto r = writeSafely (f, "three", bak, 3, { Expected::content, hash }); that (! r.ok && r.conflict && f.loadFileAsString() == "two", "sees a change", p + ": " + r.problem, __LINE__); }
        { juce::FileInputStream open (f); const auto r = writeSafely (f, "four", bak, 2, { Expected::content, contentHash (f, {}) }); that (r.ok ? f.loadFileAsString() == "four" : f.loadFileAsString() == "two", "while somebody reads it", p + (r.ok ? ": saved" : ": " + r.problem), __LINE__); } withStranger (d.getChildFile ("over"), putsAnotherSlowly, p, 10); if (onWindows) withStranger (d.getChildFile ("into"), writesIntoSlowly, p, 10); juce::StringArray left; for (auto& x : d.findChildFiles (File::findFiles, false)) left.add (x.getFileName()); that (left.size() == 2, "nothing is left over", p + ": " + left.joinIntoString (", "), __LINE__); d.deleteRecursively();
    }
}
TEST ("processes: tools end with the program that started them")
{
    const auto d = folder ("orphans"); const auto f = d.getChildFile ("ids.txt"); std::vector<int> ids; { Child c ({ "child:tools", f.getFullPathName(), "0", "0" }); const auto t = now(); while (f.loadFileAsString().isEmpty() && now() - t < 10000) juce::Thread::sleep (10); for (auto& s : juce::StringArray::fromTokens (f.loadFileAsString(), " ", {})) ids.push_back (s.getIntValue()); int up = 0; for (int id : ids) up += alive (id); that (ids.size() >= 2 && up == (int) ids.size(), "they run", String (up), __LINE__); c.end(); }
    const auto t = now(); int up = 1; while (up && now() - t < 3000) { up = 0; for (int id : ids) up += alive (id); juce::Thread::sleep (5); } that (up == 0, "none is left", String (up), __LINE__);
}
TEST ("processes: nothing is started that cannot be ended")
{
    for (int fault : { 1, 2, 3 }) { Process::testFault = fault; const auto mark = folder ("contained").getChildFile ("ran.txt"); const auto write = "echo x > \"" + mark.getFullPathName() + "\""; { Process p (shell (write, write)); that (! p.started() && p.failure() == Process::Failure::notContained, "refused", String (fault), __LINE__); } auto kind = ToolFailure::failed; String said; try { runTool (shell (write, write), {}); } catch (const ToolFailure& e) { kind = e.kind; said = e.what(); } Process::testFault = 0; juce::Thread::sleep (100); that (kind == ToolFailure::notContained && said.contains ("under control") && ! mark.exists(), "it never ran", String (fault) + " " + said, __LINE__); }
    CHECK (Process ({ onWindows ? "C:\\nowhere.exe" : "/nowhere" }).failure() == Process::Failure::notFound); { const auto text = folder ("contained").getChildFile ("no.exe"); text.replaceWithText ("not a program"); CHECK (Process ({ text.getFullPathName() }).failure() == Process::Failure::notStarted); }
    // One that crashes is over at once, and does not open a window that waits.
    { const auto t = now(); Process p (crasher()); char b[4096]; while (p.read (b, sizeof (b), 50) >= 0 && now() - t < 15000) {} that (p.exitCode (0) != 0 && now() - t < 14000, "a crash", String (now() - t) + " ms", __LINE__); }
}
TEST ("processes: limits that belong to one call")
{
    auto kindOf = [] (const juce::StringArray& a, const Job& j, const ToolLimits& l, const std::function<void (const String&)>& f = {}) { try { runTool (a, j, f, l); } catch (const ToolFailure& e) { return e.kind; } return ToolFailure::failed; }; 
    // One that talks on and on still has an end, and what it says does not pile up when every line was already read.
    { int64 lines = 0; const auto t = now(); const auto k = kindOf (shell ("for /l %i in (1,1,100000000) do @echo a line that says something new %i", "i=0; while :; do echo a line that says something new $i; i=$((i+1)); done"), {}, { 0, 5 } /* long enough for a busy computer to start it */, [&] (const String&) { ++lines; }); that (k == ToolFailure::tooLong && now() - t < 7000 && lines > 1000, "too long", String (now() - t) + " ms, " + String (lines) + " lines", __LINE__); }
    { const auto t = now(); const auto k = kindOf (sleeper (30), {}, { 1, 0 }); that (k == ToolFailure::silent && now() - t < 4000, "silent", String (now() - t), __LINE__); }
    // Time in which it was paused does not count.
    { const auto t = now(); Job j; j.paused = [t] { const auto ms = now() - t; return ms > 200 && ms < 2700; }; const auto text = runTool (shell ("for /l %i in (1,1,4) do @(echo line %i& ping -n 2 127.0.0.1 >nul)", "for i in 1 2 3 4 5; do echo line $i; sleep 1; done" /* one that is held goes on counting there */), j, {}, { 0, 6 }); that (text.contains ("line 4") && now() - t > 6100, "paused", String (now() - t) + " ms", __LINE__); }
    // One line without an end is cut into pieces, and the text that comes back is the end of it.
    { size_t longest = 0; const auto text = runTool (longLine(), {}, [&] (const String& l) { longest = std::max (longest, l.getNumBytesAsUTF8()); }); that (longest <= (1 << 20) + 1 && text.endsWith ("END") && text.length() < 1 << 19, "a line without an end", String ((int) longest) + ", " + String (text.length()), __LINE__); }
}
#if JUCE_WINDOWS
TEST ("processes: libraries are not taken from the current folder")
{
    // Whoever opens a project by a double click works in its folder. A plugin that asks for a library by name must not get one that lies there.
    const auto d = folder ("planted"), was = File::getCurrentWorkingDirectory(); const String name = "yosegi-planted.dll"; File::getSpecialLocation (File::windowsSystemDirectory).getChildFile ("version.dll").copyFileTo (d.getChildFile (name));
    struct Back { File to; ~Back() { to.setAsCurrentWorkingDirectory(); SetDllDirectoryW (nullptr); } } back { was }; d.setAsCurrentWorkingDirectory();
    { juce::DynamicLibrary l; that (l.open (name), "Windows does look there, or this test says nothing", {}, __LINE__); }
    os::forgetCurrentFolder(); { juce::DynamicLibrary l; that (! l.open (name), "and does not any more", {}, __LINE__); } { juce::DynamicLibrary l; that (l.open (d.getChildFile (name).getFullPathName()), "a plugin itself is still found by its whole path", {}, __LINE__); }
}
#endif
#if ! JUCE_WINDOWS
TEST ("processes: nobody else can look into Yosegi's folder")
{
    // It has copies of recordings and recovery copies. The usual rights of a new folder let everybody on the computer read it.
    const auto was = umask (022); const auto d = folder ("mine"), fresh = d.getChildFile ("a/new one"), open = d.getChildFile ("from before"); open.createDirectory(); chmod (open.getFullPathName().toRawUTF8(), 0755); auto rights = [] (const File& f) { struct stat s {}; return ::stat (f.getFullPathName().toRawUTF8(), &s) == 0 ? (int) (s.st_mode & 0777) : -1; };
    CHECK (onlyMine (fresh) && rights (fresh) == 0700); CHECK (! onlyMine (open, false) && rights (open) == 0755); CHECK (onlyMine (open) && rights (open) == 0700); that (rights (Folders::home()) == 0700, "the real one", String::toHexString (rights (Folders::home())), __LINE__); if (getuid() != 0) CHECK (! onlyMine (File ("/usr"))); umask (was);
}
TEST ("processes: a thread for sound goes first")
{
    // Whether it may is up to the system. What letPlay says about that has to be true, and one that hangs must not take the program with it.
    std::atomic<bool> end { false }, says { false }; std::atomic<int> how { -1 }, later { -1 }; std::thread t ([&] { says = os::letPlay (os::thisThread()); how = sched_getscheduler (0) & ~SCHED_RESET_ON_FORK; if (says) { rlimit r {}; getrlimit (RLIMIT_RTTIME, &r); if (r.rlim_cur != RLIM_INFINITY) { const auto from = now(); while (now() - from < 400) {} } } later = sched_getscheduler (0) & ~SCHED_RESET_ON_FORK; }); t.join();
    printf ("     %s\n", ! says ? "this system does not let anybody do that" : later == how ? "allowed by the system itself" : "allowed by RealtimeKit, and taken back after a tenth of a second without a pause"); that (says == (how == SCHED_RR), "it is as it says", String (how), __LINE__);
    if (const auto want = juce::SystemStats::getEnvironmentVariable ("YOSEGI_NEED_RANK", {}); want.isNotEmpty()) that (says && (want == "kit") == (later != how), "the way that is there was taken", want, __LINE__);
}
#endif
