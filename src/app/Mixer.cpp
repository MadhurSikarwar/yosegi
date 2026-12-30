#include "Mixer.h"
#include "Timeline.h"

namespace yosegi
{
using namespace ui; using juce::Graphics; using juce::Colour; using juce::Rectangle; using Just = juce::Justification;

/* ---------- meters ---------- */
void LevelMeter::feed (Meter* m, bool alive)
{
    if (m && m->clipped.exchange (false)) clip = true; bool move = false;
    for (size_t c = 0; c < 2; ++c)
    {
        const float p = m && alive ? (float) gainToDb (m->peak[c].exchange (0)) : -90.f, r = m && alive ? (float) gainToDb (m->rms[c].load()) : -90.f, op = peak[c], orr = rms[c], oh = hold[c]; peak[c] = std::max ({ p, peak[c] - 0.9f, -90.f }); rms[c] = std::max ({ r, rms[c] - 1.4f, -90.f });
        if (peak[c] >= hold[c]) { hold[c] = peak[c]; age[c] = 0; } else if (++age[c] > 100) hold[c] = std::max (-90.f, hold[c] - 0.8f); move |= std::abs (op - peak[c]) + std::abs (orr - rms[c]) + std::abs (oh - hold[c]) > 0.05f;
    } if (move || clip) repaint();
}
void LevelMeter::feed (float l, float r) { Meter m; m.peak[0] = l; m.peak[1] = r; m.rms[0] = l * 0.7f; m.rms[1] = r * 0.7f; m.clipped = std::max (l, r) >= 0.999f; feed (&m, true); }
void LevelMeter::paint (Graphics& g)
{
    const float w = (float) getWidth(), h = (float) getHeight(), top = 9, bar = (w - 2) / 2; auto y = [=] (float db) { return top + (h - top) * (1 - juce::jlimit (0.f, 1.f, (db + 60) / 66)); }; const auto woods = woodsFor (wood); const auto weave = weaveFor (wood);
    for (int c = 0; c < 2; ++c)
    {
        const float x = (float) c * (bar + 2); const auto i = (size_t) c; const Rectangle<float> slot (x, top, bar, h - top); g.setColour (col::edge); g.fillRect (slot); g.setFillType (inlay (g, weave, woods.calm().dimmed (0.94f), 11, { 0, 0 })); g.fillRect (slot); g.setColour (col::edge.withAlpha (0.5f)); g.fillRect (x, y (0), bar, 1.f);
        // The average is solid inlay and the peak a paler continuation. Above -6 dB the wood turns orange, above 0 red.
        auto part = [&] (float to, float strength) { const std::tuple<float, float, Colour> zones[] { { -60.f, -6.f, wood }, { -6.f, 0.f, col::orange }, { 0.f, 6.f, col::red } }; int n = 0; for (auto& [lo, hi, tone] : zones) { if (to > lo) { const float a = y (std::min (to, hi)); const Rectangle<float> r (x, a, bar, y (lo) - a); if (n == 0) { g.setFillType (inlay (g, weave, woods.calm().dimmed (1 - strength), 11, { 0, 0 })); g.fillRect (r); } else { g.setColour (tone.withAlpha (strength)); g.fillRect (r); } } ++n; } }; part (peak[i], 0.5f); part (rms[i], 1.f);
        if (hold[i] > -58) { g.setColour (col::skin); g.fillRect (x, y (hold[i]) - 1, bar, 2.f); }
    } g.setColour (clip ? col::red : col::line); g.fillPath (slant ({ 0, 1, w, 5 }, 3));
}

/* ---------- strips ---------- */
void drawGroup (Graphics& g, int group, juce::Point<float> c) { g.setColour (col::skin); g.fillPath (hexagon (c, 8)); g.setColour (col::ink); g.setFont (type (11, semibold)); g.drawText (String::charToString ((juce::juce_wchar) ('A' + group - 1)), Rectangle<float> (16, 14).withCentre (c), Just::centred); }
Strip::SendRow::SendRow (Session& x, String t, String b) : s (x), track (t), bus (b)
{
    knob.setSpec (-60, 12, 0, 0.5); addAndMakeVisible (knob); knob.onMenu = [this] { juce::PopupMenu m; const auto l = "send:" + bus; item (m, "Automate", [this, l] { s.showLane (track, l); }, true, {}, s.automated (track, l)); showMenu (m); }; knob.onEdit = [this] (double v, const String& k) { s.editTrack (track, [&] (Track& q) { for (auto& e : q.sends) if (e.bus == bus) { e.db = v; return; } q.sends.push_back ({ bus, v, false }); }, k); };
}
void Strip::SendRow::resized() { knob.setBounds (getLocalBounds().removeFromRight (20).withSizeKeepingCentre (20, 20)); }
void Strip::SendRow::paint (Graphics& g) { g.setColour (on ? col::brass : col::faint); g.fillEllipse (2, (float) getHeight() / 2 - 2.5f, 5, 5); g.setColour (on ? col::text : col::dim); g.setFont (type (11.5f)); g.drawText (name + (pre ? " (pre)" : ""), 10, 0, getWidth() - 32, getHeight(), Just::centredLeft, true); }
void Strip::SendRow::mouseUp (const juce::MouseEvent& e)
{
    auto toggle = [this] { s.editTrack (track, [&] (Track& q) { const auto n = q.sends.size(); std::erase_if (q.sends, [&] (auto& x) { return x.bus == bus; }); if (q.sends.size() == n) q.sends.push_back ({ bus, 0, false }); }); }; if (! e.mods.isPopupMenu()) { toggle(); return; }
    juce::PopupMenu m; item (m, on ? "Remove send" : "Add send", toggle); item (m, "Before the fader", [this] { s.editTrack (track, [&] (Track& q) { for (auto& x : q.sends) if (x.bus == bus) x.preFader = ! x.preFader; }); }, on, {}, pre); showMenu (m);
}

Strip::Strip (Session& x, const String& i) : id (i), s (x)
{
    kind = i == "master" ? Track::Kind::master : s.project().track (i)->kind; for (auto* c : std::initializer_list<juce::Component*> { &fader, &db, &meter, &out }) addAndMakeVisible (c); if (kind != Track::Kind::master) for (auto* c : std::initializer_list<juce::Component*> { &pan, &mute, &solo }) addAndMakeVisible (c);
    pan.setSpec (-100, 100, 0, 1); fader.setSpec (-60, 12, 0, 0.1); db.setRange (-60, 12, 1, "dB"); mute.onColour = col::orange; solo.onColour = col::brass; pan.onEdit = [this] (double v, const String& k) { s.editTrack (id, [v] (Track& t) { t.pan = v / 100; }, k); }; fader.onEdit = [this] (double v, const String& k) { s.mixTrack (id, [v] (Track& t) { t.volumeDb = v <= -60 ? -120 : v; }, k); }; db.onValue = [this] (double v) { s.mixTrack (id, [v] (Track& t) { t.volumeDb = v; }); };
    for (auto [c, l] : { std::pair { &pan, "pan" }, { &fader, "volume" } }) c->onMenu = [this, l = l] { if (kind == Track::Kind::master) return; juce::PopupMenu m; item (m, "Automate", [this, l] { s.showLane (id, l); }, true, {}, s.automated (id, l)); showMenu (m); };
    mute.onClick = [this] { s.mixTrack (id, [] (Track& t) { t.mute = ! t.mute; }); }; solo.onClick = [this] { s.mixTrack (id, [] (Track& t) { t.solo = ! t.solo; }); };
    out.onClick = [this]
    {
        s.selectTrack (id); if (kind == Track::Kind::master) return; juce::PopupMenu m; const auto* t = s.project().track (id); item (m, "Master", [this] { s.editTrack (id, [] (Track& q) { q.output.clear(); }); }, true, {}, t->output.isEmpty()); for (auto& b : s.project().tracks) if (b->kind == Track::Kind::bus && b->id != id) item (m, b->name, [this, o = b->id] { s.editTrack (id, [o] (Track& q) { q.output = o; }); }, ! s.project().wouldLoop (id, b->id), {}, t->output == b->id);
        m.addSeparator(); item (m, "New bus", [this] { auto b = makeTrack ("Bus", (int) s.project().tracks.size(), Track::Kind::bus); s.edit ([&] (Project& p) { p.add (b); p.edit (id)->output = b.id; }); }); showMenu (m, &out);
    }; refresh();
}
void Strip::refresh()
{
    const auto* t = s.project().track (id); if (! t) return; name = t->name; colour = kind == Track::Kind::master ? Colour (woodColour (6)) : Colour (t->colour); fader.wood = pan.wood = meter.wood = colour; selected = s.track == id; group = t->group; pan.show (t->pan * 100); fader.show (std::max (-60.0, t->volumeDb)); db.setValue (std::max (-60.0, t->volumeDb)); if (t->volumeDb <= -60 && ! db.isBeingEdited()) db.setText ("Off", juce::dontSendNotification); mute.on (t->mute); solo.on (t->solo);
    const int p = juce::roundToInt (t->pan * 100); panText = p == 0 ? "Centre" : String (std::abs (p)) + (p < 0 ? " L" : " R"); mute.setTitle ("Mute " + name); solo.setTitle ("Solo " + name); fader.setTitle (name + " volume"); db.setTitle (name + " volume in dB"); pan.setTitle (name + " pan"); const auto* o = t->output.isEmpty() ? nullptr : s.project().track (t->output); out.setButtonText (kind == Track::Kind::master ? String ((int) t->effects.size()) + (t->effects.size() == 1 ? " effect" : " effects") : o ? o->name : "Master"); out.setTooltip (kind == Track::Kind::master ? "Show master effects" : "Where this track goes");
    std::vector<const Track*> buses; if (kind != Track::Kind::master) for (auto& b : s.project().tracks) if (b->kind == Track::Kind::bus && b->id != id && ! s.project().wouldLoop (id, b->id)) buses.push_back (b.get()); bool same = (int) buses.size() == sends.size(); for (int i = 0; same && i < sends.size(); ++i) same = sends[i]->bus == buses[(size_t) i]->id; if (! same) { sends.clear(); for (auto* b : buses) addAndMakeVisible (sends.add (new SendRow (s, id, b->id))); resized(); }
    for (int i = 0; i < sends.size(); ++i) { auto& r = *sends[i]; r.name = buses[(size_t) i]->name; r.on = r.pre = false; double v = 0; for (auto& e : t->sends) if (e.bus == r.bus) { r.on = true; r.pre = e.preFader; v = e.db; } r.knob.setVisible (r.on); r.knob.show (v); r.knob.setTitle (name + " send to " + r.name); r.repaint(); } repaint();
}
void Strip::resized()
{
    auto r = getLocalBounds().reduced (7, 0).withTrimmedTop (38).withTrimmedBottom (6); if (kind != Track::Kind::master) { auto a = r.removeFromTop (36); pan.setBounds (a.removeFromLeft (36)); auto c = a.withTrimmedLeft (4).removeFromTop (20); mute.setBounds (c.removeFromLeft (c.getWidth() / 2 - 1)); c.removeFromLeft (2); solo.setBounds (c); r.removeFromTop (4); }
    out.setBounds (r.removeFromTop (21)); r.removeFromTop (4); db.setBounds (r.removeFromBottom (20)); r.removeFromBottom (5); for (auto* q : sends) if (r.getHeight() > 72) { q->setVisible (true); q->setBounds (r.removeFromTop (20)); } else q->setVisible (false); auto m = r.withSizeKeepingCentre (62, r.getHeight()); fader.setBounds (m.removeFromLeft (32)); m.removeFromLeft (6); meter.setBounds (m.removeFromLeft (24));
}
void Strip::paint (Graphics& g)
{
    g.fillAll (selected ? col::raised : col::base); const float w = (float) getWidth(); juce::Path band; band.startNewSubPath (0, 0); band.lineTo (w, 0); band.lineTo (w, 24); band.lineTo (0, 36); band.closeSubPath(); fillInlay (g, band, colour, 26, { 0, 0 }, selected ? 0.f : 0.3f); if (selected) { g.setColour (col::skin); g.fillRect (0.f, 0.f, w, 2.f); }
    const auto plate = Rectangle<float> (7, 7, w - 14, 21); g.setColour (col::edge); g.fillPath (mitre (plate, 7)); g.setColour (selected ? col::skin : col::text); g.setFont (type (13, semibold)); g.drawText (name, plate.reduced (6, 0).withTrimmedLeft (group ? 12.f : 0.f), Just::centred, true); if (group) drawGroup (g, group, { plate.getX() + 13, plate.getCentreY() }); g.setColour (col::edge); g.fillRect (w - 1, 0.f, 1.f, (float) getHeight()); if (kind != Track::Kind::master) { g.setColour (col::dim); g.setFont (type (12)); g.drawText (panText, 47, 61, getWidth() - 52, 15, Just::centredLeft, true); }
}
void Strip::tick()
{
    // An armed track shows what comes in, so the level can be set before recording.
    if (const auto* t = s.project().track (id); t && t->armed) { meter.feed (s.audio.inputLevel (t->input), s.audio.inputLevel (t->input + (t->stereoInput ? 1 : 0))); return; }
    meter.feed (s.audio.engine().meter (id), s.playing() || s.audio.player().monitoring); }

/* ---------- master ---------- */
MasterView::MasterView (Session& x) : s (x)
{
    for (auto* c : std::initializer_list<juce::Component*> { &reset, &mono, &image }) addAndMakeVisible (c); reset.setTooltip ("Start measuring loudness again"); reset.onClick = [this] { s.audio.restartLoudness(); }; setTitle ("Master loudness and spectrum");
    mono.setTooltip ("Listen in mono, to hear what cancels out"); mono.onColour = col::orange; mono.onClick = [this] { s.audio.mono = ! s.audio.mono; mono.on (s.audio.mono); }; image.setTooltip ("Show the stereo image instead of the spectrum"); image.onClick = [this] { image.on (! image.getToggleState()); repaint(); };
}
void MasterView::resized()
{
    auto r = getLocalBounds().reduced (12, 10); figures = r.removeFromBottom (44); reset.setBounds (figures.removeFromRight (58).withSizeKeepingCentre (58, 24)); { auto q = r.removeFromBottom (20); image.setBounds (q.removeFromRight (44).withTrimmedTop (1)); q.removeFromRight (3); mono.setBounds (q.removeFromRight (44).withTrimmedTop (1)); phase = q.withTrimmedRight (8); } r.removeFromBottom (2); scale = r.removeFromBottom (15); graph = r; tris.clear(); field.clear(); const float s0 = 12.5f, h = s0 * std::sqrt (3.f) / 2; rows = std::max (1, (int) ((float) graph.getHeight() / h)); cols = std::max (1, (int) ((float) graph.getWidth() / (s0 / 2)) - 1); const float hh = (float) graph.getHeight() / (float) rows, ww = (float) graph.getWidth() / (float) (cols + 1);
    for (int j = 0; j < rows; ++j) for (int i = 0; i < cols; ++i) { const bool up = ((i + j) & 1) == 0; const float x = (float) graph.getX() + (float) i * ww, y = (float) graph.getBottom() - (float) (j + 1) * hh; juce::Path p; if (up) p.addTriangle (x, y + hh, x + 2 * ww, y + hh, x + ww, y); else p.addTriangle (x, y, x + 2 * ww, y, x + ww, y + hh); const auto c = p.getBounds().getCentre(); p.applyTransform (juce::AffineTransform::scale (0.88f, 0.88f, c.x, up ? y + hh * 0.62f : y + hh * 0.38f)); field.addPath (p); tris.push_back ({ p, i, j, up }); }
}
void MasterView::tick()
{
    if (++count % 2) return; spectrum.update (s.comparing() ? s.audio.referenceTap : s.audio.engine().masterTap, s.playing()); auto& l = s.audio.engine().loudness; auto show = [] (double v) { return std::isfinite (v) && v > -99 ? String (v, 1) : String ("-"); }; if (count % 12 == 0) values = { show (l.momentary), show (l.shortTerm), show (l.integrated()), show (gainToDb (l.truePeak)), l.clipped > 0 ? String (l.clipped.load()) : String() }; repaint();
}
void MasterView::paint (Graphics& g)
{
    g.fillAll (col::base); paintPhase (g); if (image.getToggleState()) { paintImage (g); paintFigures (g); return; } g.setColour (col::line.withAlpha (0.55f)); g.fillPath (field);
    // A mosaic of the spectrum: one column per band, one row per few decibels. Woods run from plum at the bottom to pale at the top.
    const double sr = s.project().sampleRate, k = 20000.0 / 30, floorDb = 84; static const Colour ramp[] { Colour (0xff7a2f52), Colour (0xffb23a35), Colour (0xffd8622b), Colour (0xffecae2e), Colour (0xfffbeccb) }; std::array<juce::Path, 10> lit; juce::Path caps; std::vector<float> level ((size_t) cols), peak ((size_t) cols); for (int i = 0; i < cols; ++i) { const double a = 30 * std::pow (k, (double) i / cols), b = 30 * std::pow (k, (double) (i + 1) / cols); level[(size_t) i] = (float) ((spectrum.band (false, sr, a, b) + floorDb) / floorDb) * (float) rows; peak[(size_t) i] = (float) ((spectrum.band (true, sr, a, b) + floorDb) / floorDb) * (float) rows; }
    for (auto& t : tris) { const float v = level[(size_t) t.col], p = peak[(size_t) t.col]; if ((float) t.row + 0.5f < v) lit[(size_t) (std::min (4, t.row * 5 / rows) * 2 + (t.up ? 0 : 1))].addPath (t.shape); else if (p > 0.6f && t.row == (int) (p - 0.5f)) caps.addPath (t.shape); } for (size_t i = 0; i < 10; ++i) { g.setColour (i & 1 ? ramp[i / 2].darker (0.28f) : ramp[i / 2]); g.fillPath (lit[i]); } g.setColour (col::dim); g.fillPath (caps);
    g.setFont (type (11.5f)); g.setColour (col::dim); for (int hz : { 50, 100, 200, 500, 1000, 2000, 5000, 10000 }) { const int x = scale.getX() + (int) (std::log (hz / 30.0) / std::log (k) * scale.getWidth()); g.fillRect (x, scale.getY() + 1, 1, 3); g.drawText (hz >= 1000 ? String (hz / 1000) + "k" : String (hz), x - 16, scale.getY() + 3, 33, 13, Just::centred); }
    paintFigures (g);
}
void MasterView::paintPhase (Graphics& g)
{
    // Right of the middle is safe; left of it, parts of the mix vanish on a phone or a club system.
    auto r = phase; const float v = s.playing() && ! s.audio.stereo.silent ? s.audio.stereo.correlation.load() : 0.f; shownPhase += (v - shownPhase) * 0.25f; g.setColour (col::dim); g.setFont (type (12)); g.drawText ("Phase", r.removeFromLeft (38), Just::centredLeft); const auto text = r.removeFromRight (36);
    const auto bar = r.toFloat().withSizeKeepingCentre ((float) r.getWidth(), 7); const float mid = bar.getCentreX(), x = mid + shownPhase * (bar.getWidth() / 2 - 3); g.setColour (col::well); g.fillPath (slant (bar, 4)); g.setColour (shownPhase < -0.05f ? col::red : shownPhase < 0.2f ? col::orange : col::green); g.fillRect (Rectangle<float>::leftTopRightBottom (std::min (mid, x), bar.getY(), std::max (mid, x), bar.getBottom())); g.setColour (col::frame); g.fillRect (mid, bar.getY() - 2, 1.f, bar.getHeight() + 4); g.setColour (col::skin); g.fillRect (x - 1.5f, bar.getY() - 2, 3.f, bar.getHeight() + 4);
    g.setColour (shownPhase < -0.05f ? col::red.brighter (0.3f) : col::text); g.drawText ((shownPhase >= 0.005f ? "+" : "") + String (shownPhase, 2), text, Just::centredRight);
}
void MasterView::paintImage (Graphics& g)
{
    // Mono is a vertical line, a wide mix a cloud, and anything lying flat is out of phase.
    const auto area = graph.withBottom (scale.getBottom()).toFloat(); const auto c = area.getCentre(); const float R = std::min (area.getWidth(), area.getHeight()) / 2 - 2; g.setColour (col::well); g.fillPath (hexagon (c, R)); g.setColour (col::line); g.strokePath (hexagon (c, R), juce::PathStrokeType (1)); g.strokePath (hexagon (c, R / 2), juce::PathStrokeType (1)); const float d = R * 0.6f; for (float k : { -1.f, 1.f }) g.drawLine (c.x - d * k, c.y - d, c.x + d * k, c.y + d, 1.f); g.drawLine (c.x, c.y - R, c.x, c.y + R, 1.f);
    g.setColour (col::dim); g.setFont (type (12)); g.drawText ("L", Rectangle<float> (16, 14).withCentre ({ c.x - d - 8, c.y - d - 6 }), Just::centred); g.drawText ("R", Rectangle<float> (16, 14).withCentre ({ c.x + d + 8, c.y - d - 6 }), Just::centred); if (! s.playing()) return;
    constexpr int n = 1536; std::array<float, n> a, b; s.audio.stereo.latest (a.data(), b.data(), n); float top = 0.05f; for (size_t i = 0; i < n; ++i) top = std::max ({ top, std::abs (a[i]), std::abs (b[i]) }); imageScale = std::max (top, imageScale * 0.97f); juce::RectangleList<float> dots;
    for (size_t i = 0; i < n; ++i) { const float l = a[i] / imageScale, r = b[i] / imageScale; dots.addWithoutMerging ({ c.x + (r - l) * 0.5f * R - 0.8f, c.y - (l + r) * 0.5f * R - 0.8f, 1.6f, 1.6f }); } g.setColour (col::brass.withAlpha (0.75f)); g.fillRectList (dots);
}
void MasterView::paintFigures (Graphics& g)
{
    if (values[4].isNotEmpty()) { const auto t = values[4] + " samples clipped"; const auto r = Rectangle<int> (graph.getRight() - textWidth (t, type (12, semibold)) - 18, graph.getY(), textWidth (t, type (12, semibold)) + 18, 19).toFloat(); g.setColour (col::lacquer); g.fillPath (slant (r, 7, true, false)); g.setColour (col::skin); g.setFont (type (12, semibold)); g.drawText (t, r.withTrimmedLeft (6), Just::centred); }
    auto b = figures.withTrimmedRight (6); const char* names[] { "Momentary", "Short", "Integrated", "Peak dBTP" }; const int w = b.getWidth() / 4; for (size_t i = 0; i < 4; ++i) { auto c = b.removeFromLeft (w); g.setColour (col::dim); g.setFont (type (12)); g.drawText (names[i], c.removeFromTop (17), Just::bottomLeft, true); g.setColour (i == 3 && values[3].getFloatValue() > 0 ? col::red.brighter (0.2f) : i == 2 ? col::brass : col::skin); g.setFont (type (21, semibold)); g.drawText (values[i].isEmpty() ? "-" : values[i], c, Just::centredLeft); }
}

/* ---------- mixer ---------- */
Mixer::Mixer (Session& x) : s (x), master (x, "master"), info (x), frames (this, [this] { ++count; if (count % 2 == 0) { for (auto* q : strips) q->tick(); master.tick(); } info.tick(); }) { addAndMakeVisible (view); view.setViewedComponent (&row, false); view.setScrollBarsShown (false, true); addAndMakeVisible (master); addAndMakeVisible (info); s.add (this); layout(); }
void Mixer::sessionChanged (int what) { if (what & (projectChange | selectionChange)) { layout(); for (auto* q : strips) q->refresh(); master.refresh(); } }
void Mixer::layout()
{
    const auto& t = s.project().tracks; bool same = strips.size() == (int) t.size(); for (int i = 0; same && i < strips.size(); ++i) same = strips[i]->id == t[(size_t) i]->id; if (! same) { juce::OwnedArray<Strip> next; for (auto& q : t) { Strip* keep = nullptr; for (int i = 0; i < strips.size(); ++i) if (strips[i]->id == q->id) { keep = strips.removeAndReturn (i); break; } next.add (keep ? keep : new Strip (s, q->id)); row.addAndMakeVisible (next.getLast()); } strips.swapWith (next); }
    constexpr int w = 104; const int bar = strips.size() * w > view.getWidth() ? 10 : 0; row.setSize (std::max (1, strips.size() * w), std::max (1, view.getHeight() - bar)); for (int i = 0; i < strips.size(); ++i) strips[i]->setBounds (i * w, 0, w, row.getHeight());
}
void Mixer::resized() { auto r = getLocalBounds(); info.setBounds (r.removeFromRight (std::min (340, getWidth() / 3))); master.setBounds (r.removeFromRight (112)); view.setBounds (r.withTrimmedRight (3)); layout(); }

/* ---------- transport ---------- */
void PlayButton::paintButton (Graphics& g, bool over, bool down)
{
    const auto c = getLocalBounds().toFloat().getCentre(); const float R = (float) std::min (getWidth(), getHeight()) / 2 - 1; const bool on = getToggleState(); g.setColour (hasKeyboardFocus (false) ? col::brass : col::edge); g.fillPath (hexagon (c, R + 1)); constexpr float third = juce::MathConstants<float>::pi / 3;
    for (int i = 0; i < 6; ++i) { juce::Path p; p.startNewSubPath (c); p.lineTo (c.getPointOnCircumference (R, third * (float) i)); p.lineTo (c.getPointOnCircumference (R, third * (float) (i + 1))); p.closeSubPath(); const auto m = p.getBounds().getCentre(); p.applyTransform (juce::AffineTransform::scale (0.91f, 0.91f, m.x, m.y)); Colour f = i & 1 ? col::lacquer : col::red; if (on) f = petal >= 0 && i * petals / 6 == petal ? col::brass : f.interpolatedWith (col::edge, 0.45f); else if (over) f = f.brighter (0.15f); g.setColour (down ? f.darker (0.3f) : f); g.fillPath (p); }
    g.setColour (col::edge); g.fillPath (hexagon (c, R * 0.6f)); draw (g, icon, Rectangle<float> (30, 30).withCentre (c), col::skin);
}

Transport::Transport (Session& x) : s (x), frames (this, [this] { tick(); })
{
    for (auto* c : std::initializer_list<juce::Component*> { &playButton, &start, &record, &options, &loop, &click, &tap, &beatOne, &compare, &bpm, &bar }) addAndMakeVisible (c); start.onClick = [this] { s.seek (0); }; playButton.onClick = [this] { s.togglePlay(); }; record.onClick = [this] { s.toggleRecord(); }; record.onColour = col::lacquer; options.onClick = [this]
    {
        juce::PopupMenu m; const char* names[] { "No count-in", "Count in one bar", "Count in two bars" }; for (int i = 0; i < 3; ++i) item (m, names[i], [this, i] { s.countBars = i; s.savePrefs(); s.notify (playChange); }, true, {}, s.countBars == i); m.addSeparator();
        item (m, "Record only the time selection", [this] { s.punch = ! s.punch; s.notify (playChange); }, true, {}, s.punch); item (m, "Loop, and keep every pass as a take", [this] { s.toggleLoop(); }, s.range || s.project().loopEnd > s.project().loopStart, "L", s.project().loop); showMenu (m, &options);
    }; loop.onClick = [this] { s.toggleLoop(); }; click.onClick = [this] { s.audio.metronome = ! s.audio.metronome; sessionChanged (playChange); if (s.audio.metronome && s.project().bpm <= 0) s.say ("Set a tempo to hear the metronome"); };
    compare.onPick = [this] (int i) { if (i == 2) s.compareReference (! s.comparing()); else s.setOriginal (i == 0); }; compare.buttons[0]->setTooltip ("Hear the recordings before effects (A)"); compare.buttons[1]->setTooltip ("Hear the mix"); compare.buttons[2]->setTooltip ("Hear the reference song at the loudness of your mix (Shift+A)"); bpm.setTitle ("Tempo"); bpm.setRange (0, 400, 2, "BPM"); bpm.forNothing = "not set"; bpm.onValue = [this] (double v) { s.setTempoHere (v, (int) barValue); }; bpm.setTooltip ("Tempo at the playhead"); bar.setTitle ("Beats in a bar"); bar.setRange (1, 32, 0, "/ bar"); bar.onValue = [this] (double v) { s.setTempoHere (bpmValue, (int) v); };
    tap.setTooltip ("Tap along to set the tempo (T)"); tap.onClick = [this] { s.tapTempo(); }; beatOne.setTooltip ("Put the first beat of a bar at the playhead"); beatOne.onClick = [this] { s.edit ([f = s.audio.heard()] (Project& p) { p.beatOffset = f; }); }; s.add (this); sessionChanged (everything);
}
void Transport::sessionChanged (int what) { if (! (what & (projectChange | playChange | viewChange | selectionChange))) return; const auto& p = s.project(); const bool busy = s.playing() || s.counting(); playButton.icon = busy ? Icon::pause : Icon::play; playButton.on (busy); playButton.repaint(); record.on (s.audio.recording()); loop.on (p.loop); click.on (s.audio.metronome); compare.show (s.comparing() ? 2 : s.original() ? 0 : 1); showTempo(); repaint (info); }
void Transport::showTempo() { const auto& p = s.project(); const auto& m = s.tempo(); bpmValue = m.empty() ? p.bpm : m.at ((double) s.audio.heard()).bpm; barValue = m.empty() ? p.beatsPerBar : m.at ((double) s.audio.heard()).perBar; bpm.setValue (bpmValue); bar.setValue (barValue); }
void Transport::tick() { const auto f = s.audio.heard(); const auto& p = s.project(); auto t = timeText (f, p.sampleRate); String b; const auto& m = s.tempo(); if (! m.empty()) { if (const auto k = m.position ((double) f); k.bar >= 0) b << k.bar + 1 << "." << k.beat + 1; if (const auto& q = m.at ((double) f); q.bpm != bpmValue || q.perBar != (int) barValue) showTempo(); } if (const int left = s.audio.beatsLeft()) b = "-" + String (left); { const int of = m.empty() ? 6 : std::min (6, m.at ((double) f).perBar), at = m.empty() ? (int) (f / p.sampleRate % 6) : m.position ((double) f).beat % of; playButton.setPetal (s.playing() ? at : -1, of); } if (t != time || b != position) { time = t; position = b; repaint (clock); repaint (barText); } }
void Transport::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (12).withTrimmedRight (12); auto put = [&r] (juce::Component& c, int w, int h = 28) { c.setBounds (r.removeFromLeft (w).withSizeKeepingCentre (w, h)); r.removeFromLeft (5); }; put (playButton, 54, 54); r.removeFromLeft (3); put (start, 30); record.setBounds (r.removeFromLeft (30).withSizeKeepingCentre (30, 28)); options.setBounds (r.removeFromLeft (20).withSizeKeepingCentre (18, 26)); r.removeFromLeft (3); put (loop, 30); put (click, 30); r.removeFromLeft (6); clock = r.removeFromLeft (172); barText = r.removeFromLeft (52); r.removeFromLeft (4); put (compare, 248, 26); r.removeFromLeft (8); tempoText = r.removeFromLeft (44); put (bpm, 84, 23); put (bar, 58, 23); put (tap, 40, 25); beatOne.setVisible (r.getWidth() > 84); if (beatOne.isVisible()) put (beatOne, 78, 25); info = r;
}
void Transport::paint (Graphics& g)
{
    g.fillAll (col::raised); g.setColour (col::edge); g.fillRect (0, getHeight() - 1, getWidth(), 1); const auto main = time.upToFirstOccurrenceOf (".", false, false), rest = time.fromFirstOccurrenceOf (".", true, false); const float y = (float) clock.getCentreY() - 15; const Colour lit = s.audio.recording() ? col::red.brighter (0.15f) : col::skin; const float w = drawFigures (g, main, { (float) clock.getX(), y }, 30, lit, col::base); drawFigures (g, rest, { (float) clock.getX() + w + 1, y + 11 }, 19, s.audio.recording() ? lit : col::brass, col::base);
    g.setColour (col::text); g.setFont (type (17, medium)); g.drawText (position, barText, Just::centredLeft); g.setColour (col::dim); g.setFont (type()); g.drawText ("Tempo", tempoText, Just::centredLeft);
    const auto& p = s.project(); const String rate = num (p.sampleRate / 1000.0, p.sampleRate % 1000 ? 1 : 0) + " kHz"; String t = rate; if (s.range) t = timeText (s.range->start, p.sampleRate) + " to " + timeText (s.range->end, p.sampleRate) + ", " + String ((double) (s.range->end - s.range->start) / p.sampleRate, 3) + " s    " + t; if (s.comparing()) t = "Reference " + String (s.referenceDb > 0 ? "+" : "") + String (s.referenceDb, 1) + " dB    " + t; if (s.punch) t = String (s.range ? "Records only the selection    " : "Punch-in is on, select a time    ") + t; if (s.countBars > 0) t = "Count-in " + String (s.countBars) + (s.countBars == 1 ? " bar    " : " bars    ") + t; if (textWidth (t, type()) > info.getWidth()) t = t.dropLastCharacters (rate.length()).trimEnd(); /* the one that can be done without comes last */ g.drawText (t, info, Just::centredRight, true);
}
} // namespace yosegi
