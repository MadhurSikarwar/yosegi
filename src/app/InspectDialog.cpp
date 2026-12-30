#include "DialogParts.h"
#include "Dialogs.h"
#include "core/Inspect.h"

namespace yosegi
{
using namespace ui; using juce::Graphics; using juce::File; using Just = juce::Justification;

/** Looks at one file: what it is, what is wrong with it and where. The places can be heard, and a repaired copy can be compared and saved. */
class InspectDialog : public DialogBody, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    /** The argument is a file, or empty. "convert:" in front of it leads back to the converter. */
    InspectDialog (Session& x, const String& arg) : s (x), back (arg.startsWith ("convert:"))
    {
        title = "Audio inspector"; wantWidth = 1080; wantHeight = 700; for (auto* c : std::initializer_list<juce::Component*> { &open, &wave, &play, &sides, &ceiling, &view, &result }) addAndMakeVisible (c); for (auto* c : std::initializer_list<juce::Component*> { &show, &add }) addChildComponent (c); view.setViewedComponent (&rows, false); view.setScrollBarsShown (true, false); limit = juce::jlimit (-9.0, 0.0, s.project().exporting.ceiling); ceiling.setRange (-9, 0, 1, "dBTP"); ceiling.setTitle ("Peak ceiling"); ceiling.setValue (limit); ceiling.onValue = [this] (double v) { limit = v; fix.ceiling = v; judgeAgain(); changed(); };
        open.onClick = [this] { chooser = std::make_unique<juce::FileChooser> ("Choose a file to look at", File::getSpecialLocation (File::userMusicDirectory), "*.mp3;*.wav;*.flac;*.aac;*.m4a;*.ogg;*.opus;*.aif;*.aiff;*.wma;*.mp4;*.mov;*.mkv;*.avi;*.webm"); chooser->launchAsync (Chooser::openMode | Chooser::canSelectFiles, [w = SafePointer<InspectDialog> (this)] (const juce::FileChooser& c) { if (w && c.getResult() != File()) w->look (c.getResult()); }); };
        play.onClick = [this] { if (s.audio.previewing()) s.audio.stopPreview(); else hear (0, -1); refresh(); }; sides.onPick = [this] (int i) { mended = i == 1; if (mended && ! sound[1].frames) mend(); else swap(); refresh(); }; wave.onPick = [this] (double at) { hear (at, -1); refresh(); }; show.onClick = [this] { saved.revealToUser(); }; add.onClick = [this] { s.importFiles ({ saved.getFullPathName() }); add.setEnabled (false); };
        save = button ("Save repaired copy...", [this] { chooseTarget(); }, ui::Button::Style::primary); button (back ? "Back" : "Close", [this] { leave(); }); refresh(); startTimerHz (20); if (const auto f = back ? arg.substring (8) : arg; File::isAbsolutePath (f)) look (f);
    }
    ~InspectDialog() override { stopJobs(); s.audio.forgetPreview(); }
    void runTo (const File& f) override { store ({ f, f.existsAsFile() }); }

    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; } void fileDragEnter (const juce::StringArray&, int, int) override { over = true; repaint(); } void fileDragExit (const juce::StringArray&) override { over = false; repaint(); } void filesDropped (const juce::StringArray& f, int, int) override { over = false; repaint(); for (auto& p : f) if (isMediaFile (p)) { look (p); return; } say ("That is not an audio file.", true); }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedTop (10); auto top = r.removeFromTop (30); open.setBounds (top.removeFromLeft (open.idealWidth() + 8).reduced (0, 1)); top.removeFromLeft (14); auto side = top.removeFromRight (176); ceiling.setBounds (side.removeFromRight (84).reduced (0, 2)); ceilingName = side; name = top; r.removeFromTop (8); const bool some = found != nullptr; box = some || job ? juce::Rectangle<int>() : r.withTrimmedBottom (34);
        auto foot = r.removeFromBottom (30).withTrimmedBottom (4); if (show.isVisible()) { show.setBounds (foot.removeFromRight (show.idealWidth() + 8)); foot.removeFromRight (6); add.setBounds (foot.removeFromRight (add.idealWidth() + 8)); foot.removeFromRight (10); } result.setBounds (foot.withTrimmedTop (5));
        wave.setBounds (r.removeFromTop (juce::jlimit (96, 200, r.getHeight() * 32 / 100))); r.removeFromTop (6); auto bar = r.removeFromTop (28); play.setBounds (bar.removeFromLeft (30)); bar.removeFromLeft (8); sides.setBounds (bar.removeFromRight (220)); clock = bar; r.removeFromTop (8); figures = r.removeFromTop (92); r.removeFromTop (10); view.setBounds (r); rows.setSize (view.getWidth() - (rows.all.size() * Row::high > view.getHeight() ? 12 : 0), std::max (view.getHeight(), rows.all.size() * Row::high));
    }
    void paint (Graphics& g) override
    {
        if (! box.isEmpty()) paintDropZone (g, box, over, "Drop an audio file here to look at it", "It is only read. Repairs go into a new file."); else if (over) { g.setColour (col::brass); g.drawRect (getLocalBounds().withTrimmedTop (4), 2); }
        g.setFont (type()); g.setColour (col::dim); g.drawText ("Peak ceiling", ceilingName, Just::centredLeft); if (file == File()) return; g.setColour (col::skin); g.setFont (type (15, semibold)); const int w = std::min (name.getWidth(), textWidth (file.getFileName(), type (15, semibold)) + 12); g.drawText (file.getFileName(), name.withWidth (w), Just::centredLeft, true); g.setColour (col::faint); g.setFont (type (12.5f)); g.drawText (file.getParentDirectory().getFullPathName(), name.withTrimmedLeft (w), Just::centredLeft, true);
        if (! found) return; const bool after = mended && fixed; const auto& i = after ? *fixed : *found; const double at = s.audio.previewing() ? (double) s.audio.previewFrame() / rate() : 0; g.setFont (type()); g.setColour (col::dim); g.drawText (timeText ((int64) (at * 1000), 1000, 1) + " of " + timeText ((int64) (i.seconds (i.frames) * 1000), 1000, 1) + (lookingForClicks ? "     Looking for clicks..." : mending ? "     Preparing the repaired sound..." : ""), clock, Just::centredLeft, true);
        // Twelve figures in two rows. Those that a finding is about stand out.
        const auto left = after ? judge (i, limit) : findings; auto has = [&left] (Finding::Kind k) { for (auto& f : left) if (f.kind == k) return f.serious ? 2 : 1; return 0; }; struct Tile { String name, value; int mark = 0; }; const auto& f = i.info; const auto& l = i.loudness; double off = 0; for (double o : i.offset) off = std::max (off, std::abs (o)); const bool loud = std::isfinite (l.integrated);
        const Tile tiles[] { { "Format", soundName (f) + (f.bitDepth ? ", " + String (f.bitDepth) + "-bit" : String()) }, { "Sample rate", num (f.sampleRate / 1000.0, f.sampleRate % 1000 ? 1 : 0) + " kHz" }, { "Channels", f.channels == 1 ? String ("Mono") : f.channels == 2 ? String ("Stereo") : String (f.channels), std::max ({ has (Finding::deadChannel), has (Finding::opposed), has (Finding::twins) }) }, { "Length", timeText ((int64) (i.seconds (i.frames) * 1000), 1000, 1) }, { "Bitrate", f.bitRate > 0 && ! after ? String (juce::roundToInt (f.bitRate / 1000.0)) + " kbps" : String ("-") }, { "Size", after ? String ("Not saved yet") : File::descriptionOfSizeInBytes (i.bytes) },
            { "Loudness", loud ? String (l.integrated, 1) + " LUFS" : String (i.end > i.start ? "Too short" : "Silent"), has (Finding::silent) }, { "Loudness range", loud ? String (l.range, 1) + " LU" : String ("-") }, { "True peak", std::isfinite (l.truePeakDb) ? decibels (l.truePeakDb) + " dBTP" : String ("-"), has (Finding::peaks) }, { "Clipped samples", grouped (i.clipped), has (Finding::clipping) }, { "Off centre", String (off * 100, 2) + " %", has (Finding::offset) }, { "Silence at the ends", String (i.seconds (i.start), 1) + " and " + String (i.seconds (i.frames - i.end), 1) + " s", std::max (has (Finding::emptyStart), has (Finding::emptyEnd)) } };
        for (int k = 0; k < 12; ++k) { const auto r = juce::Rectangle<float> ((float) figures.getX() + (float) figures.getWidth() * (float) (k % 6) / 6, (float) figures.getY() + (float) (k / 6 * 47), (float) figures.getWidth() / 6 - 6, 43); const auto& t = tiles[k]; g.setColour (col::raised); g.fillPath (mitre (r, 8)); if (t.mark) { g.setColour (t.mark == 2 ? col::red : col::brass); g.fillRect (r.withWidth (3).withTrimmedTop (8)); } g.setColour (col::dim); g.setFont (type (12)); g.drawText (t.name, r.reduced (11, 0).withTrimmedTop (4).withHeight (15), Just::centredLeft, true); g.setColour (t.mark == 2 ? col::red.brighter (0.45f) : t.mark ? col::brass : col::skin); g.setFont (type (15.5f, semibold)); g.drawText (t.value, r.reduced (11, 0).withTrimmedTop (19).withHeight (20), Just::centredLeft, true); }
        if (findings.empty()) { auto r = view.getBounds().withHeight (50); g.setColour (lookingForClicks ? col::brass : col::green); g.fillPath (hexagon ({ (float) r.getX() + 20, (float) r.getCentreY() }, 9)); g.setColour (col::skin); g.setFont (type (15, semibold)); g.drawText (lookingForClicks ? "Nothing wrong so far" : "Nothing is wrong with this file", r.withTrimmedLeft (42), Just::centredLeft); }
    }

private:
    using Chooser = juce::FileBrowserComponent;
    /** The whole file at a glance, with the places that something is wrong with. */
    struct Wave : juce::Component
    {
        explicit Wave (InspectDialog& x) : d (x) { setTitle ("Waveform"); setMouseCursor (juce::MouseCursor::PointingHandCursor); } InspectDialog& d; std::function<void (double)> onPick; void mouseDown (const juce::MouseEvent& e) override { if (d.found && onPick) onPick (juce::jlimit (0.0, 1.0, (double) e.x / getWidth()) * d.length()); }
        void paint (Graphics& g) override
        {
            const auto r = getLocalBounds().toFloat(); g.setColour (col::well); g.fillRect (r); const auto p = d.peaks[d.mended && d.peaks[1] ? 1 : 0]; if (! p || ! d.found)
            {
                if (! d.job) return; const auto m = d.job->message(); auto q = getLocalBounds().withSizeKeepingCentre (std::min (420, getWidth() - 40), 40); g.setFont (type (14)); g.setColour (col::skin); g.drawText (m.isEmpty() ? "Reading" : m, q.removeFromTop (22), Just::centred); const auto b = q.toFloat().withSizeKeepingCentre ((float) q.getWidth(), 11); g.setColour (col::raised); g.fillPath (slant (b, 5)); fillInlay (g, slant (b.withWidth (10 + (b.getWidth() - 10) * (float) d.job->progress.load()), 5), col::brass, 14, b.getTopLeft(), 0, 1, true); return;
            }
            const double secs = d.length(), per = secs * d.rate() / getWidth(); auto x = [&] (double sec) { return (float) (sec / secs * getWidth()); }; const int lanes = p->channels; const float h = (r.getHeight() - 16) / (float) lanes; juce::Path w;
            for (int c = 0; c < lanes; ++c) { const float mid = 8 + h * ((float) c + 0.5f), lim = h / 2 - 2; std::vector<juce::Point<float>> under; for (int k = 0; k < getWidth(); ++k) { auto [lo, hi] = p->range (c, k * per, (k + 1) * per); const float a = mid - juce::jlimit (-1.f, 1.f, hi) * lim - 0.5f, b = mid - juce::jlimit (-1.f, 1.f, lo) * lim + 0.5f; if (k) w.lineTo ((float) k, a); else w.startNewSubPath (0, a); under.push_back ({ (float) k, b }); } for (size_t k = under.size(); k-- > 0;) w.lineTo (under[k]); w.closeSubPath(); }
            const juce::Colour tone = d.mended && d.peaks[1] ? col::green : col::brass; g.setFillType (inlay (g, weaveFor (tone), woodsFor (tone).calm(), 30)); g.fillPath (w); g.setColour (col::text.withAlpha (0.35f)); const float dash[] { 4, 5 }; const float top = (float) dbToGain (d.limit); for (int c = 0; c < lanes; ++c) for (float side : { -1.f, 1.f }) { const float y = 8 + h * ((float) c + 0.5f) + side * top * (h / 2 - 2); g.drawDashedLine ({ 0, y, r.getWidth(), y }, dash, 2, 1); }
            for (size_t k = 0; k < d.findings.size(); ++k) { const auto& f = d.findings[k]; const bool on = (int) k == d.picked; for (auto& q : f.places) { const float a = x (d.found->seconds (q.first)), b = std::max (a + 2, x (d.found->seconds (q.second))); g.setColour ((f.serious ? col::red : col::brass).withAlpha (on ? 0.42f : f.serious && ! d.mended ? 0.2f : 0.f)); g.fillRect (a, 0.f, b - a, r.getHeight()); /* what matters less, and what has been repaired, shows only when it is heard */ g.setColour (f.serious ? col::red : col::brass); g.fillRect (a, 0.f, std::max (b - a, 3.f), on ? 6.f : 4.f); } }
            if (d.s.audio.previewing()) { g.setColour (col::skin); g.fillRect (x ((double) d.s.audio.previewFrame() / d.rate()), 0.f, 1.5f, r.getHeight()); }
        }
    };
    struct Row : juce::Component
    {
        static constexpr int high = 50; Row (InspectDialog& x, const Finding& f, int i) : d (x), what (f) { setTitle (f.title); addChildComponent (hear); addChildComponent (mend); hear.setVisible (! f.places.empty()); hear.setTitle ("Hear: " + f.title); hear.onClick = [this, i] { d.hearPlace (i, *this); }; mend.setVisible (f.fix.isNotEmpty()); mend.setButtonText (f.fix); mend.setToggleState (chosen (d.fix, f.kind), juce::dontSendNotification); mend.onClick = [this] { d.decided.insert (what.kind); choose (d.fix, what.kind, mend.getToggleState()); d.changed(); }; tell(); }
        void tell() { const auto n = what.places.size(); hear.setButtonText (n < 2 ? String ("Hear it") : next ? "Hear " + String ((int) next) + " of " + String ((int) n) : "Hear " + String ((int) n) + " places"); }
        void resized() override { auto r = getLocalBounds().withTrimmedRight (6); mend.setBounds (r.removeFromRight (178).withSizeKeepingCentre (178, 26)); r.removeFromRight (12); hear.setBounds (r.removeFromRight (118).withSizeKeepingCentre (118, 26)); }
        void paint (Graphics& g) override { g.setColour (col::raised); g.fillRect (0, getHeight() - 1, getWidth(), 1); g.setColour (what.serious ? col::red : col::brass); const juce::Point<float> c (20, (float) getHeight() / 2); if (what.serious) g.fillPath (hexagon (c, 8.5f)); else g.strokePath (hexagon (c, 7.5f), juce::PathStrokeType (1.8f)); auto r = getLocalBounds().withTrimmedLeft (42).withTrimmedRight (330); g.setColour (col::skin); g.setFont (type (14.5f, semibold)); g.drawText (what.title, r.withTrimmedTop (6).withHeight (19), Just::centredLeft, true); g.setColour (col::dim); g.setFont (type()); g.drawText (what.detail, r.withTrimmedTop (25).withHeight (18), Just::centredLeft, true); }
        InspectDialog& d; Finding what; size_t next = 0; ui::Button hear { "Hear it" }; juce::ToggleButton mend;
    };
    struct Rows : juce::Component { juce::OwnedArray<Row> all; void resized() override { for (int i = 0; i < all.size(); ++i) all[i]->setBounds (0, i * Row::high, getWidth(), Row::high); } };
    /** Everything the first job brings back. */
    struct Seen { std::shared_ptr<Inspection> what; Source sound; std::shared_ptr<const Peaks> peaks; }; struct Mended { std::shared_ptr<Inspection> what; Source sound; std::shared_ptr<const Peaks> peaks; };

    Session& s; const bool back; File file, saved; std::shared_ptr<Inspection> found, fixed; /* the file, and how it is after the repairs that are switched on */ std::vector<Finding> findings; std::set<Finding::Kind> decided; /* switched by hand, so left alone from then on */ Treatment fix; double limit = -1; Source sound[2]; std::shared_ptr<const Peaks> peaks[2]; bool mended = false, over = false, lookingForClicks = false, mending = false, saving = false; int picked = -1, turn = 0; /* tells late results from current ones */ Jobs::Ptr job, clicksJob, mendJob;
    ui::Button open { "Choose file..." }, play { Icon::play, "Play the file" }, show { "Show in folder" }, add { "Add to project" }; Segments sides { { "Original", "Repaired" }, "Which version to hear" }; Wave wave { *this }; NumberBox ceiling; juce::Viewport view; Rows rows; Text result { {} }; ui::Button* save = nullptr; juce::Rectangle<int> box, name, ceilingName, clock, figures; std::unique_ptr<juce::FileChooser> chooser;

    int rate() const { return s.project().sampleRate; } double length() const { return found ? std::max (0.001, found->seconds (found->frames)) : 1; } void say (const String& t, bool bad = false) { result.colour = bad ? col::red.brighter (0.35f) : col::text; result.set (t); result.repaint(); }
    void leave() { if (back) juce::MessageManager::callAsync ([&q = s] { q.openDialog ("convert", {}); }); else close(); } void stopJobs() { ++turn; for (auto* j : { &job, &clicksJob, &mendJob }) if (*j) { s.jobs.cancel ((*j)->id); *j = nullptr; } lookingForClicks = mending = saving = false; }
    void timerCallback() override { if (job || s.audio.previewing() || play.icon == Icon::stop) { const auto icon = s.audio.previewing() ? Icon::stop : Icon::play; if (play.icon != icon) { play.icon = icon; play.repaint(); if (icon == Icon::play) picked = -1; } wave.repaint(); repaint (clock); } }

    void look (const File& f)
    {
        stopJobs(); s.audio.forgetPreview(); s.previewing.clear(); file = f; found.reset(); findings.clear(); decided.clear(); mended = false; picked = -1; for (int k : { 0, 1 }) { sound[k] = {}; peaks[k].reset(); } fixed.reset(); saved = File(); say ({}); rows.all.clear(); auto w = SafePointer<InspectDialog> (this);
        job = s.jobs.start ("Inspect " + f.getFileName(), [f, to = rate()] (const Job& j)
        {
            Seen r; r.what = std::make_shared<Inspection> (inspect (f, j.part (0, 0.8))); r.sound = playable (*r.what, to, j.part (0.8, 0.95, "Preparing the sound")); if (const auto p = PcmFile::open (r.sound)) r.peaks = Peaks::build (*p, j.cancelled); return r;
        }, [w, t = turn] (Seen r) { if (! w || w->turn != t) return; w->job = nullptr; w->found = r.what; w->sound[0] = r.sound; w->peaks[0] = r.peaks; w->fix = treatmentFor (*r.what, w->limit); w->judgeAgain(); w->searchClicks(); w->refresh(); }, Jobs::light, [w, t = turn] (const String& e) { if (! w || w->turn != t) return; w->job = nullptr; if (e.isNotEmpty()) { w->file = File(); w->say (e, true); } w->refresh(); }); refresh();
    }
    void searchClicks()
    {
        if (found->info.channels > 2) return; lookingForClicks = true; auto w = SafePointer<InspectDialog> (this); clicksJob = s.jobs.start ("Look for clicks", [i = found] (const Job& j) { return findClicks (i->sound, i->rate(), j); }, [w, t = turn] (std::vector<Stretch> c) { if (! w || w->turn != t) return; w->clicksJob = nullptr; w->lookingForClicks = false; w->found->clicks = std::move (c); w->judgeAgain(); w->changed(); w->refresh(); }, Jobs::light, [w, t = turn] (const String&) { if (! w || w->turn != t) return; w->clicksJob = nullptr; w->lookingForClicks = false; w->refresh(); });
    }
    /** Lists the findings again. What is serious and can be repaired is switched on until somebody decides otherwise. */
    void judgeAgain()
    {
        if (! found) return; findings = judge (*found, limit); picked = -1; for (int k = Finding::silent; k <= Finding::twins; ++k) { const auto kind = (Finding::Kind) k; const auto it = std::find_if (findings.begin(), findings.end(), [kind] (auto& f) { return f.kind == kind; }); if (it == findings.end() || it->fix.isEmpty()) choose (fix, kind, false); else if (! decided.contains (kind)) choose (fix, kind, it->serious); }
        rows.all.clear(); for (size_t i = 0; i < findings.size(); ++i) rows.addAndMakeVisible (rows.all.add (new Row (*this, findings[i], (int) i))); rows.resized(); refresh();
    }
    /** The choice of repairs is a new one, so the repaired sound has to be made again. */
    void changed() { sound[1] = {}; peaks[1].reset(); if (mended && fix.any()) mend(); else if (mended) { mended = false; swap(); } refresh(); }
    void mend()
    {
        if (! found || ! fix.any()) return; if (mendJob) s.jobs.cancel (mendJob->id); mending = true; auto w = SafePointer<InspectDialog> (this); const int mine = ++mendTurn; mendJob = s.jobs.start ("Repair " + file.getFileName(), [i = found, t = fix, to = rate()] (const Job& q) { Mended r; r.what = std::make_shared<Inspection> (treated (*i, t, q.part (0, 0.9))); r.sound = playable (*r.what, to, q.part (0.9, 1)); if (const auto p = PcmFile::open (r.sound)) r.peaks = Peaks::build (*p, q.cancelled); return r; },
            [w, t = turn, mine] (Mended r) { if (! w || w->turn != t || w->mendTurn != mine) return; w->mending = false; w->mendJob = nullptr; w->sound[1] = r.sound; w->peaks[1] = r.peaks; const auto old = std::exchange (w->fixed, r.what); if (w->s.audio.previewing()) w->swap(); else w->s.audio.forgetPreview(); /* the old files go now, and nothing may hold them */ w->refresh(); }, Jobs::light, [w, t = turn, mine] (const String& e) { if (! w || w->turn != t || w->mendTurn != mine) return; w->mending = false; w->mendJob = nullptr; w->mended = false; if (e.isNotEmpty()) w->say (e, true); w->refresh(); });
    }
    int mendTurn = 0;

    /** Plays from one time to another in the version that is chosen. */
    void hear (double from, double to) { const auto& q = sound[mended && sound[1].frames ? 1 : 0]; if (! q.frames) return; s.previewing.clear(); ends = to; s.audio.preview (q, (int64) (from * rate()), to < 0 ? -1 : (int64) (to * rate())); } double ends = -1;
    /** Goes on at the same place in the other version. */
    void swap() { if (s.audio.previewing()) hear ((double) s.audio.previewFrame() / rate(), ends); }
    void hearPlace (int i, Row& row) { const auto& f = findings[(size_t) i]; const auto& p = f.places[row.next % f.places.size()]; row.next = row.next % f.places.size() + 1; row.tell(); picked = i; const double a = found->seconds (p.first), b = found->seconds (p.second); hear (std::max (0.0, a - 1), std::min (length(), std::min (b, a + 6) + 1)); refresh(); }

    void chooseTarget()
    {
        const auto ext = file.hasFileExtension ("wav") ? "wav" : "flac"; chooser = std::make_unique<juce::FileChooser> ("Save the repaired copy", file.getSiblingFile (file.getFileNameWithoutExtension() + " (repaired)." + ext), "*.flac;*.wav"); chooser->launchAsync (Chooser::saveMode | Chooser::canSelectFiles | Chooser::warnAboutOverwriting, [w = SafePointer<InspectDialog> (this), ext] (const juce::FileChooser& c)
        { if (! w || c.getResult() == File()) return; auto f = c.getResult(); if (! f.hasFileExtension ("wav;flac")) f = Existing::freeName (f.withFileExtension (ext), [] (const File& q) { return q.exists(); }); /* Windows only asked about the name as it was typed */ w->store ({ f, f.existsAsFile() }); });
    }
    void store (const Target& to)
    {
        if (! found || ! fix.any()) return; saving = true; say ({}); auto w = SafePointer<InspectDialog> (this); auto j = s.jobs.start ("Save " + to.file.getFileName(), [i = found, t = fix, to] (const Job& q) { return repair (*i, t, to.file, to.replace, q); },
            [w, t = turn] (Converted r) { if (! w || w->turn != t) return; w->saving = false; w->job = nullptr; w->saved = r.file; w->add.setEnabled (true); w->say ("Saved " + r.file.getFileName() + (r.loudness && std::isfinite (r.loudness->integrated) ? ": " + String (r.loudness->integrated, 1) + " LUFS, peak " + decibels (r.loudness->truePeakDb) + " dBTP" : String())); w->refresh(); }, Jobs::light, [w, t = turn] (const String& e) { if (! w || w->turn != t) return; w->saving = false; w->job = nullptr; w->say (e.isEmpty() ? "Stopped" : e, e.isNotEmpty()); w->refresh(); }); job = j; refresh();
    }

    void refresh()
    {
        if (! s.audio.previewing()) picked = -1; const bool some = found != nullptr, busy = job != nullptr; for (auto* c : std::initializer_list<juce::Component*> { &play, &sides, &view }) c->setVisible (some); wave.setVisible (some || busy); sides.show (mended ? 1 : 0); sides.buttons[1]->setEnabled (some && fix.any()); play.icon = s.audio.previewing() ? Icon::stop : Icon::play; save->setEnabled (some && fix.any() && ! busy); save->setButtonText (saving ? "Saving..." : "Save repaired copy..."); show.setVisible (saved != File()); add.setVisible (saved != File()); rows.setEnabled (! saving); ceiling.setEnabled (! saving); open.setEnabled (! saving); resized(); wave.repaint(); repaint();
    }
};
std::unique_ptr<DialogBody> inspectDialog (Session& s, const String& arg) { return std::make_unique<InspectDialog> (s, arg); }
} // namespace yosegi
