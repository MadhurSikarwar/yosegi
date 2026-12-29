#include "Cache.h"
#include "System.h"

namespace yosegi
{
using juce::File;
[[noreturn]] static void fail (const String& m) { throw std::runtime_error (m.toStdString()); }

String fingerprint (const String& text) { Sha256 h; h.add (text.toRawUTF8(), text.getNumBytesAsUTF8()); return h.text(); }
String fingerprint (const File& f, const Job& job, bool afresh)
{
    struct Seen { FileState state; String sha; }; static juce::CriticalSection lock; static std::map<String, Seen> seen; const auto name = f.getFullPathName(); const auto before = stateOf (f);
    if (! afresh) { const juce::ScopedLock l (lock); if (const auto i = seen.find (name); i != seen.end() && i->second.state == before) return i->second.sha; }
    juce::FileInputStream in (f); if (! in.openedOk()) fail ("Cannot open " + name); Sha256 h; std::vector<char> buf (1 << 21); int64 sum = 0; for (;;) { const int n = in.read (buf.data(), (int) buf.size()); if (n <= 0) break; h.add (buf.data(), (size_t) n); sum += n; job.check(); } if (sum < before.size) fail (name + " could not be read to its end"); /* a bad place on the disk, or a network that went away */ const auto sha = h.text();
    if (stateOf (f) == before) { const juce::ScopedLock l (lock); if (seen.size() > 20000) seen.clear(); seen[name] = { before, sha };
        // Most of what is looked at is gone soon, such as the sound of an export on its way. So each time two others are asked whether they are still there, in turn. Only those of our own, because a drive of the network that is gone would keep everybody waiting.
        static String turn; for (int k = 0; k < 2 && ! seen.empty(); ++k) { auto i = seen.upper_bound (turn); if (i == seen.end()) i = seen.begin(); turn = i->first; if (const File x (turn); x.isAChildOf (Folders::home()) && ! x.existsAsFile()) seen.erase (i); } } return sha;
}

static constexpr int listVersion = 1;
static File listOf (const File& f) { return f.withFileExtension ("json"); }

CachedSound lookAtCached (const File& f, int channels, const Job& job, bool afresh)
{
    CachedSound r; const auto bytes = f.getSize(); if (! f.existsAsFile()) return r; r.state = CachedSound::damaged; if (bytes <= 0 || bytes % (4 * channels) != 0) return r; r.frames = bytes / (4 * channels); const auto list = listOf (f); if (! list.existsAsFile()) { r.state = CachedSound::unlisted; return r; }
    try
    {
        const auto v = readJson (list, 1 << 20); if ((int) v["version"] != listVersion || (int64) v["bytes"] != bytes || (int) v["channels"] != channels) return r; r.made = v["made"].toString(); r.legacy = v["legacy"]; r.from = v["from"].toString(); if (v["sha256"].toString() != fingerprint (f, job, afresh)) return r;
        r.state = CachedSound::good; list.setLastModificationTime (juce::Time::getCurrentTime()); /* it counts as used now */
    }
    catch (const Cancelled&) { throw; } catch (const std::exception&) {} return r;
}
void publishCached (const File& part, const File& to, int channels, const String& made, const String& about, const Job& job, bool legacy, const String& from)
{
    auto* o = new juce::DynamicObject(); const var v (o); o->setProperty ("version", listVersion); o->setProperty ("sha256", fingerprint (part, job)); o->setProperty ("bytes", part.getSize()); o->setProperty ("channels", channels); o->setProperty ("made", made); o->setProperty ("about", about.substring (0, 400)); if (legacy) o->setProperty ("legacy", true); if (from.isNotEmpty()) o->setProperty ("from", from);
    // The sound comes first. If the program ends before the list is there, the old list does not fit the new sound, or there is none, and it is made again.
    if (part != to) if (const auto e = moveOver (part, to)) fail (to.existsAsFile() ? "A sound in the cache is damaged and in use. Close the project that plays it, then try again" : "Could not write to " + to.getParentDirectory().getFullPathName() + ". " + fileProblem (e)); if (const auto w = writeSafely (listOf (to), juce::JSON::toString (v, true)); ! w) fail ("Could not write to " + to.getParentDirectory().getFullPathName() + ". " + w.problem);
}

void noteOrigin (const File& f, const String& from) { try { auto v = readJson (listOf (f), 1 << 20); if (auto* o = v.getDynamicObject(); o && v["from"].toString() != from) { o->setProperty ("from", from); writeSafely (listOf (f), juce::JSON::toString (v, true)); } } catch (const std::exception&) {} }

Source cachedSound (const char* kind, const String& recipe, int channels, int64 frames, const std::function<void (const File&)>& make, const Job& job)
{
    const auto made = fingerprint (recipe); const auto f = Folders::cache (kind).getChildFile (made.substring (0, 40) + ".f32"); const Source r { f.getFullPathName(), frames, channels }; NamedLock lock ("yosegi-cache-" + f.getFileNameWithoutExtension()); while (! lock.enter (100)) job.check();
    if (const auto c = lookAtCached (f, channels, job); c.state == CachedSound::good && c.made == made && c.frames == frames) return r;
    const auto part = f.getSiblingFile (f.getFileNameWithoutExtension() + "." + newId().substring (0, 6) + ".part"); struct Clean { File f; ~Clean() { f.deleteFile(); } } clean { part }; needRoom (part.getParentDirectory(), frames * 4 * channels); make (part); if (part.getSize() != frames * 4 * channels) fail ("The edited clip is incomplete"); publishCached (part, f, channels, made, recipe, job); return r;
}

/** How the names of folders begin that nobody uses any more. */
static constexpr const char* droppedFolder = ".old-";
/** Moves a folder out of the way before deleting it, so that nobody finds half of it. Leaves one alone that is in use. */
bool dropFolder (const File& d)
{
    const auto away = d.getSiblingFile (droppedFolder + newId());
    // A virus scanner that looks at one of the files for a moment keeps the folder from being moved, as somebody who plays it does.
    if (patiently (5, [&] (juce::uint32& why) { if (unused (d) && moveToNew (d, away)) return true; why = lastFileError(); return false; }) != 0) return false;
    away.deleteRecursively(); return true; // what cannot be deleted yet goes with the next trimCache
}

void trimCache (int64 mostBytes, const std::set<String>& keep)
{
    for (auto& d : Folders::cache ("stems").findChildFiles (File::findDirectories, false, String (droppedFolder) + "*")) d.deleteRecursively(); // what dropFolder could not delete at once
    struct Entry { File f; int64 bytes; juce::Time used; }; std::vector<Entry> all; int64 sum = 0; const auto now = juce::Time::getCurrentTime();
    for (auto& d : Folders::cache ("stems").findChildFiles (File::findDirectories, false)) { if (d.getFileName().startsWithChar ('.')) continue; int64 n = 0; bool wanted = false; for (auto& f : d.findChildFiles (File::findFiles, false)) { n += f.getSize(); wanted |= keep.contains (f.getFullPathName()); } sum += n; const auto list = d.getChildFile ("stems.json"); if (! wanted) all.push_back ({ d, n, (list.existsAsFile() ? list : d).getLastModificationTime() }); }
    const auto clips = Folders::cache ("clips"); for (auto& f : clips.findChildFiles (File::findFiles, false, "*.f32")) { const auto list = listOf (f); sum += f.getSize(); if (! keep.contains (f.getFullPathName())) all.push_back ({ f, f.getSize(), (list.existsAsFile() ? list : f).getLastModificationTime() }); }
    std::sort (all.begin(), all.end(), [] (auto& a, auto& b) { return a.used < b.used; });
    for (auto& e : all)
    {
        if (sum <= mostBytes) break; if (now - e.used < juce::RelativeTime::hours (12)) continue; if (e.f.isDirectory()) { if (dropFolder (e.f)) sum -= e.bytes; continue; }
        // Whoever is making or looking at it right now keeps it, and so does whoever has it open.
        NamedLock lock ("yosegi-cache-" + e.f.getFileNameWithoutExtension()); if (lock.enter (0) && removeUnused (e.f)) { sum -= e.bytes; listOf (e.f).deleteFile(); }
    }
    for (auto* kind : { "clips", "pcm" }) for (auto& l : Folders::cache (kind).findChildFiles (File::findFiles, false, "*.json")) if (now - l.getLastModificationTime() > juce::RelativeTime::days (1) && ! l.withFileExtension ("f32").existsAsFile()) l.deleteFile();
    // What a program was still writing when it ended. Nothing that is being written stays untouched for a day.
    for (auto* kind : { "clips", "pcm" }) for (auto& f : Folders::cache (kind).findChildFiles (File::findFiles, false, "*.part")) if (now - f.getLastModificationTime() > juce::RelativeTime::days (1)) f.deleteFile();
}

CacheSize cacheSize()
{
    CacheSize r; for (auto& f : Folders::cache ("pcm").findChildFiles (File::findFiles, false, "*.f32")) { r.decoded += f.getSize(); ++r.recordings; } for (auto& f : Folders::cache ("clips").findChildFiles (File::findFiles, false, "*.f32")) { r.made += f.getSize(); ++r.others; } for (auto& f : Folders::cache ("stems").findChildFiles (File::findFiles, true, "*.f32")) { r.made += f.getSize(); ++r.others; } return r;
}
/** The channels and the rate that a list or a name tells. */
static int channelsOf (const File& f) { try { return juce::jlimit (1, 2, (int) readJson (listOf (f), 1 << 20)["channels"]); } catch (const std::exception&) { return 1; } }
static int rateOf (const File& f) { return f.getFileNameWithoutExtension().fromLastOccurrenceOf ("_", false, false).getIntValue(); }
static bool timedOf (const File& f) { return f.getFileName().contains (timedMark); }
/** Whether a recording is still there, and still the one that a sound was decoded from. */
static bool sameRecording (const CachedSound& c, const File& f, const Job& job) { if (! File::isAbsolutePath (c.from)) return false; const File from (c.from); try { return from.existsAsFile() && c.made == madeFrom (fingerprint (from, job), rateOf (f), channelsOf (f), timedOf (f)); } catch (const Cancelled&) { throw; } catch (const std::exception&) { return false; } }
CacheCheck checkCache (const Job& job)
{
    CacheCheck r; std::vector<File> all; int64 sum = 0, done = 0; for (auto* kind : { "pcm", "clips" }) for (auto& f : Folders::cache (kind).findChildFiles (File::findFiles, false, "*.f32")) all.push_back (f); const auto stems = Folders::cache ("stems").findChildFiles (File::findDirectories, false); for (auto& f : all) sum += f.getSize(); for (auto& d : stems) for (auto& f : d.findChildFiles (File::findFiles, false, "*.f32")) sum += f.getSize();
    auto tell = [&] (const File& f, int64 bytes) { job.check(); job.update (sum > 0 ? (double) done / (double) sum : 0, f.getFileName()); done += bytes; };
    for (auto& f : all)
    {
        const auto bytes = f.getSize(); tell (f, bytes); const bool decoded_ = f.getParentDirectory().getFileName() == "pcm"; CachedSound c; String mend;
        {
            NamedLock lock ("yosegi-cache-" + f.getFileNameWithoutExtension()); if (! lock.enter (500)) { ++r.busy; continue; } /* somebody may be looking at it for a moment */ if (! f.existsAsFile()) continue; c = lookAtCached (f, channelsOf (f), job, true); if (c.state == CachedSound::good) { ++r.whole; continue; } if (c.state == CachedSound::unlisted) { ++r.unlisted; continue; }
            if (! decoded_) { if (removeUnused (f)) { listOf (f).deleteFile(); ++r.dropped; } else ++r.busy; continue; } if (sameRecording (c, f, job)) mend = c.from;
        }
        // Decoding it takes the same lock.
        if (mend.isEmpty()) r.lost.add (c.from.isEmpty() ? f.getFileName() : File (c.from).getFileName()); else try { importMedia (File (mend), rateOf (f), job.part (0, 0), timedOf (f)); ++r.mended; } catch (const Cancelled&) { throw; } catch (const std::exception&) { ++r.busy; }
    }
    for (auto& d : stems)
    {
        if (d.getFileName().startsWithChar ('.')) continue; bool whole = false; int n = 0; try { const auto v = readJson (d.getChildFile ("stems.json"), 1 << 20); whole = true; const bool old = (int) v["version"] == 1; if (auto* o = v["stems"].getDynamicObject()) for (auto& p : o->getProperties()) { const auto f = d.getChildFile (p.name.toString() + ".f32"); tell (f, f.getSize()); ++n; whole = whole && f.existsAsFile() && p.value.toString() == (old ? contentHash (f, job) : fingerprint (f, job, true)); } whole = whole && n > 0; } catch (const Cancelled&) { throw; } catch (const std::exception&) { whole = false; }
        if (whole) r.whole += n; else { NamedLock lock ("yosegi-separation"); /* whoever makes stems replaces these folders */ if (lock.enter (0) && dropFolder (d)) ++r.dropped; else ++r.busy; }
    }
    return r;
}
int64 dropDecoded (const std::set<String>& keep, const Job& job)
{
    int64 freed = 0; const auto all = Folders::cache ("pcm").findChildFiles (File::findFiles, false, "*.f32"); int k = 0; for (auto& f : all)
    {
        job.update ((double) k++ / all.size(), f.getFileName()); job.check(); if (keep.contains (f.getFullPathName())) continue; NamedLock lock ("yosegi-cache-" + f.getFileNameWithoutExtension()); if (! lock.enter (500)) continue; CachedSound c; try { const auto v = readJson (listOf (f), 1 << 20); c.made = v["made"].toString(); c.from = v["from"].toString(); } catch (const std::exception&) { continue; }
        const auto bytes = f.getSize(); if (sameRecording (c, f, job) && removeUnused (f)) { listOf (f).deleteFile(); freed += bytes; }
    } return freed;
}

std::shared_ptr<void> keepInPlace (const File& f)
{
    // Only what is kept for later. Temporary sounds are deleted by whoever made them, whether somebody still plays them or not.
    const auto kind = f.getParentDirectory(), all = Folders::home().getChildFile ("cache"); if (kind != all.getChildFile ("pcm") && kind != all.getChildFile ("clips") && kind.getParentDirectory() != all.getChildFile ("stems")) return {}; auto g = std::make_shared<FileGuard> (f, false); return g->handle ? g : nullptr;
}
} // namespace yosegi
