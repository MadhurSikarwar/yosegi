#include "Helpers.h"
#include "core/Media.h"
#include "core/System.h"
#include <windows.h>

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** Saving that is broken off, and everything that can go wrong when it is put right again. Whatever happens, some file still has the last version that was saved, and Yosegi says which one. */
namespace
{
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
File folder (const String& name) { auto d = tempDir().getChildFile ("recovery").getChildFile (name); d.deleteRecursively(); d.createDirectory(); return d; }

/** A project as far as saving is concerned: something that can be read back, and says which version it is. */
String version (const String& name, int size = 4000) { return "{ \"version\": \"" + name + "\", \"notes\": \"" + String::repeatedString ("x", size) + "\" }"; }
void put (const File& f, const String& text) { f.replaceWithText (text, false, false, "\n"); }
/** Long enough ago that whatever goes by the age of a file would think that nobody needs it. A file keeps its age when it is renamed, so this is how every project looks that was not saved within the last hour. */
void age (const File& d, int hours = 3) { for (auto& f : d.findChildFiles (File::findFiles, false)) f.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::hours (hours)); }

/** All files of a folder that hold exactly this. */
juce::StringArray holding (const File& d, const String& text) { juce::StringArray r; for (auto& f : d.findChildFiles (File::findFiles, false)) if (f.loadFileAsString() == text) r.add (f.getFileName()); return r; }
juce::StringArray names (const File& d) { juce::StringArray r; for (auto& f : d.findChildFiles (File::findFiles, false)) r.add (f.getFileName()); r.sort (true); return r; }
File asideOf (const File& f, const char* id) { return f.getSiblingFile (f.getFileName() + "." + id + ".before"); }
Expected as (const String& text) { return { Expected::content, contentHash (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8())) }; }

/** Does something in the middle of a save, at one of its steps. */
struct AtStep
{
    AtStep (int step, std::function<void()> what) { testAtStep = [step, what = std::move (what), done = std::make_shared<bool> (false)] (int k) { if (k == step && ! std::exchange (*done, true)) what(); }; }
    ~AtStep() { testAtStep = nullptr; }
};

/** Takes away the right to make files in a folder, as when a drive or a share becomes read-only. Files that are there can still be changed and deleted, which is the worst case: what cannot be put back can still be thrown away. */
class NoNewFiles
{
public:
    explicit NoNewFiles (const File& f) : d (f) { change ("/deny", ":(WD,AD)"); }
    ~NoNewFiles() { end(); }
    void end() { if (! std::exchange (over, true)) change ("/remove:d", ""); }
    /** False for an account that may do everything anyway. */
    bool works() const { const auto t = d.getChildFile ("try.txt"); if (! t.replaceWithText ("x")) return true; t.deleteFile(); return false; }

private:
    void change (const char* how, const char* rights) const { runTool ({ File::getSpecialLocation (File::windowsSystemDirectory).getChildFile ("icacls.exe").getFullPathName(), d.getFullPathName(), how, juce::SystemStats::getEnvironmentVariable ("USERNAME", {}) + rights }, {}); }
    const File d; bool over = false;
};

/** A drive with a letter of its own that can be pulled out and put back in, without the rights that a real one would take: Windows forgets the letter, so every name on it stops leading anywhere, while files that are open stay open. */
class Drive
{
public:
    explicit Drive (const File& f) : place (f.getFullPathName())
    {
        const auto taken = GetLogicalDrives(); for (wchar_t c = L'Z'; c > L'F' && letter == 0; --c) if ((taken & (1u << (c - L'A'))) == 0) letter = c;
        if (letter) plugIn();
    }
    ~Drive() { pullOut(); }
    bool there() const { return in; }
    File root() const { return File (name() + "\\"); }
    void plugIn() { if (! in) in = DefineDosDeviceW (DDD_NO_BROADCAST_SYSTEM, name().toWideCharPointer(), place.toWideCharPointer()) != FALSE; }
    void pullOut() { if (std::exchange (in, false)) DefineDosDeviceW (DDD_NO_BROADCAST_SYSTEM | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, name().toWideCharPointer(), place.toWideCharPointer()); }

private:
    String name() const { return String::charToString ((juce::juce_wchar) letter) + ":"; }
    const String place; wchar_t letter = 0; bool in = false;
};
}

TEST ("recovery: a version that cannot be put back is not thrown away")
{
    // The program ended between the two renames of its last save, and the project had not been saved for three hours before that.
    const auto d = folder ("cannot"), f = d.getChildFile ("song.yosegi"), aside = asideOf (f, "1a2b3c4d"); const auto only = version ("the only one"); put (aside, only);
    put (d.getChildFile ("~song.yosegi.lock"), ""); // left behind as well, so that saving gets as far as cleaning up
    age (d); NoNewFiles locked (d); if (! locked.works()) { printf ("     not tried: this account may write anywhere\n"); return; }
    const auto r = writeSafely (f, version ("new"), {}, 1); that (! r.ok, "saving gives up", r.problem, __LINE__);
    that (holding (d, only).size() == 1, "the only version is still there", names (d).joinIntoString (", "), __LINE__);
    locked.end(); CHECK (bool (putBack (f))); CHECK (f.loadFileAsString() == only);
}

TEST ("recovery: of several versions that lie aside none is lost")
{
    const auto d = folder ("several"), f = d.getChildFile ("song.yosegi"); const auto oldest = version ("oldest"), older = version ("older"), newest = version ("newest"); put (asideOf (f, "00000001"), oldest); put (asideOf (f, "00000002"), newest); put (asideOf (f, "00000003"), older);
    age (d, 5); asideOf (f, "00000003").setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::hours (4)); asideOf (f, "00000002").setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::hours (3));
    CHECK (bool (putBack (f))); that (f.loadFileAsString() == newest, "the newest gets the name", names (d).joinIntoString (", "), __LINE__);
    const auto r = writeSafely (f, version ("after"), f.getSiblingFile ("song.yosegi.bak"), 3, as (newest)); that (r.ok, "it can be saved", r.problem, __LINE__);
    for (auto& t : { oldest, older, newest }) that (holding (d, t).size() == 1, "each version is somewhere", t.substring (0, 30) + ": " + names (d).joinIntoString (", "), __LINE__);
}

TEST ("recovery: a version beside a project that is there is kept")
{
    // The program ended after the new file had its name and before the version before had become the backup.
    const auto d = folder ("beside"), f = d.getChildFile ("song.yosegi"), bak = f.getSiblingFile ("song.yosegi.bak"); const auto now_ = version ("now"), before = version ("before"), older = version ("long before"); put (f, now_); put (asideOf (f, "1a2b3c4d"), before); put (bak, older); age (d);
    CHECK (writeSafely (f, version ("after"), bak, 3, as (now_)).ok); that (holding (d, before).size() == 1, "the version before is still there", names (d).joinIntoString (", "), __LINE__); CHECK (bak.loadFileAsString() == now_);
}

TEST ("recovery: a backup that cannot be made costs no version")
{
    const auto old = version ("old"), next = version ("next"), older = version ("older"); for (bool seen : { false, true }) for (int how : { 0, 1, 2 })
    {
        const auto where = String (how == 0 ? "no folder for it" : how == 1 ? "somebody holds it" : "a folder has its name") + (seen ? ", two steps" : ", one step"); const auto d = folder ("backup"), f = d.getChildFile ("song.yosegi"), bak = how == 0 ? d.getChildFile ("gone/song.yosegi.bak") : f.getSiblingFile ("song.yosegi.bak"); put (f, old); HANDLE h = INVALID_HANDLE_VALUE;
        if (how == 1) { put (bak, older); h = CreateFileW (bak.getFullPathName().toWideCharPointer(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); } if (how == 2) bak.createDirectory();
        const auto r = writeSafely (f, next, bak, 1, seen ? as (old) : Expected()); if (h != INVALID_HANDLE_VALUE) CloseHandle (h);
        that (r.ok && ! r.backup && f.loadFileAsString() == next, "it is saved, and said", where + ": " + r.problem, __LINE__); that (holding (d, old).size() == 1, "the version before is still there", where + ": " + names (d).joinIntoString (", "), __LINE__); that (! bool (putBack (f)) && leftBeside (f, ".before").empty(), "and would not come back by itself", where, __LINE__);
    }
}

TEST ("recovery: rights that go away in the middle of a save")
{
    for (int step : { 1, 2, 3, 4, 5, 6 })
    {
        const auto d = folder ("rights"), f = d.getChildFile ("song.yosegi"), bak = f.getSiblingFile ("song.yosegi.bak"); const auto old = version ("old"), next = version ("next"); put (f, old); age (d); std::unique_ptr<NoNewFiles> locked; bool works = true; Written r;
        { const AtStep at (step, [&] { locked = std::make_unique<NoNewFiles> (d); works = locked->works(); }); r = writeSafely (f, next, bak, 2, as (old)); } if (! works) { printf ("     not tried: this account may write anywhere\n"); return; }
        const auto where = "step " + String (step) + ": " + (r.ok ? String ("saved") : r.problem) + "; " + names (d).joinIntoString (", "); that (holding (d, old).size() >= 1, "the last version is there", where, __LINE__); if (r.ok) CHECK (f.loadFileAsString() == next);
        // Another try while nothing has changed does no harm either.
        writeSafely (f, next, bak, 1, as (old)); that (holding (d, old).size() >= 1, "and still is after another try", where, __LINE__);
        locked.reset(); putBack (f); that (f.loadFileAsString() == (r.ok ? next : old), "it is back when the rights are", where, __LINE__);
    }
}

TEST ("recovery: a drive that is pulled out in the middle of a save")
{
    // A real drive that is pulled out takes administrator rights to imitate. This is a letter that stops leading anywhere.
    for (int way : { 0, 1, 2 }) for (int step : { 1, 2, 3, 4, 5, 6, 7 })
    {
        const auto real = folder ("drive"); Drive drive (real); if (! drive.there()) { printf ("     not tried: no letter is free\n"); return; } const auto f = drive.root().getChildFile ("song.yosegi"), bak = f.getSiblingFile ("song.yosegi.bak"); const auto old = version ("old"), next = version ("next"); put (f, old); age (real);
        Written r; testOldDrive = way == 2; { const AtStep at (step, [&] { drive.pullOut(); }); r = writeSafely (f, next, bak, 2, way == 1 ? as (old) : Expected()); } testOldDrive = false; const auto where = "way " + String (way) + ", step " + String (step) + ": " + (r.ok ? String ("saved") : r.problem) + "; " + names (real).joinIntoString (", ");
        that (holding (real, old).size() >= 1 || holding (real, next).size() >= 1, "a whole version is on it", where, __LINE__); if (! r.ok) that (holding (real, old).size() >= 1, "it was not saved, so the last version is there", where, __LINE__);
        drive.plugIn(); age (real); putBack (f); const auto text = f.loadFileAsString(); that (text == old || text == next, "and has its name again when it is put back in", where, __LINE__); const auto again = writeSafely (f, version ("after"), bak, 3, as (text)); that (again.ok && bak.loadFileAsString() == text, "and can be saved again", where + ": " + again.problem, __LINE__);
    }
}

TEST ("recovery: somebody else who saves at any step loses nothing")
{
    for (int step : { 1, 2, 3, 4, 5, 6, 7 }) for (bool folderInstead : { false, true })
    {
        const auto d = folder ("somebody"), f = d.getChildFile ("song.yosegi"), bak = f.getSiblingFile ("song.yosegi.bak"), theirs_ = d.getChildFile ("theirs.tmp"); const auto old = version ("old"), next = version ("next"), theirs = version ("theirs"); put (f, old); put (theirs_, theirs); bool did = false;
        Written r; { const AtStep at (step, [&] { if (folderInstead) did = ! f.exists() && f.createDirectory().wasOk(); else did = moveOver (theirs_, f, 1) == 0; }); r = writeSafely (f, next, bak, 2, as (old)); } const auto where = "step " + String (step) + (folderInstead ? ", a folder" : "") + ": " + (r.ok ? String ("saved") : r.problem) + "; " + names (d).joinIntoString (", ");
        // Up to step 4 it is the other program that replaces our last version. After that it is ours to keep.
        if (step >= 5) that (holding (d, old).size() >= 1, "the version before is there", where, __LINE__); if (did && ! folderInstead) that (holding (d, theirs).size() >= 1, "theirs is there", where, __LINE__); that (r.ok || r.problem.isNotEmpty(), "it says how it went", where, __LINE__);
    }
}
