#include "Session.h"
#include "Help.h"
#include "Look.h"
#include "core/Cache.h"
#include "core/System.h"

namespace yosegi
{
using juce::File;

double pitchFactor (const Clip& c) { return std::pow (2.0, c.semitones / 12) * (c.keepPitch ? 1 : c.speed); }
double toMedia (const Clip& c, int64 frames, double f) { const double p = (f - (double) c.start + (double) c.offset) * c.speed; return c.reversed ? (double) frames - p : p; }
double fromMedia (const Clip& c, int64 frames, double m) { return (c.reversed ? (double) frames - m : m) / c.speed - (double) c.offset + (double) c.start; }
static std::vector<String> trackIds (const Project& p) { std::vector<String> v; for (auto& t : p.tracks) v.push_back (t->id); return v; }
static Recipe recipeOf (const Clip& c) { return { c.speed, c.semitones, c.keepPitch, c.reversed, c.edits, c.evenLevel }; }

static File prefsFile() { return Folders::home().getChildFile ("prefs.json"); }
void Session::savePrefs() const { auto v = juce::JSON::parse (prefsFile().loadFileAsString()); if (! v.isObject()) v = var (new juce::DynamicObject()); auto* o = v.getDynamicObject(); /* what another version has written stays */ if (toldOld.isNotEmpty()) o->setProperty ("toldOld", toldOld); o->setProperty ("countBars", countBars); o->setProperty ("cacheGB", cacheGB); o->setProperty ("pluginsApart", plugins.apart.load()); o->setProperty ("pluginsLater", oneBlockLater.load()); o->setProperty ("pluginPlaces", plugins.places()); o->setProperty ("sourceTiming", sourceTiming); o->setProperty ("mediaIsolation", openMedia() ? "compatible" : "strict"); if (batch.folder != File()) o->setProperty ("convertTo", batch.folder.getFullPathName()); writeSafely (prefsFile(), juce::JSON::toString (v), {}, 1); }

Session::Session() : current (std::make_shared<const Project>()), saved (current) { jobs.onChange = [this] { notify (jobsChange); }; jobs.onError = [this] (const String& e) { say (e, true); }; audio.sync (*current); const auto v = juce::JSON::parse (prefsFile().loadFileAsString()); toldOld = v["toldOld"].toString(); plugins.apart = (bool) v["pluginsApart"]; oneBlockLater = (bool) v["pluginsLater"]; plugins.setPlaces (v["pluginPlaces"]); sourceTiming = (bool) v["sourceTiming"]; isolation = v["mediaIsolation"].toString() == "compatible" ? Isolation::compatible : Isolation::strict; if (v["countBars"].isInt()) countBars = juce::jlimit (0, 4, (int) v["countBars"]); if (v["cacheGB"].isInt() || v["cacheGB"].isDouble()) cacheGB = juce::jlimit (0.0, 100000.0, (double) v["cacheGB"]); startTimerHz (20);
    if (const File to (v["convertTo"].toString()); to.isDirectory()) batch.folder = to; batch.settings.sound.sampleRate = batch.settings.sound.bitDepth = batch.settings.sound.channels = 0;
    batch.onFinished = [this] { const int bad = batch.failed, all = bad + batch.done; if (! batch.watched && all > 0) say (bad ? String (bad) + " of " + String (all) + (all == 1 ? " file" : " files") + " could not be converted" : String (all) + (all == 1 ? " file" : " files") + " converted", bad > 0, "Show", [this] { if (openDialog) openDialog ("convert", {}); }); };
}
Session::~Session() { stopTimer(); jobs.stopAll(); plugins.closeAll(); }
void Session::notify (int what) { listeners.call ([what] (Listener& l) { l.sessionChanged (what); }); }

/* ---------- editing ---------- */
void Session::publish (int extra)
{
    bars = TempoMap (*current);
    // Selections must never point at something that is gone.
    if (! clips.empty()) { std::set<String> there; for (auto& t : current->tracks) for (auto& c : t->clips) if (chosen.contains (c.id)) there.insert (c.id); if (there.size() != chosen.size()) { std::erase_if (clips, [&] (auto& id) { return ! there.contains (id); }); chosen = std::move (there); } } if (current->track (track) == nullptr) track = "master"; std::erase_if (lanes, [this] (auto& l) { return ! lane (l.first, l.second); });
    followSlicing(); audio.sync (*current); notify (projectChange | extra);
}
void Session::edit (const std::function<void (Project&)>& fn, const String& key)
{
    auto next = std::make_shared<Project> (*current); fn (*next); held = keepLocked (*current, *next); if (held) { if (key.isEmpty() || key != heldKey) say (help::keys ("Locked clips stay as they are. Ctrl+L unlocks them.")); heldKey = key; if (key.isEmpty() && juce::JSON::toString (toVar (*next)) == juce::JSON::toString (toVar (*current))) return; } const auto now = juce::Time::getMillisecondCounter(); const bool merge = key.isNotEmpty() && key == lastKey && (key.startsWith ("drag") || now - lastEdit < 1000) && ! past.empty() && current != saved;
    if (! merge) { past.push_back (current); if (past.size() > 300) past.erase (past.begin()); } lastKey = key; lastEdit = now; future.clear(); current = std::move (next); publish();
}
void Session::undo() { if (past.empty()) return; lastKey.clear(); future.push_back (current); current = past.back(); past.pop_back(); publish (selectionChange); }
void Session::redo() { if (future.empty()) return; lastKey.clear(); past.push_back (current); current = future.back(); future.pop_back(); publish (selectionChange); }

void Session::selectTrack (const String& id) { if (track == id) return; track = id; audio.engine().tapHash = Engine::hash (id); { const auto* t = current->track (id); audio.setKeyboardTrack (id, t && playsNotes (*t)); } notify (selectionChange); }
void Session::selectClips (std::vector<String> v) { if (held) std::erase_if (v, [this] (auto& id) { return current->clip (id).second == nullptr; }); if (clips == v) return; clips = std::move (v); chosen = { clips.begin(), clips.end() }; followSlicing(); notify (selectionChange); }
bool Session::selected (const String& id) const { return chosen.contains (id); }
void Session::setRange (std::optional<Range> r, std::set<String> on) { if (r && r->end <= r->start) r.reset(); range = r; rangeTracks = r ? std::move (on) : std::set<String>(); notify (viewChange | selectionChange); }
Selection Session::selection() const
{
    Selection x; if (! range) return x; x.start = range->start; x.end = range->end; x.tracks = rangeTracks; if (! x.tracks.empty()) return x;
    // A selection from the ruler means the chosen clips, then the chosen track, then everything.
    if (! clips.empty()) for (auto& t : current->tracks) for (auto& c : t->clips) if (c.start < x.end && c.end() > x.start && chosen.contains (c.id)) x.clips.insert (c.id); if (! x.clips.empty()) return x;
    if (const auto* t = selectedTrack(); t && holdsClips (*t)) x.tracks = { t->id }; else for (auto& q : current->tracks) if (holdsClips (*q)) x.tracks.insert (q->id); return x;
}
void Session::setRegion (std::optional<Region> r) { region = r; notify (spectroChange); }
void Session::setView (View v) { v.start = std::max (0.0, v.start); view = v; notify (viewChange); }
void Session::setSpectro (const std::function<void (SpectroSettings&)>& f) { f (spectro); notify (spectroChange); }

void Session::say (const String& t, bool error, const String& action, std::function<void()> run) { std::erase_if (notices, [&] (auto& n) { return n.text == t; }); /* said again, not twice */ notices.push_back ({ ++noticeId, t, error, action, std::move (run), juce::Time::getMillisecondCounter() + (error ? 10000u : 5500u) }); if (notices.size() > 4) notices.erase (notices.begin()); notify (noticeChange); }
void Session::dismiss (int id) { std::erase_if (notices, [id] (auto& n) { return n.id == id; }); notify (noticeChange); }

/** Writes the recovery copy, if there is something in it that the last one does not have. Until that has worked this comes round again every five seconds. */
bool Session::writeCopy()
{
    if (! dirty() || current == autosaved || (current->tracks.empty() && current->media.empty())) return true;
    const auto f = autosaveFile (current->id);
    // One that nobody has looked at is somebody's only copy. If it cannot be put aside, it is not written over either.
    const bool free = ownCopies.contains (f.getFullPathName()) || ! f.existsAsFile() || moveToFree (f, f.getParentDirectory(), f.getFileNameWithoutExtension() + " older", ".json") != File(); if (free) ownCopies.insert (f.getFullPathName());
    auto* o = new juce::DynamicObject(); const var v (o); o->setProperty ("path", file.getFullPathName()); o->setProperty ("saved", juce::Time::currentTimeMillis()); o->setProperty ("project", toVar (withPluginState()));
    if (free && writeSafely (f, juce::JSON::toString (v, true), {}, 1)) { autosaved = current; savedAt = juce::Time::getCurrentTime(); notify (saveChange); if (std::exchange (autosaveFails, false)) say ("Recovery copies are being written again"); return true; }
    if (! std::exchange (autosaveFails, true)) say ("The recovery copy could not be written, so save your project now. Check that there is room on the disk with " + f.getParentDirectory().getFullPathName() + ".", true); return false;
}

/** Work goes on whatever the sound card does. A recording ends where the card did, and nothing begins to play by itself out of another one. */
void Session::followCard()
{
    const auto news = audio.watchCard(); const bool recorded = audio.recordingCut() || (audio.recording() && (news.kind == Audio::CardNews::stopped || news.kind == Audio::CardNews::another));
    if (recorded) { audio.player().stop(); finishRecording(); } const String kept (recorded ? " The recording ended there, and what there is of it is kept." : "");
    auto settings = [this] { if (openDialog) openDialog ("audio", {}); };
    switch (news.kind)
    {
        case Audio::CardNews::nothing: if (recorded) say ("The recording ended, because the sound card runs in another way now. What there is of it is kept.", true); break;
        case Audio::CardNews::stopped: audio.player().stop(); say (news.wanted + " has stopped" + (news.problem.isEmpty() ? String() : " (" + news.problem + ")") + ". Yosegi goes on trying to reach it, and your work is safe." + kept, true, "Audio settings", settings); break;
        case Audio::CardNews::returned: say (news.now + " is back"); break;
        case Audio::CardNews::another:
        {
            // Whoever wore headphones may have speakers and a microphone in the same room now.
            const bool open = std::any_of (current->tracks.begin(), current->tracks.end(), [] (auto& t) { return t->monitor; }); audio.player().stop();
            if (open) edit ([] (Project& p) { std::vector<String> ids; for (auto& t : p.tracks) if (t->monitor) ids.push_back (t->id); for (auto& id : ids) p.edit (id)->monitor = false; });
            say (news.wanted + " is gone, so the sound comes out of " + news.now + " now." + (open ? " Listening to the inputs is off, because a microphone could hear the speakers." : "") + kept, true, "Audio settings", settings); break;
        }
        case Audio::CardNews::there: say (news.wanted + " is there again", false, "Use it", [this] { audio.player().stop(); if (const auto e = audio.useAgain(); e.isNotEmpty()) say ("It could not be opened: " + e, true); }); break;
    }
}
void Session::sleeps()
{
    if (audio.recording()) finishRecording(); audio.player().stop(); audio.cancelCount(); writeCopy();
}
void Session::wakes() { audio.reopen(); }

void Session::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounter(); if (std::erase_if (notices, [now] (auto& n) { return (int) (now - n.until) > 0; })) notify (noticeChange);
    if (playing() != wasPlaying) { wasPlaying = playing(); notify (playChange); } if (previewing.isNotEmpty() && ! audio.previewing()) { previewing.clear(); notify (playChange); } if (! jobs.active.empty()) notify (jobsChange);
    if (++ticks % 100 == 0) writeCopy(); followCard();
    if (ticks % 36000 == 0) tidyCache(); // every half hour
    // Somebody should hear of a full disk while there is still time to do something.
    if (ticks % 1200 == 200) checkRoom();
    audio.tidy();
    { const auto news = plugins.look(); for (auto& f : news.said) say (f, true, file != File() ? "Save" : "", [this] { save (file); }); pluginsEdited |= news.edited; if (audio.engine().settle (playing())) audio.sync (*current); }
    if (ticks % 20 == 0 && std::exchange (pluginsEdited, false)) { current = std::make_shared<const Project> (*current); notify (saveChange); } // what was changed in the window of a plugin is unsaved work as well
    if (audio.recording() && audio.lostFrames() > 0 && ! std::exchange (toldLost, true)) say ("The disk cannot keep up, so parts of this recording are missing", true);
}

/** Whatever the project, or a step back or forward, may still play is not touched. */
std::set<String> Session::inUse() const
{
    std::set<String> keep; auto rooms = [&keep] (const std::vector<Effect>& fx) { for (auto& e : fx) if (e.impulse.path.isNotEmpty()) keep.insert (e.impulse.path); }; auto look = [&] (const Project& p) { for (auto& [id, m] : p.media) keep.insert (m.source.path); if (p.master) rooms (p.master->effects); for (auto& t : p.tracks) { rooms (t->effects); for (auto& c : t->clips) { keep.insert (c.source.path); keep.insert (c.dry.path); rooms (c.effects); } } }; look (*current); for (auto* v : { &past, &future }) for (auto& p : *v) look (*p); for (auto& c : clipboard.pieces) { keep.insert (c.clip.source.path); keep.insert (c.clip.dry.path); } return keep;
}
void Session::checkRoom()
{
    // Asking may take a while on some drives, so nothing waits for it.
    jobs.start ("Look at the free space", [a = Folders::home(), b = recordings()] (const Job&) { const auto x = freeRoom (a), y = freeRoom (b); return y >= 0 && (x < 0 || y < x) ? std::pair (y, b.getFullPathName()) : std::pair (x, a.getFullPathName()); }, [this] (const std::pair<int64, String>& r) { if (r.first > lowRoom + lowRoom / 2) toldFull = false; else if (r.first >= 0 && r.first < lowRoom && ! std::exchange (toldFull, true)) say ("Only " + File::descriptionOfSizeInBytes (r.first) + " are free on " + (r.second.startsWith ("\\\\") ? r.second : "drive " + r.second.substring (0, 2)) + ". Recording, separating and exporting may stop before they are done.", true, "Stored sounds...", [this] { if (openDialog) openDialog ("stored", {}); }); });
}
void Session::checkExtras() { jobs.start ("Look at FFmpeg", [] (const Job&) { return ffmpegSupport(); }, [this] (const FFmpegSupport& f) { tellOld (f); }); }
void Session::setOpenMedia (bool on)
{
    isolation = on ? Isolation::compatible : Isolation::strict; savePrefs();
    say (on ? "FFmpeg is used as it is. A prepared recording could use a fault in it to read your files, so open only those that you trust. The File menu takes this back." : "From now on FFmpeg is used only while it is shut off from your other files."); checkExtras();
}
void Session::setSourceTiming (bool on)
{
    sourceTiming = on; savePrefs();
    say (on ? "From now on, imported videos and recordings keep their own timing: silence takes the place of sound that begins late or is missing. What is imported already stays as it is." : "From now on, imported sound begins at once, and goes on without gaps.");
}
/** A video whose sound begins later than its picture is worth a word, because otherwise it is only noticed when it does not fit. */
void Session::tellTiming (const Media& m)
{
    if (m.info.begins < SourceTiming::smallest) return; const auto late = String (m.info.begins, 2) + " s after the file begins";
    if (m.info.begins > SourceTiming::longest) { say ("By its own clock, the sound of " + m.name + " begins " + late + ". That cannot be right, so it begins at once.", true); return; }
    if (m.timed) { say ("The sound of " + m.name + " begins " + late + ", and that is kept as silence."); return; }
    say ("The sound of " + m.name + " begins " + late + ". Here it begins at once. To keep its timing, switch that on and import the file again.", false, "Preserve source timing", [this] { setSourceTiming (true); });
}
void Session::tellOld (const FFmpegSupport& f)
{
    ffmpeg = f;
    if (f.version.isNotEmpty() && ! f.used) { say ("FFmpeg " + f.version + " cannot be shut off from your other files, so Yosegi does not use it. Set up extras installs one that can. Until then nothing can be imported or exported, unless you allow this one.", true, "Allow it", [this] { setOpenMedia (true); }); return; }
    // One that is shut off from everything is worth one word. One that is not is worth it every time.
    if (! f.works || ! f.old || (f.caged && toldOld == f.version)) return; toldOld = f.version; savePrefs();
    say ("FFmpeg " + f.version + " has faults that are known. " + (f.caged ? "Yosegi keeps it away from your files and the network, and can install a newer one." : "This build cannot be shut off from your files either, so open only recordings that you trust until you have installed the newer one."), ! f.caged, "Set up extras", [this] { if (openDialog) openDialog ("extras", {}); });
}
void Session::tidyCache()
{
    jobs.start ("Tidy the cache", [keep = inUse(), most = (int64) (cacheGB * 1073741824.0)] (const Job&) { trimCache (most, keep); return 0; }, [] (int) {});
}

/* ---------- transport ---------- */
void Session::play (bool wholeSong)
{
    // With sound selected, only that is played, and the playhead returns to its beginning.
    if (range && ! wholeSong && ! current->loop && ! audio.recording()) { audio.player().seek (range->start); audio.player().setEnd (range->end, range->start); } else audio.player().setEnd();
    audio.stopPreview(); const auto& p = *current; const auto at = audio.heard(); if (p.loop && ! audio.recording() && (at < p.loopStart || at >= p.loopEnd)) audio.player().seek (p.loopStart); audio.engine().loudness.clipped = 0; audio.player().play(); notify (playChange);
}
void Session::stop() { audio.cancelCount(); audio.player().stop(); if (audio.recording()) finishRecording(); notify (playChange); }
void Session::togglePlay() { if (playing() || audio.recording()) stop(); else play(); }
void Session::seek (int64 f) { audio.player().seek (f); notify (playChange | viewChange); }
void Session::setOriginal (bool on) { if (referenceOn) compareReference (false); audio.engine().original = on; notify (playChange | projectChange); }
void Session::setReference (const String& id)
{
    if (referenceOn) compareReference (false); if (id.isEmpty() || current->reference == id) { edit ([] (Project& p) { p.reference.clear(); }); return; } const auto it = current->media.find (id); if (it == current->media.end()) return; const auto src = it->second.source; const auto name = it->second.name;
    jobs.start ("Measure " + name, [src, rate = current->sampleRate] (const Job& j) { Project p; p.sampleRate = rate; auto t = makeTrack ("r", 0); Clip c; c.id = newId(); c.source = c.dry = src; c.length = src.frames; t.clips = { c }; p.add (t); Render r (p); return r.run (0, src.frames, [] (auto*, int64) {}, { [&] (double v) { j.update (v); }, j.cancelled }).integrated; },
        [this, id, name, project = current->id] (double lufs) { if (! stillOpen (project) || ! current->media.contains (id)) return; if (! std::isfinite (lufs)) { say (name + " is too quiet to compare with", true); return; } edit ([&] (Project& p) { p.reference = id; p.referenceLufs = lufs; }); say (name + " is the reference, at " + String (lufs, 1) + " LUFS. Press Shift+A, or Reference below, to hear it at the level of your mix."); });
}
void Session::compareReference (bool on)
{
    if (! on) { referenceOn = false; audio.setReference (nullptr, referenceDb, false); notify (playChange); return; }
    const auto it = current->media.find (current->reference); if (it == current->media.end()) { say ("Right-click a song in the Media list and choose Use as reference"); notify (playChange); return; }
    // Louder always sounds better, so the reference is brought to the loudness of the mix, as far as that does not clip.
    auto& l = audio.engine().loudness; double mix = l.integrated(); if (! std::isfinite (mix) || mix < -60) mix = l.shortTerm; if (! std::isfinite (mix) || mix < -60) mix = current->referenceLufs; referenceDb = juce::jlimit (-30.0, 12.0, mix - current->referenceLufs); audio.setReference (&it->second.source, referenceDb, true); referenceOn = true; notify (playChange);
}
void Session::preview (const String& id) { if (previewing == id) { audio.stopPreview(); previewing.clear(); } else if (auto it = current->media.find (id); it != current->media.end()) { audio.preview (it->second.source); previewing = audio.previewing() ? id : String(); } notify (playChange); }
void Session::toggleLoop()
{
    if (current->loop) edit ([] (Project& p) { p.loop = false; }); else if (range) edit ([r = *range] (Project& p) { p.loopStart = r.start; p.loopEnd = r.end; p.loop = true; }); else if (current->loopEnd > current->loopStart) edit ([] (Project& p) { p.loop = true; }); else say ("Drag across the ruler to choose a loop region first");
}
File Session::recordings() { const auto own = juce::SystemStats::getEnvironmentVariable ("YOSEGI_RECORDINGS", {}); return own.isNotEmpty() ? File (own) : File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Yosegi Recordings"); }
void Session::setArmed (const String& id, bool on)
{
    if (const auto* t = current->track (id); t && playsNotes (*t)) { editTrack (id, [on] (Track& q) { q.armed = on; }); return; }
    if (on) { const auto* t = current->track (id); if (const auto e = audio.openInputs (t->input + (t->stereoInput ? 2 : 1)); e.isNotEmpty()) { say ("Recording is not available: " + e, true); return; } } editTrack (id, [on] (Track& t) { t.armed = on; if (! on) t.monitor = false; });
}
void Session::toggleRecord()
{
    if (audio.recording()) { stop(); return; } if (std::none_of (current->tracks.begin(), current->tracks.end(), [] (auto& t) { return t->armed; })) { say ("Press R on the track you want to record to first"); return; }
    if (playing()) audio.player().stop(); audio.player().setEnd(); const auto& p = *current; const double from = (double) (p.loop ? p.loopStart : punch && range ? range->start : audio.heard()), beat = bars.empty() ? p.sampleRate / 2.0 : bars.at (from).beat; const int inBar = bars.empty() ? 4 : bars.at (from).perBar; const auto lead = (int64) std::llround (beat * inBar * std::max (1, countBars)); punchRange.reset(); loopRange.reset(); bool clicks = countBars > 0;
    // A loop is recorded round and round. Punching in plays the music that leads up to the selection, so it needs no clicks.
    if (p.loop && p.loopEnd > p.loopStart) { loopRange = Range { p.loopStart, p.loopEnd }; audio.player().seek (p.loopStart); }
    else if (punch) { if (! range) { say ("Drag across the ruler to choose what to record, or turn off punch-in"); return; } punchRange = range; audio.player().seek (std::max<int64> (0, range->start - lead)); clicks = false; }
    toldLost = false; audio.loopTakes = loopRange.has_value(); if (! audio.startRecording (*current, recordings())) { audio.loopTakes = false; say ("Recording could not start. Check the input in Audio settings.", true); return; }
    noteRecording();
    if (const auto free = freeRoom (recordings()); free >= 0) if (const auto minutes = free / (int64) ((audio.devices.getCurrentAudioDevice() ? std::max (1.0, audio.devices.getCurrentAudioDevice()->getCurrentSampleRate()) : 48000.0) * 4 * 60 * std::max<int64> (1, std::count_if (current->tracks.begin(), current->tracks.end(), [] (auto& t) { return t->armed && ! playsNotes (*t); }) * 2)); minutes < 30) say ("There is room for about " + String (minutes) + (minutes == 1 ? " minute" : " minutes") + " of recording on this drive", true);
    audio.stopPreview(); audio.sync (*current); if (clicks) audio.countIn (lead, beat, inBar); else audio.player().play(); notify (playChange);
}
/** While something is recorded, and until it is in the project, a file says where it is written to. If Yosegi ends before that, for whatever reason, it finds that file the next time. */
File Session::recordingNote() { return Folders::home().getChildFile ("recording.json"); }
void Session::noteRecording()
{
    const auto files = audio.recordingFiles(); if (files.empty()) return; juce::Array<juce::var> names; for (auto& f : files) names.add (f.getFullPathName());
    auto* o = new juce::DynamicObject(); const juce::var note (o); o->setProperty ("files", names); o->setProperty ("project", current->name); o->setProperty ("from", (double) audio.heard() / current->sampleRate);
    writeSafely (recordingNote(), juce::JSON::toString (note), {}, 1); // without it the recording goes on all the same, and lies in its folder
}
void Session::tellUnfinishedRecording()
{
    const auto note = recordingNote(); if (! note.existsAsFile()) return; const auto v = juce::JSON::parse (note.loadFileAsString()); note.deleteFile();
    juce::StringArray there; if (auto* all = v["files"].getArray()) for (auto& p : *all) if (juce::File::isAbsolutePath (p.toString())) if (const File f (p.toString()); f.isAChildOf (recordings()) && f.hasFileExtension ("wav") && f.getSize() > 1000 && there.size() < 64) there.add (f.getFullPathName());
    if (there.isEmpty()) return; const double from = v["from"]; const auto name = v["project"].toString();
    say ("Yosegi ended while something was recorded" + (name.isEmpty() ? String() : " for " + name) + ". What there is of it is in " + File (there[0]).getFileName() + (there.size() > 1 ? " and " + String (there.size() - 1) + " more" : String()) + ", in " + recordings().getFullPathName() + ".", true, "Add it here", [this, there, from] { importFiles (there, (int64) (juce::jlimit (0.0, 1e6, from) * current->sampleRate)); });
    notices.back().until += 10 * 60 * 1000; // it is worth more than the usual ten seconds
}
void Session::finishRecording()
{
    const auto takes = audio.stopRecording(); audio.loopTakes = false; audio.sync (*current); const auto in = punchRange.value_or (Range()), round = loopRange.value_or (Range());
    if (std::any_of (current->tracks.begin(), current->tracks.end(), [] (auto& t) { return t->armed && playsNotes (*t); }))
    {
        const auto played = audio.takePerformance(); const auto from = punchRange ? in.start : 0, to = punchRange ? in.end : std::numeric_limits<int64>::max(); auto kept = played.messages; std::erase_if (kept, [&] (auto& m) { return m.status == 0x90 && (m.frame < from || m.frame >= to); }); std::vector<String> made;
        edit ([&] (Project& p) { for (auto& id : trackIds (p)) if (const auto* t = p.track (id); t->armed && playsNotes (*t)) if (const auto c = placeMidi (p, id, kept, played.start, loopRange ? round.end : played.end); c.isNotEmpty()) made.push_back (c); }); if (made.empty()) say (takes.empty() ? "No notes were played" : "No notes were played on the instrument"); else selectClips (made);
    }
    { double lost = 0; for (auto& t : takes) lost = std::max (lost, t.lost); if (lost > 0) say ("About " + String (std::max (0.1, lost), 1) + " s of this recording could not be written and is silent. The rest is in its place.", true); }
    if (takes.empty()) recordingNote().deleteFile(); const auto left = std::make_shared<size_t> (takes.size()); auto oneIsIn = [left] { if (--*left == 0) recordingNote().deleteFile(); };
    for (auto& t : takes) jobs.start ("Save recording", [f = t.file, rate = current->sampleRate] (const Job& j) { return importMedia (f, rate, j); }, [this, t, in, round, oneIsIn, id = current->id] (Media m)
    {
        oneIsIn(); if (current->id != id) { say ("The recording is kept as " + t.file.getFileName() + ". It is not in this project, because it was made for another one.", false, "Show in folder", [f = t.file] { f.revealToUser(); }); return; } m.kind = Media::Kind::recording; String made; edit ([&] (Project& p) { made = placeRecording (p, { t.trackId, m, t.start, in.start, in.end, round.start, round.end, p.sampleRate }); });
        if (made.isEmpty()) { say ("Nothing was recorded inside the time selection"); return; } selectClips ({ made }); if (const auto* c = current->clip (made).second; c && ! c->takes.empty()) say ("Recorded take " + String (c->take + 1) + " of " + String ((int) c->takes.size()) + ". Press [ and ] to switch takes.");
    }, Jobs::light, [this, oneIsIn] (const String& e) { oneIsIn(); if (e.isNotEmpty()) say (e, true); });
}
void Session::tapTempo()
{
    const auto now = juce::Time::currentTimeMillis(); if (! taps.empty() && now - taps.back() > 2000) taps.clear(); taps.push_back (now); if (taps.size() > 9) taps.erase (taps.begin()); if (taps.size() < 3) return; const double bpm = 60000.0 * (double) (taps.size() - 1) / (double) (taps.back() - taps.front()); setTempoHere (std::round (bpm * 10) / 10, bars.empty() ? current->beatsPerBar : bars.at ((double) audio.heard()).perBar, "tap");
}

/* ---------- media ---------- */
static Clip clipFrom (const Media& m, int64 at) { Clip c; c.id = newId(); c.name = m.name; c.mediaId = m.id; c.start = std::max<int64> (0, at); c.length = m.source.frames; c.source = c.dry = m.source; return c; }

void Session::importFiles (const juce::StringArray& paths, std::optional<int64> at, const String& trackId)
{
    juce::Array<File> files; int skipped = 0; for (auto& p : paths) { const File f (p); if (f.hasFileExtension ("mid;midi")) { importMidi (f); if (paths.size() == 1) return; continue; } if (f.hasFileExtension ("yosegi")) { safely ([this, f] { open (f); }); return; } if (isMediaFile (f)) files.add (f); else ++skipped; } if (skipped) say (String (skipped) + (skipped == 1 ? " file is" : " files are") + " not a supported audio or video format", true); if (files.isEmpty()) return;
    auto start = [this, at, trackId, id = current->id] (const File& f, int rate, bool first)
    {
        allowPlace (f.getFullPathName()); jobs.start ("Import " + f.getFileName(), [f, rate, timed = sourceTiming] (const Job& j) { return importMedia (f, rate, j, timed); }, [this, at, first, trackId, id] (const Media& m)
        {
            if (current->id != id) return; String made, owner; edit ([&] (Project& p)
            {
                const Media* use = &m; for (auto& [k, x] : p.media) if (x.hash == m.hash && x.timed == m.timed && x.kind != Media::Kind::stem) use = &x; const Media media = *use; p.media[media.id] = media; if (! at) return; auto c = clipFrom (media, *at); made = c.id; owner = trackId;
                if (auto* t = first && trackId.isNotEmpty() ? p.edit (trackId) : nullptr; t && t->kind == Track::Kind::audio) t->clips.push_back (c); else { auto n = makeTrack (media.name, (int) p.tracks.size()); n.clips.push_back (c); owner = n.id; p.add (n); }
            }); if (made.isNotEmpty()) { track = {}; selectTrack (owner); selectClips ({ made }); if (current->tracks.size() == 1) fit(); } if (m.info.channels > 2) say (m.name + " has " + String (m.info.channels) + " channels and was folded down to stereo"); tellTiming (m);
        });
    };
    if (! current->media.empty() || ! current->tracks.empty()) { bool first = true; for (auto& f : files) { start (f, current->sampleRate, first); first = false; } return; }
    // The first file decides the project's rate, so the main recording is never resampled.
    jobs.start ("Read " + files[0].getFileName(), [f = files[0]] (const Job&) { return probe (f).info.sampleRate; }, [this, files, start, id = current->id] (int rate)
    {
        if (current->id != id) return; const auto& ok = formats().front().rates; if (current->media.empty() && std::find (ok.begin(), ok.end(), rate) != ok.end() && rate != current->sampleRate) edit ([rate, with = withPluginState()] (Project& p) { p = with; /* plugins are made anew for another rate, with the settings that the project has */ p.sampleRate = rate; p.exporting.sampleRate = rate; }); bool first = true; for (auto& f : files) { start (f, current->sampleRate, first); first = false; }
    });
}
void Session::place (const String& mediaId, int64 frame, const String& trackId)
{
    auto it = current->media.find (mediaId); if (it == current->media.end()) return; const auto c = clipFrom (it->second, frame); String owner = trackId;
    edit ([&] (Project& p) { if (auto* t = trackId.isEmpty() ? nullptr : p.edit (trackId); t && t->kind == Track::Kind::audio) t->clips.push_back (c); else { auto n = makeTrack (it->second.name, (int) p.tracks.size()); n.clips.push_back (c); owner = n.id; p.add (n); } }); selectTrack (owner); selectClips ({ c.id });
}
void Session::removeMedia (const String& id)
{
    edit ([&] (Project& p) { std::set<String> gone { id }; for (auto& [k, m] : p.media) if (m.parentId == id) gone.insert (k); for (auto& g : gone) { p.media.erase (g); if (p.reference == g) p.reference.clear(); } std::vector<String> ids; for (auto& t : p.tracks) if (std::any_of (t->clips.begin(), t->clips.end(), [&] (auto& c) { return gone.contains (c.mediaId); })) ids.push_back (t->id); for (auto& t : ids) std::erase_if (p.edit (t)->clips, [&] (auto& c) { return gone.contains (c.mediaId); }); for (auto& t : trackIds (p)) if (std::any_of (p.track (t)->clips.begin(), p.track (t)->clips.end(), [&] (auto& c) { return std::any_of (c.takes.begin(), c.takes.end(), [&] (auto& k) { return gone.contains (k.mediaId); }); })) for (auto& c : p.edit (t)->clips) { int at = c.take; for (int i = (int) c.takes.size(); --i >= 0;) if (gone.contains (c.takes[(size_t) i].mediaId)) { c.takes.erase (c.takes.begin() + i); if (i < at) --at; } c.take = std::max (0, at); if (c.takes.size() < 2) { c.takes.clear(); c.take = 0; } } });
}
void Session::extract (const String& id, const File& folder) { const auto it = current->media.find (id); if (it == current->media.end()) return; if (const auto far = strangePlaces (*current, file); ! far.isEmpty() && reachable (it->second.originalPath, file) == File()) { askForPlaces (far, [this, id, folder] { extract (id, folder); }); return; } jobs.start ("Copy original audio", [f = File (it->second.originalPath), folder] (const Job& j) { return extractOriginal (f, folder, j); }, [this] (const File& f) { say ("Copied the audio without re-encoding", false, "Show in folder", [f] { f.revealToUser(); }); }); }

/* ---------- tracks ---------- */
void Session::addTrack (Track::Kind k) { int n = 1; for (auto& t : current->tracks) n += t->kind == k; auto t = makeTrack ((k == Track::Kind::bus ? "Bus " : k == Track::Kind::instrument ? "Instrument " : "Track ") + String (n), (int) current->tracks.size(), k); if (k == Track::Kind::instrument) t.effects.push_back (makeEffect (FxType::synth)); edit ([&] (Project& p) { p.add (t); }); selectTrack (t.id); selectClips ({}); }
void Session::editTrack (const String& id, const std::function<void (Track&)>& f, const String& key) { edit ([&] (Project& p) { if (auto* t = p.edit (id)) f (*t); }, key.isEmpty() ? key : key + ":" + id); }
void Session::mixTrack (const String& id, const std::function<void (Track&)>& f, const String& key)
{
    const bool alone = juce::ModifierKeys::currentModifiers.isCommandDown();
    edit ([&] (Project& p)
    {
        auto* t = p.edit (id); if (! t) return; const double was = std::max (-60.0, t->volumeDb); const bool mute = t->mute, solo = t->solo; f (*t); if (t->group == 0 || alone) return;
        const double by = std::max (-60.0, t->volumeDb) - was; const Track lead = *t;
        for (auto& o : trackIds (p))
        {
            if (o == id || p.track (o)->group != lead.group) continue; auto* x = p.edit (o);
            if (by != 0 && x->volumeDb > -60) x->volumeDb = juce::jlimit (-59.9, 12.0, x->volumeDb + by); if (lead.mute != mute) x->mute = lead.mute; if (lead.solo != solo) x->solo = lead.solo;
        }
    }, key.isEmpty() ? key : key + ":" + id);
}
void Session::removeTrack (const String& id)
{
    edit ([&] (Project& p) { const int i = p.indexOf (id); if (i < 0) return; p.tracks.erase (p.tracks.begin() + i); std::vector<String> ids { "master" }; for (auto& t : p.tracks) ids.push_back (t->id); for (auto& x : ids) { const auto* t = p.track (x); const bool uses = t->output == id || std::any_of (t->sends.begin(), t->sends.end(), [&] (auto& s) { return s.bus == id; }) || std::any_of (t->effects.begin(), t->effects.end(), [&] (auto& e) { return e.sidechain == id; }); if (! uses) continue; auto* e = p.edit (x); if (e->output == id) e->output.clear(); std::erase_if (e->sends, [&] (auto& s) { return s.bus == id; }); std::erase_if (e->lanes, [&] (auto& l) { return l.target == "send:" + id; }); for (auto& f : e->effects) if (f.sidechain == id) f.sidechain.clear(); } });
}
void Session::moveTrack (const String& id, int by) { const int i = current->indexOf (id), j = i + by; if (i < 0 || j < 0 || j >= (int) current->tracks.size()) return; edit ([i, j] (Project& p) { auto t = p.tracks[(size_t) i]; p.tracks.erase (p.tracks.begin() + i); p.tracks.insert (p.tracks.begin() + j, t); }, "move"); }
void Session::askPlugins() { bool any = false; auto look = [&any] (const std::vector<Effect>& fx) { for (auto& e : fx) any |= e.type == FxType::plugin; }; if (current->master) look (current->master->effects); for (auto& t : current->tracks) { look (t->effects); for (auto& c : t->clips) look (c.effects); } if (! any) return; const bool clean = current == saved; current = std::make_shared<const Project> (withPluginState()); if (clean) saved = current; }
void Session::duplicateTrack (const String& id) { askPlugins(); const auto* t = current->track (id); if (! t || t->kind == Track::Kind::master) return; auto n = *t; n.id = newId(); n.name += " copy"; n.armed = n.monitor = false; { const auto old = n.effects; n.effects = cloneEffects (n.effects); for (auto& l : n.lanes) for (size_t i = 0; i < old.size(); ++i) l.target = l.target.replace ("fx:" + old[i].id + ":", "fx:" + n.effects[i].id + ":"); } std::vector<Clip*> copies; for (auto& c : n.clips) { c = twinOf (c); copies.push_back (&c); } freeCopies (copies); edit ([&] (Project& p) { p.add (n, p.indexOf (id) + 1); }); selectTrack (n.id); }

/* ---------- clips ---------- */
void Session::editClip (const String& id, const std::function<void (Clip&)>& f, const String& key) { edit ([&] (Project& p) { if (auto [t, c] = p.editClip (id); c) f (*c); }, key.isEmpty() ? key : key + ":" + id); }

static bool crosses (const Track& t, int64 f) { return std::any_of (t.clips.begin(), t.clips.end(), [f] (auto& c) { return f > c.start && f < c.end(); }); }

void Session::split (int64 f, const String& only)
{
    askPlugins(); std::vector<String> sel; if (only.isNotEmpty()) sel = withMates (*current, { only }); else sel = clips; edit ([&] (Project& p) { for (auto& id : trackIds (p)) { if (! crosses (*p.track (id), f)) continue; auto* t = p.edit (id); std::vector<Clip> more; for (auto& c : t->clips) if (sel.empty() || std::find (sel.begin(), sel.end(), c.id) != sel.end()) if (auto r = splitClip (c, f)) more.push_back (*r); t->clips.insert (t->clips.end(), more.begin(), more.end()); } });
}
void Session::deleteSelection() { if (hasSound()) { clearRange(); return; } if (! clips.empty()) edit ([sel = clips] (Project& p) { removeClips (p, sel); }); else if (range) clearRange(); }
void Session::clearRange() { if (range) edit ([x = selection()] (Project& p) { clearSelection (p, x); }); }
void Session::rippleDelete()
{
    // Sound that was chosen closes up on its own tracks. A stretch of time alone is taken out of the whole song.
    if (range && (! rangeTracks.empty() || ! clips.empty()) && hasSound()) { const auto at = range->start; edit ([x = selection()] (Project& p) { closeSelection (p, x); }); setRange ({}); seek (at); }
    else if (! clips.empty()) edit ([sel = clips] (Project& p) { removeAndClose (p, sel); });
    else if (range) { const auto r = *range; edit ([r] (Project& p) { cutTime (p, r.start, r.end); }); setRange ({}); seek (r.start); }
    else say ("Select clips, or drag across the ruler, to choose what to take out");
}
void Session::fadeSelected (bool in) { if (hasSound()) edit ([&] (Project& p) { fadeSelection (p, selection(), in); }); else say ("Drag across a waveform to choose where to fade"); }
void Session::volumeSelected (double db, const String& key) { if (hasSound()) edit ([&] (Project& p) { changeVolume (p, selection(), db, p.sampleRate); }, key); }
void Session::normaliseSelected (double to) { if (! hasSound()) return; const double top = peakOf (*current, selection()); if (top < 1e-5) { say ("The selection is silent"); return; } volumeSelected (to - gainToDb (top)); say ("Its loudest moment is now at " + String (to, 0) + " dB"); }
void Session::isolateSelected() { if (! hasSound()) return; std::vector<String> made; edit ([&] (Project& p) { made = isolate (p, selection()); }); setRange ({}); selectClips (made); }
void Session::reverseSelected() { if (! hasSound()) return; const auto r = *range; const auto on = rangeTracks; isolateSelected(); for (auto& id : std::vector<String> (clips)) if (const auto* c = current->clip (id).second; c && ! c->midi) changeRecipe (id, [] (Recipe& q) { q.reversed = ! q.reversed; }); setRange (r, on); }
void Session::insertSilence() { if (! range) { say ("Drag across the ruler to choose where, and how much"); return; } edit ([r = *range] (Project& p) { insertTime (p, r.start, r.end - r.start); }); }
void Session::nudge (int64 by)
{
    if (clips.empty()) { seek (std::max<int64> (0, audio.heard() + by)); return; }
    std::set<String> on; for (auto& t : current->tracks) for (auto& c : t->clips) if (selected (c.id)) { by = std::max (by, -c.start); on.insert (t->id); } // nothing moves before the start, and the clips keep their distance
    if (by != 0) edit ([&] (Project& p) { for (auto& id : on) for (auto& c : p.edit (id)->clips) if (selected (c.id)) c.start += by; }, "nudge");
}
void Session::useTake (const String& id, int index)
{
    const auto* c = current->clip (id).second; if (! c || index < 0 || index >= (int) c->takes.size() || index == c->take) return; const auto m = current->media.find (c->takes[(size_t) index].mediaId); if (m == current->media.end()) { say ("The recording behind this take is missing", true); return; }
    auto r = recipeOf (*c); r.edits = c->takes[(size_t) index].edits; if (r == Recipe()) { editClip (id, [&] (Clip& x) { x = withTake (x, index, m->second.source, m->second.source); }); return; }
    jobs.start ("Switch take", [src = m->second.source, rate = current->sampleRate, r] (const Job& j) { return renderRecipe (src, rate, r, j); }, [this, id, index, r, project = current->id] (const std::pair<Source, Source>& v)
    {
        const auto* now = stillOpen (project) ? current->clip (id).second : nullptr; if (! now || index >= (int) now->takes.size()) return;
        auto wanted_ = recipeOf (*now); wanted_.edits = now->takes[(size_t) index].edits; if (! (wanted_ == r)) { useTake (id, index); return; } // its speed or something else was changed meanwhile
        editClip (id, [&] (Clip& x) { x = withTake (x, index, v.first, v.second); });
    });
}
void Session::stepTake (int by) { for (auto& id : std::vector<String> (clips)) if (const auto* c = current->clip (id).second; c && ! c->takes.empty()) { const int n = (int) c->takes.size(); useTake (id, ((c->take + by) % n + n) % n); } }
void Session::keepTake (const String& id) { editClip (id, [] (Clip& c) { c.takes.clear(); c.take = 0; }); }
void Session::cropToRange() { if (! hasSound()) { say ("Drag across a waveform to choose what to keep first"); return; } edit ([x = selection()] (Project& p) { std::vector<String> in; for (auto& t : p.tracks) for (auto& c : t->clips) if (x.covers (t->id, c)) in.push_back (c.id); for (auto& id : in) if (auto [t, c] = p.editClip (id); c) trim (*c, std::max (c->start, x.start), std::min (c->end(), x.end)); }); }
void Session::trim (Clip& c, int64 a, int64 b)
{
    // Notes have room on both sides; a recording ends where it ends.
    const int64 s = c.midi ? std::max<int64> (a, 0) : std::max ({ a, c.start - c.offset, (int64) 0 }), e = c.midi ? b : std::min (b, c.start - c.offset + c.source.frames); if (e - s < 16) return; c.offset += s - c.start; c.length = e - s; c.start = s; c.fadeIn = std::min (c.fadeIn, c.length); c.fadeOut = std::min (c.fadeOut, c.length - c.fadeIn);
}
void Session::duplicateClips()
{
    askPlugins(); if (hasSound())
    {
        // The copy follows the original, and stays selected so that pressing the key again adds one more.
        const auto r = *range; const auto on = rangeTracks; const auto copied = copySelection (*current, selection()); std::vector<String> made; edit ([&] (Project& p) { made = paste (p, copied, r.end, {}, false); }); selectClips (made); setRange (Range { r.end, r.end + copied.length }, on); return;
    }
    if (clips.empty()) return; int64 lo = std::numeric_limits<int64>::max(), hi = 0; for (auto& s : clips) if (auto* c = current->clip (s).second) { lo = std::min (lo, c->start); hi = std::max (hi, c->end()); } std::vector<String> made;
    edit ([&] (Project& p) { for (auto& s : clips) if (auto [t, c] = p.editClip (s); c) { Clip n = twinOf (*c); n.start += hi - lo; made.push_back (n.id); t->clips.push_back (n); } std::vector<Clip*> copies; for (auto& id : made) copies.push_back (p.editClip (id).second); freeCopies (copies); }); selectClips (made);
}
void Session::copyClips() { askPlugins(); if (hasSound()) clipboard = copySelection (*current, selection()); else if (! clips.empty()) clipboard = yosegi::copyClips (*current, clips); }
void Session::pasteClips (bool makeRoom)
{
    if (clipboard.empty()) return; auto what = clipboard; std::erase_if (what.pieces, [this] (auto& q) { return ! q.clip.midi && ! current->media.contains (q.clip.mediaId); }); const auto at = range ? range->start : audio.heard(); const auto* sel = selectedTrack(); std::vector<String> made;
    // Pasting over a selection replaces it, whatever its length.
    edit ([&] (Project& p) { if (hasSound() && ! makeRoom) clearSelection (p, selection()); made = paste (p, what, at, sel ? sel->id : String(), makeRoom); }); if (made.empty()) { say ("There is no track here that can hold what you copied"); return; } setRange ({}); selectClips (made); if (! playing()) seek (at + what.length);
}

/** Renders a clip again as it is now. */
void Session::refresh (const String& id) { if (const auto* c = current->clip (id).second; c && ! c->midi && ! wanted.contains (id)) { wanted[id] = recipeOf (*c); changeRecipe (id, [] (Recipe&) {}); } }
void Session::changeRecipe (const String& id, const std::function<void (Recipe&)>& fn, bool keepEnd)
{
    const auto [t, c] = current->clip (id); if (! c) return; const auto it = current->media.find (c->mediaId); if (it == current->media.end()) { say ("The recording behind this clip is missing", true); return; }
    // Changes made while an earlier one renders build on it, and only the latest result is used.
    auto r = wanted.contains (id) ? wanted[id] : recipeOf (*c); const auto stretched = [] (const Recipe& x) { return x.speed != 1 || x.semitones != 0; }; const bool fresh = ! stretched (r) && ! stretched (recipeOf (*c)); fn (r); if (fresh && stretched (r)) r.even = true; /* one that is stretched for the first time. Those of older projects stay as they sound until somebody changes that */ if (r == recipeOf (*c) && ! wanted.contains (id)) return; wanted[id] = r;
    jobs.start ("Update " + c->name, [m = it->second.source, rate = current->sampleRate, r] (const Job& j) { return renderRecipe (m, rate, r, j); }, [this, id, r, media = c->mediaId, keepEnd, from = it->second.source] (const std::pair<Source, Source>& v)
    {
        if (auto w = wanted.find (id); w == wanted.end() || ! (w->second == r)) return; if (const auto now = current->media.find (media); now != current->media.end() && ! (now->second.source == from) && present (now->second.source)) { changeRecipe (id, [] (Recipe&) {}, keepEnd); return; } /* the recording was found or exchanged in the meantime */ wanted.erase (id);
        editClip (id, [&] (Clip& x)
        {
            if (x.mediaId != media) return; // another take was chosen while this one rendered
            const auto end = x.end(); const double k = x.speed / r.speed; auto scale = [k] (int64 f) { return (int64) std::llround ((double) f * k); }; if (k != 1) { x.offset = std::min (scale (x.offset), v.first.frames - 1); x.length = std::clamp<int64> (scale (x.length), 1, v.first.frames - x.offset); x.fadeIn = std::min (scale (x.fadeIn), x.length); x.fadeOut = std::min (scale (x.fadeOut), x.length - x.fadeIn); for (auto& q : x.level) q.frame = scale (q.frame); if (keepEnd) x.start = std::max<int64> (0, end - x.length); }
            if (x.reversed != r.reversed) { x.offset = std::max<int64> (0, v.first.frames - x.offset - x.length); for (auto& q : x.level) q.frame = v.first.frames - q.frame; std::reverse (x.level.begin(), x.level.end()); } x.speed = r.speed; x.semitones = r.semitones; x.keepPitch = r.keepPitch; x.evenLevel = r.even; x.reversed = r.reversed; x.edits = r.edits; x.source = v.first; x.dry = v.second;
        });
    }, Jobs::light, [this, id, r] (const String& e) { if (auto w = wanted.find (id); w != wanted.end() && w->second == r) wanted.erase (w); if (e.isNotEmpty()) say (e, true); });
}
void Region::paint (const Dab& d)
{
    const auto a = d.frame - (int64) d.reach, b = d.frame + (int64) d.reach; const double lo = d.hz * std::exp2 (-d.octaves), hi = d.hz * std::exp2 (d.octaves); if (path.empty()) *this = { a, b, lo, hi, {} }; else { start = std::min (start, a); end = std::max (end, b); low = std::min (low, lo); high = std::max (high, hi); } path.push_back (d);
}
void Session::applyRegion (double gain, bool heal)
{
    if (! region) return; const auto r = *region; std::vector<const Clip*> hit; if (spectro.mode == SpectroSettings::clip) { if (auto* c = selectedClip()) hit = { c }; } else if (auto* t = selectedTrack()) for (auto& c : t->clips) hit.push_back (&c); std::erase_if (hit, [&] (auto* c) { return c->start >= r.end || c->end() <= r.start; });
    if (hit.empty()) { say ("The region does not cover any audio"); return; } std::vector<Clip> copy; for (auto* c : hit) copy.push_back (*c);
    for (auto& c : copy)
    {
        const auto m = current->media.find (c.mediaId); if (m == current->media.end()) continue; const auto n = m->second.source.frames; const double a = toMedia (c, n, (double) std::max (r.start, c.start)), b = toMedia (c, n, (double) std::min (r.end, c.end())), k = pitchFactor (c);
        changeRecipe (c.id, [&] (Recipe& x) { x.edits.push_back ({ newId(), (int64) std::min (a, b), (int64) std::max (a, b), r.low / k, r.high / k, heal ? 0 : gain, juce::jlimit (512, 8192, spectro.fft), {}, heal }); for (auto d : r.path) { d.frame = (int64) toMedia (c, n, (double) d.frame); d.hz /= k; d.reach *= c.speed; x.edits.back().path.push_back (d); } });
    }
    setRegion ({});
}

void Session::matchLoudness (const String& id, double want)
{
    const auto* c = current->clip (id).second; if (! c) return; Clip x = *c; x.gainDb = 0; Project p; p.sampleRate = current->sampleRate; auto t = makeTrack ("m", 0); t.clips = { x }; p.add (t); auto r = std::make_shared<Render> (p);
    jobs.start ("Measure loudness", [r, a = x.start, b = x.end()] (const Job& j) { return r->run (a, b, [] (auto*, int64) {}, { [&] (double v) { j.update (v); }, j.cancelled }); }, [this, id, want, project = current->id] (const LoudnessReport& l)
    {
        if (! stillOpen (project) || ! current->clip (id).second) return;
        if (! std::isfinite (l.integrated)) { say ("This clip is too short or too quiet to measure", true); return; } const double full = want - l.integrated, g = std::min (full, -1 - l.truePeakDb); editClip (id, [g] (Clip& y) { y.gainDb = std::round (g * 100) / 100; });
        say (g < full ? "Set to " + String (l.integrated + g, 1) + " LUFS. Going louder would clip, so use a limiter to reach " + String (want, 1) + "." : "Set to " + String (want, 1) + " LUFS");
    });
}
void Session::findBeats (const String& id, bool follow)
{
    const auto* c = current->clip (id).second; if (! c) return; jobs.start ("Find beats", [s = Span { c->source, c->offset, c->offset + c->length }, rate = current->sampleRate] (const Job& j) { return yosegi::findBeats (s, rate, j); }, [this, id, follow, source = c->source, project = current->id] (const Beats& b)
    {
        if (! stillOpen (project)) return; const auto* now = current->clip (id).second; if (! now || ! (now->source == source)) { say ("The clip was changed while its beats were looked for, so the tempo stays as it is. Look for them again."); return; }
        const auto shift = now->start - now->offset; /* it may have been moved */ edit ([&] (Project& p) { std::erase_if (p.markers, [] (auto& m) { return m.kind == Marker::Kind::beat; }); for (auto f : b.frames) p.markers.push_back ({ newId(), {}, f + shift, Marker::Kind::beat }); p.bpm = b.bpm; p.beatOffset = b.frames.empty() ? 0 : b.frames.front() + shift; p.tempos.clear(); if (follow) { std::vector<int64> beats; for (auto f : b.frames) beats.push_back (f + shift); followBeats (p, beats); } }); const int n = (int) current->tempos.size(); say ("Found " + String (b.frames.size()) + " beats at " + String (b.bpm, 1) + " BPM" + (! follow ? "" : n ? ", with " + String (n) + (n == 1 ? " tempo change" : " tempo changes") : ". The tempo is steady.")); });
}
void Session::align (const String& id, const String& ref)
{
    const auto *a = current->clip (ref).second, *b = current->clip (id).second; if (! a || ! b) return; auto span = [] (const Clip& c) { return Span { c.dry, c.offset, c.offset + c.length }; };
    jobs.start ("Align clips", [x = span (*a), y = span (*b), rate = current->sampleRate] (const Job& j) { return yosegi::align (x, y, rate, j); }, [this, id, ref, was = std::pair (*a, *b), project = current->id] (const Alignment& r)
    {
        if (! stillOpen (project)) return; auto same = [] (const Clip* x, const Clip& y) { return x != nullptr && x->dry == y.dry && x->offset == y.offset; }; const auto* there = current->clip (ref).second; const auto from = was.first.start;
        if (! same (there, was.first) || there->start != from || ! same (current->clip (id).second, was.second)) { say ("Nothing was moved, because the clips were changed while they were compared. Align them again."); return; }
        const int64 at = from + r.offset; editClip (id, [at] (Clip& c) { if (at >= 0) { c.start = at; return; } trim (c, c.start - at, c.end()); c.start = 0; }); const bool weak = r.confidence < 0.15;
        say (String (r.byWaveform ? "Matched the sound both recordings share. " : "Matched by rhythm. ") + (weak ? "The match is weak, so check it by ear." : "Moved to " + String ((double) std::max<int64> (0, at) / current->sampleRate, 3) + " s."), weak, "Undo", [this] { undo(); });
    }, Jobs::large);
}

void Session::separate (const SeparateOptions& o)
{
    const auto it = current->media.find (o.mediaId); if (it == current->media.end()) return; const Media src = it->second; const int rate = current->sampleRate; struct Use { Clip clip; String track; }; std::vector<Use> uses; if (o.place) for (auto& t : current->tracks) for (auto& c : t->clips) if (c.mediaId == o.mediaId) uses.push_back ({ c, t->id });
    struct Result { Separation sep; std::vector<std::vector<std::pair<Source, Source>>> sources; };
    jobs.start ("Separate " + src.name, [src, rate, o, uses] (const Job& j)
    {
        Result r { yosegi::separate (src.source, rate, o.model, o.device, o.passes, j), {} }; for (auto& s : r.sep.stems) { auto& v = r.sources.emplace_back(); for (auto& u : uses) { auto x = recipeOf (u.clip); x.edits.clear(); v.push_back (renderRecipe (s.source, rate, x, j)); } } return r;
    }, [this, src, o, was = uses, id = current->id] (const Result& r)
    {
        if (current->id != id) return; edit ([&] (Project& p)
        {
            // The clip may have been moved or trimmed since. The stems follow it, unless its speed or pitch is another now.
            auto uses = was; for (auto& u : uses) if (const auto [t, c] = p.clip (u.clip.id); c) { auto x = recipeOf (*c), y = recipeOf (u.clip); x.edits.clear(); y.edits.clear(); if (x == y && c->mediaId == o.mediaId) u = { *c, t->id }; } if (std::none_of (uses.begin(), uses.end(), [&] (auto& u) { return p.track (u.track); })) uses.clear();
            int at = uses.empty() ? (int) p.tracks.size() : p.indexOf (uses[0].track) + 1; for (size_t i = 0; i < r.sep.stems.size(); ++i)
            {
                const auto& s = r.sep.stems[i]; Media m; for (auto& [k, x] : p.media) if (x.parentId == o.mediaId && x.model == o.model && x.stem == s.name) m = x; const auto label = s.name.substring (0, 1).toUpperCase() + s.name.substring (1);
                if (m.id.isEmpty()) { m.id = newId(); m.name = src.name + " " + s.name; m.originalPath = src.originalPath; m.hash = src.hash + ":" + o.model + ":" + s.name; m.kind = Media::Kind::stem; m.info = src.info; m.info.codec = "pcm_f32le"; m.info.bitDepth = 32; m.info.channels = 2; m.parentId = o.mediaId; m.stem = s.name; m.model = o.model; } m.source = s.source; p.media[m.id] = m; if (! o.place || (! o.stems.isEmpty() && ! o.stems.contains (s.name))) continue;
                auto t = makeTrack (label, (int) p.tracks.size()); if (s.name == "drums") t.volumeDb = o.drumsDb; if (uses.empty()) t.clips = { clipFrom (m, 0) }; for (size_t u = 0; u < uses.size(); ++u) { Clip c = twinOf (uses[u].clip); c.takes.clear(); c.take = 0; c.locked = false; c.group.clear(); c.id = newId(); c.mediaId = m.id; c.name = m.name; c.edits.clear(); c.source = r.sources[i][u].first; c.dry = r.sources[i][u].second; t.clips.push_back (c); } p.add (t, at++);
            }
            for (auto& u : uses) if (auto* t = p.edit (u.track)) t->mute = true;
        }); say ("Separated " + src.name + " into " + String (r.sep.stems.size()) + " stems" + (r.sep.cached ? " from an earlier run" : r.sep.device == "cpu" ? " on the processor" : " on the graphics card") + (was.empty() ? "" : ". The original track is muted."));
    }, Jobs::heavy);
}

/* ---------- notes ---------- */
void Session::findPlugins() { jobs.start ("Find plugins", [&p = plugins] (const Job& j) { juce::StringArray no; const int n = p.scan (j, &no); return std::pair { n, no }; }, [this] (const std::pair<int, juce::StringArray>& r) { audio.engine().retryPlugins(); audio.sync (*current); say (r.first ? "Found " + String (r.first) + " plugins" : "No VST3 plugins were found in the standard folder"); if (auto no = r.second; ! no.isEmpty()) { const int more = no.size() - 5; if (more > 0) no.removeRange (5, more); say ("Left out, because they are faulty: " + no.joinIntoString (", ") + (more > 0 ? " and " + String (more) + " more" : String()), true); } tellMissingPlugins(); notify (projectChange); }); }
void Session::setPluginsApart (bool on) { plugins.apart = on; savePrefs(); say (on ? "From now on, VST3 plugins start in processes of their own. Those that run already stay where they are until Yosegi starts again." : "From now on, plugins start inside Yosegi. Those that run already stay where they are until Yosegi starts again."); }
void Session::setPluginPlace (const Effect& e, Plugins::Place place)
{
    plugins.setPlace (e, place); savePrefs(); const auto* live = audio.engine().processor (e.id);
    if (live == nullptr) { audio.engine().retryPlugins(); audio.sync (*current); } // it may start there
    const String where = place == Plugins::Place::inside ? "inside Yosegi" : place == Plugins::Place::ownProcess ? "in a process of its own" : "where the others do";
    say (e.pluginName + " starts " + where + " from now on." + (live ? " If it runs already, it stays where it is until Yosegi starts again." : ""));
}
void Session::setPluginsLater (bool on) { oneBlockLater = on; savePrefs(); }
void Session::addInstrument (Effect e)
{
    const bool hosted = e.type == FxType::plugin; const auto fx = e.id; auto name = hosted ? e.pluginName : e.type == FxType::synth ? String (spec (e.type).params[0].options[(size_t) juce::roundToInt (e.get ("sound"))]) : String (spec (e.type).label); auto t = makeTrack (name, (int) current->tracks.size(), Track::Kind::instrument); t.effects.push_back (std::move (e)); edit ([&] (Project& p) { p.add (t); }); selectTrack (t.id); selectClips ({});
    if (hosted && audio.engine().processor (fx) == nullptr) say ("The plugin could not be loaded: " + plugins.lastError, true);
}
void Session::addMidiClip (const String& id, int64 at)
{
    const auto* t = current->track (id); if (! t || ! playsNotes (*t)) return; String made;
    edit ([&] (Project& p)
    {
        // Notes need bars to sit in, so a project without a tempo gets the usual one.
        if (p.bpm <= 0) { p.bpm = 120; p.beatOffset = 0; } const TempoMap m (p); const auto bar = m.position ((double) at).bar; const auto a = std::max<int64> (0, (int64) std::llround (m.frameOf (bar))); auto b = (int64) std::llround (m.frameOf (bar + 4)); auto* x = p.edit (id); for (auto& c : x->clips) { if (c.start <= a && c.end() > a) return; if (c.start > a) b = std::min (b, c.start); }
        Clip c; c.id = made = newId(); c.midi = true; c.name = x->name; c.start = a; c.length = std::max<int64> (32, b - a); x->clips.push_back (c);
    }); if (made.isNotEmpty()) { selectTrack (id); selectClips ({ made }); }
}
void Session::importMidi (const File& f)
{
    try
    {
        Project p = *current; const auto tracks = readMidi (f, p); std::vector<String> made; for (auto& x : tracks) { auto t = makeTrack (x.name, (int) p.tracks.size(), Track::Kind::instrument); auto e = makeEffect (FxType::synth); if (x.drums) e.set ("sound", 7); t.effects = { e }; t.clips = { x.clip }; made.push_back (x.clip.id); p.add (t); } const auto first = p.tracks[p.tracks.size() - tracks.size()]->id; edit ([&] (Project& q) { q = p; }); selectTrack (first); selectClips ({ made[0] }); if (current->tracks.size() == tracks.size()) fit(); say ("Added " + String ((int) tracks.size()) + (tracks.size() == 1 ? " track from " : " tracks from ") + f.getFileName());
    }
    catch (const std::exception& e) { say (e.what(), true); }
}
void Session::exportMidi (const File& f) { try { writeMidi (*current, f.withFileExtension ("mid")); say ("Saved " + f.withFileExtension ("mid").getFileName(), false, "Show in folder", [f] { f.withFileExtension ("mid").revealToUser(); }); } catch (const std::exception& e) { say (e.what(), true); } }
void Session::bounceTrack (const String& id)
{
    const auto* t = current->track (id); if (! t || t->clips.empty()) { say ("There is nothing on this track yet"); return; } auto p = withPluginState(); { auto* x = p.edit (id); x->volume.clear(); x->panning.clear(); x->volumeDb = x->pan = 0; x->mute = false; std::erase_if (x->lanes, [] (auto& l) { return l.target == "mute"; }); } int64 a = std::numeric_limits<int64>::max(), b = 0; for (auto& c : t->clips) { a = std::min (a, c.start); b = std::max (b, c.end()); } b += current->sampleRate * 3;
    auto r = std::make_shared<Render> (p, id, &plugins); if (const auto off = notRunning (p, r->engine); ! off.isEmpty()) { say ("This track cannot become a recording as it should sound, because " + off.joinIntoString (" and ") + (off.size() == 1 ? " is" : " are") + " not running on this computer. Bypass or remove " + (off.size() == 1 ? "it" : "them") + " first.", true); return; } const auto out = recordings().getNonexistentChildFile (File::createLegalFileName (t->name) + " " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S"), ".wav"); recordings().createDirectory();
    jobs.start ("Turn " + t->name + " into audio", [r, p, a, b, out, rate = current->sampleRate] (const Job& j) { const auto temp = Folders::temporary().getChildFile (newId() + ".f32"); struct Clean { File f; ~Clean() { f.deleteFile(); } } clean { temp }; bounceToFile (*r, a, b, temp, {}, { [&] (double v) { j.update (v * 0.8); }, j.cancelled }); mustHaveWorked (p, r->engine); ExportSettings s; s.sampleRate = rate; s.bitDepth = 32; s.dither = false; encode ({ temp.getFullPathName(), b - a, 2 }, rate, s, out, { [] (double, const String&) {}, j.cancelled }); return importMedia (out, rate, j); }, [this, id, a, name = t->name, project = current->id] (Media m)
    {
        if (current->id != project) return; m.kind = Media::Kind::recording; auto c = clipFrom (m, a); String made; edit ([&] (Project& q) { q.media[m.id] = m; auto n = makeTrack (name + " audio", (int) q.tracks.size()); if (const auto* o = q.track (id)) { n.volumeDb = o->volumeDb; n.pan = o->pan; n.output = o->output; } n.clips = { c }; made = n.id; q.add (n, q.indexOf (id) + 1); if (auto* o = q.edit (id)) o->mute = true; }); selectTrack (made); selectClips ({ c.id }); say (name + " is now a recording. The instrument is muted, so you can still change it.");
    });
}

/* ---------- handling ---------- */
/** Strokes of one ten-second part of a recording, in frames of the recording. Parts are listened to when they are first needed. */
const std::vector<int64>& Session::strokesAt (const Source& src, int64 part)
{
    const std::pair<String, int64> key { src.path, part }; if (auto it = strokes.find (key); it != strokes.end()) return it->second; if (strokes.size() > 400) strokes.clear();
    const int rate = current->sampleRate; const int64 size = rate * 10, a = part * size, from = std::max<int64> (0, a - rate / 5), to = std::min (src.frames, a + size + rate / 5); auto& v = strokes[key];
    try { if (to > from) for (auto f : strokesIn (mapSound ({ src, from, to }, rate, {}), 50, 0.05)) if (f + from >= a && f + from < a + size) v.push_back (f + from); } catch (const std::exception&) {} return v;
}
std::optional<int64> Session::placeNear (int64 from, int dir)
{
    std::vector<const Track*> on; if (const auto* t = selectedTrack(); t && ! t->clips.empty()) on = { t }; else for (auto& q : current->tracks) on.push_back (q.get());
    const int64 slack = current->sampleRate / 500, size = current->sampleRate * 10; std::optional<int64> best; auto offer = [&] (int64 f) { if (dir > 0 ? f > from + slack && (! best || f < *best) : f < from - slack && (! best || f > *best)) best = std::max<int64> (0, f); };
    if (dir < 0) offer (0); for (auto* t : on) for (auto& c : t->clips) { offer (c.start); offer (c.end()); if (c.midi) for (auto& n : c.notes) if (n.start >= c.offset && n.start < c.offset + c.length) offer (c.start + n.start - c.offset); }
    // Between here and the nearest edge a stroke may come first.
    for (auto* t : on) for (auto& c : t->clips)
    {
        if (c.midi || ! present (c.source)) continue; const int64 a = std::max (c.start, dir > 0 ? from : best.value_or (0)), b = std::min (c.end(), dir > 0 ? best.value_or (c.end()) : from); if (b - a <= slack) continue; const int64 shift = c.start - c.offset, first = (a - shift) / size, last = (b - 1 - shift) / size;
        for (int64 k = 0; k <= std::min<int64> (last - first, 11); ++k) { bool found = false; for (auto f : strokesAt (c.source, dir > 0 ? first + k : last - k)) if (const auto at = f + shift; at > a + slack && at < b - slack) { offer (at); found = true; } if (found) break; }
    } return best;
}
void Session::jump (int dir, bool select)
{
    // Going back while playing has to leave more room, or the stroke that was just reached would hold the playhead forever.
    const auto here = audio.heard(); const auto to = placeNear (playing() && dir < 0 ? here - current->sampleRate / 4 : here, dir); if (! to) return;
    if (select)
    {
        const auto slack = current->sampleRate / 1000; const auto anchor = range && std::abs (range->start - here) < slack ? range->end : range && std::abs (range->end - here) < slack ? range->start : here; auto on = range ? rangeTracks : std::set<String>(); if (! range) if (const auto* t = selectedTrack(); t && ! t->clips.empty()) on = { t->id }; setRange (Range { std::min (anchor, *to), std::max (anchor, *to) }, on);
    }
    seek (*to); if (const double px = ((double) *to - view.start) / view.fpp; px < viewWidth * 0.04 || px > viewWidth * 0.96) setView ({ (double) *to - viewWidth * view.fpp * 0.3, view.fpp });
}
void Session::stretchClip (const String& id, double speed, bool keepEnd) { changeRecipe (id, [speed] (Recipe& r) { r.speed = juce::jlimit (0.25, 4.0, speed); }, keepEnd); }
void Session::lockSelected()
{
    if (clips.empty()) { say ("Select the clips to lock first"); return; } const bool on = std::any_of (clips.begin(), clips.end(), [this] (auto& id) { const auto* c = current->clip (id).second; return c && ! c->locked; });
    edit ([&] (Project& p) { for (auto& id : clips) if (auto* c = p.editClip (id).second) c->locked = on; }); say (on ? (clips.size() == 1 ? "Locked. The clip stays where it is and cannot be cut." : "Locked " + String ((int) clips.size()) + " clips. They stay where they are and cannot be cut.") : String ("Unlocked"));
}
void Session::groupSelected (bool together) { if (clips.size() < 2 && together) { say (help::keys ("Select two or more clips to group them. Ctrl+click adds one.")); return; } if (clips.empty()) return; edit ([&] (Project& p) { groupClips (p, clips, together); }); say (together ? "Grouped. These clips are now chosen, moved, trimmed and cut together." : "Ungrouped"); }

/* ---------- cutting up ---------- */
void Slicing::work (Part& p) const { if (! p.map) return; p.kept.clear(); p.cuts.clear(); if (mode == silence) p.kept = soundIn (*p.map, threshold - p.gain, gap, before, after); else for (auto f : strokesIn (*p.map, sensitivity, shortest)) if (f > 0 && f < p.length) p.cuts.push_back (f); }
void Session::followSlicing()
{
    if (! slicing) return; std::vector<Slicing::Part> next;
    for (auto& id : clips)
    {
        const auto* c = current->clip (id).second; if (! c || c->midi || ! present (c->source)) continue; if (c->group.isNotEmpty() && std::any_of (next.begin(), next.end(), [&] (auto& q) { return q.group == c->group; })) continue; /* a group is cut where its first clip says */ int64 a = c->offset, b = a + c->length; if (const auto it = slicing->only.find (id); it != slicing->only.end()) { a = std::max (a, it->second.first); b = std::min (b, it->second.second); if (b <= a) continue; } Slicing::Part p { id, c->source, a, b - a, c->gainDb, nullptr, {}, {}, nullptr, c->start + a - c->offset, c->group }; if (const auto* old = slicing->of (id); old && old->source == p.source && old->offset == p.offset && old->length == p.length) { p.map = old->map; p.job = old->job; if (! p.map) { next.push_back (p); continue; } slicing->work (p); next.push_back (p); continue; }
        next.push_back (p); next.back().job = jobs.start ("Listen to " + c->name, [span = Span { c->source, a, b }, rate = current->sampleRate, strokes = slicing->mode == Slicing::strokes] (const Job& j) { return std::make_shared<const SoundMap> (mapSound (span, rate, j, strokes)); }, [this, p] (const std::shared_ptr<const SoundMap>& m)
        {
            if (! slicing || (slicing->mode == Slicing::strokes && ! m->complete)) return; for (auto& q : slicing->parts) if (q.clip == p.clip && q.source == p.source && q.offset == p.offset && q.length == p.length) q.map = m;
            // The first guess lies between the quiet moments of the recording and the loud ones.
            if (! slicing->picked && slicing->parts.front().map == m) { auto l = m->level; if (! l.empty()) { std::sort (l.begin(), l.end()); const double quiet = std::max (-90.f, l[l.size() / 10]), loud = l[l.size() * 95 / 100]; slicing->threshold = juce::jlimit (-70.0, -12.0, std::round (std::max (quiet + 8, quiet + (loud - quiet) * 0.4) + slicing->parts.front().gain)); } }
            changeSlicing ([] (auto&) {});
        });
    }
    // Nobody waits for clips that are no longer chosen.
    for (auto& q : slicing->parts) if (q.job && ! q.map && std::none_of (next.begin(), next.end(), [&] (auto& n) { return n.job == q.job; })) jobs.cancel (q.job->id); slicing->parts = std::move (next); if (slicing->parts.empty()) slicing.reset();
}
void Session::endSlicing() { if (! slicing) return; for (auto& p : slicing->parts) if (p.job && ! p.map) jobs.cancel (p.job->id); lastSlicing = *slicing; slicing.reset(); }
void Session::startSlicing (Slicing::Mode m)
{
    if (slicing) stopSlicing(); Slicing z = lastSlicing; z.mode = m; z.parts.clear(); z.picked = false; z.only.clear(); z.range.reset(); z.tracks.clear();
    if (hasSound())
    {
        // Selected sound is only marked here. It is cut out when the result is applied, so that leaving changes nothing.
        const auto x = selection(); std::vector<String> ids; for (auto& t : current->tracks) for (auto& c : t->clips) if (! c.midi && x.covers (t->id, c)) { ids.push_back (c.id); z.only[c.id] = { c.offset + std::max<int64> (0, x.start - c.start), c.offset + std::min (c.length, x.end - c.start) }; } if (! ids.empty()) { z.range = range; z.tracks = rangeTracks; setRange ({}); selectClips (ids); }
    }
    slicing = z; followSlicing(); if (! slicing) { if (z.range) setRange (z.range, z.tracks); say ("Select a clip with sound first"); return; } if (onShowClip) onShowClip(); notify (selectionChange);
}
void Session::changeSlicing (const std::function<void (Slicing&)>& f) { if (! slicing) return; f (*slicing); for (auto& p : slicing->parts) slicing->work (p); notify (selectionChange); }
void Session::stopSlicing() { if (! slicing) return; endSlicing(); if (lastSlicing.range && ! range) setRange (lastSlicing.range, lastSlicing.tracks); notify (selectionChange); }
void Session::applySlicing()
{
    if (! slicing || ! slicing->ready()) return; const auto z = *slicing; endSlicing(); std::vector<String> made; edit ([&] (Project& p)
    {
        for (auto& part : z.parts)
        {
            const auto* c = p.clip (part.clip).second; if (! c) continue; const auto from = c->start + part.offset - c->offset, to = from + part.length; auto all = withMates (p, { part.clip }); std::erase_if (all, [&] (auto& id) { return p.clip (id).second->midi; });
            if (part.length < c->length) { all = isolate (p, { from, to, {}, { all.begin(), all.end() } }); if (all.empty()) continue; } std::vector<String> ids; auto add = [&] (const std::vector<String>& v) { ids.insert (ids.end(), v.begin(), v.end()); };
            if (z.mode == Slicing::strokes) { auto at = part.cuts; for (auto& f : at) f += from; for (auto& id : all) add (splitAt (p, id, at)); }
            else
            {
                auto keep = part.kept; for (auto& k : keep) { k.first += from; k.second += from; }
                // A grouped clip can begin earlier or end later than the one that was listened to. That part stays.
                for (auto& id : all) { auto own = keep; const auto q = *p.clip (id).second; if (q.start < from) own.insert (own.begin(), { q.start, from }); if (q.end() > to) own.push_back ({ to, q.end() }); add (keepOnly (p, id, own)); }
                if (z.close && all.size() == 1) closeUp (p, ids); else if (z.close) for (auto& id : ids) { auto* q = p.editClip (id).second; int64 gone = 0; for (size_t i = 1; i < keep.size() && q->start >= keep[i].first; ++i) gone += keep[i].first - keep[i - 1].second; q->start -= gone; }
            } made.insert (made.end(), ids.begin(), ids.end());
        }
    }); selectClips (made); if (! held) say (z.mode == Slicing::strokes ? "Split into " + String (z.pieces()) + " pieces" : "Took out " + String ((double) z.removed() / current->sampleRate, 1) + " s of silence");
}

/* ---------- effects ---------- */
void Session::editChain (const String& owner, const std::function<void (std::vector<Effect>&)>& f, const String& key) { edit ([&] (Project& p) { if (auto* fx = p.editEffects (owner)) f (*fx); }, key.isEmpty() ? key : key + ":" + owner); }
void Session::editEffect (const String& t, const String& id, const std::function<void (Effect&)>& f, const String& key) { editChain (t, [&] (auto& fx) { for (auto& e : fx) if (e.id == id) f (e); }, key.isEmpty() ? key : key + ":" + id); }
void Session::addEffect (const String& t, Effect e) { const bool hosted = e.type == FxType::plugin; const auto id = e.id; editChain (t, [&] (auto& fx) { fx.push_back (std::move (e)); }); if (hosted && audio.engine().processor (id) == nullptr) say ("The plugin could not be loaded: " + plugins.lastError, true); }
void Session::removeEffect (const String& t, const String& id) { plugins.closeWindow (id); edit ([&] (Project& p) { if (auto* fx = p.editEffects (t)) std::erase_if (*fx, [&] (auto& e) { return e.id == id; }); if (p.track (t)) std::erase_if (p.edit (t)->lanes, [&] (auto& l) { return effectLane (l.target).first == id; }); }); }
void Session::moveEffect (const String& t, const String& id, int to) { editChain (t, [&] (auto& fx) { auto it = std::find_if (fx.begin(), fx.end(), [&] (auto& e) { return e.id == id; }); if (it == fx.end()) return; auto e = *it; fx.erase (it); fx.insert (fx.begin() + juce::jlimit (0, (int) fx.size(), to), e); }); }
void Session::loadChain (const String& t, const std::vector<Effect>& fx) { if (auto* x = current->effectsOf (t)) for (auto& e : *x) plugins.closeWindow (e.id); edit ([&] (Project& p) { if (auto* x = p.editEffects (t)) *x = cloneEffects (fx); if (p.track (t)) std::erase_if (p.edit (t)->lanes, [] (auto& l) { return l.target.startsWith ("fx:"); }); }); }
void Session::showEffects (bool ofClip) { clipScope = ofClip; if (onShowEffects) onShowEffects(); notify (selectionChange); }
void Session::effectsOnSelected() { if (hasSound()) isolateSelected(); if (selectedClip()) showEffects (true); }
void Session::learnNoise (const String& trackId, const String& fxId)
{
    // Learns from what reaches this effect: the clips of its track, or its own clip, through the effects before it.
    const auto* t = current->track (trackId); const auto [home, own] = current->clip (trackId); if (! own && (! t || t->clips.empty())) { say ("This track has no audio to learn from"); return; } Track x = own ? *home : *t; if (own) { x.clips = { *own }; x.effects.clear(); auto& c = x.clips[0]; c.gainDb = 0; c.level.clear(); c.fadeIn = c.fadeOut = 0; c.effects.erase (std::find_if (c.effects.begin(), c.effects.end(), [&] (auto& e) { return e.id == fxId; }), c.effects.end()); } else x.effects.erase (std::find_if (x.effects.begin(), x.effects.end(), [&] (auto& e) { return e.id == fxId; }), x.effects.end());
    int64 a = std::numeric_limits<int64>::max(), b = 0; for (auto& c : x.clips) { a = std::min (a, c.start); b = std::max (b, c.end()); } const bool chosen = range && range->start < b && range->end > a, quiet = ! chosen; if (chosen) { a = std::max (a, range->start); b = std::min (b, range->end); } b = std::min (b, a + current->sampleRate * 60);
    Project p; p.sampleRate = current->sampleRate; x.volume.clear(); x.panning.clear(); std::erase_if (x.lanes, [] (auto& l) { return l.target == "mute"; }); x.volumeDb = x.pan = 0; x.mute = x.solo = false; x.output.clear(); x.sends.clear(); p.add (x); auto r = std::make_shared<Render> (p, "master", &plugins);
    jobs.start ("Learn noise", [r, a, b, quiet] (const Job& j) { std::vector<float> L, R; r->run (a, b, [&] (auto* v, int64 n) { for (int64 i = 0; i < n; i += 2) { L.push_back (v[i]); R.push_back (v[i + 1]); } }, { [&] (double q) { j.update (q); }, j.cancelled, [&] { L.clear(); R.clear(); } }); return yosegi::learnNoise (L.data(), R.data(), (int64) L.size(), quiet); },
        [this, trackId, fxId, quiet, project = current->id] (std::vector<float> n) { if (! stillOpen (project)) return; auto v = std::make_shared<const std::vector<float>> (std::move (n)); editEffect (trackId, fxId, [v] (Effect& e) { e.noise = v; }); say (quiet ? "Learned noise from the quietest moments" : "Learned noise from the selection"); });
}

void Session::loadRoom (const String& trackId, const String& fxId, const File& f)
{
    allowPlace (f.getFullPathName()); jobs.start ("Load " + f.getFileName(), [f, rate = current->sampleRate] (const Job& j) { return importMedia (f, rate, j); }, [this, trackId, fxId, f, project = current->id] (const Media& m) { if (! stillOpen (project)) return; editEffect (trackId, fxId, [&] (Effect& e) { e.impulse = m.source; e.impulsePath = f.getFullPathName(); if (e.type == FxType::room) e.set ("room", 8); }); say ("Loaded " + m.name); });
}

/* ---------- automation ---------- */
std::optional<LaneInfo> Session::lane (const String& id, const String& name) const
{
    const auto* t = current->track (id); if (! t) return {}; auto i = laneInfo (*current, *t, name); const auto [fx, what] = effectLane (name);
    if (i && what.startsWithChar ('p') && what.substring (1).containsOnly ("0123456789")) for (auto& e : t->effects) if (e.id == fx && e.type == FxType::plugin) if (auto* p = audio.engine().processor (fx)) { const int n = what.substring (1).getIntValue(); if (n < p->paramCount()) { i->label = e.pluginName + ": " + p->paramName (n); i->value = p->paramValue (n); } }
    return i;
}
void Session::showLane (const String& id, const String& name) { if (name.isEmpty()) lanes.erase (id); else lanes[id] = name; notify (viewChange | selectionChange); }
void Session::clearLane (const String& id, const String& name) { editTrack (id, [&] (Track& t) { lanePoints (t, name).clear(); std::erase_if (t.lanes, [] (auto& l) { return l.points.empty(); }); }); }
void Session::writeLane (const String& id, const String& name, double v, const String& key)
{
    const auto info = lane (id, name); if (! info) return; const auto at = std::max<int64> (0, audio.heard()); const auto gesture = key + name; const bool going = playing() && writing == gesture && lastWrite >= 0 && lastWrite <= at; const auto from = going ? lastWrite : at;
    editTrack (id, [&] (Track& t)
    {
        auto& p = lanePoints (t, name);
        // A new pass starts with a point that holds the old value, so what came before keeps its shape.
        if (playing() && ! going && ! p.empty() && at > 0) { const double was = curveAt (p, at - 1, info->stepped, info->log); std::erase_if (p, [&] (auto& q) { return q.frame == at - 1; }); p.push_back ({ at - 1, was }); }
        std::erase_if (p, [&] (auto& q) { return q.frame > from && q.frame <= at || q.frame == at; }); p.push_back ({ at, v }); std::sort (p.begin(), p.end(), [] (auto& a, auto& b) { return a.frame < b.frame; });
    }, "dragwrite" + key); lastWrite = at; writing = gesture;
}

/* ---------- markers ---------- */
void Session::addMarker (Marker::Kind k, int64 f) { edit ([&] (Project& p) { p.markers.push_back ({ newId(), {}, std::max<int64> (0, f), k }); }); }
void Session::editMarker (const String& id, const std::function<void (Marker&)>& f, const String& key) { edit ([&] (Project& p) { for (auto& m : p.markers) if (m.id == id) f (m); }, key.isEmpty() ? key : key + ":" + id); }
void Session::setTempoHere (double bpm, int perBar, const String& key) { edit ([&, at = audio.heard()] (Project& p) { setTempo (p, at, bpm, perBar); followTempo (p, bars); }, key); }
void Session::addTempo (int64 f)
{
    if (bars.empty()) { say ("Set the first tempo below, then add changes"); return; } const auto at = std::max<int64> (0, (int64) std::llround (bars.nearest ((double) f, bars.at ((double) f).beat * 0.99, bars.at ((double) f).beat * 1.01))); const auto now = bars.at ((double) at);
    edit ([&] (Project& p) { std::erase_if (p.tempos, [at] (auto& c) { return c.frame == at; }); p.tempos.push_back ({ at, now.bpm, now.perBar }); std::sort (p.tempos.begin(), p.tempos.end(), [] (auto& a, auto& b) { return a.frame < b.frame; }); }); seek (at); say ("The tempo below now applies from " + ui::timeText (at, current->sampleRate, 2) + " on");
}
void Session::removeTempo (int i) { edit ([this, i] (Project& p) { if (i >= 0 && i < (int) p.tempos.size()) p.tempos.erase (p.tempos.begin() + i); followTempo (p, bars); }); }
void Session::moveTempo (int i, int64 f, const String& key) { edit ([=, this] (Project& p) { if (i < 0 || i >= (int) p.tempos.size()) return; const int64 lo = i ? p.tempos[(size_t) i - 1].frame + 1 : 0, hi = i + 1 < (int) p.tempos.size() ? p.tempos[(size_t) i + 1].frame - 1 : std::numeric_limits<int64>::max(); p.tempos[(size_t) i].frame = std::clamp (f, lo, hi); followTempo (p, bars); }, key); }
void Session::removeMarker (const String& id) { edit ([&] (Project& p) { std::erase_if (p.markers, [&] (auto& m) { return m.id == id; }); }); }

/* ---------- view ---------- */
void Session::fit() { const auto e = current->end(); setView ({ 0, std::max (0.02, (e ? (double) e : current->sampleRate * 30.0) * 1.04 / viewWidth) }); }
void Session::zoom (double k, double px) { if (px < 0) px = viewWidth / 2.0; const double top = std::max (4000.0, (double) current->end() * 4 / viewWidth), next = juce::jlimit (0.02, top, view.fpp * k); setView ({ view.start + px * (view.fpp - next), next }); }
void Session::zoomToRange() { if (! range) { fit(); return; } const double n = (double) (range->end - range->start); setView ({ (double) range->start - n * 0.05, std::max (0.02, n * 1.1 / viewWidth) }); }
std::shared_ptr<const Peaks> Session::peaks (const Source& s)
{
    if (auto it = peakCache.find (s.path); it != peakCache.end()) return it->second; if (s.path.isEmpty() || ! peakPending.insert (s.path).second) return nullptr;
    jobs.start ("Draw waveform", [s] (const Job& j) { const auto f = PcmFile::open (s); return f ? Peaks::build (*f, j.cancelled) : nullptr; }, [this, s] (std::shared_ptr<const Peaks> p) { keepPeaks (s.path, std::move (p)); peakPending.erase (s.path); notify (viewChange); }); return nullptr;
}
/** Waveforms of the open project stay, however many there are, because they would be asked for again at once. The others, such as those of clips that have been edited since, go once they are many or large. */
void Session::keepPeaks (const String& path, std::shared_ptr<const Peaks> p)
{
    constexpr size_t enough = 400, enoughBytes = 256 << 20;
    if (p) peakBytes += p->bytes();
    peakCache[path] = std::move (p); if (peakCache.size() <= std::max (enough, peaksKept * 2) && peakBytes <= std::max (enoughBytes, peakBytesKept * 2)) return;

    std::set<String> used { path }; for (auto& t : current->tracks) for (auto& c : t->clips) used.insert (c.source.path);
    std::erase_if (peakCache, [&] (const auto& e) { return ! used.contains (e.first); });
    peaksKept = peakCache.size(); peakBytes = 0; for (auto& [k, kept] : peakCache) if (kept) peakBytes += kept->bytes(); peakBytesKept = peakBytes;
}
} // namespace yosegi
