#include "MediaPanel.h"
#include "Timeline.h"

namespace yosegi
{
using namespace ui; using juce::Graphics; using Just = juce::Justification;

MediaPanel::MediaPanel (Session& x) : s (x) { addAndMakeVisible (import); addAndMakeVisible (list); import.onClick = [this] { s.openDialog ("import", {}); }; list.setModel (this); list.setRowHeight (42); list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack); list.setTitle ("Media"); s.add (this); sessionChanged (everything); }
const Media* MediaPanel::at (int i) const { if (i < 0 || i >= (int) rows.size()) return nullptr; const auto it = s.project().media.find (rows[(size_t) i]); return it == s.project().media.end() ? nullptr : &it->second; }
void MediaPanel::sessionChanged (int what)
{
    if (! (what & (projectChange | playChange))) return; const auto& m = s.project().media; std::vector<const Media*> top; for (auto& [k, x] : m) if (! m.contains (x.parentId)) top.push_back (&x); std::sort (top.begin(), top.end(), [] (auto* a, auto* b) { return a->name.compareNatural (b->name) < 0; }); std::vector<String> next; const char* order[] { "vocals", "drums", "bass", "guitar", "piano", "other" };
    for (auto* t : top) { next.push_back (t->id); for (auto* o : order) for (auto& [k, x] : m) if (x.parentId == t->id && x.stem == o) next.push_back (k); } if (next != rows) { rows = next; list.updateContent(); } list.repaint(); repaint();
}
String MediaPanel::getNameForRow (int i) { auto* m = at (i); return m ? m->name : String(); }
var MediaPanel::getDragSourceDescription (const juce::SparseSet<int>& r) { auto* m = r.isEmpty() ? nullptr : at (r[0]); return m ? var ("media:" + m->id) : var(); }
void MediaPanel::resized() { auto r = getLocalBounds(); auto h = r.removeFromTop (TimelineCanvas::top); import.setBounds (h.removeFromRight (70).withSizeKeepingCentre (60, 24)); list.setBounds (r); }
void MediaPanel::paint (Graphics& g)
{
    g.fillAll (col::base); g.setColour (col::skin); g.setFont (type (13, semibold)); g.drawText ("Media", 12, 0, 100, TimelineCanvas::top, Just::centredLeft); g.setColour (col::line); g.fillRect (0, TimelineCanvas::top - 1, getWidth(), 1);
    if (rows.empty()) { g.setColour (col::dim); g.setFont (type()); g.drawFittedText ("Imported files and separated stems appear here. Double-click one, or drag it, to put it on the timeline.", getLocalBounds().withTrimmedTop (TimelineCanvas::top + 12).reduced (12, 0).removeFromTop (76), Just::topLeft, 4, 1.f); } if (over) { g.setColour (col::brass); g.drawRect (getLocalBounds(), 2); }
}
void MediaPanel::paintListBoxItem (int i, Graphics& g, int w, int h, bool sel)
{
    const auto* m = at (i); if (! m) return; const bool stem = m->kind == Media::Kind::stem, on = s.previewing == m->id; if (sel) { g.setColour (col::raised); g.fillRect (0, 0, w, h); g.setColour (col::brass); g.fillRect (0, 0, 2, h); } const int x = stem ? 22 : 8; const auto hc = juce::Point<float> ((float) x + 12, 21); g.setColour (on ? col::brass : col::line); g.fillPath (hexagon (hc, 13)); if (! on) { g.setColour (col::base); g.fillPath (hexagon (hc, 11.4f)); } draw (g, on ? Icon::stop : Icon::play, { (float) x, 9, 24, 24 }, on ? col::ink : col::text);
    const auto& f = m->info; String name = stem ? m->stem.substring (0, 1).toUpperCase() + m->stem.substring (1) : m->name, d; if (stem) d = "Stem of " + (s.project().media.contains (m->parentId) ? s.project().media.at (m->parentId).name : String ("a removed file")); else { if (m->kind == Media::Kind::video) d << "Video, "; if (m->kind == Media::Kind::recording) d << "Recording, "; d << soundName (f) << ", " << num (f.sampleRate / 1000.0, f.sampleRate % 1000 ? 1 : 0) << " kHz"; if (f.bitDepth) d << ", " << f.bitDepth << "-bit"; else if (f.bitRate) d << ", " << f.bitRate / 1000 << " kbps"; d << (f.channels == 1 ? ", mono" : f.channels == 2 ? ", stereo" : ", " + String (f.channels) + " channels"); } if (s.project().reference == m->id) d = "Reference, " + d; const bool gone = s.lost (*m); if (gone) d = "Missing, right-click to find it";
    const auto len = timeText (m->source.frames, s.project().sampleRate, 0); g.setFont (type()); g.setColour (col::dim); const int lw = textWidth (len, type()) + 4; g.drawText (len, w - lw - 8, 4, lw, 18, Just::centredRight); g.setColour (col::skin); g.drawText (name, x + 32, 4, w - x - 44 - lw, 18, Just::centredLeft, true); g.setColour (gone ? col::red.brighter (0.35f) : col::dim); g.setFont (type (12)); g.drawText (d, x + 32, 21, w - x - 40, 16, Just::centredLeft, true);
}
void MediaPanel::listBoxItemClicked (int i, const juce::MouseEvent& e)
{
    const auto* m = at (i); if (! m) return; const auto id = m->id; const bool stem = m->kind == Media::Kind::stem; if (! e.mods.isPopupMenu()) { if (e.x < (stem ? 48 : 34)) s.preview (id); return; }
    juce::PopupMenu p; auto& S = s; if (S.lost (*m)) { item (p, "Locate this file...", [&S, id] { S.openDialog ("locate", id); }); item (p, "Search a folder for all missing files...", [&S] { S.openDialog ("search", {}); }); p.addSeparator(); } item (p, "Add to timeline at playhead", [&S, id] { S.place (id, S.audio.heard()); }); item (p, "Use as reference", [&S, id] { S.setReference (id); }, true, {}, S.project().reference == id); item (p, "Play it from the keyboard", [&S, id] { const auto& x = S.project().media.at (id); auto e = makeEffect (FxType::sampler); e.impulse = x.source; e.impulsePath = x.originalPath; S.addInstrument (e); }, m->source.frames < 120 * (int64) S.project().sampleRate); item (p, "Separate into stems...", [&S, id] { S.openDialog ("separate", id); }, ! stem); item (p, "Inspect this file...", [&S, path = m->originalPath] { S.openDialog ("inspect", path); }, ! stem && ! S.lost (*m)); item (p, "Export this file...", [&S, id] { S.openDialog ("export", id); }); item (p, "Copy original audio without re-encoding...", [&S, id] { S.openDialog ("extract", id); }, ! stem); item (p, "Show original in folder", [f = juce::File (m->originalPath)] { f.revealToUser(); }); p.addSeparator(); item (p, "Remove from project", [&S, id] { S.removeMedia (id); }, true, {}, false, true); showMenu (p);
}
void MediaPanel::listBoxItemDoubleClicked (int i, const juce::MouseEvent& e) { if (auto* m = at (i); m && e.x > 48) s.place (m->id, s.audio.heard()); }
void MediaPanel::returnKeyPressed (int i) { if (auto* m = at (i)) s.place (m->id, s.audio.heard()); }
} // namespace yosegi
