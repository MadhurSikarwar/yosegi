#include "Media.h"
#include "Cache.h"
#include "Separate.h"
#include "System.h"
#include <thread>

namespace yosegi
{
[[noreturn]] static void fail (const String& m) { throw std::runtime_error (m.toStdString()); }
void Job::check() const { for (;; juce::Thread::sleep (30)) { if (cancelled && cancelled()) throw Cancelled(); if (! paused || ! paused()) return; } }
Job Job::part (double lo, double hi, const String& what) const { return { [f = progress, lo, hi, what] (double p, const String& m) { if (f) f (lo + (hi - lo) * p, m.isEmpty() ? what : m); }, cancelled, paused }; }

juce::File Folders::home()
{
    static const auto f = [] { const auto env = juce::SystemStats::getEnvironmentVariable ("YOSEGI_HOME", {}); auto d = env.isNotEmpty() ? juce::File (env) : juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".yosegi"); d.createDirectory(); return d; }(); return f;
}

/** A folder with a lock that Windows lets go of when the program ends, however it ends. The thread that holds it lives as long as the program. */
juce::File Folders::temporary()
{
    static const struct Run
    {
        juce::File f = cache ("bounces").getChildFile ("run-" + newId()); juce::WaitableEvent ready, end; std::thread holder; Run() { holder = std::thread ([this, own = juce::File (f)] { juce::InterProcessLock lock (runLock (own.getFileName())); lock.enter (-1); own.createDirectory(); ready.signal(); end.wait (-1); own.deleteRecursively(); }); ready.wait (-1); } ~Run() { end.signal(); holder.join(); }
    } run; const auto f = run.f; if (! f.isDirectory()) f.createDirectory(); return f; // a copy, because asking Windows about a file changes the text inside it, and many threads come here. The one that holds the lock has its own as well
}
void clearTemporary()
{
    const auto mine = Folders::temporary(); for (auto& d : mine.getParentDirectory().findChildFiles (juce::File::findDirectories, false, "run-*")) { if (d == mine) continue; juce::InterProcessLock lock (Folders::runLock (d.getFileName())); if (lock.enter (0)) d.deleteRecursively(); }
    for (auto& f : mine.getParentDirectory().findChildFiles (juce::File::findFiles, false)) if (juce::Time::getCurrentTime() - f.getLastModificationTime() > juce::RelativeTime::days (1)) f.deleteFile(); // from versions that had no folders
    // Results that were being written when the program ended. They have no real name yet, so nothing refers to them.
    for (auto* kind : { "pcm", "clips" }) for (auto& f : Folders::cache (kind).findChildFiles (juce::File::findFiles, false, "*.part;*.layer;*.mid")) if (juce::Time::getCurrentTime() - f.getLastModificationTime() > juce::RelativeTime::days (1)) f.deleteFile();
}

static Written writeNow (const juce::File& target, const String& text, const juce::File& backup, int tries, const Expected& expected, bool keepOther);
Written writeSafely (const juce::File& target, const String& text, const juce::File& backup, int tries, const Expected& expected, bool keepOther) { try { return writeNow (target, text, backup, tries, expected, keepOther); } catch (const std::exception& e) { Written r; r.problem = String::fromUTF8 (e.what()); return r; } }
Written writeNow (const juce::File& target, const String& text, const juce::File& backup, int tries, const Expected& expected, bool keepOther)
{
    Written r; auto failed = [&r] (const String& why) { r.ok = false; r.problem = why; return r; }; tries = std::max (1, tries);
    // Whoever writes the same file at the same time waits for the other to finish: a lock of Windows for this computer, and a file beside it for others that share the folder.
    juce::InterProcessLock here ("yosegi-" + cacheKey (target.getFullPathName().toLowerCase())); if (! here.enter (tries * 1000)) return failed ("Another program is saving the same file"); const SaveLock everywhere (target, tries * 1000); if (! everywhere.handle) return failed (fileProblem (everywhere.error));
    putBack (target, true); // a save that was broken off on a drive that needs two steps
    // Copies that were being written when a program or the computer stopped. They never got their name, and nobody else is writing here now.
    for (auto& left : { leftBeside (target, ".part"), leftBeside (target.getSiblingFile (target.getFileName() + ".bak"), ".part"), leftBeside (target, ".before") }) for (auto& f : left) if (juce::Time::getCurrentTime() - f.getLastModificationTime() > juce::RelativeTime::hours (1)) f.deleteFile();
    Temps temp; const auto size = text.getNumBytesAsUTF8(); auto beside = [&temp] (const juce::File& f) { return temp.add (f.getSiblingFile (f.getFileName() + "." + newId().substring (0, 8) + ".part")); }; const auto part = beside (target);
    { juce::FileOutputStream o (part); bool ok = o.openedOk(); if (! ok) return failed (fileProblem (lastFileError())); ok = o.write (text.toRawUTF8(), size); o.flush(); if (! ok || o.getStatus().failed()) return failed (fileProblem (lastFileError())); }
    if (juce::MemoryBlock back; ! part.loadFileAsData (back) || back.getSize() != size || std::memcmp (back.getData(), text.toRawUTF8(), size) != 0) return failed ("What was written cannot be read back"); const auto hash = contentHash (part, {}); saveStep (1);
    // From here until the new file is in its place, nobody can write into the old one. So what is compared and copied is what is replaced.
    juce::File copy, aside; for (int i = 0;; ++i)
    {
        std::unique_ptr<FileGuard> old; if (target.existsAsFile()) { old = std::make_unique<FileGuard> (target); if (! old->handle) { if (i + 1 < tries) { juce::Thread::sleep (100); continue; } return failed (fileProblem (old->error)); } } saveStep (2);
        if (old && expected.kind != Expected::anything && (expected.kind == Expected::nothing || contentHash (target, {}) != expected.hash))
        {
            if (! keepOther) { r.conflict = true; return failed (expected.kind == Expected::nothing ? target.getFileName() + " is already there" : target.getFileName() + " has been changed by somebody else"); }
            const auto other = beside (target); if (! target.copyFileTo (other) || ! other.hasIdenticalContentTo (target)) return failed ("The other version could not be kept"); other.setReadOnly (false); r.other = moveToFree (other, target.getParentDirectory(), target.getFileNameWithoutExtension() + " (other version)", target.getFileExtension()); if (r.other == juce::File()) return failed ("The other version could not be kept. " + fileProblem (lastFileError()));
        }
        // The version before is copied first and gets its name last. So a save that fails leaves the one before that alone, and a copy that fails halfway never gets the name.
        const bool keep = old && backup != juce::File(); if (keep) { copy = beside (backup); r.backup = target.copyFileTo (copy) && copy.hasIdenticalContentTo (target); copy.setReadOnly (false); } saveStep (3);
        if (! old) { if (moveToNew (part, target)) break; const auto e = lastFileError(); if (target.existsAsFile() && i < 20) continue; /* somebody was quicker, so it is looked at */ return failed (fileProblem (e)); }
        saveStep (4); const auto e = replaceHeld (part, target, *old, expected.kind == Expected::content, aside); if (e == 0) break; if (keep) copy.deleteFile();
        // Somebody has put another file here. It is looked at like one that was there from the start. What had to be moved away for that is kept.
        if (e == 183 && aside != juce::File()) { moveToFree (aside, target.getParentDirectory(), target.getFileNameWithoutExtension() + " (version before)", target.getFileExtension()); aside = juce::File(); } if ((e == replacedMeanwhile || e == 183) && i < 50) continue;
        if (i + 1 >= tries) return failed (fileProblem (e)); juce::Thread::sleep (100);
    }
    saveStep (6); r.ok = true; r.hash = hash; if (copy != juce::File()) r.backup = r.backup && moveOver (copy, backup, tries) == 0; saveStep (7); if (aside != juce::File()) aside.deleteFile(); /* also when there is no backup, which is said: as a leftover it would come back when somebody deletes the project */ return r;
}

String toolPath (const String& name)
{
    const auto exe = name + (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::Windows ? ".exe" : ""), beside = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (exe).getFullPathName();
    if (juce::File (beside).existsAsFile()) return beside; if (const auto own = Folders::home().getChildFile ("ffmpeg").getChildFile (exe); own.existsAsFile()) return own.getFullPathName(); // where the setup puts the version that Yosegi is tested with
    for (auto& dir : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}), ";", "\"")) if (juce::File::isAbsolutePath (dir)) if (auto f = juce::File (dir).getChildFile (exe); f.existsAsFile()) return f.getFullPathName();
    // Where winget puts it. Programs that were already running do not see it on PATH yet.
    if (const auto f = juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Microsoft\\WinGet\\Links").getChildFile (exe); f.existsAsFile()) return f.getFullPathName();
    fail (name + " was not found. Choose Set up extras in the File menu to install FFmpeg.");
}

FFmpegSupport ffmpegSupport()
{
    FFmpegSupport r; try { toolPath ("ffprobe"); const auto said = runTool ({ toolPath ("ffmpeg"), "-hide_banner", "-version" }, {}, {}, { 0, 60 }); r.version = said.fromFirstOccurrenceOf ("ffmpeg version ", false, false).upToFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf ("-", false, false); r.works = true; for (auto* l : { "soxr", "mp3lame", "opus" }) r.works = r.works && said.contains ("--enable-lib" + String (l)); r.caged = mediaCaged(); r.old = olderThan (r.version, helperFile ("setup.ps1").loadFileAsString().fromFirstOccurrenceOf ("$version = '", false, false).upToFirstOccurrenceOf ("'", false, false)); } catch (const std::exception&) {} return r;
}
bool olderThan (const String& version, const String& other)
{
    auto parts = [] (const String& v) { std::array<int, 3> r {}; const auto a = juce::StringArray::fromTokens (v, ".", {}); for (int i = 0; i < std::min (3, a.size()); ++i) r[(size_t) i] = a[i].getIntValue(); return r; }; auto plain = [] (const String& v) { return v.isNotEmpty() && v.containsOnly ("0123456789."); }; return plain (version) && plain (other) && parts (version) < parts (other);
}

static bool isProgress (const String& l) { return l.containsChar ('=') && l.upToFirstOccurrenceOf ("=", false, false).trim().containsOnly ("abcdefghijklmnopqrstuvwxyz0123456789_"); }
static int seconds (const char* name, int otherwise) { const auto env = juce::SystemStats::getEnvironmentVariable (name, {}).getIntValue(); return env > 0 ? env : otherwise; }
int toolDeadline() { return seconds ("YOSEGI_TOOL_DEADLINE", 24 * 3600); }
int toolPatience() { return seconds ("YOSEGI_TOOL_PATIENCE", 600); }

/** Reads what a program says until it ends, and ends it when it has to. */
static String attend (Process& p, const String& name, const Job& job, const std::function<void (const String&)>& onLine, const ToolLimits& limits)
{
    using Bad = ToolFailure; if (! p.started()) throw ToolFailure (p.failure() == Process::Failure::notContained ? Bad::notContained : Bad::notStarted, p.failure() == Process::Failure::notContained ? "Windows does not let Yosegi keep " + name + " under control, so it was not started" : "Could not start " + name, p.detail());
    auto now = [] { return juce::Time::getMillisecondCounter(); }; auto span = [] (juce::uint32 ms) { return ms >= 120000 ? String (ms / 60000) + " minutes" : String (ms / 1000) + " seconds"; };
    juce::MemoryOutputStream all, line; char buf[4096]; auto heard = now(), start = now(); String place; const auto patience = (juce::uint32) (limits.quiet > 0 ? std::min (limits.quiet, toolPatience()) : toolPatience()) * 1000u, most = (juce::uint32) std::min (limits.total > 0 ? std::min (limits.total, toolDeadline()) : toolDeadline(), 2000000) * 1000u;
    auto follow = [&] { if (! job.paused || ! job.paused()) return; const auto from = now(); p.hold (true); job.check(); p.hold (false); start += now() - from; heard = now(); }; // the program itself stands still while the job is paused, and that time does not count
    // FFmpeg goes on reporting while it waits for a disk that does not answer. Only a report that has moved on counts as a sign of life.
    auto sign = [&] (const String& l) { const auto k = l.upToFirstOccurrenceOf ("=", false, false); if (k == "out_time_us") { if (l != place) { place = l; heard = now(); } } else if (! isProgress (l)) heard = now(); };
    auto whole = [&] { if (line.getDataSize()) { const auto l = line.toUTF8(); sign (l); if (onLine) onLine (l); } line.reset(); };
    for (;;)
    {
        follow(); if (job.cancelled && job.cancelled()) { p.kill(); throw Cancelled(); } const int n = p.read (buf, sizeof (buf), 50); if (n < 0) break; follow();
        if (now() - heard > patience) { p.kill(); throw ToolFailure (Bad::silent, name + " has not got any further for " + span (patience) + ", so it was stopped"); } if (now() - start > most) { p.kill(); throw ToolFailure (Bad::tooLong, name + " was not done after " + span (most) + ", so it was stopped"); } if (n == 0) continue;
        // Whoever reads the lines as they come needs only the last of them again, for what went wrong. So such a program may talk for as long as it works.
        all.write (buf, (size_t) n); if (onLine && all.getDataSize() > 1 << 19) { const juce::MemoryBlock last (static_cast<const char*> (all.getData()) + all.getDataSize() - (1 << 18), 1 << 18); all.reset(); all.write (last.getData(), last.getSize()); } if (all.getDataSize() > mostToolOutput) { p.kill(); throw ToolFailure (Bad::tooMuch, name + " said far more than there can be to say, so it was stopped"); }
        for (int i = 0; i < n; ++i) if (buf[i] == '\n' || buf[i] == '\r') whole(); else { line.writeByte (buf[i]); if (line.getDataSize() > 1 << 20) whole(); }
    }
    const auto text = all.toUTF8();
    if (p.exitCode (30000) != 0)
    {
        job.check(); auto lines = juce::StringArray::fromLines (text.trimEnd());
        for (int i = lines.size(); --i >= 0;) if (lines[i].trim().isEmpty() || isProgress (lines[i])) lines.remove (i); // progress lines, not messages
        throw ToolFailure (Bad::failed, lines.isEmpty() ? String ("The program stopped unexpectedly") : lines[lines.size() - 1].substring (0, 400));
    }
    return text;
}

String runTool (const juce::StringArray& args, const Job& job, const std::function<void (const String&)>& onLine, const ToolLimits& limits) { Process p (args); return attend (p, juce::File (args[0]).getFileNameWithoutExtension(), job, onLine, limits); }

/** Puts open files in the place of their names. */
static juce::StringArray handedOver (const juce::StringArray& args, Cage& cage)
{
    // Without a name, FFmpeg has to be told what to write.
    static const std::map<String, const char*> kinds { { ".wav", "wav" }, { ".aiff", "aiff" }, { ".flac", "flac" }, { ".mp3", "mp3" }, { ".m4a", "ipod" }, { ".opus", "opus" }, { ".ogg", "ogg" }, { ".mp4", "mp4" }, { ".ac3", "ac3" }, { ".eac3", "eac3" }, { ".mka", "matroska" }, { ".jpg", "image2pipe" } }; juce::StringArray r; int said = 0;
    for (int i = 0; i < args.size(); ++i)
    {
        const auto& a = args[i]; if (a == "-protocol_whitelist") { r.addArray ({ a, "fd" }); ++i; continue; }
        if (a == "-i" && i + 1 < args.size() && juce::File::isAbsolutePath (args[i + 1])) { const juce::File f (args[++i]); const int n = cage.read (f); if (n == 0) throw ToolFailure (ToolFailure::noFile, f.getFileName() + " cannot be read. " + fileProblem (lastFileError())); r.addArray ({ "-fd", String (n), "-i", "fd:" }); said = r.size(); continue; }
        if (i == args.size() - 1 && i > 0 && juce::File::isAbsolutePath (a)) { const juce::File f (a); const int n = cage.write (f, args.contains ("-n")); if (n == 0) throw ToolFailure (ToolFailure::noFile, "Could not write " + f.getFullPathName() + ". " + fileProblem (lastFileError())); if (r.indexOf ("-f", false, said) < 0) { const auto k = kinds.find (f.getFileExtension().toLowerCase()); if (k == kinds.end()) throw ToolFailure (ToolFailure::noFile, "Yosegi does not write files that end in " + f.getFileExtension()); r.addArray ({ "-f", k->second }); } r.addArray ({ "-fd", String (n), "fd:" }); continue; }
        r.add (a);
    }
    return r;
}
static String runCaged (const juce::StringArray& args, const Job& job, const std::function<void (const String&)>& onLine, const ToolLimits& limits)
{
    Cage cage; const auto a = handedOver (args, cage); Process p (a, &cage); cage.close(); const auto at = args.indexOf ("-i"); try { return attend (p, juce::File (args[0]).getFileNameWithoutExtension(), job, onLine, limits); }
    catch (const ToolFailure& e) { if (e.kind != ToolFailure::failed || at < 0) throw; throw ToolFailure (e.kind, String::fromUTF8 (e.what()).replace ("fd:", juce::File::isAbsolutePath (args[at + 1]) ? juce::File (args[at + 1]).getFileName() : args[at + 1])); }
}
bool mediaCaged (String* why)
{
    static std::mutex busy; static std::map<String, String> known; /* what went wrong, or nothing */ const auto ffmpeg = toolPath ("ffmpeg"), probe = toolPath ("ffprobe"); auto stamp = [] (const String& p) { const juce::File f (p); return p + "|" + String (f.getSize()) + "|" + String (f.getLastModificationTime().toMilliseconds()) + "|"; }; const auto key = stamp (ffmpeg) + stamp (probe) + String (Process::testFault.load()); const std::lock_guard guard (busy); if (const auto i = known.find (key); i != known.end()) { if (why) *why = i->second; return i->second.isEmpty(); }
    // A file that somebody sent has no say in this: what is tried is made here.
    // A busy computer or a full disk says nothing about FFmpeg. So that is tried again, and not remembered.
    String problem; for (int turn = 0; turn < 3; ++turn) { bool passing = false; problem.clear(); try
    {
        Temps temp; const auto wav = temp (".wav"), out = temp (".m4a"); { juce::MemoryOutputStream o; o << "RIFF"; o.writeInt (36 + 9600); o << "WAVEfmt "; o.writeInt (16); o.writeShort (1); o.writeShort (1); o.writeInt (48000); o.writeInt (96000); o.writeShort (2); o.writeShort (16); o << "data"; o.writeInt (9600); for (int i = 0; i < 4800; ++i) o.writeShort ((short) (8000 * std::sin (i * 0.05))); if (! wav.replaceWithData (o.getData(), o.getDataSize())) throw ToolFailure (ToolFailure::noFile, "The trial could not be written"); }
        auto kind = [&] (const juce::File& f) { juce::StringArray a { probe, "-v", "error", "-show_entries", "stream=codec_name", "-of", "csv=p=0" }; a.addArray (onlyFile (f)); return runCaged (a, {}, {}, { 20, 30 }).trim(); }; juce::StringArray a { ffmpeg, "-v", "error", "-nostdin", "-y" }; a.addArray (onlyFile (wav)); a.addArray ({ "-c:a", "aac", "-movflags", "+faststart", out.getFullPathName() });
        if (const auto k = kind (wav); k != "pcm_s16le") problem = "ffprobe took a WAV file for " + k.quoted(); else { runCaged (a, {}, {}, { 20, 30 }); if (const auto q = kind (out); q != "aac") problem = "ffprobe took an AAC file for " + q.quoted(); }
    } catch (const ToolFailure& e) { passing = e.kind == ToolFailure::silent || e.kind == ToolFailure::tooLong || e.kind == ToolFailure::noFile; problem = String::fromUTF8 (e.what()) + (e.detail.isEmpty() ? String() : " " + e.detail); } catch (const std::exception& e) { problem = String::fromUTF8 (e.what()); }
        if (! passing) { known[key] = problem; break; } } if (why) *why = problem; return problem.isEmpty();
}
String runMedia (const juce::StringArray& args, const Job& job, const std::function<void (const String&)>& onLine, const ToolLimits& limits) 
{
    if (mediaCaged()) return runCaged (args, job, onLine, limits);
    // FFmpeg would only say that something is wrong. Opening the files first says what.
    Cage look; for (int i = 0; i + 1 < args.size(); ++i) if (args[i] == "-i" && juce::File::isAbsolutePath (args[i + 1])) if (const juce::File f (args[i + 1]); look.read (f) == 0) throw ToolFailure (ToolFailure::noFile, f.getFileName() + " cannot be read. " + fileProblem (lastFileError())); look.close();
    if (const auto& last = args[args.size() - 1]; juce::File::isAbsolutePath (last) && args[args.size() - 2] != "-i") if (const juce::File f (last); ! f.getParentDirectory().isDirectory()) throw ToolFailure (ToolFailure::noFile, "Could not write " + last + ". " + fileProblem (3)); return runTool (args, job, onLine, limits);
}

juce::StringArray onlyFile (const juce::File& f, bool picture)
{
    static const String sound ("wav,w64,aiff,flac,mp3,aac,loas,ogg,mov,matroska,asf,avi,mpeg,mpegts,caf,au,ac3,eac3,ac4,dts,dtshd,truehd,mlp,amr,ape,wv,tta,tak,dsf,iff,flv,mpc,mpc8,rm,voc,wtv,mxf,gxf,nut,sox,oma,qcp,shn,ivf,dv,r3d,av1"), pictures ("image2,jpeg_pipe,png_pipe,mjpeg,webp_pipe,bmp_pipe,tiff_pipe,gif,gif_pipe,apng");
    juce::StringArray r { "-protocol_whitelist", "file", "-format_whitelist", picture ? pictures : sound };
    // Artwork at the beginning can be larger than what FFmpeg looks at to find out what a file is. Then its name says it.
    if (static const std::map<String, const char*> tagged { { ".mp3", "mp3" }, { ".flac", "flac" }, { ".aac", "aac" } }; ! picture) if (const auto k = tagged.find (f.getFileExtension().toLowerCase()); k != tagged.end()) { juce::uint8 h[10] {}; juce::FileInputStream in (f); if (in.openedOk() && in.read (h, 10) == 10 && std::memcmp (h, "ID3", 3) == 0 && ((h[6] & 0x7f) << 21 | (h[7] & 0x7f) << 14) > 4 << 20) r.addArray ({ "-f", k->second }); }
    r.addArray ({ "-i", f.getFullPathName() }); return r;
}

static const juce::StringArray audioExt { ".mp3", ".wav", ".flac", ".aac", ".m4a", ".ogg", ".opus", ".aif", ".aiff", ".wma" }, videoExt { ".mp4", ".mov", ".mkv", ".avi", ".webm" };
bool isMediaFile (const juce::File& f) { const auto e = f.getFileExtension().toLowerCase(); return f.existsAsFile() && (audioExt.contains (e) || videoExt.contains (e)); }
bool present (const Source& s) { const auto n = pcmBytes (s); return n && juce::File (s.path).getSize() >= *n; }
bool ownCache (const Source& s) { return juce::File::isAbsolutePath (s.path) && ! s.path.contains ("..") && juce::File (s.path).isAChildOf (Folders::home().getChildFile ("cache")); }
static juce::File placesFile() { return Folders::home().getChildFile ("places.txt"); }
/** Server and folder of a network path, or nothing for a local one. */
static String shareOf (const String& path) { const auto p = path.replaceCharacter ('/', '\\').toLowerCase(); if (! p.startsWith ("\\\\") || p.startsWith ("\\\\?\\") || p.startsWith ("\\\\.\\")) return {}; const auto a = juce::StringArray::fromTokens (p.substring (2), "\\", {}); return a.size() > 1 && a[0].isNotEmpty() ? a[0] + "\\" + a[1] : String(); }
bool mayOpen (const String& path, const juce::File& project) { if (path.length() < 3) return false; if (path[1] == ':') return path[2] == '\\' || path[2] == '/'; const auto share = shareOf (path); return share.isNotEmpty() && (share == shareOf (project.getFullPathName()) || juce::StringArray::fromLines (placesFile().loadFileAsString()).contains (share)); }
juce::File reachable (const String& path, const juce::File& project) { return mayOpen (path, project) ? juce::File (path) : juce::File(); }
void allowPlace (const String& path) { const auto share = shareOf (path); if (share.isEmpty()) return; auto all = juce::StringArray::fromLines (placesFile().loadFileAsString()); all.removeEmptyStrings(); if (all.contains (share)) return; all.add (share); writeSafely (placesFile(), all.joinIntoString ("\n") + "\n"); }
/** Everything in a project that names a file of the cache. */
template <typename F> static void sourcesOf (Project& p, F f) { for (auto& [id, m] : p.media) f (m.source); std::vector<String> ids { "master" }; for (auto& t : p.tracks) ids.push_back (t->id); for (auto& id : ids) { auto* t = p.edit (id); for (auto& e : t->effects) f (e.impulse); for (auto& c : t->clips) { f (c.source); f (c.dry); for (auto& e : c.effects) f (e.impulse); } } }
void keepOwnCache (Project& p) { sourcesOf (p, [] (Source& s) { if (! ownCache (s)) s.path.clear(); }); }
juce::StringArray strangePlaces (const Project& p, const juce::File& project)
{
    juce::StringArray r; auto look = [&] (const String& path) { if (const auto s = shareOf (path); s.isNotEmpty() && ! mayOpen (path, project)) r.addIfNotAlreadyThere ("\\\\" + s); }; auto rooms = [&] (const std::vector<Effect>& fx) { for (auto& e : fx) look (e.impulsePath); };
    for (auto& [id, m] : p.media) if (m.kind != Media::Kind::stem) look (m.originalPath); if (p.master) rooms (p.master->effects); for (auto& t : p.tracks) { rooms (t->effects); for (auto& c : t->clips) rooms (c.effects); } look (p.exporting.cover); return r;
}
var readJson (const juce::File& f, int64 most, String* hash)
{
    for (int i = 0; i < 3 && ! f.existsAsFile(); ++i) putBack (f); /* somebody may be saving it at this moment */ if (! f.existsAsFile()) fail ("File not found: " + f.getFullPathName()); juce::MemoryBlock m; if (const auto e = readWhole (f, m, most)) fail (f.getSize() > most ? f.getFileName() + " is too large to be a file of this kind" : f.getFileName() + " cannot be read. " + fileProblem (e)); if (hash) *hash = contentHash (m);
    var v; if (const auto r = juce::JSON::parse (String::createStringFromData (m.getData(), (int) m.getSize()), v); r.failed()) fail (f.getFileName() + " is damaged (" + r.getErrorMessage() + ")"); return v;
}
juce::File recoveryFile (const juce::File& folder, const String& id) { return folder.getChildFile ((safeName (id) ? id : cacheKey (id)) + ".json"); }
String cacheKey (const String& s)
{
    juce::uint64 a = 0xcbf29ce484222325ull, b = 0x9e3779b97f4a7c15ull; for (auto p = s.toUTF8(); ! p.isEmpty();) { const auto c = (juce::uint64) p.getAndAdvance(); a = (a ^ c) * 0x100000001b3ull; b = (b + c) * 0xff51afd7ed558ccdull; b ^= b >> 32; }
    return String::toHexString ((int64) a).paddedLeft ('0', 16) + String::toHexString ((int64) b).paddedLeft ('0', 16);
}

/** Adds the tags of a file or stream under one spelling. What belongs to the old file rather than to the music is left out. */
static void readTags (std::map<String, String>& to, const var& from)
{
    static const juce::StringArray known { "title", "artist", "album", "album_artist", "composer", "performer", "genre", "date", "comment", "track", "disc", "lyrics", "copyright", "publisher" }, old { "encoder", "encoded_by", "major_brand", "minor_version", "compatible_brands", "creation_time", "handler_name", "vendor_id", "language", "duration", "bps", "number_of_frames", "number_of_bytes", "itunsmpb", "itunnorm", "itunpgap", "metadata_block_picture", "coverart" };
    if (auto* o = from.getDynamicObject()) for (auto& p : o->getProperties()) { const auto name = p.name.toString(), low = name.toLowerCase(); if (old.contains (low) || low.startsWith ("_statistics") || low.startsWith ("id3v2_priv")) continue; to[known.contains (low) ? low : name] = p.value.toString(); }
}

Probe probe (const juce::File& f, const Job& job)
{
    String text; try { juce::StringArray a { toolPath ("ffprobe"), "-v", "error", "-print_format", "json", "-show_format", "-show_streams" }; a.addArray (onlyFile (f)); text = runMedia (a, job, {}, { 0, 1800 }); } catch (const Cancelled&) { throw; } catch (const ToolFailure& e) { if (e.kind != ToolFailure::failed) throw; fail (f.getFileName() + " is not a readable media file"); }
    const auto d = juce::JSON::parse (text.fromFirstOccurrenceOf ("{", true, false)); const auto& fmt = d["format"]; Probe p; const var* a = nullptr;
    if (auto* st = d["streams"].getArray()) for (auto& s : *st) { if (s["codec_type"] == "audio" && a == nullptr) a = &s; if (s["codec_type"] != "video") continue; if ((int) s["disposition"]["attached_pic"] == 0) p.video = true; else if (p.cover < 0 || s["tags"]["comment"].toString().startsWithIgnoreCase ("Cover (front)")) p.cover = (int) s["index"]; }
    if (a == nullptr) fail (f.getFileName() + " has no audio stream");
    const auto& s = *a; auto& i = p.info; const auto sf = s["sample_fmt"].toString(); i.codec = s["codec_name"].toString(); i.container = fmt["format_name"].toString(); i.sampleRate = s["sample_rate"].toString().getIntValue(); i.channels = (int) s["channels"]; i.layout = s["channel_layout"].toString();
    i.bitDepth = s["bits_per_raw_sample"].toString().getIntValue(); if (! i.bitDepth) i.bitDepth = s["bits_per_sample"].toString().getIntValue(); i.bitRate = s["bit_rate"].toString().getIntValue(); if (! i.bitRate && ! p.video) i.bitRate = fmt["bit_rate"].toString().getIntValue();
    i.duration = s["duration"].toString().getDoubleValue(); if (i.duration <= 0) i.duration = fmt["duration"].toString().getDoubleValue(); if (i.sampleRate <= 0 || i.channels <= 0) fail (f.getFileName() + " has an unreadable audio stream"); if (i.container.contains ("ogg")) readTags (p.tags, s["tags"]); /* Ogg keeps its tags with the sound */ readTags (p.tags, fmt["tags"]); return p;
}

/** Two 64-bit FNV-style lanes over whole blocks: quick, and collisions between a user's own files are not a concern. */
struct ContentHasher
{
    juce::uint64 a = 0xcbf29ce484222325ull, b = 0x9e3779b97f4a7c15ull, bytes = 0;
    /** Only the last piece may have a length that is no multiple of eight. */
    void add (const char* d, size_t n)
    {
        bytes += n; auto x = a, y = b; auto one = [&] (juce::uint64 v) { x = (x ^ v) * 0x100000001b3ull; x ^= x >> 29; y = (y + v) * 0xff51afd7ed558ccdull; y ^= y >> 32; }; const size_t whole = n / 8; for (size_t i = 0; i < whole; ++i) { juce::uint64 v; std::memcpy (&v, d + i * 8, 8); one (v); } if (n % 8) { juce::uint64 v = 0; std::memcpy (&v, d + whole * 8, n % 8); one (v); } a = x; b = y;
    }
    String text() const { return String::toHexString ((int64) a).paddedLeft ('0', 16) + String::toHexString ((int64) (b ^ bytes)).paddedLeft ('0', 16); }
};
String contentHash (const juce::MemoryBlock& m) { ContentHasher h; h.add (static_cast<const char*> (m.getData()), m.getSize()); return h.text(); }
String contentHash (const juce::File& f, const Job& job)
{
    juce::FileInputStream in (f); if (! in.openedOk()) fail ("Cannot open " + f.getFullPathName()); ContentHasher h; std::vector<char> buf (1 << 20); for (;;) { const int n = in.read (buf.data(), (int) buf.size()); if (n <= 0) break; job.check(); h.add (buf.data(), (size_t) n); } return h.text();
}

juce::StringArray placesOf (const MediaInfo& i)
{
    static const std::map<String, const char*> known { { "2.1", "FL+FR+LFE" }, { "3.0", "FL+FR+FC" }, { "3.0(back)", "FL+FR+BC" }, { "4.0", "FL+FR+FC+BC" }, { "quad", "FL+FR+BL+BR" }, { "quad(side)", "FL+FR+SL+SR" }, { "3.1", "FL+FR+FC+LFE" }, { "5.0", "FL+FR+FC+BL+BR" }, { "5.0(side)", "FL+FR+FC+SL+SR" }, { "4.1", "FL+FR+FC+LFE+BC" }, { "5.1", "FL+FR+FC+LFE+BL+BR" }, { "5.1(side)", "FL+FR+FC+LFE+SL+SR" }, { "6.0", "FL+FR+FC+BC+SL+SR" }, { "6.0(front)", "FL+FR+FLC+FRC+SL+SR" }, { "hexagonal", "FL+FR+FC+BL+BR+BC" }, { "6.1", "FL+FR+FC+LFE+BC+SL+SR" }, { "6.1(back)", "FL+FR+FC+LFE+BL+BR+BC" }, { "6.1(front)", "FL+FR+LFE+FLC+FRC+SL+SR" }, { "7.0", "FL+FR+FC+BL+BR+SL+SR" }, { "7.0(front)", "FL+FR+FC+FLC+FRC+SL+SR" }, { "7.1", "FL+FR+FC+LFE+BL+BR+SL+SR" }, { "7.1(wide)", "FL+FR+FC+LFE+BL+BR+FLC+FRC" }, { "7.1(wide-side)", "FL+FR+FC+LFE+FLC+FRC+SL+SR" }, { "octagonal", "FL+FR+FC+BL+BR+BC+SL+SR" }, { "3.1.2", "FL+FR+FC+LFE+TFL+TFR" }, { "5.1.2", "FL+FR+FC+LFE+SL+SR+TFL+TFR" }, { "5.1.2(back)", "FL+FR+FC+LFE+BL+BR+TFL+TFR" }, { "5.1.4", "FL+FR+FC+LFE+SL+SR+TFL+TFR+TBL+TBR" }, { "7.1.2", "FL+FR+FC+LFE+BL+BR+SL+SR+TFL+TFR" }, { "7.1.4", "FL+FR+FC+LFE+BL+BR+SL+SR+TFL+TFR+TBL+TBR" }, { "7.2.3", "FL+FR+FC+LFE+BL+BR+SL+SR+TFL+TFR+TBC+LFE2" }, { "9.1.4", "FL+FR+FC+LFE+BL+BR+FLC+FRC+SL+SR+TFL+TFR+TBL+TBR" }, { "9.1.6", "FL+FR+FC+LFE+BL+BR+FLC+FRC+SL+SR+TFL+TFR+TBL+TBR+TSL+TSR" } };
    static const char* usual[] { "2.1", "4.0", "5.0", "5.1", "6.1", "7.1" }; auto name = i.layout; if ((name.isEmpty() || name == "unknown" || name.endsWith (" channels")) && i.channels >= 3 && i.channels <= 8) name = usual[i.channels - 3]; const auto it = known.find (name);
    const auto r = juce::StringArray::fromTokens (it != known.end() ? String (it->second) : name.contains ("(") ? name.fromFirstOccurrenceOf ("(", false, false).upToFirstOccurrenceOf (")", false, false) : name, "+", {}); return r.size() == i.channels ? r : juce::StringArray();
}

/** A filter that makes stereo of any arrangement without leaving a speaker out. */
static String foldOf (const MediaInfo& i)
{
    const auto at = placesOf (i); if (at.isEmpty()) fail ("Nobody knows where the " + String (i.channels) + " channels of this file belong, so they cannot be made stereo. Choose WAV, which keeps them as they are."); juce::StringArray l, r;
    for (int k = 0; k < at.size(); ++k) { const auto& s = at[k]; const bool left = s.endsWith ("L") || s == "FLC", right = s.endsWith ("R") || s == "FRC"; const auto part = String (s == "FL" || s == "FR" || s == "FLC" || s == "FRC" ? "1" : left || right || s == "FC" || s.startsWith ("LFE") ? "0.7071" : "0.5") + "*c" + String (k); if (! right) l.add (part); if (! left) r.add (part); } return "pan=stereo|FL=" + l.joinIntoString ("+") + "|FR=" + r.joinIntoString ("+");
}

Source decode (const juce::File& f, const MediaInfo& info, int rate, const juce::File& to, const Job& job, bool everyone)
{
    const int ch = std::min (2, info.channels); juce::StringArray a { toolPath ("ffmpeg"), "-v", "error", "-nostdin", "-y", "-progress", "pipe:1", "-stats_period", "0.2" }; a.addArray (onlyFile (f)); a.addArray ({ "-map", "0:a:0", "-vn", "-ac", String (ch) });
    juce::StringArray filter; if (everyone && info.channels > 2) { filter.add ("aformat=sample_fmts=fltp"); /* whole numbers would be cut off where the sum gets too large */ filter.add (foldOf (info)); } if (info.sampleRate != rate) filter.add ("aresample=" + String (rate) + ":resampler=soxr:precision=28"); if (! filter.isEmpty()) a.addArray ({ "-af", filter.joinIntoString (",") }); a.addArray ({ "-f", "f32le", "-c:a", "pcm_f32le", to.getFullPathName() });
    runMedia (a, job, [&] (const String& l) { if (l.startsWith ("out_time_us=") && info.duration > 0) job.update (l.substring (12).getDoubleValue() / 1e6 / info.duration); });
    if (to.getSize() < 4 * ch) fail (f.getFileName() + " contains no audio"); return { to.getFullPathName(), to.getSize() / (4 * ch), ch };
}

void copyInto (const juce::File& from, const juce::File& to, const Job& job, int64 most)
{
    juce::FileInputStream in (from); if (! in.openedOk()) fail (from.getFileName() + " cannot be read. " + fileProblem (lastFileError())); const int64 all = most < 0 ? in.getTotalLength() : most; if (in.getTotalLength() < all) fail (from.getFileName() + " is shorter than it should be"); to.deleteFile(); juce::FileOutputStream o (to, 0); std::vector<char> buf (1 << 22);
    for (int64 left = all; left > 0;) { job.check(); const int n = in.read (buf.data(), (int) std::min<int64> (left, (int64) buf.size())); if (n <= 0) fail (from.getFileName() + " could not be read to its end"); if (! o.openedOk() || ! o.write (buf.data(), (size_t) n)) fail ("Could not write " + to.getFullPathName() + ". " + fileProblem (lastFileError())); left -= n; } o.flush(); if (o.getStatus().failed() || to.getSize() != all) fail ("Could not write " + to.getFullPathName() + ". " + fileProblem (lastFileError()));
}

/** Everything that decides what a recording is decoded to. The number says how it is done, and changes with it. */
static String pcmRecipe (const String& sha, int rate, int channels) { return "pcm1|" + sha + "|" + String (rate) + "|" + String (channels); }
String madeFrom (const String& sha, int rate, int channels) { return fingerprint (pcmRecipe (sha, rate, channels)); }

Media importMedia (const juce::File& f, int rate, const Job& job)
{
    if (! f.existsAsFile()) fail ("File not found: " + f.getFullPathName());
    const auto p = probe (f, job); job.update (0.02, "Reading"); Media m; m.id = newId(); m.name = f.getFileNameWithoutExtension(); m.originalPath = f.getFullPathName(); m.kind = p.video ? Media::Kind::video : Media::Kind::audio; m.info = p.info; m.hash = contentHash (f, job);
    m.sha = fingerprint (f, job); const auto out = Folders::cache ("pcm").getChildFile (m.hash + "_" + String (rate) + ".f32"); const int ch = std::min (2, p.info.channels); const auto recipe = pcmRecipe (m.sha, rate, ch), made = fingerprint (recipe);
    juce::InterProcessLock lock ("yosegi-cache-" + out.getFileNameWithoutExtension()); while (! lock.enter (100)) job.check(); /* the same sound may be read twice at once */ auto there = lookAtCached (out, ch, job);
    if (there.state != CachedSound::good || there.made != made)
    {
        const auto temp = out.getSiblingFile (out.getFileNameWithoutExtension() + "." + newId().substring (0, 6) + ".part"); struct Clean { juce::File f; ~Clean() { f.deleteFile(); } } clean { temp }; needRoom (temp.getParentDirectory(), (int64) (p.info.duration * rate) * 4 * ch); decode (f, p.info, rate, temp, job.part (0.05, 0.95, "Decoding"));
        // One from before there were lists, or one that is open, may well be the same. Then only the list is missing.
        const bool same = out.existsAsFile() && out.getSize() == temp.getSize() && fingerprint (out, job) == fingerprint (temp, job); publishCached (same ? out : temp, out, ch, made, recipe, job, false, f.getFullPathName()); there = lookAtCached (out, ch, job); if (there.state != CachedSound::good) fail ("Could not write to " + out.getParentDirectory().getFullPathName());
    }
    if (there.from != f.getFullPathName() && ! juce::File (there.from).existsAsFile()) noteOrigin (out, f.getFullPathName()); m.source = { out.getFullPathName(), there.frames, ch }; return m;
}

std::optional<Source> decoded (const Media& m, int rate, const Job& job, bool* damaged)
{
    if (m.hash.length() != 32 || ! m.hash.containsOnly ("0123456789abcdef")) return {}; const auto f = Folders::cache ("pcm").getChildFile (m.hash + "_" + String (rate) + ".f32"); const int ch = juce::jlimit (1, 2, m.info.channels > 0 ? m.info.channels : m.source.channels); juce::InterProcessLock lock ("yosegi-cache-" + f.getFileNameWithoutExtension()); while (! lock.enter (100)) job.check();
    auto c = lookAtCached (f, ch, job); if (c.state == CachedSound::unlisted) { publishCached (f, f, ch, {}, "Decoded by a version that made no lists", job, true); c = lookAtCached (f, ch, job); } // it gets a list as it is now, because the recording may not be there to decode it again
    const bool right = c.state == CachedSound::good && (c.legacy || m.sha.isEmpty() || c.made == fingerprint (pcmRecipe (m.sha, rate, ch))); if (damaged) *damaged = c.state != CachedSound::missing && ! right; if (! right) return {}; if (! c.legacy && c.from.isEmpty() && juce::File::isAbsolutePath (m.originalPath)) noteOrigin (f, m.originalPath); /* older lists do not say it */ return Source { f.getFullPathName(), c.frames, ch };
}

juce::File extractOriginal (const juce::File& f, const juce::File& folder, const Job& job)
{
    const auto p = probe (f, job); const auto codec = p.info.codec; static const std::map<String, String> ext { { "aac", ".m4a" }, { "alac", ".m4a" }, { "mp3", ".mp3" }, { "opus", ".opus" }, { "vorbis", ".ogg" }, { "flac", ".flac" }, { "ac3", ".ac3" }, { "eac3", ".eac3" } };
    const auto it = ext.find (codec); static const juce::StringArray wav { "pcm_u8", "pcm_s16le", "pcm_s24le", "pcm_s32le", "pcm_f32le", "pcm_f64le", "pcm_alaw", "pcm_mulaw" }, aiff { "pcm_s8", "pcm_s16be", "pcm_s24be", "pcm_s32be", "pcm_f32be", "pcm_f64be" }; /* samples whose bytes run the other way */ const String end = wav.contains (codec) ? ".wav" : aiff.contains (codec) ? ".aiff" : it == ext.end() ? ".mka" : it->second; const auto name = f.getFileNameWithoutExtension() + " (original audio)"; if (! folder.isDirectory()) fail ("The folder does not exist: " + folder.getFullPathName());
    // It gets its name once it is whole. Until then only this file is written, and only this one is deleted if something goes wrong.
    Temps temp; const auto part = temp.add (folder.getChildFile (name + "." + temp.id.substring (0, 8) + ".part" + end)); juce::StringArray a { toolPath ("ffmpeg"), "-v", "error", "-nostdin", "-n", "-progress", "pipe:1", "-stats_period", "0.2" }; a.addArray (onlyFile (f)); a.addArray ({ "-map", "0:a:0", "-vn", "-c:a", "copy", part.getFullPathName() });
    runMedia (a, job, [&] (const String& l) { if (l.startsWith ("out_time_us=") && p.info.duration > 0) job.update (l.substring (12).getDoubleValue() / 1e6 / p.info.duration); }); job.check();
    const auto out = moveToFree (part, folder, name, end); if (out == juce::File()) fail ("Could not write to " + folder.getFullPathName() + ". " + fileProblem (lastFileError())); return out;
}
} // namespace yosegi
