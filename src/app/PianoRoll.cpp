#include "PianoRoll.h"
#include "Timeline.h"

namespace yosegi
{
using namespace ui; using juce::Colour; using juce::Graphics; using juce::MouseEvent; using juce::Rectangle; using Just = juce::Justification;
constexpr int keyW = 46;
static bool black (int pitch) { return (0b010101001010 >> (((pitch % 12) + 12) % 12)) & 1; }
static const std::pair<const char*, double> grids[] { { "1/4", 1 }, { "1/4 triplet", 2 / 3.0 }, { "1/8", 0.5 }, { "1/8 triplet", 1 / 3.0 }, { "1/16", 0.25 }, { "1/16 triplet", 1 / 6.0 }, { "1/32", 0.125 } };

PianoRoll::PianoRoll (Session& x) : s (x), frames (this, [this] { if (! isShowing()) return; const float px = canvas.x ((double) s.audio.heard()); if (std::abs (px - playhead.x) > 0.3f) { for (float q : { playhead.x, px }) playhead.repaint ((int) q - 2, 0, 5, playhead.getHeight()); playhead.x = px; } })
{
    setTitle ("Notes"); for (auto* c : std::initializer_list<juce::Component*> { &grid, &quantiseButton, &strength, &swing, &velocity, &typing, &keys, &canvas, &playhead }) addAndMakeVisible (c); juce::StringArray n; for (auto& [l, b] : grids) n.add (l); grid.setItems (n); grid.show (4); grid.onChange = [this] { canvas.repaint(); };
    for (auto* r : { &strength, &swing, &velocity }) { r->labelWidth = 62; r->boxWidth = 48; } strength.show (100); swing.show (0); strength.onEdit = [this] (double v, const String&) { strength.show (v); }; swing.onEdit = [this] (double v, const String&) { swing.show (v); }; quantiseButton.onClick = [this] { quantiseChosen(); }; quantiseButton.setTooltip ("Move notes onto the grid (Q)");
    velocity.onEdit = [this] (double v, const String& k) { const auto t = targets(); edit ([&] (Clip& c) { for (int i : t) c.notes[(size_t) i].velocity = (int) v; }, k); }; typing.onColour = col::orange; typing.setTooltip ("Play with the letter keys: A to K are white keys, W to U black ones, Z and X change the octave. Shortcuts pause meanwhile."); typing.onClick = [this] { s.typing = ! s.typing; typing.on (s.typing); }; s.add (this);
}
bool PianoRoll::wanted (const Session& s) { if (! s.clips.empty()) return s.selectedNotes() != nullptr; const auto* t = s.selectedTrack(); return t && playsNotes (*t); }
double PianoRoll::gridBeats() const { return grids[(size_t) std::max (0, grid.index())].second; }
Colour PianoRoll::wood() const { const auto [t, c] = clip() ? s.project().clip (clip()->id) : std::pair<const Track*, const Clip*> (s.selectedTrack(), nullptr); return t ? Colour (t->colour) : col::brass; }
int64 PianoRoll::snapped (double f, bool down) const { if (s.tempo().empty() || (! s.snap && ! down)) return (int64) std::llround (f); const double b = s.tempo().beats (f) / gridBeats(); return (int64) std::llround (s.tempo().frame ((down ? std::floor (b + 1e-6) : std::round (b)) * gridBeats())); }
void PianoRoll::edit (const std::function<void (Clip&)>& f, const String& key) { if (auto* c = clip()) s.editClip (c->id, f, key); }
std::vector<int> PianoRoll::targets() const { std::vector<int> v (chosen.begin(), chosen.end()); if (v.empty()) if (auto* c = clip()) for (int i = 0; i < (int) c->notes.size(); ++i) v.push_back (i); return v; }

void PianoRoll::sessionChanged (int what)
{
    if (what & (projectChange | selectionChange))
    {
        const auto* c = clip(); const auto id = c ? c->id : String(); if (id != shown) { shown = id; chosen.clear(); if (c) reveal(); } if (c) std::erase_if (chosen, [&] (int i) { return i >= (int) c->notes.size(); }); showValues(); repaint();
    }
    if (what & (viewChange | toolChange)) canvas.repaint();
}
void PianoRoll::showValues() { const auto* c = clip(); const auto t = targets(); int sum = 0; for (int i : t) sum += c->notes[(size_t) i].velocity; velocity.show (t.empty() ? 100 : (double) (sum / (int) t.size())); velocity.setEnabled (! t.empty()); quantiseButton.setEnabled (! t.empty()); typing.on (s.typing); }
/** Scrolls so that the notes are in the middle. */
void PianoRoll::reveal() { const auto* c = clip(); if (! c || c->notes.empty()) { scrollTo (60 + canvas.gridHeight() / 2.0 / rowH); return; } int lo = 127, hi = 0; for (auto& n : c->notes) { lo = std::min (lo, n.pitch); hi = std::max (hi, n.pitch); } scrollTo ((lo + hi) / 2.0 + canvas.gridHeight() / 2.0 / rowH); }
void PianoRoll::scrollTo (double t) { top = juce::jlimit (std::min (127.0, (double) canvas.gridHeight() / rowH - 1), 127.0, t); keys.repaint(); canvas.repaint(); }

void PianoRoll::resized()
{
    auto r = getLocalBounds(); auto l = r.removeFromLeft (headWidth); canvas.setBounds (r); playhead.setBounds (r); keys.setBounds (l.removeFromRight (keyW).withTrimmedBottom (Canvas::lane)); l = l.reduced (8, 6); l.removeFromTop (22); const int h = juce::jlimit (22, 28, (l.getHeight() - 20) / 6); auto row = [&] { return l.removeFromTop (h).withSizeKeepingCentre (l.getWidth(), 21); };
    auto a = row(); grid.setBounds (a.removeFromRight (a.getWidth() - 62)); strength.setBounds (row()); swing.setBounds (row()); quantiseButton.setBounds (row()); velocity.setBounds (row()); typing.setBounds (row()); if (clip()) reveal();
}
void PianoRoll::paint (Graphics& g)
{
    g.fillAll (col::base); g.setColour (col::skin); g.setFont (type (13, semibold)); const auto* c = clip(); g.drawText (c ? c->name : "Notes", 10, 5, headWidth - keyW - 14, 18, Just::centredLeft, true); g.setColour (col::dim); g.setFont (type()); g.drawText ("Grid", 8, grid.getY(), 60, grid.getHeight(), Just::centredLeft); g.setFont (type (12)); g.drawText ("Loudness", headWidth - 64, getHeight() - Canvas::lane + 4, 58, 16, Just::centredRight);
}
void PianoRoll::Playhead::paint (Graphics& g) { g.setColour (col::skin); g.fillRect (std::round (x), 0.f, 1.f, (float) getHeight()); }

/* ---------- keys ---------- */
void PianoRoll::Keys::paint (Graphics& g)
{
    g.fillAll (col::edge); const auto bottom = o.canvas.pitchAt ((float) getHeight()); g.setFont (type (11, medium));
    for (int p = std::max (0, bottom - 1); p <= std::min (127, (int) o.top + 1); ++p) { const float y = o.canvas.y (p), h = (float) o.rowH; const bool dark = black (p); g.setColour (p == down ? col::brass : dark ? col::ink : col::skin); g.fillRect (0.f, y, dark ? (float) getWidth() * 0.62f : (float) getWidth() - 1, h - 1); if (p % 12 == 0 && h > 8) { g.setColour (col::ink); g.drawText (noteName (p), 0, (int) y - 1, getWidth() - 4, (int) h + 1, Just::centredRight); } }
}
void PianoRoll::Keys::mouseDrag (const MouseEvent& e) { const int p = juce::jlimit (0, 127, o.canvas.pitchAt ((float) e.y)); if (p == down) return; if (down >= 0) o.s.audio.note (down, 0); down = p; o.s.audio.note (p, juce::jlimit (30, 127, 40 + e.x * 87 / std::max (1, getWidth()))); repaint(); }
void PianoRoll::Keys::mouseUp (const MouseEvent&) { if (down >= 0) o.s.audio.note (down, 0); down = -1; repaint(); }

/* ---------- notes ---------- */
PianoRoll::Canvas::Canvas (PianoRoll& r) : o (r) { setTitle ("Note grid"); setOpaque (true); }
float PianoRoll::Canvas::x (double f) const { return (float) ((f - o.s.view.start) / o.s.view.fpp); }
double PianoRoll::Canvas::frameAt (float px) const { return std::max (0.0, o.s.view.start + px * o.s.view.fpp); }
float PianoRoll::Canvas::y (int p) const { return (float) ((o.top - p) * o.rowH); }
int PianoRoll::Canvas::pitchAt (float py) const { return (int) std::ceil (o.top - py / o.rowH); }

PianoRoll::Canvas::Hit PianoRoll::Canvas::hit (juce::Point<float> p) const
{
    const auto* c = o.clip(); if (! c) return {}; const auto from = (double) o.origin(); const int n = (int) c->notes.size();
    if (p.y >= (float) gridHeight()) { int best = -1; float d = 7; for (int i = 0; i < n; ++i) if (const float q = std::abs (x (from + (double) c->notes[(size_t) i].start) + 3 - p.x) - (o.chosen.contains (i) ? 0.5f : 0); q < d) { d = q; best = i; } return { best < 0 ? Part::none : Part::velocity, best }; }
    const int pitch = pitchAt (p.y); for (int i = n; --i >= 0;) { const auto& q = c->notes[(size_t) i]; if (q.pitch != pitch) continue; const float a = x (from + (double) q.start), b = std::max (a + 4, x (from + (double) (q.start + q.length))); if (p.x < a - 2 || p.x > b + 3) continue; return { b - a > 16 && p.x < a + 5 ? Part::left : p.x > b - (b - a > 16 ? 6.f : 3.f) ? Part::right : Part::body, i }; } return {};
}
void PianoRoll::Canvas::sound (int pitch, int v) { if (sounding == pitch) return; if (sounding >= 0) o.s.audio.note (sounding, 0); sounding = pitch; if (pitch >= 0) o.s.audio.note (pitch, v); }

void PianoRoll::Canvas::paint (Graphics& g)
{
    const auto& s = o.s; const int w = getWidth(), gh = gridHeight(); const float h = (float) o.rowH; g.fillAll (col::well); for (int p = std::max (0, pitchAt ((float) gh) - 1); p <= std::min (127, (int) o.top + 1); ++p) { const float yy = y (p); g.setColour (black (p) ? col::edge : col::well.brighter (0.05f)); g.fillRect (0.f, yy, (float) w, h); if (p % 12 == 0 || p % 12 == 5) { g.setColour (col::line.withAlpha (p % 12 ? 0.35f : 0.8f)); g.fillRect (0.f, yy + h - 1, (float) w, 1.f); } }
    const double from = s.view.start, to = from + w * s.view.fpp; const auto& tempo = s.tempo();
    if (! tempo.empty())
    {
        // Lines of the chosen grid as long as they are not too dense, then beats and bars on top.
        for (auto& part : tempo.all()) { const double step = part.beat * o.gridBeats(); if (step / s.view.fpp < 7) continue; const double a = std::max (from, (double) part.start), end = &part == &tempo.all().back() ? to : std::min (to, (double) (&part + 1)->start); g.setColour (col::line.withAlpha (0.28f)); for (double k = std::ceil ((a - (double) part.start) / step); (double) part.start + k * step < end; ++k) g.fillRect ((int) x ((double) part.start + k * step), 0, 1, getHeight()); }
        tempo.grid (std::max (0.0, from), to, 14 * s.view.fpp, [&] (double f, bool bar) { g.setColour (bar ? col::frame.withAlpha (0.75f) : col::line.withAlpha (0.75f)); g.fillRect ((int) x (f), 0, 1, getHeight()); });
    }
    g.setColour (col::base); g.fillRect (0, gh, w, lane); g.setColour (col::line); g.fillRect (0, gh, w, 1); const auto* c = o.clip();
    if (! c) { g.setColour (col::text); g.setFont (type (13.5f)); g.drawFittedText ("Double-click this track on the timeline to add a clip, then double-click here to add notes. Or press R on the track and record.", getLocalBounds().withTrimmedBottom (lane).reduced (20, 0), Just::centred, 3, 1.f); return; }
    const float a = x ((double) c->start), b = x ((double) c->end()); const Colour wood = o.wood(); const auto from0 = (double) o.origin(); const auto small = type (10.5f, semibold); const auto clipTo = g.getClipBounds().toFloat();
    for (int i = 0; i < (int) c->notes.size(); ++i)
    {
        const auto& n = c->notes[(size_t) i]; const float l = x (from0 + (double) n.start), r = std::max (l + 4, x (from0 + (double) (n.start + n.length))); if (r < clipTo.getX() - 10 || l > clipTo.getRight() + 10) continue; const bool on = o.chosen.contains (i), heard = from0 + (double) n.start >= (double) c->start && from0 + (double) n.start < (double) c->end();
        // Louder notes are lighter, and the bar below says the same again.
        const float loud = (float) n.velocity / 127; Colour fill = wood.interpolatedWith (col::edge, 0.5f * (1 - loud)).interpolatedWith (col::skin, 0.12f * loud); if (! heard) fill = fill.withMultipliedSaturation (0.3f).withAlpha (0.35f);
        if (n.pitch >= pitchAt ((float) gh) - 1) { juce::Graphics::ScopedSaveState st (g); g.reduceClipRegion (0, 0, w, gh); const Rectangle<float> q (l, y (n.pitch) + 0.5f, r - l, h - 1); g.setColour (fill); g.fillRect (q); g.setColour (on ? col::skin : col::edge); g.drawRect (q.expanded (on ? 0.5f : 0), on ? 1.6f : 1.f); if (r - l > 30 && h >= 10) { g.setColour (fill.getPerceivedBrightness() > 0.42f ? col::ink : col::skin); g.setFont (small); g.drawText (noteName (n.pitch), q.withTrimmedLeft (4), Just::centredLeft); } }
        const float vh = loud * (lane - 12); g.setColour (on ? col::skin : fill); g.fillRect (l + 1.5f, (float) getHeight() - 4 - vh, 3.f, vh); g.fillPath (hexagon ({ l + 3, (float) getHeight() - 4 - vh }, 4));
    }
    g.setColour (col::edge.withAlpha (0.55f)); g.fillRect (0.f, 0.f, a, (float) getHeight()); g.fillRect (b, 0.f, (float) w - b, (float) getHeight()); g.setColour (wood); g.fillRect (a - 1, 0.f, 2.f, (float) getHeight()); g.fillRect (b - 1, 0.f, 2.f, (float) getHeight());
    if (c->notes.empty()) { g.setColour (col::text); g.setFont (type (13.5f)); g.drawText ("Double-click to add a note", Rectangle<float>::leftTopRightBottom (std::max (0.f, a), 0, std::min ((float) w, b), (float) gh), Just::centred); }
    if (! box.isEmpty()) { g.setColour (col::skin.withAlpha (0.12f)); g.fillRect (box); g.setColour (col::skin); g.drawRect (box, 1.f); }
}

void PianoRoll::Canvas::create (const MouseEvent& e)
{
    const auto* c = o.clip(); if (! c || e.position.y >= (float) gridHeight()) return; const auto at = o.snapped (frameAt (e.position.x), true); const int pitch = juce::jlimit (0, 127, pitchAt (e.position.y)); const auto& t = o.s.tempo(); const auto cell = t.empty() ? (int64) o.s.project().sampleRate / 4 : (int64) std::llround (t.frame (t.beats ((double) at) + o.gridBeats())) - at; const auto len = o.lastLength > 0 ? o.lastLength : cell; const auto from = o.origin(); const int index = (int) c->notes.size();
    o.edit ([&] (Clip& q) { q.notes.push_back ({ at - from, std::max<int64> (32, len), pitch, 100 }); if (at < q.start) { q.offset -= q.start - at; q.length += q.start - at; q.start = at; } if (at + len > q.end()) { const auto& m = o.s.tempo(); q.length = (m.empty() ? at + len : (int64) std::llround (m.frameOf (m.position ((double) (at + len) - 1).bar + 1))) - q.start; } }); o.chosen = { index }; o.showValues(); repaint(); sound (pitch, 100);
}

void PianoRoll::Canvas::mouseDown (const MouseEvent& e)
{
    o.getParentComponent()->grabKeyboardFocus(); drag = nullptr; moved = false; ++gesture; box = {}; const auto* c = o.clip(); if (! c) return; const auto h = hit (e.position); if (e.mods.isPopupMenu()) { if (h.note >= 0 && ! o.chosen.contains (h.note)) { o.chosen = { h.note }; o.showValues(); repaint(); } menu (e); return; }
    if (h.part == Part::none) { if (e.mods.isCommandDown()) { create (e); return; } const auto before = e.mods.isShiftDown() ? o.chosen : std::set<int>(); o.chosen = before; o.showValues(); repaint(); const auto start = e.position; drag = [this, start, before] (const MouseEvent& m, const String&) { box = Rectangle<float> (start, m.position).constrainedWithin (getLocalBounds().toFloat()); o.chosen = before; const auto from = (double) o.origin(); if (auto* k = o.clip()) for (int i = 0; i < (int) k->notes.size(); ++i) { const auto& n = k->notes[(size_t) i]; if (Rectangle<float>::leftTopRightBottom (x (from + (double) n.start), y (n.pitch), x (from + (double) (n.start + n.length)), y (n.pitch) + (float) o.rowH).intersects (box)) o.chosen.insert (i); } o.showValues(); repaint(); }; return; }
    if (e.mods.isShiftDown()) { if (o.chosen.contains (h.note)) o.chosen.erase (h.note); else o.chosen.insert (h.note); } else if (! o.chosen.contains (h.note)) o.chosen = { h.note }; o.showValues(); repaint(); const auto was = c->notes; const auto lead = was[(size_t) h.note]; const auto from = o.origin(); const auto grab = frameAt (e.position.x); const auto set = o.chosen; if (h.part != Part::velocity) sound (lead.pitch, lead.velocity);
    if (h.part == Part::velocity) drag = [this, was, lead, set, h] (const MouseEvent& m, const String& k) { const int v = juce::jlimit (1, 127, juce::roundToInt (((float) getHeight() - 4 - m.position.y) / (lane - 12) * 127)), by = v - lead.velocity; o.edit ([&] (Clip& q) { q.notes = was; for (int i : set) q.notes[(size_t) i].velocity = juce::jlimit (1, 127, was[(size_t) i].velocity + by); if (set.empty()) q.notes[(size_t) h.note].velocity = v; }, k); };
    else if (h.part == Part::body) drag = [this, was, lead, set, from, grab, y0 = e.position.y] (const MouseEvent& m, const String& k)
    {
        const double want = (double) (from + lead.start) + frameAt (m.position.x) - grab; int64 by = o.snapped (want) - from - lead.start; int up = pitchAt (m.position.y) - pitchAt (y0); for (int i : set) { by = std::max (by, -(from + was[(size_t) i].start)); up = juce::jlimit (-was[(size_t) i].pitch, 127 - was[(size_t) i].pitch, up); } o.edit ([&] (Clip& q) { q.notes = was; for (int i : set) { q.notes[(size_t) i].start += by; q.notes[(size_t) i].pitch += up; } }, k); sound (lead.pitch + up, lead.velocity);
    };
    else drag = [this, was, lead, set, from, right = h.part == Part::right] (const MouseEvent& m, const String& k)
    {
        const auto edge = o.snapped (frameAt (m.position.x)) - from; const int64 by = right ? edge - lead.start - lead.length : edge - lead.start; const int64 least = o.s.project().sampleRate / 100; o.edit ([&] (Clip& q) { q.notes = was; for (int i : set) { auto& n = q.notes[(size_t) i]; if (right) n.length = std::max (least, n.length + by); else { const auto d = std::min (by, n.length - least); n.start += d; n.length -= d; } } }, k); if (right) o.lastLength = std::max (least, lead.length + by);
    };
}
void PianoRoll::Canvas::mouseDrag (const MouseEvent& e) { if (! drag || (! moved && e.getDistanceFromDragStart() < 3)) return; moved = true; const auto f = drag; f (e, "dragnote" + String (gesture)); }
void PianoRoll::Canvas::mouseUp (const MouseEvent&) { drag = nullptr; sound (-1, 0); if (! box.isEmpty()) { box = {}; repaint(); } }
void PianoRoll::Canvas::mouseMove (const MouseEvent& e) { using C = juce::MouseCursor; const auto p = hit (e.position).part; setMouseCursor (p == Part::left || p == Part::right ? C::LeftRightResizeCursor : p == Part::velocity ? C::UpDownResizeCursor : p == Part::body ? C::DraggingHandCursor : C::NormalCursor); }
void PianoRoll::Canvas::mouseDoubleClick (const MouseEvent& e) { if (const auto h = hit (e.position); h.part == Part::none) create (e); else if (h.part != Part::velocity) o.removeChosen(); }
void PianoRoll::Canvas::mouseWheelMove (const MouseEvent& e, const juce::MouseWheelDetails& w)
{
    auto& s = o.s; if (e.mods.isCommandDown()) s.zoom (std::exp (-w.deltaY * 1.1), e.x); else if (e.mods.isAltDown()) { const int p = pitchAt (e.position.y); o.rowH = juce::jlimit (6, 24, o.rowH + (w.deltaY > 0 ? 1 : -1)); o.scrollTo (p + e.position.y / o.rowH); } else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY)) s.setView ({ s.view.start - (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * 500 * s.view.fpp, s.view.fpp }); else o.scrollTo (o.top + w.deltaY * 14);
}
void PianoRoll::Canvas::menu (const MouseEvent& e)
{
    juce::PopupMenu m; const bool any = ! o.chosen.empty(), some = o.clip() && ! o.clip()->notes.empty(); const auto at = e; item (m, "Add note here", [this, at] { create (at); sound (-1, 0); }, e.position.y < (float) gridHeight()); m.addSeparator(); item (m, "Select all", [this] { o.handleKey (juce::KeyPress ('A', juce::ModifierKeys::commandModifier, 0)); }, some, "Ctrl+A"); item (m, "Quantise", [this] { o.quantiseChosen(); }, some, "Q"); item (m, "Up an octave", [this] { o.moveChosen (0, 12, {}); }, any, "Shift+Up"); item (m, "Down an octave", [this] { o.moveChosen (0, -12, {}); }, any, "Shift+Down"); m.addSeparator(); item (m, "Delete", [this] { o.removeChosen(); }, any, "Del", false, true); showMenu (m);
}

/* ---------- edits ---------- */
void PianoRoll::removeChosen() { const auto gone = chosen; chosen.clear(); edit ([&] (Clip& c) { for (auto i = gone.rbegin(); i != gone.rend(); ++i) if (*i < (int) c.notes.size()) c.notes.erase (c.notes.begin() + *i); }); }
void PianoRoll::moveChosen (int64 by, int up, const String& key)
{
    const auto* c = clip(); if (! c || chosen.empty()) return; const auto from = origin(); for (int i : chosen) { const auto& n = c->notes[(size_t) i]; by = std::max (by, -(from + n.start)); up = juce::jlimit (-n.pitch, 127 - n.pitch, up); } edit ([&] (Clip& q) { for (int i : chosen) { q.notes[(size_t) i].start += by; q.notes[(size_t) i].pitch += up; } }, key);
}
void PianoRoll::quantiseChosen() { if (s.tempo().empty()) { s.say ("Set a tempo first, so there is a grid to move to"); return; } const auto t = targets(); if (t.empty()) return; edit ([&] (Clip& c) { quantise (c, t, s.tempo(), gridBeats(), strength.slider.getValue() / 100, swing.slider.getValue() / 100); }); }
bool PianoRoll::handleKey (const juce::KeyPress& k)
{
    const auto* c = clip(); if (! c || ! isVisible()) return false; const int code = k.getKeyCode(); const auto m = k.getModifiers(); auto key = [code] (char x) { return code == x || code == (int) juce::CharacterFunctions::toLowerCase (x); };
    if (m.isCommandDown() && key ('A') && ! c->notes.empty() && (! chosen.empty() || canvas.isMouseOver())) { chosen.clear(); for (int i = 0; i < (int) c->notes.size(); ++i) chosen.insert (i); showValues(); canvas.repaint(); return true; } if (! m.isAnyModifierKeyDown() && key ('Q')) { quantiseChosen(); return true; } if (chosen.empty()) return false;
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { removeChosen(); return true; } if (code == juce::KeyPress::escapeKey) { chosen.clear(); showValues(); canvas.repaint(); return true; } if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey) { moveChosen (0, (code == juce::KeyPress::upKey ? 1 : -1) * (m.isShiftDown() ? 12 : 1), "notekeys"); return true; }
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey) { const auto& t = s.tempo(); const double first = (double) (origin() + c->notes[(size_t) *chosen.begin()].start); const int dir = code == juce::KeyPress::rightKey ? 1 : -1; moveChosen (t.empty() || m.isCommandDown() ? dir * s.project().sampleRate / 1000 : (int64) std::llround (t.frame (t.beats (first) + dir * gridBeats()) - first), 0, "notekeys"); return true; } return false;
}
} // namespace yosegi
