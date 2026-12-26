#include "Saving.h"
#include "Media.h"
#include "System.h"

namespace yosegi
{
namespace
{
/** Whether a version that lies aside is all there. A loss of power can leave a file empty or full of zeros, and a list or a project ends the way it began. */
bool looksWhole (const juce::MemoryBlock& m)
{
    const auto *text = static_cast<const char*> (m.getData()), *end = text + m.getSize();
    if (text == end || std::memchr (text, 0, m.getSize()) != nullptr) return false;
    const auto* first = std::find_if (text, end, [] (char c) { return c != ' ' && c != '\n' && c != '\r' && c != '\t'; });
    if (first == end || (*first != '{' && *first != '[')) return true; // no JSON, so nothing says how it has to end
    juce::var v;
    return juce::JSON::parse (String::createStringFromData (m.getData(), (int) m.getSize()), v).wasOk();
}

/** The versions of a file that lie aside, the newest first. Renaming a file does not change its time, so that says when each was saved. */
std::vector<juce::File> versionsAside (const juce::File& target)
{
    auto all = leftBeside (target, asideEnding);
    std::stable_sort (all.begin(), all.end(), [] (auto& a, auto& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
    return all;
}

/** The version that is to get the name back: the newest whole one, or the newest when none is. */
Recovery choose (const std::vector<juce::File>& versions)
{
    for (auto& f : versions)
    {
        juce::MemoryBlock m;
        // One that cannot be read right now may be the best there is. An older one must not take its place unnoticed.
        if (const auto e = patiently (5, [&] (juce::uint32& why) { return (why = readWhole (f, m, 1LL << 30)) == 0; })) return { Recovery::State::failed, f, e };
        if (looksWhole (m)) return { Recovery::State::done, f };
    }
    return { Recovery::State::done, versions.front() };
}
} // namespace

String Recovery::problem (const juce::File& target) const
{
    return "Saving " + target.getFileName() + " was broken off earlier, and the version from before that could not get its name back. " + fileProblem (error) + ". It lies at " + version.getFullPathName() + ". Try again later, or rename it to " + target.getFileName() + " yourself";
}

bool liesAside (const juce::File& target) { return ! target.exists() && ! leftBeside (target, asideEnding).empty(); }

Recovery putBack (const juce::File& target, bool locked)
{
    if (! liesAside (target)) return {};
    std::unique_ptr<SaveLock> lock;
    if (! locked)
    {
        lock = std::make_unique<SaveLock> (target, 5000);
        if (target.exists()) return {}; // it was being saved, and is there again
        if (! lock->handle) { const auto v = versionsAside (target); return v.empty() ? Recovery() : Recovery { Recovery::State::failed, v.front(), lock->error }; }
    }
    const auto versions = versionsAside (target);
    if (versions.empty()) return {};
    auto r = choose (versions);
    if (r.state == Recovery::State::failed) return r;
    r.error = patiently (5, [&] (juce::uint32& why) { if (moveToNew (r.version, target)) return true; why = lastFileError(); return target.exists(); });
    if (r.error == 0) return r.version.exists() ? Recovery() /* somebody was quicker, and nothing was touched */ : Recovery { Recovery::State::done, target };
    r.state = Recovery::State::failed;
    return r;
}

namespace
{
/** One save. It is made, runs once, and says how it went. */
class Save
{
public:
    Save (const juce::File& f, const String& t, const juce::File& b, int n, const Expected& e, bool other) : target (f), backup (b), text (t), expected (e), tries (std::max (1, n)), keepOther (other) {}

    Written run()
    {
        // Whoever writes the same file at the same time waits for the other to finish: a lock of Windows for this computer, and a file beside it for others that share the folder.
        juce::InterProcessLock here ("yosegi-" + cacheKey (target.getFullPathName().toLowerCase()));
        if (! here.enter (tries * 1000)) { fail ("Another program is saving the same file"); return r; }
        const SaveLock everywhere (target, tries * 1000);
        if (! everywhere.handle) { fail (fileProblem (everywhere.error)); return r; }
        try { if (tidyUp() && writeNew()) replace(); }
        catch (const std::exception& e) { if (r.ok) r.backup = false; else fail (String::fromUTF8 (e.what())); }
        if (! r.ok) giveBack(); else if (aside != juce::File()) keep (std::exchange (aside, {}));
        return r;
    }

private:
    bool fail (const String& why) { r.ok = false; r.problem = why; return false; }
    juce::File beside (const juce::File& f) { return temp.add (f.getSiblingFile (f.getFileName() + "." + newId().substring (0, 8) + ".part")); }
    /** Gives a version from before a name that nobody else has, where somebody can find it. If that is not possible either, it stays where it is. */
    void keep (const juce::File& version)
    {
        const auto to = moveToFree (version, target.getParentDirectory(), target.getFileNameWithoutExtension() + " (version before)", target.getFileExtension());
        std::erase (temp.files, version); // whatever has become of it, it is not to be cleared away with the rest
        r.kept.push_back (to == juce::File() ? version : to);
    }

    /** Sees to what earlier saves have left behind when they were broken off. Nobody else is saving here now, so none of it belongs to anybody. */
    bool tidyUp()
    {
        if (const auto back = putBack (target, true); back.state == Recovery::State::failed) { r.survivor = back.version; return fail (back.problem (target)); }
        // Copies that were being written. They never got their name, and the version that they were made from is there.
        for (auto& left : { leftBeside (target, ".part"), leftBeside (target.getSiblingFile (target.getFileName() + ".bak"), ".part") })
            for (auto& f : left) if (juce::Time::getCurrentTime() - f.getLastModificationTime() > juce::RelativeTime::hours (1)) f.deleteFile();
        // Versions that lie aside although the file is there. How old they are says nothing about whether somebody needs them: a file that is renamed keeps its age. So one only goes when the same content has a name.
        for (auto& f : versionsAside (target)) if (f.hasIdenticalContentTo (target) || (backup.existsAsFile() && f.hasIdenticalContentTo (backup))) f.deleteFile(); else keep (f);
        return true;
    }

    /** Step 1: all of the new version, on the disk and read back. */
    bool writeNew()
    {
        const auto size = text.getNumBytesAsUTF8(); part = beside (target);
        {
            juce::FileOutputStream o (part); if (! o.openedOk()) return fail (fileProblem (lastFileError()));
            const bool written = o.write (text.toRawUTF8(), size); o.flush();
            if (! written || o.getStatus().failed()) return fail (fileProblem (lastFileError()));
        }
        juce::MemoryBlock back;
        if (! part.loadFileAsData (back) || back.getSize() != size || std::memcmp (back.getData(), text.toRawUTF8(), size) != 0) return fail ("What was written cannot be read back");
        r.hash = contentHash (part, {}); saveStep (1); return true;
    }

    /** Steps 2 to 7. Once the old file is held, nobody can write into it until the new one is in its place. So what is compared and copied is what is replaced. */
    void replace()
    {
        for (int turn = 0;; ++turn)
        {
            std::unique_ptr<FileGuard> old; if (target.existsAsFile()) old = std::make_unique<FileGuard> (target);
            if (old && ! old->handle) { if (turn + 1 >= tries) { fail (fileProblem (old->error)); return; } juce::Thread::sleep (100); continue; }
            saveStep (2);
            if (old && ! mayBeReplaced()) return;
            wantsBackup = old && backup != juce::File(); copied = wantsBackup && copyOld(); saveStep (3);
            const auto e = old ? replaceOld (*old) : moveToNew (part, target) ? 0u : std::max (1u, lastFileError());
            if (e == 0) { finish(); return; }
            copy.deleteFile();
            // Somebody else has put a file here. It is looked at like one that was there from the start.
            const bool another = old ? e == replacedMeanwhile || e == nameIsTaken : target.existsAsFile();
            if (! giveBack()) { fail (fileProblem (e)); return; }
            if (another && turn < 50) continue;
            if (! old || turn + 1 >= tries) { fail (fileProblem (e)); return; }
            juce::Thread::sleep (100);
        }
    }

    /** Whether the file that is there is the one that whoever saves has seen. If not, that is said, or with `keepOther` it gets a name of its own first. */
    bool mayBeReplaced()
    {
        if (expected.kind == Expected::anything || (expected.kind == Expected::content && contentHash (target, {}) == expected.hash)) return true;
        if (! keepOther) { r.conflict = true; return fail (target.getFileName() + (expected.kind == Expected::nothing ? " is already there" : " has been changed by somebody else")); }
        const auto other = beside (target);
        if (! target.copyFileTo (other) || ! other.hasIdenticalContentTo (target)) return fail ("The other version could not be kept");
        other.setReadOnly (false);
        r.other = moveToFree (other, target.getParentDirectory(), target.getFileNameWithoutExtension() + " (other version)", target.getFileExtension());
        return r.other != juce::File() || fail ("The other version could not be kept. " + fileProblem (lastFileError()));
    }

    /** Copies the version before. It gets the name of the backup last, so a save that fails leaves the backup from before alone, and a copy that fails halfway never gets that name. */
    bool copyOld() { copy = beside (backup); const bool ok = target.copyFileTo (copy) && copy.hasIdenticalContentTo (target); copy.setReadOnly (false); return ok; }

    juce::uint32 replaceOld (const FileGuard& old)
    {
        saveStep (4);
        // In one step the old version is gone afterwards. So where it has not been copied, or somebody else may be saving, it is moved aside first.
        return replaceHeld (part, target, old, expected.kind != Expected::anything || (wantsBackup && ! copied), aside);
    }

    /** After a replacement that stopped halfway the old version lies aside. It gets its name back, or one of its own when somebody has taken that. False when it got neither. Then nothing more is tried, and `survivor` says where it is. */
    bool giveBack()
    {
        if (aside == juce::File()) return true;
        const auto e = patiently (tries, [&] (juce::uint32& why) { if (moveToNew (aside, target)) return true; why = lastFileError(); return target.exists(); });
        if (e != 0) { r.survivor = std::exchange (aside, {}); return false; }
        if (aside.exists()) keep (aside);
        aside = juce::File(); return true;
    }

    /** The new version has its name. The one before becomes the backup: its copy, or itself when there was no room for a copy. When it cannot be the backup, it gets another name. */
    void finish()
    {
        saveStep (6); r.ok = true;
        if (wantsBackup) r.backup = copied ? moveOver (copy, backup, tries) == 0 : aside != juce::File() && moveOver (aside, backup, tries) == 0;
        saveStep (7);
        if (r.backup) { if (aside != juce::File()) aside.deleteFile(); } // it is the backup, or nobody wants one
        else if (aside != juce::File()) keep (aside);
        else if (copied) keep (copy);
        aside = juce::File();
    }

    const juce::File target, backup; const String text; const Expected expected; const int tries; const bool keepOther;
    Written r; Temps temp; juce::File part, copy, aside; bool wantsBackup = false, copied = false;
};
} // namespace

Written writeSafely (const juce::File& target, const String& text, const juce::File& backup, int tries, const Expected& expected, bool keepOther) { return Save (target, text, backup, tries, expected, keepOther).run(); }
} // namespace yosegi
