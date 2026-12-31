#include "Dialogs.h"
#include "Help.h"
#include "DialogParts.h"
#include "core/Cache.h"
#include "core/System.h"

namespace yosegi
{
using namespace ui; using juce::Graphics; using juce::File; using Just = juce::Justification;

/* ---------- frame ---------- */
ui::Button* DialogBody::button (const String& label, std::function<void()> run, ui::Button::Style st) { auto* b = footer.add (new ui::Button (label, st)); b->onClick = std::move (run); return b; }
DialogFrame::DialogFrame (std::unique_ptr<DialogBody> b) : body (std::move (b)) { addAndMakeVisible (*body); addAndMakeVisible (x); for (auto* f : body->footer) addAndMakeVisible (f); x.onClick = [this] { ask(); }; body->close = [this] { onClose(); }; setWantsKeyboardFocus (true); setFocusContainerType (FocusContainerType::keyboardFocusContainer); setTitle (body->title); }
void DialogFrame::resized()
{
    int foot = body->footer.isEmpty() ? 0 : 50; box = getLocalBounds().withSizeKeepingCentre (std::min (getWidth() - 40, body->wantWidth), std::min (getHeight() - 40, body->wantHeight + 46 + foot)); auto r = box; auto h = r.removeFromTop (46); x.setBounds (h.removeFromRight (40).withSizeKeepingCentre (26, 26)); if (foot) { auto f = r.removeFromBottom (foot).reduced (16, 11); for (auto* b : body->footer) { b->setBounds (f.removeFromRight (std::max (72, b->idealWidth() + 8))); f.removeFromRight (8); } } body->setBounds (r.reduced (16, 0));
}
void DialogFrame::paint (Graphics& g)
{
    g.fillAll (col::edge.withAlpha (0.72f)); const auto b = box.toFloat(); const auto shape = mitre (b, 22); g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillPath (mitre (b.expanded (8), 26)); g.setColour (col::base); g.fillPath (shape);
    { juce::Graphics::ScopedSaveState st (g); g.reduceClipRegion (shape); const auto head = b.withHeight (46); g.setColour (col::raised); g.fillRect (head); const float from = b.getX() + b.getWidth() * 0.62f; fillInlay (g, slant (head.withLeft (from).withTrimmedRight (46), 26, true, true), col::red, 30, head.getTopLeft(), 0.12f); }
    g.setColour (col::frame); g.strokePath (shape, juce::PathStrokeType (1.2f)); g.setColour (col::skin); g.setFont (type (17, semibold)); g.drawText (body->title, box.withHeight (46).withTrimmedLeft (22).withWidth ((int) (box.getWidth() * 0.6f)), Just::centredLeft, true); if (! body->footer.isEmpty()) { g.setColour (col::line); g.fillRect (box.getX() + 16, box.getBottom() - 50, box.getWidth() - 32, 1); }
}
bool DialogFrame::keyPressed (const juce::KeyPress& k) { if (k == juce::KeyPress::escapeKey) ask(); return true; }
void DialogFrame::mouseDown (const juce::MouseEvent& e) { if (! box.contains (e.getPosition())) ask(); }

/* ---------- export ---------- */
class ExportDialog : public DialogBody, private juce::Timer
{
public:
    ExportDialog (Session& x, const String& arg) : set (x.project().exporting), s (x)
    {
        title = "Export"; wantWidth = 800; wantHeight = 520; if (arg.startsWith ("track:")) { scope = { ExportScope::tracks, { arg.substring (6) } }; } else if (arg == "range") scope = { ExportScope::range, {} }; else if (arg.isNotEmpty()) scope = { ExportScope::media, { arg } };
        sound.addTo (*this); sound.onChange = [this] { refresh(); }; tags.addTo (*this); cover.onChange = [this] { sound.change ([] {}); }; existing.onAnswer = [this] (Existing::Answer a) { answer (a); }; for (auto* c : std::initializer_list<juce::Component*> { &whatHead, &formatHead, &loudHead, &tagHead, &cover, &note, &result, &items }) addAndMakeVisible (c); for (auto* c : std::initializer_list<juce::Component*> { &tail, &show, &existing }) addChildComponent (c);
        if (scope.kind != ExportScope::media) { what = std::make_unique<Segments> (juce::StringArray { "Full mix", "Time selection", "Separate tracks" }, "What to export"); addAndMakeVisible (*what); what->buttons[1]->setEnabled (s.range.has_value()); what->buttons[1]->setTooltip (s.range ? String() : String ("Drag across the ruler to select a time range first")); what->onPick = [this] (int i) { scope.kind = (ExportScope::Kind) i; if (i == 2 && scope.ids.empty()) for (auto& t : s.project().tracks) scope.ids.push_back (t->id); fill(); refresh(); }; } fill();
        tail.setRange (0, 30, 1, "s"); tail.setTitle ("Extra time for reverb"); tail.onValue = [this] (double v) { sound.change ([&] { set.tail = v; }); }; show.onClick = [this] { if (! done.empty()) done[0].file.revealToUser(); };
        go = button ("Export...", [this] { start(); }, ui::Button::Style::primary); stopButton = button ("Close", [this] { if (job) s.jobs.cancel (job->id); else if (! waiting.empty()) { waiting.clear(); result.set ({}); refresh(); } else close(); }); refresh(); startTimerHz (12);
    }
    ~ExportDialog() override { if (job) s.jobs.cancel (job->id); }
    bool canClose() const override { return job == nullptr; }
    /** For a name from the file dialog, where Windows has asked about replacing it. */
    void runTo (const File& f) override { run (Existing::look ({ f }), scope); }
    void runInto (const File& d) override
    {
        const String ext = format (set.format).ext; std::vector<File> out; for (auto& id : scope.ids) { auto f = d.getChildFile (legal (s.project().name + " - " + nameOf (id)) + "." + ext); while (std::find (out.begin(), out.end(), f) != out.end()) f = f.getSiblingFile (f.getFileNameWithoutExtension() + " 2." + ext); out.push_back (f); } offer (out);
    }
    /** Starts at once when no file is in the way, and asks otherwise. */
    void offer (const std::vector<File>& files, const String& why = {})
    {
        const auto targets = Existing::look (files); const auto ask = Existing::question (targets); if (ask.isEmpty()) { run (targets, scope); return; }
        waiting = targets; done.clear(); show.setVisible (false); result.colour = col::brass; result.set (why + ask); refresh();
    }
    void answer (Existing::Answer how)
    {
        if (how == Existing::replace && Existing::more (waiting)) { std::vector<File> all; for (auto& t : std::exchange (waiting, {})) all.push_back (t.file); offer (all, "Another file has turned up. "); return; }
        auto files = Existing::answered (std::exchange (waiting, {}), how); auto what_ = scope; result.set ({});
        if (how == Existing::skip) { std::vector<Target> left; std::vector<String> ids; for (size_t i = 0; i < files.size(); ++i) if (files[i].file != File()) { left.push_back (files[i]); if (i < scope.ids.size()) ids.push_back (scope.ids[i]); } files = left; what_.ids = ids; }
        if (files.empty()) { result.colour = col::text; result.set ("Nothing was exported, because every file is already there."); refresh(); return; } run (files, what_);
    }
    void run (const std::vector<Target>& targets, const ExportScope& what_)
    {
        s.edit ([this] (Project& p) { p.exporting = set; }, "export"); done.clear(); show.setVisible (false); result.set ({}); auto w = SafePointer<ExportDialog> (this);
        job = s.runExport (what_, set, targets, [w] (std::vector<Exported> r) { if (! w) return; w->job = nullptr; w->done = std::move (r); w->report(); w->refresh(); }, [w] (const String& e) { if (! w) return; w->job = nullptr; w->result.colour = col::red; w->result.set (e.isEmpty() ? "Export stopped" : e); w->refresh(); }); refresh();
    }
    ExportSettings set; ExportScope scope;

    void refresh()
    {
        const bool lossy = format (set.format).lossy, mp4 = set.format == "mp4", tracks = scope.kind == ExportScope::tracks, files = scope.kind == ExportScope::media; if (what) what->show (scope.kind); sound.refresh(); tail.setValue (set.tail); tail.setVisible (scope.kind == ExportScope::mix || tracks); items.setVisible (tracks || files);
        bool compressed = false; for (auto& [k, m] : s.project().media) compressed |= m.info.bitDepth == 0 && m.kind != Media::Kind::stem; String t; if (tracks) t = "Each file has the track's own effects, volume and pan, but not its buses or the master."; else if (files) t = "Files are exported on their own, without track effects."; if (mp4 && set.cover.isEmpty()) t = "A video needs a cover image."; else if (set.format == "wav" && set.cover.isNotEmpty()) t = "WAV files cannot hold artwork, so it is left out."; else if (lossy && compressed && t.isEmpty()) t = "Some recordings are already compressed. They are decoded once and encoded once here. WAV or FLAC avoids another loss."; note.set (t);
        const double secs = s.exportSeconds (scope, set.tail); const bool asking = ! waiting.empty(); existing.setVisible (asking); go->setEnabled (! job && ! asking && secs > 0 && ! (mp4 && set.cover.isEmpty())); go->setButtonText (job ? "Exporting..." : "Export..."); stopButton->setButtonText (job ? "Stop" : asking ? "Cancel" : "Close"); for (auto* k : getChildren()) if (k != &result && k != &show) k->setEnabled (! job && (! asking || k == &existing)); resized(); repaint();
    }

private:
    struct Items : juce::Component { juce::OwnedArray<juce::ToggleButton> b; void resized() override { auto r = getLocalBounds(); for (auto* x : b) x->setBounds (r.removeFromTop (24)); } };
    Session& s; SoundControls sound { s, set, false }; TagFields tags { set.tags, s.project().name }; CoverPicker cover { set.cover }; Existing existing; Heading whatHead { "What to export" }, formatHead { "Format" }, loudHead { "Loudness" }, tagHead { "Tags and artwork" }; std::unique_ptr<Segments> what; Items items; NumberBox tail; ui::Button show { "Show in folder" }; std::vector<Target> waiting; /* files to write once it is clear what happens to those that are already there */ Text note { {} }, result { {} }; ui::Button *go = nullptr, *stopButton = nullptr; Jobs::Ptr job; std::vector<Exported> done; std::unique_ptr<juce::FileChooser> chooser; juce::Rectangle<int> status; Labels labels;
    void fill()
    {
        items.b.clear(); auto add = [this] (const String& id, const String& name) { auto* b = items.b.add (new juce::ToggleButton (name)); b->setToggleState (std::find (scope.ids.begin(), scope.ids.end(), id) != scope.ids.end(), juce::dontSendNotification); b->onClick = [this, b, id] { std::erase (scope.ids, id); if (b->getToggleState()) scope.ids.push_back (id); refresh(); }; items.addAndMakeVisible (b); };
        if (scope.kind == ExportScope::tracks) for (auto& t : s.project().tracks) add (t->id, t->name); if (scope.kind == ExportScope::media && ! scope.ids.empty()) { const auto& all = s.project().media; const auto it = all.find (scope.ids[0]); if (it != all.end()) { const auto root = it->second.parentId.isEmpty() ? it->first : it->second.parentId; for (auto& [k, m] : all) if (k == root || m.parentId == root) add (k, m.name); } }
    }
    void timerCallback() override { if (job) repaint (status); }
    void report()
    {
        String t; for (auto& d : done) { t << d.file.getFileName() << ": " << File::descriptionOfSizeInBytes (d.bytes) << ", " << soundName (d.info) << (d.info.bitDepth ? ", " + String (d.info.bitDepth) + "-bit" : String()) << ", " << num (d.info.sampleRate / 1000.0, d.info.sampleRate % 1000 ? 1 : 0) << " kHz"; if (d.loudness && std::isfinite (d.loudness->integrated)) t << ", " << String (d.loudness->integrated, 1) << " LUFS, peak " << String (d.loudness->truePeakDb, 1) << " dBTP"; if (d.clipped > 0) t << ". " << d.clipped << " samples clipped, so lower the master or set a loudness target"; if (d.note.isNotEmpty()) t << ". " << d.note; t << "\n"; } result.colour = col::text; result.set (t.trimEnd()); show.setVisible (! done.empty());
    }
    static String legal (const String& n) { const auto l = File::createLegalFileName (n).trim(); return l.isEmpty() ? String ("Untitled") : l; }
    String nameOf (const String& id) const { const auto& p = s.project(); if (scope.kind == ExportScope::media) return p.media.at (id).name; const auto* t = p.track (id); return t ? t->name : String ("Track"); }
    void start()
    {
        const auto& p = s.project(); const String ext = format (set.format).ext; const bool many = (scope.kind == ExportScope::tracks || scope.kind == ExportScope::media) && scope.ids.size() > 1;
        const auto folder = s.file == File() ? File::getSpecialLocation (File::userMusicDirectory) : s.file.getParentDirectory(); if (many)
        {
            chooser = std::make_unique<juce::FileChooser> ("Choose a folder for the files", folder); chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [w = SafePointer<ExportDialog> (this)] (const juce::FileChooser& c) { if (w && c.getResult() != File()) w->runInto (c.getResult()); }); return;
        }
        const auto name = legal (scope.ids.empty() || scope.kind == ExportScope::mix || scope.kind == ExportScope::range ? p.name : nameOf (scope.ids[0])); chooser = std::make_unique<juce::FileChooser> ("Export to", folder.getChildFile (name + "." + ext), "*." + ext); chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [w = SafePointer<ExportDialog> (this), ext] (const juce::FileChooser& c) { if (! w || c.getResult() == File()) return; const auto chosen = c.getResult(), f = chosen.withFileExtension (ext); if (f == chosen) w->runTo (f); else w->offer ({ f }); }); // Windows has asked about the name as it was typed
    }
    void resized() override
    {
        labels.clear(); auto r = getLocalBounds().withTrimmedTop (10); sound.placePreset (r.removeFromTop (28)); status = r.removeFromBottom (24); auto out = r.removeFromBottom (done.empty() && result.text.isEmpty() ? 0 : 44); if (show.isVisible()) show.setBounds (out.removeFromRight (112).withSizeKeepingCentre (106, 26)); if (existing.isVisible()) existing.setBounds (out.removeFromRight (existing.idealWidth())); result.setBounds (out.withTrimmedTop (4));
        auto left = r.removeFromLeft (r.getWidth() / 2 - 14); r.removeFromLeft (28); Column a { left, 92, &labels }, b { r, 92, &labels }; a.row (whatHead, 28); if (what) a.row (*what, 30); if (items.isVisible()) a.row (items, std::min (150, items.b.size() * 24 + 4)); a.put ("Extra time", tail); a.row (formatHead, 30); sound.placeFormat (a); a.r.removeFromTop (4); note.setBounds (a.r.removeFromTop (54));
        b.row (loudHead, 28); sound.placeLoudness (b); b.row (tagHead, 30); tags.place (b); b.r.removeFromTop (6); cover.setBounds (b.r.removeFromTop (76));
    }
    void paint (Graphics& g) override
    {
        g.setFont (type()); g.setColour (col::dim); for (auto& [n, r] : labels) g.drawText (n, r, Just::centredLeft);
        if (job) { auto r = status.withTrimmedTop (4); g.setColour (col::text); const auto m = job->message(); g.drawText (m.isEmpty() ? "Starting" : m, r.removeFromLeft (r.getWidth() / 2), Just::centredLeft, true); g.drawText (String (juce::roundToInt (job->progress * 100)) + " %", r.removeFromRight (44), Just::centredRight); const auto b = r.toFloat().withSizeKeepingCentre ((float) r.getWidth() - 8, 10); g.setColour (col::raised); g.fillPath (slant (b, 5)); fillInlay (g, slant (b.withWidth (10 + (b.getWidth() - 10) * (float) job->progress.load()), 5), col::brass, 14, b.getTopLeft(), 0, 1, true); }
        else { const double secs = s.exportSeconds (scope, set.tail); const auto e = estimateSize (set, secs); g.setColour (col::dim); g.drawText (timeText ((int64) (secs * 1000), 1000, 0) + " of audio, " + (e ? (set.format == "wav" ? "" : "about ") + File::descriptionOfSizeInBytes ((int64) *e) : String ("size depends on the music")) + (set.format == "mp4" ? " plus the picture" : ""), status, Just::bottomLeft); }
    }
};

/* ---------- separation ---------- */
/* ---------- extras ---------- */
/** FFmpeg and what separates songs are programs of their own. This installs them on request and says how they are. */
class ExtrasDialog : public DialogBody
{
public:
    explicit ExtrasDialog (Session& x) : s (x)
    {
        title = "Set up extras"; wantWidth = 560; wantHeight = 250; for (size_t i = 0; i < 2; ++i) { auto& q = part[i]; addAndMakeVisible (q.go); q.go.setEnabled (false); q.go.onClick = [this, i] { run (i); }; } button ("Close", [this] { close(); }); look();
    }
    void paint (Graphics& g) override
    {
        const char* names[] { "FFmpeg", "Vocal and instrument separation" }; const char* what[] { "Opens and saves audio files. Yosegi cannot import or export without it.", "PyTorch and Python, which run the models. Needs up to 6 GB of space and a good connection." };
        for (size_t i = 0; i < 2; ++i) { auto r = row (i); const auto& q = part[i]; g.setColour (q.ready ? col::green : q.busy ? col::brass : col::faint); const juce::Point<float> c ((float) r.getX() + 9, (float) r.getY() + 13); if (q.ready || q.busy) g.fillPath (hexagon (c, 8)); else g.strokePath (hexagon (c, 7), juce::PathStrokeType (1.8f)); r.removeFromLeft (28); g.setColour (col::skin); g.setFont (type (14.5f, semibold)); g.drawText (names[i], r.removeFromTop (24).withTrimmedRight (120), Just::centredLeft); g.setColour (q.failed ? col::red.brighter (0.35f) : col::dim); g.setFont (type()); g.drawFittedText (q.note.isNotEmpty() ? q.note : String (what[i]), r.removeFromTop (38).withTrimmedRight (120), Just::topLeft, 2, 1.f); }
    }
    void resized() override { for (size_t i = 0; i < 2; ++i) part[i].go.setBounds (row (i).removeFromRight (104).withHeight (28).translated (0, 6)); }

private:
    struct Part { ui::Button go { "Install" }; bool ready = false, busy = false, failed = false, renew = false; String note; }; std::array<Part, 2> part; Session& s; juce::Rectangle<int> row (size_t i) const { return getLocalBounds().withTrimmedTop (16 + (int) i * 84).withHeight (70); }
    void look()
    {
        s.jobs.start ("Check extras", [] (const Job&) { const auto f = ffmpegSupport(); return std::pair (f, separationSupport()); }, [w = SafePointer<ExtrasDialog> (this)] (const std::pair<FFmpegSupport, SeparationSupport>& r)
        { if (! w) return; w->s.ffmpeg = r.first; const bool shut = ! r.first.used, ok[] { r.first.works && ! shut, r.second.ready }, old[] { r.first.old, r.second.old }; for (size_t i = 0; i < 2; ++i) { auto& q = w->part[i]; q.ready = ok[i]; if (ok[i]) { q.failed = false; q.note = i ? (r.second.gpu.isNotEmpty() ? "Ready, on " + r.second.gpu : String (onMac ? "Ready, on the processor" : "Ready, on the processor. A recent NVIDIA card would be many times faster.")) + (r.second.old ? ". A newer version of PyTorch than " + r.second.torch + " can be installed." : String()) : r.first.old ? "Ready, version " + r.first.version + ". It has faults that are known, and a newer one can be installed." : String (r.first.caged ? "Ready" : "Ready. This build cannot be shut off from your other files, so open only recordings that you trust."); } else if (i == 0 && r.first.works && shut) { q.note = "Version " + r.first.version + " is not used, because it cannot be shut off from your other files. Install another, or allow it in the File menu."; q.renew = true; q.go.setButtonText ("Install"); q.go.setEnabled (! q.busy); continue; } q.renew = ok[i] && old[i]; q.go.setButtonText (q.renew ? "Update" : ok[i] ? "Installed" : "Install"); q.go.setEnabled ((! ok[i] || q.renew) && ! q.busy); } w->repaint(); });
    }
    void run (size_t i)
    {
        auto& q = part[i]; q.busy = true; q.failed = false; q.note = "Starting..."; q.go.setEnabled (false); repaint(); const auto cmd = setupCommand (i == 1, q.renew); auto say_ = [w = SafePointer<ExtrasDialog> (this), i] (const String& l) { juce::MessageManager::callAsync ([w, i, l] { if (w && w->part[i].busy) { w->part[i].note = l; w->repaint(); } }); };
        s.jobs.start (i ? "Set up separation" : "Install FFmpeg", [cmd, say_] (const Job& j) { String last; runTool (cmd, j, [&] (const String& l) { if (l.trim().isEmpty()) return; last = l.trim(); j.update (0.5, last); say_ (last); }); return last; }, [w = SafePointer<ExtrasDialog> (this), i, &x = s] (const String& last) { x.say (last); if (w) { w->part[i].busy = false; w->look(); } }, Jobs::heavy, [w = SafePointer<ExtrasDialog> (this), i] (const String& e) { if (! w) return; auto& p = w->part[i]; p.busy = false; p.failed = e.isNotEmpty(); p.note = e.isEmpty() ? String ("Stopped") : e; p.go.setEnabled (true); w->repaint(); });
    }
};

/** What Yosegi keeps on the disk, whether all of it is whole, and how to get room back. */
class StoredDialog : public DialogBody
{
public:
    explicit StoredDialog (Session& x) : s (x)
    {
        title = "Stored sounds"; wantWidth = 560; wantHeight = 246; button ("Close", [this] { close(); }); test = button ("Check all", [this] { check(); }); drop = button ("Remove copies", [this] { remove(); }); look();
    }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().withTrimmedTop (14); auto line = [&] (const String& name, const String& value, const String& what, int high) { auto a = r.removeFromTop (high); auto top = a.removeFromTop (22); g.setColour (col::skin); g.setFont (type (14.5f, semibold)); g.drawText (value, top.removeFromRight (150), Just::centredRight); g.drawText (name, top, Just::centredLeft); g.setColour (col::dim); g.setFont (type()); g.drawFittedText (what, a, Just::topLeft, 2, 1.f); };
        auto size = [this] (int64 n) { return known ? File::descriptionOfSizeInBytes (n) : String ("..."); };
        line ("Copies of recordings", size (now.decoded), "Yosegi plays from these. Those whose recording is still in its place can be removed, and are made again when a project needs them.", 66); line ("Stems and edited clips", size (now.made), "The oldest are removed on their own once there are more than " + String (juce::roundToInt (s.cacheGB)) + " GB.", 48); line ("Free on drive " + Folders::home().getFullPathName().substring (0, 2), size (free), {}, 32);
        g.setColour (bad ? col::red.brighter (0.35f) : col::dim); g.setFont (type()); g.drawFittedText (note, r.removeFromTop (54), Just::topLeft, 3, 1.f);
    }

private:
    Session& s; ui::Button* test; ui::Button* drop; CacheSize now; int64 free = 0; bool known = false, bad = false; String note;
    void tell (const String& t, bool wrong = false) { note = t; bad = wrong; setDescription (t); /* for those who have it read to them */ repaint(); }
    void busy (bool on) { test->setEnabled (! on); drop->setEnabled (! on && now.decoded > 0); repaint(); }
    void look() { s.jobs.start ("Measure what is stored", [] (const Job&) { return std::pair (cacheSize(), freeRoom (Folders::home())); }, [w = SafePointer<StoredDialog> (this)] (const std::pair<CacheSize, int64>& r) { if (! w) return; w->now = r.first; w->free = r.second; w->known = true; w->busy (false); }); }
    void check()
    {
        busy (true); tell ("Reading everything once. This can take some minutes."); s.jobs.start ("Check stored sounds", [] (const Job& j) { return checkCache (j); }, [w = SafePointer<StoredDialog> (this)] (const CacheCheck& c)
        {
            if (! w) return; const int wrong = c.mended + c.dropped + c.lost.size(); auto many = [] (int n, const char* one, const char* more) { return String (n) + " " + (n == 1 ? one : more); }; juce::StringArray t; t.add (wrong == 0 ? (c.whole == 1 ? String ("The one sound is whole.") : "All " + String (c.whole) + " sounds are whole.") : many (wrong, "was", "were") + " damaged" + (c.whole > 0 ? ", " + many (c.whole, "is", "are") + " whole." : String (".")));
            if (c.mended > 0) t.add (many (c.mended, "was", "were") + " made again."); if (c.dropped > 0) t.add (many (c.dropped, "was", "were") + " removed and will be made when needed."); if (! c.lost.isEmpty()) t.add ("No recording was found to repair " + c.lost.joinIntoString (", ").substring (0, 120) + ", so what is left was kept."); if (c.busy > 0) t.add (many (c.busy, "is", "are") + " in use and could not be repaired. Close other projects and try again."); w->tell (t.joinIntoString (" "), ! c.lost.isEmpty()); w->look();
        }, Jobs::light, [w = SafePointer<StoredDialog> (this)] (const String& e) { if (! w) return; w->tell (e.isEmpty() ? String ("Stopped") : e, e.isNotEmpty()); w->busy (false); });
    }
    void remove()
    {
        busy (true); tell ("Comparing the recordings with their copies."); s.jobs.start ("Remove copies of recordings", [keep = s.inUse()] (const Job& j) { return dropDecoded (keep, j); }, [w = SafePointer<StoredDialog> (this)] (int64 n) { if (! w) return; w->tell (n > 0 ? File::descriptionOfSizeInBytes (n) + " are free now." : String ("Nothing could be removed. The copies are in use, or their recordings are not where they were.")); w->look(); }, Jobs::light, [w = SafePointer<StoredDialog> (this)] (const String& e) { if (! w) return; w->tell (e.isEmpty() ? String ("Stopped") : e, e.isNotEmpty()); w->busy (false); });
    }
};

class SeparateDialog : public DialogBody
{
public:
    SeparateDialog (Session& x, const String& id) : s (x)
    {
        opt.mediaId = id; title = "Separate " + s.project().media.at (id).name; wantWidth = 580; wantHeight = 536;
        for (size_t i = 0; i <= separationPresets().size(); ++i)
        {
            auto* b = purposes.add (new juce::ToggleButton (i < separationPresets().size() ? separationPresets()[i].label : "Another model")); b->setRadioGroupId (7); b->onClick = [this, i] { choose (i); }; addAndMakeVisible (b);
        }
        juce::StringArray all; for (auto& m : separationModels()) all.add (m.label); model.setItems (all); model.onChange = [this] { purposes.getLast()->setToggleState (true, juce::dontSendNotification); use (separationModels()[(size_t) model.index()]); }; addAndMakeVisible (model);

        bool used = false; for (auto& t : s.project().tracks) for (auto& c : t->clips) used |= c.mediaId == id;
        place.setButtonText (used ? "Put stems on new tracks and mute the original" : "Put stems on new tracks"); place.setToggleState (true, juce::dontSendNotification); place.onClick = [this] { opt.place = place.getToggleState(); resized(); };
        passes.setItems ({ "1, fastest", "2 averaged, twice as long", "4 averaged, four times as long" }); passes.show (0); passes.onChange = [this] { opt.passes = 1 << passes.index(); tell(); };
        drums.labelWidth = 100; drums.show (0); drums.onEdit = [this] (double v, const String&) { opt.drumsDb = v; };
        problem.set ("Checking the graphics card and models..."); device.setItems ({ "Checking..." }); device.show (0); for (auto* c : std::initializer_list<juce::Component*> { &device, &passes, &place, &drums, &note, &problem }) addAndMakeVisible (c);

        go = button ("Separate", [this] { opt.stems.clear(); for (auto* b : stems) if (b->getToggleState()) opt.stems.add (b->getName()); s.separate (opt); close(); }, ui::Button::Style::primary); go->setEnabled (false); button ("Cancel", [this] { close(); });
        fix = button ("Set it up", [&q = s] { juce::MessageManager::callAsync ([&q] { q.openDialog ("extras", {}); }); }); fix->setVisible (false);
        // It begins with the first purpose whose model is on this computer, and without any with the first one. Somebody who has chosen one in the installer does not get another one by surprise.
        const auto& p = separationPresets(); auto here = std::find_if (p.begin(), p.end(), [] (auto& x) { return modelIsHere (*separationModel (x.model)); }); const auto first = here == p.end() ? 0 : (int) (here - p.begin());
        purposes[first]->setToggleState (true, juce::dontSendNotification); choose ((size_t) first);
        s.jobs.start ("Check separation", [] (const Job&) { return separationSupport(); }, [w = SafePointer<SeparateDialog> (this)] (const SeparationSupport& r) { if (w) w->know (r); });
    }
    SeparateOptions opt; bool ready() const { return go->isEnabled(); }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedTop (10); rows.clear();
        for (auto* b : purposes) { auto q = r.removeFromTop (42); rows.push_back (q); b->setBounds (q.withHeight (24)); if (b == purposes.getLast()) { b->setBounds (q.removeFromLeft (150).withHeight (24)); model.setBounds (q.withHeight (26).withWidth (230)); r.removeFromTop (-10); } }
        r.removeFromTop (4); auto line = r.removeFromTop (28); names = line.removeFromLeft (100); for (auto* b : stems) b->setBounds (line.removeFromLeft (76).withHeight (24));
        r.removeFromTop (4); Column c { r, 100 }; c.field (device); c.field (passes); c.field (place); drums.setVisible (opt.place && picked ("drums")); if (drums.isVisible()) c.row (drums); r = c.r; r.removeFromTop (4);
        problem.setBounds (r.removeFromTop (problem.text.isEmpty() ? 0 : 38)); note.setBounds (r);
    }
    void paint (Graphics& g) override
    {
        g.setFont (type (12.5f)); g.setColour (col::dim);
        for (size_t i = 0; i < separationPresets().size(); ++i) g.drawText (separationPresets()[i].note, rows[i].withTrimmedTop (22).withTrimmedLeft (22), Just::topLeft, true);
        g.setFont (type()); g.drawText ("Stems", names.withHeight (24), Just::centredLeft); g.drawText ("Run on", 0, device.getY(), 96, device.getHeight(), Just::centredLeft); g.drawText ("Passes", 0, passes.getY(), 96, passes.getHeight(), Just::centredLeft);
    }

private:
    bool picked (const char* stem) const { for (auto* b : stems) if (b->getName() == stem) return b->getToggleState(); return false; }
    void choose (size_t i) { use (i < separationPresets().size() ? *separationModel (separationPresets()[i].model) : separationModels()[(size_t) std::max (0, model.index())]); }
    /** Shows the stems that this model really makes, and what it needs. */
    void use (const SeparationModel& m)
    {
        opt.model = m.key; for (size_t i = 0; i < separationModels().size(); ++i) if (&separationModels()[i] == &m) model.show ((int) i);
        stems.clear(); for (auto* n : m.stems) { auto* b = stems.add (new juce::ToggleButton (String (n).substring (0, 1).toUpperCase() + String (n).substring (1))); b->setName (n); b->setToggleState (true, juce::dontSendNotification); b->onClick = [this] { resized(); allow(); }; addAndMakeVisible (b); }
        tell(); allow(); resized(); repaint();
    }
    void allow() { bool any = false; for (auto* b : stems) any |= b->getToggleState(); go->setEnabled (works && any); }
    void know (const SeparationSupport& r)
    {
        works = r.ready; gpu = r.gpu.isNotEmpty(); memory = r.memory; problem.colour = r.ready ? col::brass : col::red;
        problem.set (r.ready && r.old ? "PyTorch " + r.torch + " is an older version with faults that are known. It can still be used here, because Yosegi reads the models itself. Set up extras has a newer one." : r.problem);
        fix->setVisible (! r.ready || r.old); fix->setButtonText (r.ready ? "Update..." : "Set it up");
        device.setItems (gpu ? juce::StringArray { "Graphics card, " + r.gpu, "Processor" } : juce::StringArray { onMac ? "Processor" : "Processor (no graphics card that can be used)" }); device.show (0); device.onChange = [this] { opt.device = ! gpu || device.index() ? Device::cpu : Device::gpu; tell(); };
        tell(); allow(); resized();
    }
    void tell()
    {
        const auto& m = *separationModel (opt.model); juce::StringArray t; const bool card = gpu && opt.device != Device::cpu; t.add (String (m.label) + " by " + m.maker + ". " + m.note + ".");
        t.add (modelIsHere (m) ? "It is on this computer." : "It is downloaded once, " + megabytes (m.size()) + ".");
        if (card && memory > 0) t.add (memory > m.memory + 500 ? "It needs " + megabytes ((int64) m.memory * 1000000) + " of the graphics card." : "The graphics card has little memory for it, so it works in shorter pieces."); else if (works && ! card) t.add (m.pace < 0.8 ? String ("On a processor it takes about half as long as the song.") : "On a processor it takes " + String (m.pace, m.pace < 2 ? 1 : 0) + " times as long as the song, or more."); if (opt.passes > 1) t.add ("Each further pass takes that long again.");
        t.add (String (m.licence) == "MIT" ? "The model itself is free to use (MIT). As for all of them, nobody has settled what the recordings that it learned from allow." : "Its makers have not settled whether it may be used commercially."); note.set (t.joinIntoString (" ").replace ("..", ".") + "\nStems come from a neural network, not from filters. None was made for a tabla or a dholak. This one puts most of their strokes into " + m.hands + ", together with whatever else is there.");
    }

    Session& s; juce::OwnedArray<juce::ToggleButton> purposes, stems; std::vector<juce::Rectangle<int>> rows; juce::Rectangle<int> names; Choice model { "Model" }, device { "Run on" }, passes { "Passes" }; juce::ToggleButton place; ParamRow drums { "Drums level", -60, 6, 0, 0.5, "dB" };
    Text note { {} }, problem { {} }; ui::Button *go, *fix; bool gpu = false, works = false; int memory = 0;
};

/** The networks that separate songs: which are on this computer, how much room they take, and getting or removing one. */
class ModelsDialog : public DialogBody
{
public:
    explicit ModelsDialog (Session& x) : s (x)
    {
        title = "Separation models"; wantWidth = 660; wantHeight = 90 + 46 * (int) separationModels().size(); button ("Close", [this] { close(); });
        for (auto& m : separationModels()) { auto* b = buttons.add (new ui::Button ("Download")); b->setTitle (String ("Download ") + m.label); b->onClick = [this, &m] { modelIsHere (m) ? drop (m) : fetch (m); }; addAndMakeVisible (b); said.add (String()); } look();
    }
    void resized() override { for (int i = 0; i < buttons.size(); ++i) buttons[i]->setBounds (row (i).removeFromRight (104).withHeight (28).translated (0, 5)); }
    void paint (Graphics& g) override
    {
        for (int i = 0; i < buttons.size(); ++i)
        {
            const auto& m = separationModels()[(size_t) i]; auto r = row (i); const juce::Point<float> c ((float) r.getX() + 9, (float) r.getY() + 12); const bool here = buttons[i]->getButtonText() == "Remove"; g.setColour (here ? col::green : col::faint); if (here) g.fillPath (hexagon (c, 7)); else g.strokePath (hexagon (c, 6), juce::PathStrokeType (1.6f));
            r.removeFromLeft (26); r.removeFromRight (112); g.setColour (col::skin); g.setFont (type (14, semibold)); g.drawText (String (m.label) + ", " + megabytes (m.size()), r.removeFromTop (22), Just::centredLeft); g.setColour (col::dim); g.setFont (type (12.5f));
            juce::StringArray n; for (auto* q : m.stems) n.add (q); g.drawText (said[i].isNotEmpty() ? said[i] : "Makes " + n.joinIntoString (", ") + ". By " + m.maker + ", licence " + m.licence + ".", r.removeFromTop (18), Just::centredLeft, true);
        }
        g.setColour (col::dim); g.setFont (type (12.5f)); g.drawText (total, getLocalBounds().removeFromBottom (24), Just::centredLeft);
    }

private:
    juce::Rectangle<int> row (int i) const { return getLocalBounds().withTrimmedTop (12 + i * 46).withHeight (42); }
    int indexOf (const SeparationModel& m) const { return (int) (&m - separationModels().data()); }
    void tell (const SeparationModel& m, const String& t) { said.set (indexOf (m), t); repaint(); }
    void look()
    {
        int64 all = 0; for (auto& m : separationModels()) { const bool here = modelIsHere (m); all += here ? m.size() : 0; auto* b = buttons[indexOf (m)]; b->setButtonText (here ? "Remove" : "Download"); b->setTitle ((here ? "Remove " : "Download ") + String (m.label)); }
        total = (all > 0 ? "The models on this computer take " + megabytes (all) + ". " : String ("No model is on this computer. ")) + "Each one is also downloaded when it is needed first."; repaint();
    }
    void drop (const SeparationModel& m) { try { removeModel (m); tell (m, "Removed. What was separated with it stays."); } catch (const std::exception& e) { tell (m, e.what()); } look(); }
    void fetch (const SeparationModel& m)
    {
        auto* b = buttons[indexOf (m)]; b->setEnabled (false); tell (m, "Starting..."); auto say_ = [w = SafePointer<ModelsDialog> (this), &m] (const String& t, bool done) { if (! w) return; w->tell (m, t); if (done) { w->buttons[w->indexOf (m)]->setEnabled (true); w->look(); } };
        s.jobs.start ("Download " + String (m.label), [&m, say_] (const Job& j) { Job mine = j; mine.progress = [&j, say_] (double p, const String& t) { j.update (p, t); if (t.isNotEmpty()) juce::MessageManager::callAsync ([say_, t] { say_ (t, false); }); }; getModel (m, mine); return true; }, [say_] (bool) { say_ ("It is here, and is what its maker gave out.", true); }, Jobs::heavy, [say_, &x = s] (const String& e) { say_ (e.isEmpty() ? String ("Stopped. The next try goes on from there.") : e, true); if (e.isNotEmpty()) x.say (e, true); /* the line in here is short */ });
    }

    Session& s; juce::OwnedArray<ui::Button> buttons; juce::StringArray said; String total;
};

/* ---------- smaller dialogs ---------- */
class AlignDialog : public DialogBody
{
public:
    AlignDialog (Session& x, const String& c) : s (x), id (c)
    {
        const auto* me = s.project().clip (id).second; title = "Align " + (me ? me->name : String ("clip")); wantHeight = 118; juce::StringArray n; for (auto& t : s.project().tracks) for (auto& k : t->clips) if (k.id != id) { others.push_back (k.id); n.add (t->name == k.name ? k.name : k.name + " (" + t->name + ")"); } addAndMakeVisible (pick); addAndMakeVisible (note); pick.setItems (n); pick.show (0); auto* go = button ("Align", [this] { s.align (id, others[(size_t) std::max (0, pick.index())]); close(); }, ui::Button::Style::primary); go->setEnabled (! others.empty()); button ("Cancel", [this] { close(); }); if (others.empty()) note.set ("Put another recording on the timeline first, then align this one to it.");
    }
    void resized() override { auto r = getLocalBounds().withTrimmedTop (12); Column c { r }; c.field (pick); c.r.removeFromTop (8); note.setBounds (c.r); } void paint (Graphics& g) override { g.setColour (col::dim); g.setFont (type()); g.drawText ("Match to", 0, pick.getY(), 90, pick.getHeight(), Just::centredLeft); }

private:
    Session& s; const String id; std::vector<String> others; Choice pick { "Match to" }; Text note { "Works best when both recordings share some sound, such as two microphones or a camera that heard the song. Otherwise they are matched by rhythm, which can land a beat early or late." };
};

class NameDialog : public DialogBody
{
public:
    NameDialog (const String& t, const String& initial, const String& verb, std::function<void (String)> done) { title = t; wantWidth = 400; wantHeight = 58; addAndMakeVisible (name); name.setText (initial, false); auto ok = [this, done] { const auto n = name.getText().trim(); if (n.isEmpty()) return; done (n); close(); }; button (verb, ok, ui::Button::Style::primary); button ("Cancel", [this] { close(); }); name.onReturnKey = ok; name.onEscapeKey = [this] { close(); }; }
    void resized() override { name.setBounds (getLocalBounds().withTrimmedTop (16).removeFromTop (28)); } void parentHierarchyChanged() override { if (isShowing()) { name.grabKeyboardFocus(); name.selectAll(); } }

private:
    Field name { "Name" };
};

class RecoverDialog : public DialogBody
{
public:
    explicit RecoverDialog (Session& x) : s (x) { title = "Recover unsaved work"; build(); button ("Decide later", [this] { close(); }); }
    void build() { rows.clear(); list = s.autosaves(); for (size_t i = 0; i < list.size() && i < 8; ++i) { auto* a = rows.add (new ui::Button ("Recover", ui::Button::Style::primary)); a->onClick = [this, i] { auto& q = s; const auto what = list[i]; close(); q.safely ([&q, what] { q.recover (what); }); }; auto* b = rows.add (new ui::Button ("Discard")); b->onClick = [this, i] { s.discard (list[i]); juce::MessageManager::callAsync ([w = SafePointer<RecoverDialog> (this)] { if (! w) return; w->build(); if (w->list.empty()) w->close(); }); }; addAndMakeVisible (a); addAndMakeVisible (b); } wantHeight = 48 + rows.size() / 2 * 44; if (auto* f = dynamic_cast<DialogFrame*> (getParentComponent())) f->refit(); }
    void resized() override { auto r = getLocalBounds().withTrimmedTop (38); for (int i = 0; i + 1 < rows.size(); i += 2) { auto q = r.removeFromTop (44).reduced (0, 8); rows[i]->setBounds (q.removeFromRight (78)); q.removeFromRight (6); rows[i + 1]->setBounds (q.removeFromRight (70)); } }
    void paint (Graphics& g) override { g.setFont (type()); g.setColour (col::text); g.drawText ("Yosegi closed before these projects were saved.", 0, 8, getWidth(), 24, Just::centredLeft); int y = 40; for (size_t i = 0; i < list.size() && i < 8; ++i, y += 44) { g.setColour (col::skin); g.drawText (list[i].name, 0, y, getWidth() - 160, 18, Just::centredLeft, true); g.setColour (col::dim); g.drawText (list[i].saved.toString (true, true, false), 0, y + 17, getWidth() - 160, 18, Just::centredLeft); } }

private:
    Session& s; std::vector<Autosaved> list; juce::OwnedArray<ui::Button> rows;
};

class QuestionDialog : public DialogBody
{
public:
    QuestionDialog (const String& t, const String& m, std::function<void()> save, std::function<void()> discard) : note (m, col::text) { title = t; wantWidth = 440; wantHeight = 56; addAndMakeVisible (note); auto then = [this] (std::function<void()> f) { return [this, f] { auto run = f; close(); run(); }; }; button ("Save", then (save), ui::Button::Style::primary); button ("Cancel", [this] { close(); }); button ("Don't save", then (discard)); }
    void resized() override { note.setBounds (getLocalBounds().withTrimmedTop (18)); }

private:
    Text note;
};
std::unique_ptr<DialogBody> saveQuestion (const String& p, std::function<void()> a, std::function<void()> b) { return std::make_unique<QuestionDialog> ("Save changes to " + p + "?", "Your changes will be lost if you don't save them.", std::move (a), std::move (b)); }

class AudioDialog : public DialogBody
{
public:
    explicit AudioDialog (Session& x) : s (x), select (x.audio.devices, 0, 32, 1, 8, false, false, true, false) { title = "Audio settings"; wantWidth = 560; wantHeight = 400; addAndMakeVisible (view); view.setViewedComponent (&select, false); view.setScrollBarsShown (true, false); addAndMakeVisible (note); button ("Done", [this] { close(); }, ui::Button::Style::primary); }
    ~AudioDialog() override { s.audio.saveSetup(); s.notify (projectChange); }
    void resized() override { auto r = getLocalBounds().withTrimmedTop (10); note.setBounds (r.removeFromBottom (40)); view.setBounds (r); select.setSize (view.getWidth() - 12, std::max (view.getHeight(), select.getHeight())); }

private:
    Session& s; juce::Viewport view; juce::AudioDeviceSelectorComponent select; Text note { onWindows ? "ASIO, or Windows Audio in exclusive or low-latency mode, gives the shortest delay for recording. Turn on inputs here to record." : "A smaller buffer gives a shorter delay for recording, and more work for the computer. Turn on inputs here to record." };
};

const std::vector<Shortcut>& shortcuts()
{
    static const std::vector<Shortcut> v { { "Space", "Play or pause, or play the selection" }, { "Shift+Space", "Play on past the selection" }, { "Home", "Go to start" }, { "R", "Record on armed tracks" }, { "[ and ]", "Previous and next take" }, { "L", "Loop the time selection" }, { "K", "Metronome" }, { "T", "Tap tempo" }, { "A", "Compare with the original" }, { "Shift+A", "Compare with the reference song" }, { "S", "Split at the playhead" }, { "Del", "Delete clips, or audio in the selection" }, { "Shift+Del", "Delete and close the gap" }, { "Left, Right", "Nudge clips 10 ms, or move the playhead" }, { "Shift or Ctrl+Left", "Nudge by a beat, or by 1 ms" }, { "Alt+Left, Alt+Right", "Jump to the previous or next stroke or edge" }, { "Shift+Alt+Left, Right", "Select up to there" }, { "Ctrl+L", "Lock or unlock clips" }, { "Ctrl+G, Ctrl+Shift+G", "Group and ungroup clips" }, { "Ctrl+D", "Duplicate clips" }, { "Ctrl+X, Ctrl+C", "Cut and copy sound or clips" }, { "Ctrl+V", "Paste, replacing what is there" }, { "Ctrl+Shift+V", "Paste and make room" }, { "Ctrl+A", "Select all clips" }, { "M", "Add section marker" }, { "B", "Add beat marker" }, { "V, C", "Select tool, split tool" }, { "N", "Snapping on or off" }, { "+ and -", "Zoom in and out" }, { "Ctrl+Up, Ctrl+Down", "Taller or shorter waveforms" }, { "Z", "Zoom to selection" }, { "Shift+Z", "Show everything" }, { "Ctrl+Z, Ctrl+Y", "Undo and redo" }, { "Ctrl+T, Ctrl+B", "Add track, add bus" }, { "Ctrl+Shift+T", "Add instrument" }, { "Q", "Quantise notes" }, { "Ctrl+I", "Import" }, { "Ctrl+N, Ctrl+O", "New project, open project" }, { "Ctrl+S, Ctrl+Shift+S", "Save, save as" }, { "Ctrl+E", "Export" }, { "Esc", "Clear selection" }, { "?", "This list" } }; return v;
}
static const std::vector<Shortcut>& mouseMoves()
{
    static const std::vector<Shortcut> v { { "Scroll", "Move through tracks" }, { "Shift+scroll", "Move in time" }, { "Ctrl+scroll", "Zoom at the pointer" }, { "Alt+scroll", "Track height" }, { "Drag on a waveform", "Select sound" }, { "Drag a clip's name bar", "Move the clip" }, { "Shift+click", "Stretch the selection" }, { "Double-click volume line", "Add or remove a point" }, { "Drag on the ruler", "Select time" }, { "Alt+drag a clip", "Copy it" }, { "Alt+drag a clip's edge", "Stretch it" }, { "Ctrl+Alt+drag a clip", "Slide the sound inside it" }, { "Shift+drag a control", "Fine adjustment" }, { "Double-click a control", "Reset it" }, { "Middle drag", "Move the view" }, { "Drag on the spectrogram", "Select a region" }, { "Scroll on the spectrogram", "Zoom frequency" }, { "Alt+scroll on it", "Size of the brush" }, { "Scroll on an EQ point", "Change its Q" } }; return v;
}
class ShortcutsDialog : public DialogBody
{
public:
    ShortcutsDialog()
    {
        // As wide as the longest line, so that none of them is cut off.
        for (auto* all : { &shortcuts(), &mouseMoves() }) for (auto& k : *all) { first = std::max (first, textWidth (help::keys (k.keys), type (13, medium)) + 12); second = std::max (second, textWidth (k.what, type()) + 4); }
        title = "Keyboard and mouse"; wantWidth = 2 * (first + second) + 16 + 32 /* the edges of the frame */; wantHeight = 34 + 17 * (int) ((shortcuts().size() + 20) / 2);
        String said; for (auto* all : { &shortcuts(), &mouseMoves() }) for (auto& k : *all) said << help::keys (k.keys) << ": " << k.what << ". "; setDescription (said.trimEnd()); // the list is only drawn, so this is what a screen reader has of it
    }
    void paint (Graphics& g) override
    {
        const auto& mouse = mouseMoves();
        // Keys fill the first column and run on into the second, above the mouse actions.
        auto r = getLocalBounds().withTrimmedTop (12); const auto& keys = shortcuts(); const size_t half = (keys.size() + mouse.size() + 2) / 2; auto left = r.removeFromLeft (r.getWidth() / 2 - 8); r.removeFromLeft (16);
        auto list = [&g, this] (juce::Rectangle<int>& a, const std::vector<Shortcut>& v, size_t from, size_t to) { for (size_t i = from; i < std::min (to, v.size()); ++i) { auto q = a.removeFromTop (17); g.setFont (type (13, medium)); g.setColour (col::brass); g.drawText (help::keys (v[i].keys), q.removeFromLeft (first), Just::centredLeft); g.setFont (type()); g.setColour (col::text); g.drawText (v[i].what, q, Just::centredLeft, true); } };
        list (left, keys, 0, half); list (r, keys, half, keys.size()); r.removeFromTop (10); list (r, mouse, 0, mouse.size());
    }

private:
    int first = 0, second = 0; // how wide the keys are, and what they do
};

/** Which version this is, where its source is, and whose parts and names are in it. The licences of the parts and the owner of the names want that to be seen in the program. */
class AboutDialog : public DialogBody
{
public:
    AboutDialog()
    {
        title = "About Yosegi"; wantWidth = 560; wantHeight = 246; const String page ("https://github.com/MadhurSikarwar/yosegi"), version (YOSEGI_VERSION);
        name = "Yosegi " + version;
        text.add ("Copyright (C) 2026 Madhur Sikarwar. Yosegi is free software under the GNU Affero General Public License, version 3 only. You may use, change and pass it on under its terms. It comes without any warranty, as far as the law allows. Source code opens the source of exactly this version.");
        text.add ("It is made with JUCE and other parts, each under a licence of its own. All of them are in the file that Licences opens. FFmpeg, and what separates songs, are programs of their own with licences of their own.");
        text.add ("VST is a registered trademark of Steinberg Media Technologies GmbH. ASIO is a registered trademark of Steinberg Media Technologies GmbH.");
        setDescription (name + ". " + text.joinIntoString (" ")); // for those who have it read to them
        button ("Close", [this] { close(); }, ui::Button::Style::primary); button ("Source code", [page, version] { juce::URL (page + "/tree/v" + version).launchInDefaultBrowser(); });
        button ("Licences", [page] { const auto f = besideProgram ("Licences.txt"); if (f.existsAsFile()) f.startAsProcess(); else juce::URL (page + "/blob/main/docs/LICENCES.txt").launchInDefaultBrowser(); });
    }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().withTrimmedTop (14); g.setColour (col::skin); g.setFont (type (18, semibold)); g.drawText (name, r.removeFromTop (28), Just::centredLeft); g.setColour (col::text); g.setFont (type()); const int high[] { 62, 62, 62 };
        for (int i = 0; i < text.size(); ++i) g.drawFittedText (text[i], r.removeFromTop (high[i]), Just::topLeft, 3, 1.f);
    }

private:
    String name; juce::StringArray text;
};

std::unique_ptr<DialogBody> makeDialog (Session& s, const String& n, const String& arg)
{
    if (n == "export") return std::make_unique<ExportDialog> (s, arg); if (n == "convert") return convertDialog (s); if (n == "inspect") return inspectDialog (s, arg); if (n == "separate" && s.project().media.contains (arg)) return std::make_unique<SeparateDialog> (s, arg); if (n == "stored") return std::make_unique<StoredDialog> (s); if (n == "models") return std::make_unique<ModelsDialog> (s); if (n == "align") return std::make_unique<AlignDialog> (s, arg); if (n == "shortcuts") return std::make_unique<ShortcutsDialog>(); if (n == "about") return std::make_unique<AboutDialog>(); if (n == "recover") return std::make_unique<RecoverDialog> (s); if (n == "audio") return std::make_unique<AudioDialog> (s); if (n == "extras") return std::make_unique<ExtrasDialog> (s);
    if (n == "savechain") if (s.project().effectsOf (arg)) return std::make_unique<NameDialog> ("Save effect chain", (s.project().track (arg) ? s.project().track (arg)->name : s.project().clip (arg).second->name) + " chain", "Save", [&s, arg] (const String& name) { if (const auto* q = s.project().effectsOf (arg)) { s.saveChainPreset (name, *q); s.say ("Saved " + name); } }); return nullptr;
}
} // namespace yosegi
