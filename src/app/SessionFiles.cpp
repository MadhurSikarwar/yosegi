#include "Session.h"
#include "core/Places.h"
#include "core/System.h"

namespace yosegi
{
using juce::File;

/** Everything in a project that has effects. */
static std::vector<String> owners (const Project& p) { std::vector<String> v { "master" }; for (auto& t : p.tracks) { v.push_back (t->id); for (auto& c : t->clips) if (! c.effects.empty()) v.push_back (c.id); } return v; }

/** Settings of hosted plugins live inside the plugins until someone asks for them. */
Project Session::withPluginState() const
{
    Project p = *current; auto ids = owners (p);
    for (auto& id : ids) if (const auto* fx = p.effectsOf (id); std::any_of (fx->begin(), fx->end(), [] (auto& e) { return e.type == FxType::plugin; })) for (auto& e : *p.editEffects (id)) if (e.type == FxType::plugin) if (const auto s = Plugins::stateOf (audio.engine().processor (e.id)); s.isNotEmpty()) { e.state = s; plugins.trust ({ e }); }
    return p;
}

/** Another project is opened in the middle of a recording. It has no place in that one, but it is kept. */
void Session::leaveRecording()
{
    const auto takes = audio.stopRecording(); recordingNote().deleteFile(); if (takes.empty()) return;
    say ("The recording that was going on is kept as " + takes[0].file.getFileName() + (takes.size() > 1 ? " and " + String ((int) takes.size() - 1) + " more" : String()) + ".", false, "Show in folder", [f = takes[0].file] { f.revealToUser(); });
}
void Session::replace (Project p, const File& f, bool unsaved)
{
    // Whatever else is still being opened was asked for before this one.
    ++openings; if (opening) std::exchange (opening, nullptr)->cancelled = true;
    // These are about the project that goes away now. Pressed later, they would do it to the next one.
    std::erase_if (notices, [] (const Notice& n) { return n.action == "Save anyway" || n.action == "Undo"; });
    // Only now is the old project really gone, and its recovery copy with it.
    if (! unsaved || current->id != p.id) dropCopy(); slicing.reset(); audio.player().stop(); if (audio.recording()) leaveRecording(); plugins.closeAll(); wanted.clear(); if (referenceOn) { referenceOn = false; audio.setReference (nullptr, 0, false); } past.clear(); future.clear(); lastKey.clear(); clips.clear(); chosen.clear(); range.reset(); rangeTracks.clear(); region.reset(); lanes.clear(); peakCache.clear(); peakBytes = peaksKept = peakBytesKept = 0; current = std::make_shared<const Project> (std::move (p)); saved = unsaved ? nullptr : current; autosaved = nullptr; file = f; savedAt = {}; track = current->tracks.empty() ? "master" : current->tracks[0]->id; bars = TempoMap (*current);
    { const auto* t = current->track (track); audio.setKeyboardTrack (track, t && playsNotes (*t)); } audio.sync (*current); audio.engine().tapHash = Engine::hash (track); audio.player().seek (0); fit(); notify (everything);
}
void Session::newProject() { replace (Project(), {}, false); }

/** Stands for what a file holds, or is empty when it cannot be read. */
static String contentOf (const File& f) { try { return f.existsAsFile() ? contentHash (f, {}) : String(); } catch (const std::exception&) { return {}; } }

/** Says that nothing was saved, and where the version from before is. */
void Session::sayNotSaved (const Written& w, const File& f)
{
    const auto start = "Could not save to " + f.getFullPathName() + ". " + w.problem + ". ";
    if (w.survivor == File()) say (start + "What was saved there before is unchanged.", true);
    else say (start + (w.problem.contains (w.survivor.getFullPathName()) ? String() : "What was saved there before is whole, but has another name now: " + w.survivor.getFullPathName() + ". Yosegi gives it its name back when you save or open the project again. ") + "Your changes are still here. You can save them under another name.", true, "Show", [v = w.survivor] { v.revealToUser(); });
}
/** Names the versions that an earlier save had left behind, and that have names of their own now. */
void Session::tellKept (const Written& w, const File& f)
{
    juce::StringArray names; for (auto& k : w.kept) names.add (k.getFileName());
    if (w.ok && ! w.backup && ! names.isEmpty()) names.remove (names.size() - 1); // that one is told of with the backup
    if (! names.isEmpty()) say ("Saving " + f.getFileName() + " was broken off earlier. The version from before that is kept as " + names.joinIntoString (", "), false, "Show", [v = w.kept.front()] { v.revealToUser(); });
}

bool Session::save (const File& target, bool anyway)
{
    auto f = target.withFileExtension ("yosegi"); Expected there; if (f != file) { there.hash = contentOf (f); there.kind = anyway || there.hash.isEmpty() ? Expected::nothing : Expected::content; /* what was agreed to be replaced a moment ago */ } else if (onDisk.isNotEmpty()) there = { Expected::content, onDisk };
    Project p = withPluginState(); if (p.name == "Untitled" || file == File()) p.name = f.getFileNameWithoutExtension(); auto v = toVar (p);
    // Relative paths let a project folder be moved or copied to another computer.
    addRelativePaths (v, f);
    const auto done = writeSafely (f, juce::JSON::toString (v), f.getSiblingFile (f.getFileName() + ".bak"), 5, there, anyway);
    if (done.conflict) { say (there.kind == Expected::nothing ? f.getFileName() + " has just been made by another program. Saving now replaces that. The other version gets a name of its own." : f.getFileName() + " has been changed by another program or on another computer since this version of it was opened. Saving now replaces that. The other version gets a name of its own.", true, "Save anyway", [this, f] { save (f, true); }); return false; }
    tellKept (done, f); if (! done) { sayNotSaved (done, f); return false; } if (done.other != File()) say ("The other version is now " + done.other.getFileName(), false, "Show", [o = done.other] { o.revealToUser(); });
    if (! done.backup) say ("Saved, but the version before could not be kept as " + f.getFileName() + ".bak" + (done.kept.empty() ? String() : ". It is now " + done.kept.back().getFileName()), true);
    current = std::make_shared<const Project> (std::move (p)); saved = current; file = f; onDisk = done.hash; savedAt = juce::Time::getCurrentTime(); lastKey.clear(); clearAutosave(); remember (f); notify (projectChange | saveChange); return true;
}

/** Far more than the notes, curves and plugin settings of any song take. */
static constexpr int64 mostBytes = 1LL << 29;

void Session::open (const File& f)
{
    try
    {
        if (const auto back = putBack (f)) say (f.getFileName() + " was found under another name, because saving it was broken off. It is the version before that.", true);
        else if (back.state == Recovery::State::failed) { say (back.problem (f) + ".", true, "Show", [v = back.version] { v.revealToUser(); }); return; }
        String was; auto v = readJson (f, mostBytes, &was); followPaths (v, f);
        restore (projectFrom (v), f, false, was);
    }
    catch (const std::exception& e) { say (f.existsAsFile() ? f.getFileName() + ": " + e.what() : notFound (f), true); }
}

/** Takes the copy of a stem that lies beside the project, if it fits the recording. Then the song need not be separated again. */
static bool useKept (Media& m, const Media& parent, const File& project, int rate, const Job& job)
{
    const auto f = reachable (m.kept, project); if (! f.existsAsFile()) return false;
    try { const auto x = importMedia (f, rate, job); if (x.source.frames != parent.source.frames || x.source.channels != 2) return false; m.source = x.source; return true; }
    catch (const Cancelled&) { throw; } catch (const std::exception&) { return false; }
}

/** Rebuilds whatever the cache no longer holds, then shows the project. */
void Session::restore (Project p, const File& f, bool unsaved, const String& was, const File& copy)
{
    keepOwnCache (p); const auto noCover = p.exporting.cover.isNotEmpty() && ! mayOpen (p.exporting.cover, f) ? nameInPath (p.exporting.cover) : String(); if (noCover.isNotEmpty()) p.exporting.cover.clear(); struct Result { Project project; juce::StringArray missing, worn; /* damaged, but all there is */ juce::StringArray unmade; String why; /* clips that could not be prepared */ };
    // Projects are read side by side, and a small one is ready before a large one. What was asked for last is what counts.
    const int mine = ++openings; if (opening) opening->cancelled = true;
    opening = jobs.start ("Open " + p.name, [p, f, &host = plugins] (const Job& job)
    {
        Result r { p, {}, {}, {}, {} }; auto& q = r.project; int n = 0; for (int pass = 0; pass < 2; ++pass) for (auto& [id, m] : q.media)
        {
            if ((m.kind == Media::Kind::stem) != (pass == 1)) continue; job.update ((double) n++ / (double) (q.media.size() + 1), "Loading " + m.name);
            // That a file is there says nothing about what is in it. Its name does, or the list beside it.
            bool damaged = false; if (pass == 0) { if (const auto d = decoded (m, q.sampleRate, job, &damaged)) { m.source = *d; continue; } if (m.hash.isEmpty() && present (m.source)) continue; } else if (const auto o = q.media.find (m.parentId); o != q.media.end() && present (o->second.source) ? stemFits (m, o->second, q.sampleRate, job) : present (m.source)) continue;
            try { if (pass == 0) { if (! reachable (m.originalPath, f).existsAsFile() && f != File()) if (const auto x = findNear (f, m.originalPath, {}); x != File()) m.originalPath = x.getFullPathName(); const auto x = importMedia (reachable (m.originalPath, f), q.sampleRate, job, m.timed); if (x.hash != m.hash) r.missing.add (m.name + " (the file has changed)"); m.source = x.source; m.hash = x.hash; m.sha = x.sha; } else if (const auto o = q.media.find (m.parentId); o != q.media.end()) if (! useKept (m, o->second, f, q.sampleRate, job)) for (auto& s : yosegi::separate (o->second.source, q.sampleRate, m.model, Device::automatic, 1, job).stems) if (s.name == m.stem) m.source = s.source; }
            catch (const Cancelled&) { throw; } catch (const std::exception&) { if (damaged && present (m.source)) r.worn.add (m.name); else r.missing.add (m.name); }
        }
        std::vector<String> ids; for (auto& t : q.tracks) ids.push_back (t->id);
        for (auto& id : owners (q)) { const auto lostRoom = [] (const Effect& e) { return e.impulse.frames > 0 && ! present (e.impulse); }; if (const auto& fx = *q.effectsOf (id); std::none_of (fx.begin(), fx.end(), lostRoom)) continue; for (auto& e : *q.editEffects (id)) if (lostRoom (e)) { try { e.impulse = importMedia (reachable (e.impulsePath, f), q.sampleRate, job).source; } catch (const Cancelled&) { throw; } catch (const std::exception&) { r.missing.add (nameInPath (e.impulsePath)); } } }
        for (auto& id : ids) for (auto& c : q.edit (id)->clips) if (const auto m = q.media.find (c.mediaId); m != q.media.end() && present (m->second.source)) { /* found in the cache when nothing has changed, and made again when the recording or the way of editing has */ try { const auto s = renderRecipe (m->second.source, q.sampleRate, { c.speed, c.semitones, c.keepPitch, c.reversed, c.edits, c.evenLevel }, job); c.source = s.first; c.dry = s.second; } catch (const Cancelled&) { throw; } catch (const std::exception& e) { r.unmade.addIfNotAlreadyThere (c.name.isEmpty() ? m->second.name : c.name); r.why = String::fromUTF8 (e.what()); c.source = c.dry = Source(); /* rather silent than something else that lies there */ } }
        host.tryOut (q, job.part (0.99, 1, "Trying the plugins out")); return r;
    }, [this, f, unsaved, before = current, was, copy, mine, noCover] (const Result& r)
    {
        auto show = [this, f, unsaved, r, was, copy, mine, noCover] { if (mine != openings) return; if (noCover.isNotEmpty()) say ("The cover " + noCover + " is not on this computer. Exports have none until you choose one.", true); replace (r.project, f, unsaved); onDisk = was; recovered = copy; if (copy != File()) ownCopies.insert (copy.getFullPathName()); if (f != File()) remember (f); if (! r.missing.isEmpty()) { const bool gone = ! missing().empty(); say ((gone ? "Could not find: " : "Changed since last time: ") + r.missing.joinIntoString (", ") + (gone ? ". Those clips stay silent until you show where the files are." : ""), gone, gone ? "Search a folder..." : "", [this] { if (openDialog) openDialog ("search", {}); }); }
            if (! r.worn.isEmpty()) say ("The copies of these recordings in the cache are damaged, and the recordings are not where they were: " + r.worn.joinIntoString (", ") + ". What is left of them is played.", true, "Search a folder...", [this] { if (openDialog) openDialog ("search", {}); });
            if (! r.unmade.isEmpty()) say ("These clips could not be prepared, so they are silent: " + r.unmade.joinIntoString (", ") + ". " + r.why + ". Your edits are kept. Open the project again when that is solved.", true);
            if (const auto far = strangePlaces (r.project, f); ! far.isEmpty() && ! r.missing.isEmpty()) askForPlaces (far, [this, f] { if (f != File()) safely ([this, f] { open (f); }); /* there may be work in it by now */ }); tellMissingPlugins(); };
        if (mine != openings) return; if (current == before) show(); else safely (show); // the old project was changed while this one loaded
    });
}

void Session::tellMissingPlugins()
{
    const auto off = plugins.missing (*current, audio.engine()); if (off.isEmpty()) return; say (off.size() == 1 ? plugins.lastError + ". It is left out, and its settings are kept." : "These plugins are left out, because they are not on this computer or could not be started: " + off.joinIntoString (", ") + ". Their settings are kept.", true, "Find plugins", [this] { findPlugins(); });
}
/** Another computer learns who you are as soon as it is asked for a file, so a project alone is no reason to ask it. */
void Session::askForPlaces (const juce::StringArray& far, std::function<void()> then) { say ("This project uses files on " + far.joinIntoString (", ") + ". Yosegi looks there only when you allow it.", true, "Allow", [far, then] { for (auto& p : far) allowPlace (p); then(); }); }

/* ---------- lost files ---------- */
bool Session::lost (const Media& m) const { return m.kind != Media::Kind::stem && ! present (m.source); }
std::vector<String> Session::missing() const { std::vector<String> v; for (auto& [id, m] : current->media) if (lost (m)) v.push_back (id); return v; }

void Session::searchFolder (const File& folder)
{
    struct Want { String id, name; }; std::vector<Want> want; for (auto& id : missing()) want.push_back ({ id, nameInPath (current->media.at (id).originalPath) }); if (want.empty()) return;
    allowPlace (folder.getFullPathName()); jobs.start ("Search " + folder.getFileName(), [want, folder] (const Job& j)
    {
        std::map<String, File> found; int n = 0;
        for (const auto& e : juce::RangedDirectoryIterator (folder, true, "*", File::findFiles)) { if ((++n & 255) == 0) { j.check(); j.update (0.5, String (n) + " files"); } for (auto& w : want) if (! found.contains (w.id) && e.getFile().getFileName().equalsIgnoreCase (w.name)) found[w.id] = e.getFile(); if (found.size() == want.size()) break; }
        return found;
    }, [this, n = want.size(), project = current->id] (const std::map<String, File>& found) { if (! stillOpen (project)) return; if (found.empty()) { say (n == 1 ? "That recording is not in this folder" : "None of the missing recordings are in this folder", true); return; } relink (found, false); });
}
void Session::locate (const String& id, const File& f) { allowPlace (f.getFullPathName()); relink ({ { id, f } }, true); }

/** Reads the files again, then renders the clips and stems that depend on them. */
void Session::relink (const std::map<String, File>& found, bool lookAround)
{
    struct Result { std::map<String, Media> media; struct Made { Recipe from; Source source, dry; }; std::map<String, Made> clips; juce::StringArray changed; };
    jobs.start ("Load found files", [found, lookAround, p = *current] (const Job& job)
    {
        Result r; auto files = found; if (lookAround && ! found.empty()) for (auto& [id, m] : p.media) if (m.kind != Media::Kind::stem && ! present (m.source) && ! files.contains (id)) if (const auto f = found.begin()->second.getSiblingFile (nameInPath (m.originalPath)); f.existsAsFile()) files[id] = f;
        int n = 0; for (auto& [id, f] : files) { job.update ((double) n++ / (double) files.size(), f.getFileName()); auto m = p.media.at (id); const auto x = importMedia (f, p.sampleRate, job, m.timed); if (m.hash.isNotEmpty() && x.hash != m.hash) r.changed.add (m.name); m.source = x.source; m.info = x.info; m.hash = x.hash; m.sha = x.sha; m.originalPath = f.getFullPathName(); r.media[id] = m; }
        for (auto& [id, m] : p.media) if (m.kind == Media::Kind::stem && ! present (m.source) && r.media.contains (m.parentId)) { auto stem = m; for (auto& s : yosegi::separate (r.media[m.parentId].source, p.sampleRate, m.model, Device::automatic, 1, job).stems) if (s.name == m.stem) stem.source = s.source; stem.originalPath = r.media[m.parentId].originalPath; r.media[id] = stem; }
        for (auto& t : p.tracks) for (auto& c : t->clips) if (const auto m = r.media.find (c.mediaId); m != r.media.end()) { const Recipe how { c.speed, c.semitones, c.keepPitch, c.reversed, c.edits, c.evenLevel }; const auto s = renderRecipe (m->second.source, p.sampleRate, how, job); r.clips[c.id] = { how, s.first, s.second }; }
        return r;
    }, [this, id = current->id] (const Result& r)
    {
        if (current->id != id) return; std::vector<String> late; edit ([&] (Project& p)
        {
            for (auto& [k, m] : r.media) if (p.media.contains (k)) p.media[k] = m;
            // A clip that was changed, or came, while the files were being read is rendered again instead of getting what it was before.
            std::vector<String> ids; for (auto& t : p.tracks) for (auto& c : t->clips) if (! c.midi && r.media.contains (c.mediaId)) ids.push_back (c.id); for (auto& k : ids) { auto* c = p.editClip (k).second; const auto v = r.clips.find (k); if (v != r.clips.end() && Recipe { c->speed, c->semitones, c->keepPitch, c->reversed, c->edits, c->evenLevel } == v->second.from) { c->source = v->second.source; c->dry = v->second.dry; } else late.push_back (k); }
        }); for (auto& k : late) refresh (k); peakCache.clear(); peakBytes = peaksKept = peakBytesKept = 0; notify (everything);
        const int left = (int) missing().size(); String text = "Found " + String ((int) r.media.size()) + (r.media.size() == 1 ? " recording" : " recordings"); if (left) text << ", " << left << " still missing"; if (! r.changed.isEmpty()) text << ". Different from before: " << r.changed.joinIntoString (", "); say (text, false, left ? "Search a folder..." : "", [this] { if (openDialog) openDialog ("search", {}); });
    });
}

/* ---------- recovery ---------- */
File Session::autosaveFile (const String& id) const { const auto d = Folders::home().getChildFile ("autosave"); d.createDirectory(); const auto f = recoveryFile (d, id); if (f.isSymbolicLink()) f.deleteFile(); /* only the link goes, and what it points at is not written to */ return f; }
void Session::dropCopy() { if (const auto f = autosaveFile (current->id); ownCopies.contains (f.getFullPathName())) f.deleteFile(); if (recovered != File()) recovered.deleteFile(); recovered = File(); }
void Session::clearAutosave() { dropCopy(); autosaved = current; }
std::vector<Autosaved> Session::autosaves() const
{
    // One that cannot be read is left alone. Another program may be holding it, and somebody may still get something out of it.
    std::vector<Autosaved> r; for (auto& f : Folders::home().getChildFile ("autosave").findChildFiles (File::findFiles, false, "*.json")) try { if (f.isSymbolicLink()) continue; const auto v = readJson (f, mostBytes); if (v["project"].isObject()) r.push_back ({ f, v["project"]["name"].toString(), v["path"].toString(), juce::Time ((int64) v["saved"]) }); } catch (const std::exception&) {}
    std::sort (r.begin(), r.end(), [] (auto& a, auto& b) { return a.saved > b.saved; }); return r;
}
void Session::recover (const Autosaved& a) { try { const auto f = File::isAbsolutePath (a.path) ? File (a.path) : File(); restore (projectFrom (readJson (a.file, mostBytes)["project"]), f, true, f.getLastModificationTime() > a.saved ? "newer than the copy" : contentOf (f), a.file); } catch (const std::exception& e) { say (e.what(), true); } }
void Session::discard (const Autosaved& a) { a.file.deleteFile(); }

/* ---------- lists and presets ---------- */
static File recentFile() { return Folders::home().getChildFile ("recent.txt"); }
juce::StringArray Session::recent() const { juce::StringArray a; a.addLines (recentFile().loadFileAsString()); for (int i = a.size(); --i >= 0;) if (! File::isAbsolutePath (a[i])) a.remove (i); else if (const File f (a[i]); ! f.existsAsFile() && ! liesAside (f)) a.remove (i); /* opening it brings it back, and says so */ return a; }
void Session::remember (const File& f) { auto a = recent(); a.removeString (f.getFullPathName(), true); a.insert (0, f.getFullPathName()); a.removeRange (10, 100); writeSafely (recentFile(), a.joinIntoString ("\n"), {}, 1); }
File Session::presetFile (const char* kind) { return Folders::home().getChildFile (String ("presets-") + kind + ".json"); }
static std::vector<std::pair<String, var>> readPresets (const File& f) { std::vector<std::pair<String, var>> r; const auto v = juce::JSON::parse (f.loadFileAsString()); if (auto* o = v.getDynamicObject()) for (auto& p : o->getProperties()) r.emplace_back (p.name.toString(), p.value); return r; }
/** Changes one preset and keeps the others. A file that cannot be read is put aside, since there may be something in it that somebody wants back. Returns what went wrong. */
static String writePreset (const File& f, const String& name, const var& value)
{
    var v; if (f.existsAsFile()) try { v = readJson (f, 1 << 28); } catch (const std::exception&) {} if (! v.isObject()) { if (f.existsAsFile() && f.getSize() > 0 && moveToFree (f, f.getParentDirectory(), f.getFileNameWithoutExtension() + " (damaged)", f.getFileExtension()) == File()) return "The file with the presets is damaged and cannot be put aside: " + f.getFullPathName(); v = var (new juce::DynamicObject()); }
    if (value.isVoid()) v.getDynamicObject()->removeProperty (name); else v.getDynamicObject()->setProperty (name, value); const auto w = writeSafely (f, juce::JSON::toString (v)); return w.ok ? String() : "The preset could not be saved. " + w.problem;
}
void Session::keepPreset (const char* kind, const String& n, const var& v) { if (const auto e = writePreset (presetFile (kind), n, v); e.isNotEmpty()) say (e, true); }
std::vector<ChainPreset> Session::chainPresets() const { std::vector<ChainPreset> r; for (auto& [n, v] : readPresets (presetFile ("chain"))) r.push_back ({ n, "Mine", effectsFrom (v) }); return r; }
void Session::saveChainPreset (const String& n, const std::vector<Effect>& fx) { auto copy = fx; for (auto& e : copy) { e.sidechain.clear(); if (e.type == FxType::plugin) e.state = Plugins::stateOf (audio.engine().processor (e.id)); } keepPreset ("chain", n, toVar (copy)); }
void Session::deletePreset (const char* kind, const String& n) { keepPreset (kind, n, {}); }
std::vector<std::pair<String, ExportSettings>> Session::exportPresets() const { std::vector<std::pair<String, ExportSettings>> r; for (auto& [n, v] : readPresets (presetFile ("export"))) r.emplace_back (n, exportFrom (v)); return r; }
void Session::saveExportPreset (const String& n, const ExportSettings& s) { auto c = s; c.tags.clear(); c.cover.clear(); keepPreset ("export", n, toVar (c)); }

/** Copies a recording into a folder, under its name or one like it, and returns where it is. It gets its name when all of it is there. */
static File copyBeside (const File& folder, const File& f, const Job& j)
{
    if (f.getParentDirectory() == folder) return f; if (! f.existsAsFile()) throw std::runtime_error (("File not found: " + f.getFullPathName()).toStdString());
    auto t = folder.getChildFile (f.getFileName()); if (t.existsAsFile() && ! t.hasIdenticalContentTo (f)) t = t.getNonexistentSibling(); if (t.existsAsFile()) return t;
    Temps own; const auto part = own.add (t.getSiblingFile (t.getFileName() + "." + newId().substring (0, 8) + ".part")); copyInto (f, part, j); part.setLastModificationTime (f.getLastModificationTime());
    if (! moveToNew (part, t)) throw std::runtime_error (("Could not write " + t.getFullPathName() + ". " + fileProblem (lastFileError())).toStdString()); return t;
}
/** Writes a stem as a WAV file with every bit of it. */
static File writeStem (const File& folder, const Media& m, int rate, const Job& j)
{
    Temps own; const auto part = own.add (folder.getChildFile (newId().substring (0, 8) + ".part")); const auto pcm = PcmFile::open (m.source); if (pcm == nullptr) throw std::runtime_error (("Could not read " + m.name).toStdString());
    {
        auto o = std::make_unique<juce::FileOutputStream> (part); if (! o->openedOk()) throw std::runtime_error (("Could not write to " + folder.getFullPathName() + ". " + fileProblem (lastFileError())).toStdString()); std::unique_ptr<juce::OutputStream> out = std::move (o);
        juce::WavAudioFormat wav; const auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint)); if (! w) throw std::runtime_error ("Could not write a WAV file");
        juce::AudioBuffer<float> b (2, 1 << 16); for (int64 at = 0; at < m.source.frames; at += b.getNumSamples()) { const int n = (int) std::min<int64> (b.getNumSamples(), m.source.frames - at); pcm->read (at, n, b.getWritePointer (0), b.getWritePointer (1)); if (! w->writeFromAudioSampleBuffer (b, 0, n)) throw std::runtime_error (("Could not write to " + folder.getFullPathName() + ". " + fileProblem (lastFileError())).toStdString()); j.check(); }
    }
    auto t = folder.getChildFile (File::createLegalFileName (m.name + ".wav")); if (t.existsAsFile() && t.hasIdenticalContentTo (part)) return t; if (t.existsAsFile()) t = t.getNonexistentSibling();
    if (! moveToNew (part, t)) throw std::runtime_error (("Could not write " + t.getFullPathName() + ". " + fileProblem (lastFileError())).toStdString()); return t;
}

/** Puts everything that the project needs from this computer beside it: recordings, stems, sounds of rooms and samplers, and the cover. */
void Session::collect()
{
    if (file == File()) { say ("Save the project first"); return; } if (const auto far = strangePlaces (*current, file); ! far.isEmpty()) { askForPlaces (far, [this] { collect(); }); return; }
    const auto folder = mediaFolder (file); std::map<String, File> from; std::map<String, Media> stems;
    for (auto& [id, m] : current->media) if (m.kind != Media::Kind::stem) from[id] = File (m.originalPath); else if (present (m.source)) stems[id] = m;
    for (auto& o : owners (*current)) for (auto& e : *current->effectsOf (o)) if (e.impulse.frames > 0) from["fx:" + o + ":" + e.id] = File (e.impulsePath);
    if (const auto c = reachable (current->exporting.cover, file); c.existsAsFile()) from["cover"] = c;
    jobs.start ("Copy media", [folder, from, stems, rate = current->sampleRate] (const Job& j)
    {
        folder.createDirectory(); int64 all = 0; for (auto& [id, f] : from) if (f.getParentDirectory() != folder) all += f.getSize(); for (auto& [id, m] : stems) all += m.source.frames * 8; needRoom (folder, all);
        std::map<String, String> to; const double steps = (double) (from.size() + stems.size()); for (auto& [id, f] : from) { j.update ((double) to.size() / steps, f.getFileName()); to[id] = copyBeside (folder, f, j).getFullPathName(); }
        for (auto& [id, m] : stems) { j.update ((double) to.size() / steps, m.name); to[id] = writeStem (folder, m, rate, j).getFullPathName(); } return to;
    }, [this, folder, project = current->id, name = file.getFileName()] (const std::map<String, String>& to)
    {
        if (! stillOpen (project)) { say ("The recordings of " + name + " are copied, but another project was opened before that was done. Open it and collect them once more, so that it uses the copies.", false, "Show in folder", [folder] { folder.revealToUser(); }); return; }
        edit ([&] (Project& p)
        {
            for (auto& [id, path] : to)
                if (auto it = p.media.find (id); it != p.media.end()) (it->second.kind == Media::Kind::stem ? it->second.kept : it->second.originalPath) = path;
                else if (id == "cover") p.exporting.cover = path;
                else if (id.startsWith ("fx:")) if (auto* fx = p.editEffects (id.substring (3).upToFirstOccurrenceOf (":", false, false))) for (auto& e : *fx) if (id.endsWith (e.id)) e.impulsePath = path;
        });
        save (file); say ("Everything that this project needs lies next to it now. Copy both to take it to another computer.", false, "Show in folder", [folder] { folder.revealToUser(); });
    });
}

/* ---------- export ---------- */
/** Names of the plugins for which something is true, among those that the engine hears and that are not bypassed. */
template <typename F> static juce::StringArray pluginsWhere (const Project& p, const Engine& e, F test) { juce::StringArray r; auto look = [&] (const std::vector<Effect>& fx) { for (auto& x : fx) if (x.type == FxType::plugin && ! x.bypass && e.hears (x.id) && test (e.processor (x.id))) r.addIfNotAlreadyThere (x.pluginName.isEmpty() ? String ("a plugin without a name") : x.pluginName); }; look (p.master->effects); for (auto& t : p.tracks) { look (t->effects); for (auto& c : t->clips) look (c.effects); } return r; }
juce::StringArray notRunning (const Project& p, const Engine& e) { return pluginsWhere (p, e, [] (const Processor* q) { return q == nullptr; }); }
/** A plugin that fails halfway changes everything after it. Nobody would hear of that, so there is no file rather than such a one. */
void mustHaveWorked (const Project& p, const Engine& e)
{
    const auto bad = pluginsWhere (p, e, [] (const Processor* q) { return q != nullptr && ! q->works(); }); if (! bad.isEmpty()) throw std::runtime_error ((bad.joinIntoString (" and ") + (bad.size() == 1 ? " has" : " have") + " crashed while the mix was rendered, so nothing was written. Start Yosegi again and try once more, or bypass " + (bad.size() == 1 ? "it" : "them")).toStdString());
}
static Clip clipFromSource (const Media& m) { Clip c; c.id = newId(); c.source = c.dry = m.source; c.length = m.source.frames; return c; }
Range Session::exportRange (const ExportScope& s, double tail) const { if (s.kind == ExportScope::range && range) return *range; return { 0, current->end() + (int64) (tail * current->sampleRate) }; }
double Session::exportSeconds (const ExportScope& s, double tail) const { if (s.kind == ExportScope::media) { int64 n = 0; for (auto& id : s.ids) if (auto it = current->media.find (id); it != current->media.end()) n += it->second.source.frames; return (double) n / current->sampleRate; } const auto r = exportRange (s, tail); return (double) (r.end - r.start) / current->sampleRate * (s.kind == ExportScope::tracks ? (double) s.ids.size() : 1); }

Jobs::Ptr Session::runExport (const ExportScope& scope, const ExportSettings& s, const std::vector<Target>& targets, std::function<void (std::vector<Exported>)> done, std::function<void (const String&)> ended)
{
    struct Item { String name; std::shared_ptr<Render> render; Source direct; int64 a, b; Target out; Project from {}; String note {}; }; std::vector<Item> items; const auto p = withPluginState(); const auto r = exportRange (scope, s.tail); size_t k = 0;
    auto add = [&] (const String& name, const Project& q, const String& target, int64 a, int64 b) { items.push_back ({ name, std::make_shared<Render> (q, target, &plugins), {}, a, b, targets.at (k++) }); auto& it = items.back(); it.render->mono = s.channels == 1; it.from = q; if (const auto off = notRunning (q, it.render->engine); ! off.isEmpty()) it.note = "Made without " + off.joinIntoString (" and ") + (off.size() == 1 ? ", which is" : ", which are") + " not running on this computer"; };
    if (scope.kind == ExportScope::tracks) { for (auto& id : scope.ids) if (auto* t = p.track (id)) add (t->name, p, id, r.start, r.end); }
    else if (scope.kind == ExportScope::media) { for (auto& id : scope.ids) { const auto& m = p.media.at (id); if (! s.normalise) { items.push_back ({ m.name, nullptr, m.source, 0, m.source.frames, targets.at (k++) }); continue; } Project q; q.sampleRate = p.sampleRate; auto t = makeTrack ("x", 0); t.clips = { clipFromSource (m) }; q.add (t); add (m.name, q, "master", 0, m.source.frames); } } // untouched files go straight to the encoder
    else add (p.name, p, "master", r.start, r.end);
    return jobs.start ("Export", [items, s, rate = p.sampleRate, single = items.size() == 1, title = p.name] (const Job& job)
    {
        std::vector<Exported> out; const double n = (double) items.size(); for (size_t i = 0; i < items.size(); ++i)
        {
            const auto& it = items[i]; auto part = [&, i] (double lo, double hi, const String& what) { return [&job, i, n, lo, hi, what] (double v, const String& m) { job.update (((double) i + lo + (hi - lo) * v) / n, m.isEmpty() ? what : m); }; }; Exported x; Source src = it.direct; const auto temp = Folders::temporary().getChildFile (newId() + ".f32"); struct Clean { File f; ~Clean() { f.deleteFile(); } } clean { temp };
            const auto flat = Folders::temporary().getChildFile (newId() + ".f32"), next = it.out.file.getSiblingFile (it.out.file.getFileNameWithoutExtension() + "." + newId().substring (0, 8) + ".new" + it.out.file.getFileExtension()); const Clean also { flat }, too { next }; LoudnessReport first; const bool level = it.render && s.normalise; const double drawn = it.render ? 0.5 : 0;
            if (it.render) { const auto show = part (0, drawn, "Rendering " + it.name); first = bounceToFile (*it.render, it.a, it.b, level ? flat : temp, std::nullopt, { [show] (double v) { show (v, {}); }, job.cancelled }); mustHaveWorked (it.from, it.render->engine); src = { temp.getFullPathName(), it.b - it.a, 2 }; if (level && ! std::isfinite (first.integrated)) throw std::runtime_error ("The mix is silent or shorter than 0.4 seconds, so its loudness cannot be set"); }
            auto e = s; if (! single || e.tags["title"].isEmpty()) e.tags["title"] = single ? title : it.name; const Job rest { part (drawn, 1, "Encoding " + it.name), job.cancelled, job.paused }; Checked r; if (it.out.file.exists() && ! it.out.replace) throw std::runtime_error ((it.out.file.getFileName() + " is already there").toStdString());
            // It gets its name when it has been read back. With a loudness target its peaks have to be right as well.
            const Ceiling top { s.ceiling, s.strict, level, it.render ? first.truePeakDb : -INFINITY }; if (level) r = underCeiling (top, [&] (double limiter, double down, const Job& j) { const auto set = j.part (0, 0.4, "Setting the loudness"); levelFile (flat, src.frames, rate, first.integrated, temp, { s.lufs - down, limiter }, s.channels == 1, { [&set] (double v) { set.update (v); }, job.cancelled }); return encode (src, rate, e, next, j.part (0.4, 1), true); }, rest);
            else if (s.strict) r = underCeiling (top, [&] (double, double down, const Job& j) { Temps own; return encode (down > 0 ? turned (src, -down, own, j.part (0, 0.2, "Turning it down")) : src, rate, e, next, j.part (0.2, 1), true); }, rest);
            else { r.made = encode (src, rate, e, next, rest.part (0, 0.85), true); r.loudness = readBack (next, r.made, rest.part (0.85, 1, "Checking " + it.name)); }
            job.check(); putInPlace (next, it.out.file, it.out.replace); x.file = it.out.file; x.bytes = r.made.bytes; x.clipped = r.made.clipped; x.info = r.made.info; x.loudness = r.loudness; if (level || s.strict) x.note = r.note (top); if (it.note.isNotEmpty()) x.note = x.note.isEmpty() ? it.note : it.note + ". " + x.note; out.push_back (x);
        } return out;
    }, std::move (done), Jobs::light, std::move (ended));
}
} // namespace yosegi
