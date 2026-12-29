#include "Timeline.h"
#include "Help.h"
#include "Mixer.h"

namespace yosegi
{
using namespace ui;
using juce::Colour; using juce::Graphics; using juce::MouseEvent; using juce::Rectangle; using juce::Point;
using Just = juce::Justification;

/** The name of an entry, and in a second line what it is for. Look draws the two. */
static String explained (const String& label, const String& what)
{
    const auto t = what.isNotEmpty() ? help::keys (what) : help::of (label); if (t.isEmpty()) help::unexplained().addIfNotAlreadyThere (label); return t.isEmpty() || ! help::inMenus() ? label : label + "\n" + t;
}
void item (juce::PopupMenu& m, const String& label, std::function<void()> action, bool enabled, const String& key, bool ticked, bool danger, const String& what)
{
    juce::PopupMenu::Item i (explained (label, what)); i.itemID = m.getNumItems() + 1; i.action = std::move (action); i.isEnabled = enabled; i.isTicked = ticked; i.shortcutKeyDescription = help::keys (key); if (danger) i.colour = Colour (0xffea8a77); m.addItem (std::move (i));
}
void submenu (juce::PopupMenu& m, const String& label, const juce::PopupMenu& inside, bool enabled) { m.addSubMenu (explained (label, {}), inside, enabled); }
void showMenu (juce::PopupMenu m, juce::Component* at) { auto o = juce::PopupMenu::Options().withStandardItemHeight (25); m.showMenuAsync (at ? o.withTargetComponent (at) : o.withMousePosition()); }

juce::PopupMenu instrumentMenu (Session& s, std::function<void (Effect)> use)
{
    if (! use) use = [&s] (Effect e) { s.addInstrument (std::move (e)); }; juce::PopupMenu m; const auto& sounds = spec (FxType::synth).params[0].options; for (int i = 0; i < (int) sounds.size(); ++i) item (m, sounds[(size_t) i], [use, i] { use (makeEffect (FxType::synth, { { "sound", i } })); }); item (m, "Sampler", [use] { use (makeEffect (FxType::sampler)); }); m.addSeparator();
    std::map<String, juce::PopupMenu> makers; for (auto& d : s.plugins.known.getTypes()) if (d.isInstrument) item (makers[d.manufacturerName.isEmpty() ? String ("Other") : d.manufacturerName], d.name, [use, d] { use (Plugins::effectFor (d)); }); for (auto& [n, p] : makers) submenu (m, n, p); item (m, makers.empty() ? "Find VST3 instruments" : "Look for more", [&s] { s.findPlugins(); }); return m;
}

juce::PopupMenu selectionMenu (Session& s)
{
    juce::PopupMenu m; item (m, "Play it", [&s] { s.play(); }, true, "Space"); m.addSeparator(); item (m, "Cut", [&s] { s.copyClips(); s.deleteSelection(); }, true, "Ctrl+X"); item (m, "Copy", [&s] { s.copyClips(); }, true, "Ctrl+C"); item (m, "Paste over it", [&s] { s.pasteClips (false); }, true, "Ctrl+V"); item (m, "Duplicate", [&s] { s.duplicateClips(); }, true, "Ctrl+D"); item (m, "Delete", [&s] { s.deleteSelection(); }, true, "Del", false, true); item (m, "Delete and close the gap", [&s] { s.rippleDelete(); }, true, "Shift+Del", false, true); m.addSeparator();
    { juce::PopupMenu v; for (int db : { 6, 3, 1, -1, -3, -6, -12 }) item (v, (db > 0 ? "+" : "") + String (db) + " dB", [&s, db] { s.volumeSelected (db); }); v.addSeparator(); item (v, "Loudest moment to -1 dB", [&s] { s.normaliseSelected (-1); }); submenu (m, "Volume", v); } item (m, "Fade in", [&s] { s.fadeSelected (true); }); item (m, "Fade out", [&s] { s.fadeSelected (false); }); item (m, "Reverse", [&s] { s.reverseSelected(); }); m.addSeparator(); item (m, "Effects on it...", [&s] { s.effectsOnSelected(); }); item (m, "Remove silence...", [&s] { s.startSlicing (Slicing::silence); }); item (m, "Split at strokes...", [&s] { s.startSlicing (Slicing::strokes); }); item (m, "Make it a clip of its own", [&s] { s.isolateSelected(); }); item (m, "Export this stretch of the mix...", [&s] { s.openDialog ("export", "range"); }); item (m, "Zoom to it", [&s] { s.zoomToRange(); }, true, "Z"); return m;
}

static float laneY (double v, const LaneInfo& i, int y, int h) { return (float) (y + 7 + (1 - juce::jlimit (0.0, 1.0, i.position (v))) * (h - 14)); }

/** Every curve a track can have. Curves that exist are ticked. */
static juce::PopupMenu laneMenu (Session& s, const String& id)
{
    juce::PopupMenu m; const auto* t = s.project().track (id); if (! t) return m; const auto it = s.lanes.find (id); const String shown = it == s.lanes.end() ? String() : it->second;
    auto add = [&] (juce::PopupMenu& to, const String& lane, const String& label) { item (to, label, [&s, id, lane, shown] { s.showLane (id, lane == shown ? String() : lane); }, true, {}, automated (*t, lane)); }; std::map<String, juce::PopupMenu> effects, bands; std::vector<String> order;
    for (auto& lane : possibleLanes (s.project(), *t))
    {
        const auto info = s.lane (id, lane); if (! info) continue; const auto [fx, what] = effectLane (lane); if (fx.isEmpty()) { add (m, lane, info->label); continue; } if (! effects.contains (fx)) order.push_back (fx);
        const auto rest = info->label.fromFirstOccurrenceOf (": ", false, false); add (what.startsWith ("band") ? bands[fx] : effects[fx], lane, rest.substring (0, 1).toUpperCase() + rest.substring (1));
    }
    if (! order.empty()) m.addSeparator();
    for (auto& fx : order)
    {
        auto& sub = effects[fx]; if (bands.contains (fx)) submenu (sub, "Bands", bands[fx]); const auto name = s.lane (id, "fx:" + fx + ":on")->label.upToLastOccurrenceOf (": ", false, false);
        if (auto* p = s.audio.engine().processor (fx); p && p->paramCount() > 0) { sub.addSeparator(); constexpr int page = 28; const int n = std::min (p->paramCount(), 2000); for (int a = 0; a < n; a += page) { juce::PopupMenu q; for (int i = a; i < std::min (n, a + page); ++i) add (n > page ? q : sub, "fx:" + fx + ":p" + String (i), p->paramName (i)); if (n > page) submenu (sub, p->paramName (a) + " to " + p->paramName (std::min (n, a + page) - 1), q); } }
        submenu (m, name, sub);
    }
    if (shown.isNotEmpty()) { m.addSeparator(); item (m, "Clear this curve", [&s, id, shown] { s.clearLane (id, shown); }, automated (*t, shown), {}, false, true); item (m, "Hide", [&s, id] { s.showLane (id, {}); }); } return m;
}

TimelineCanvas::TimelineCanvas (Session& x) : s (x) { setTitle ("Timeline"); setBufferedToImage (true); setOpaque (true); }
int TimelineCanvas::contentHeight() const { int h = 0; for (auto& t : s.project().tracks) h += t->height; return h; }
void TimelineCanvas::resized() { s.viewWidth = std::max (50, getWidth()); }

/* ---------- the volume line of a clip ---------- */
/** Height of a level. 0 dB lies near the top, away from the middle of the clip where sound is selected, and silence at the bottom. */
double TimelineCanvas::linePos (double db) { return db >= 0 ? 0.86 + 0.14 * std::min (1.0, db / 12) : db <= -59.95 ? 0 : 0.86 * std::pow (10.0, db / 36); }
static double lineDb (double pos) { return pos >= 0.86 ? std::min (12.0, (pos - 0.86) / 0.14 * 12) : pos < 0.02 ? -60 : std::max (-60.0, 36 * std::log10 (pos / 0.86)); }
/** The line is there for chosen clips, where it has room and no other curve is shown. */
bool TimelineCanvas::hasLine (const Track& t, const Clip& c) const { return ! s.slicing && ! c.midi && t.height >= 56 && s.selected (c.id) && ! s.lanes.contains (t.id); }
float TimelineCanvas::lineY (double db, int y, int h) const { return (float) (y + bar + 4 + (1 - linePos (db)) * (h - bar - 10)); }
double TimelineCanvas::lineAt (float py, int y, int h) const { return lineDb (1 - (py - (float) (y + bar + 4)) / (float) (h - bar - 10)); }

/* ---------- finding things under the pointer ---------- */
TimelineCanvas::Hit TimelineCanvas::hit (Point<int> p) const
{
    const auto& pr = s.project(); if (p.y < ruler) return { Part::ruler };
    if (p.y < top) { for (auto m = pr.markers.rbegin(); m != pr.markers.rend(); ++m) if (std::abs (x ((double) m->frame) - p.x) < 6) return { Part::marker, {}, {}, m->id }; for (int i = (int) pr.tempos.size(); --i >= 0;) if (const double d = p.x - x ((double) pr.tempos[(size_t) i].frame); d > -5 && d < 34) return { Part::tempo, {}, {}, {}, i }; return { Part::marks }; }
    int y = top - scroll; for (auto& t : pr.tracks)
    {
        const int h = t->height; if (p.y >= y + h) { y += h; continue; }
        if (s.range && ! s.lanes.contains (t->id) && (s.rangeTracks.empty() || s.rangeTracks.contains (t->id)) && p.y > y + bar) for (int e = 0; e < 2; ++e) if (std::abs (x ((double) (e ? s.range->end : s.range->start)) - p.x) < 4) return { e ? Part::rangeEnd : Part::rangeStart, t->id, {}, {}, -1, y };
        if (auto l = s.lanes.find (t->id); l != s.lanes.end()) if (const auto info = s.lane (t->id, l->second)) { const auto& pts = lanePoints (*t, l->second); int at = -1; for (int i = 0; i < (int) pts.size(); ++i) if (std::hypot (x ((double) pts[(size_t) i].frame) - p.x, laneY (pts[(size_t) i].value, *info, y, h) - (float) p.y) < 8) at = i; return { Part::point, t->id, {}, {}, at, y }; }
        for (auto c = t->clips.rbegin(); c != t->clips.rend(); ++c)
        {
            const double a = x ((double) c->start), b = x ((double) c->end()); if (p.x < a - 3 || p.x > b + 3) continue; Part part = Part::clip;
            if (c->midi) { if (b - a > 20) part = p.x < a + 7 ? Part::left : p.x > b - 7 ? Part::right : Part::clip; } else if (b - a > 36) { const double in = a + (double) c->fadeIn / s.view.fpp, out = b - (double) c->fadeOut / s.view.fpp; if (p.y < y + 16 && (std::abs (p.x - in) < 7 || (p.x < a + 9 && ! c->fadeIn))) part = Part::fadeIn; else if (p.y < y + 16 && (std::abs (p.x - out) < 7 || (p.x > b - 9 && ! c->fadeOut))) part = Part::fadeOut; else if (p.x < a + 7) part = Part::left; else if (p.x > b - 7) part = Part::right; }
            if (part == Part::clip && p.y < y + bar) part = Part::header;
            if (part == Part::clip && hasLine (*t, *c))
            {
                const double origin = (double) (c->start - c->offset); for (int i = 0; i < (int) c->level.size(); ++i) if (std::hypot (x (origin + (double) c->level[(size_t) i].frame) - p.x, lineY (c->gainDb + c->level[(size_t) i].value, y, h) - (float) p.y) < 7) return { Part::linePoint, t->id, c->id, {}, i, y };
                if (std::abs (lineY (c->gainDb + (c->level.empty() ? 0 : curveAt (c->level, (int64) (frameAt (p.x) - origin))), y, h) - (float) p.y) < 4.f) return { Part::line, t->id, c->id, {}, -1, y };
            } return { part, t->id, c->id, {}, -1, y };
        }
        return { Part::lane, t->id, {}, {}, -1, y };
    }
    return {};
}
std::vector<int64> TimelineCanvas::targets (const std::set<String>& skip) const { const auto& p = s.project(); std::vector<int64> v { 0, s.audio.heard(), p.loopStart, p.loopEnd }; for (auto& m : p.markers) v.push_back (m.frame); for (auto& t : p.tracks) for (auto& c : t->clips) if (! skip.contains (c.id)) { v.push_back (c.start); v.push_back (c.end()); } return v; }
int64 TimelineCanvas::snapped (double f, const std::vector<int64>& t) const
{
    if (! s.snap) return (int64) std::llround (f); double best = f, near = 8 * s.view.fpp; auto test = [&] (double q) { if (std::abs (q - f) < near) { near = std::abs (q - f); best = q; } }; for (auto q : t) test ((double) q);
    if (! s.tempo().empty()) test (s.tempo().nearest (f, 14 * s.view.fpp, 160 * s.view.fpp)); return (int64) std::llround (best);
}

/* ---------- painting ---------- */
/** Seconds between ruler labels so that they sit about 90 pixels apart. */
static double tickStep (double secPerPx) { const double want = secPerPx * 90; if (want > 40) { for (double v : { 60., 120., 300., 600., 1800., 3600. }) if (v >= want) return v; return 7200; } const double p = std::pow (10, std::floor (std::log10 (want))); for (double m : { 1., 2., 5., 10. }) if (m * p >= want) return m * p; return p * 10; }

void TimelineCanvas::paintClip (Graphics& g, const Track& t, const Clip& c, int y, int h, int64 lap, bool second)
{
    const auto& v = s.view; const double a = x ((double) c.start), b = x ((double) c.end()); if (b < 0 || a > getWidth()) return; const bool sel = s.selected (c.id); Colour tone (t.colour); if (t.mute) tone = tone.withMultipliedSaturation (0.2f).interpolatedWith (col::ink, 0.45f); const float l = (float) std::max (a, -4.0), r = (float) std::min (b, getWidth() + 4.0), Y = (float) y + 1, H = (float) h - 3; const Rectangle<float> box (l, Y, std::max (1.f, r - l), H); const bool narrow = b - a < 8; if (second && ! narrow) return; // no room for a name or handles, which matters when there are thousands
    juce::Graphics::ScopedSaveState state (g); g.reduceClipRegion (box.getSmallestIntegerContainer()); if (! second) { const float seam = juce::jlimit (l, std::max (l, r), (float) x ((double) lap)); g.setColour (tone.interpolatedWith (col::edge, sel ? 0.78f : 0.84f)); g.fillRect (box.withLeft (seam)); if (seam > l) { g.setOpacity (0.45f); g.fillRect (box.withRight (seam)); } } const float body = Y + 17; const bool stereo = c.source.channels == 2 && H > 74; const int lanes = stereo ? 2 : 1; const float bh = (H - 19) / (float) lanes; const auto peaks = s.peaks (c.source);
    if (narrow && ! second) { g.setColour (tone.interpolatedWith (col::edge, 0.35f)); g.fillRect (box.withHeight (16)); g.setColour (sel ? col::skin : col::edge); if (sel) { g.fillRect (box.withHeight (2)); g.fillRect (box.withTop (Y + H - 2)); } if (b - a >= 2) g.fillRect ((float) a, Y, 1.f, H); return; }
    if (c.midi) { paintNotes (g, t, c, box, body); } else {
    // The waveform is cut out of the track's own inlay, in woods close enough in tone for its outline to stay clear.
    juce::Path wave; g.setColour (tone.withAlpha (0.5f)); for (int q = 0; q < lanes; ++q) g.fillRect (l, body + bh * ((float) q + 0.5f), r - l, 1.f); auto cutOut = [&] (const juce::Path& p) { auto weave = Colour (t.colour); g.setFillType (inlay (g, weaveFor (weave), woodsFor (tone).calm(), 30, { (float) a, Y })); g.fillPath (p); g.setColour (tone.interpolatedWith (col::skin, 0.3f)); }; g.setColour (tone.interpolatedWith (col::skin, 0.3f));
    // Only where there is room for words. Whether the recording is there is asked of the disk, and there may be thousands of clips.
    if (! peaks) { if (box.getWidth() > 60) { g.setColour (col::text); g.setFont (type (12)); g.drawText (present (c.source) ? "Drawing waveform..." : "Audio missing", box.reduced (8, 0).withTrimmedTop (14), Just::centredLeft); } }
    else for (int q = 0; q < lanes; ++q)
    {
        const float mid = body + bh * ((float) q + 0.5f), lim = bh / 2 - 1; const double amp = lim * dbToGain (c.gainDb + s.tall); auto clipY = [&] (double val) { return mid - (float) juce::jlimit ((double) -lim, (double) lim, val * amp); }; juce::Path p;
        const auto f = v.fpp < Peaks::factors[0] * 2 ? PcmFile::open (c.source) : nullptr;
        if (v.fpp < 3)
        {
            // Close up, the line runs through every sample.
            if (! f) break; const int64 f0 = std::max<int64> (0, (int64) (v.start - (double) c.start)), f1 = std::min (c.length - 1, (int64) (v.start + getWidth() * v.fpp - (double) c.start) + 1); std::vector<float> L, R; const int n = (int) std::max<int64> (0, f1 - f0 + 1); L.resize ((size_t) n); R.resize ((size_t) n); if (n) f->read (c.offset + f0, n, L.data(), R.data()); juce::RectangleList<float> dots;
            for (int i = 0; i < n; ++i) { const float px = (float) x ((double) (c.start + f0 + i)), py = clipY ((q ? R : L)[(size_t) i] * fadeGain (c, f0 + i) * lineGain (c, f0 + i)); if (i) p.lineTo (px, py); else p.startNewSubPath (px, py); if (v.fpp < 0.16) dots.addWithoutMerging ({ px - 2, py - 2, 4, 4 }); } g.strokePath (p, juce::PathStrokeType (1.2f)); g.fillRectList (dots);
        }
        else
        {
            const auto clip = g.getClipBounds(); const int x0 = std::max ((int) l, clip.getX() - 1), x1 = std::min ((int) std::ceil (r), clip.getRight() + 1); if (x1 <= x0) continue; std::vector<Point<float>> under; const float fine = 1 / juce::jlimit (1.f, 3.f, (float) g.getInternalContext().getPhysicalPixelScaleFactor()); const double wide = v.fpp * fine; const int columns = (int) std::ceil ((float) (x1 - x0) / fine); under.reserve ((size_t) columns); const bool fades = c.fadeIn || c.fadeOut; bool first = true;
            for (int k = 0; k < columns; ++k) // one column for each pixel of the screen
            {
                const float px = (float) x0 + (float) k * fine; const double at = v.start + px * v.fpp - (double) c.start; if (at + wide < 0 || at >= (double) c.length) continue; const double f0 = std::max (0.0, at), f2 = std::min ((double) c.length, at + wide); auto [lo, hi] = peaks->exact (f.get(), std::min (q, peaks->channels - 1), (double) c.offset + f0, (double) c.offset + f2);
                if (lanes == 1 && peaks->channels == 2) { const auto o = peaks->exact (f.get(), 1, (double) c.offset + f0, (double) c.offset + f2); lo = std::min (lo, o.first); hi = std::max (hi, o.second); } const double e = (fades ? fadeGain (c, (int64) f0) : 1) * lineGain (c, (int64) f0); float yt = clipY (hi * e), yb = clipY (lo * e); if (yb - yt < 1) { yt -= 0.5f; yb += 0.5f; } if (narrow) { g.fillRect (px, yt, fine, yb - yt); continue; } /* an outline this thin would vanish */ if (first) p.startNewSubPath (px, yt); else p.lineTo (px, yt); first = false; under.push_back ({ px, yb });
            }
            for (size_t i = under.size(); i-- > 0;) p.lineTo (under[i]); if (! first) { p.closeSubPath(); cutOut (p); }
        }
    }
    if (! c.edits.empty()) if (auto m = s.project().media.find (c.mediaId); m != s.project().media.end()) { g.setColour (col::brass); for (auto& e : c.edits) { const double q = x (fromMedia (c, m->second.source.frames, (double) e.start)), w = x (fromMedia (c, m->second.source.frames, (double) e.end)); g.fillRect ((float) std::min (q, w), Y + H - 3, (float) std::max (2.0, std::abs (w - q)), 2.f); } }
    for (int side = 0; side < 2; ++side)
    {
        const int64 len = side ? c.fadeOut : c.fadeIn; const double w = (double) len / v.fpp, edge = side ? b : a; const float dir = side ? -1.f : 1.f;
        if (w > 1) { juce::Path p; p.startNewSubPath ((float) edge, Y + H); for (int i = 0; i <= 20; ++i) { const double u = i / 20.0; const auto f = side ? c.length - 1 - (int64) (u * (double) len) : (int64) (u * (double) len); p.lineTo ((float) (edge + dir * u * w), Y + H - (H - 1) * (float) fadeGain (c, std::clamp<int64> (f, 0, c.length - 1))); } g.setColour (col::skin.withAlpha (0.85f)); g.strokePath (p, juce::PathStrokeType (1.2f)); p.lineTo ((float) edge, Y); p.closeSubPath(); g.setColour (col::edge.withAlpha (0.4f)); g.fillPath (p); }
    } }
    if (const auto* z = s.slicing ? s.slicing->over (c) : nullptr; z && z->map)
    {
        const float top = Y + 17, tall = H - 18; const int64 first = z->start; auto at = [&] (int64 f) { return (float) x ((double) (first + f)); }; const bool part = z->length < c.length; const float pl = std::max (l, at (0)), pr = std::min (r, at (z->length)); // only the selected part of a clip may be meant
        if (s.slicing->mode == Slicing::silence)
        {
            if (part) { g.setColour (col::skin); for (float px : { at (0), at (z->length) }) if (px >= l && px <= r) g.fillRect (px - 0.5f, top, 1.f, tall); }
            for (int q = 0; q < lanes; ++q) for (float dir : { -1.f, 1.f }) { const float my = body + bh * ((float) q + 0.5f) + dir * std::min (bh / 2 - 1, (bh / 2 - 1) * (float) dbToGain (s.slicing->threshold + s.tall)); g.setColour (col::skin.withAlpha (0.75f)); const float dash[] { 4, 4 }; if (pr > pl) g.drawDashedLine ({ pl, my, pr, my }, dash, 2, 1.f); }
            int64 from = 0; auto gone = [&] (int64 a0, int64 b0) { const float p0 = std::max (l, at (a0)), p1 = std::min (r, at (b0)); if (b0 <= a0 || p1 < l || p0 > r) return; g.setColour (col::edge.withAlpha (0.82f)); g.fillRect (p0, top, p1 - p0, tall); g.setColour (col::red); g.fillRect (p0, top, p1 - p0, 2.f); }; for (auto& k : z->kept) { gone (from, k.first); from = k.second; } gone (from, z->length);
        }
        else { float last = -10; auto cuts = z->cuts; if (part) { cuts.insert (cuts.begin(), 0); cuts.push_back (z->length); } for (auto f : cuts) { const float px = at (f); if (px < l || px > r || px < last + 1) continue; last = px; g.setColour (col::edge.withAlpha (0.7f)); g.fillRect (px - 1.5f, top, 3.f, tall); g.setColour (col::skin); g.fillRect (px - 0.5f, top, 1.f, tall); juce::Path flag; flag.addTriangle (px - 4, top, px + 4, top, px, top + 6); g.fillPath (flag); } }
    }
    if (hasLine (t, c) && ! narrow)
    {
        // The line sits on a dark edge, so it can be told from any wave behind it.
        const double origin = (double) (c.start - c.offset); juce::Path p; const float x0 = std::max (l, 0.f), x1 = std::min (r, (float) getWidth()); auto Yv = [&] (double at) { return lineY (c.gainDb + (c.level.empty() ? 0 : curveAt (c.level, (int64) (v.start + at * v.fpp - origin))), y, h); }; p.startNewSubPath (x0, Yv (x0)); for (auto& q : c.level) if (const double px = x (origin + (double) q.frame); px > x0 && px < x1) p.lineTo ((float) px, lineY (c.gainDb + q.value, y, h)); p.lineTo (x1, Yv (x1));
        g.setColour (col::edge.withAlpha (0.8f)); g.strokePath (p, juce::PathStrokeType (3.6f)); g.setColour (col::skin); g.strokePath (p, juce::PathStrokeType (1.4f)); for (auto& q : c.level) { const juce::Point<float> at ((float) x (origin + (double) q.frame), lineY (c.gainDb + q.value, y, h)); if (at.x < l - 6 || at.x > r + 6) continue; g.setColour (col::edge); g.fillPath (hexagon (at, 6)); g.setColour (col::skin); g.fillPath (hexagon (at, 4.6f)); }
    }
    if (narrow) return; String more; if (! c.takes.empty()) more << "take " << c.take + 1 << " of " << (int) c.takes.size() << "  "; if (c.reversed) more << "reversed  "; if (c.speed != 1) more << String (c.speed * 100, 1) << " %  "; if (c.semitones != 0) more << (c.semitones > 0 ? "+" : "") << String (c.semitones, 2) << " st  "; if (! c.effects.empty()) more << (int) c.effects.size() << (c.effects.size() == 1 ? " effect  " : " effects  "); if (c.gainDb != 0) more << (c.gainDb > 0 ? "+" : "") << String (c.gainDb, 1) << " dB"; more = more.trim();
    const auto bold = type (12, semibold), plain = type (12); const bool tied = c.group.isNotEmpty() && groups[c.group] > 1; const float lead = sel ? 12.f : 7.f, in = lead + (c.locked ? 13.f : 0.f) + (tied ? 17.f : 0.f), nw = (float) std::min (textWidth (c.name, bold), 260), mw = more.isEmpty() ? 0.f : (float) textWidth (more, plain) + 10; g.setColour (tone.interpolatedWith (col::edge, 0.35f)); g.fillRect (box.withHeight (16)); const auto tab = box.withHeight (16).withWidth (std::min (box.getWidth(), in + nw + mw + 18)); g.setColour (col::edge); g.fillPath (slant (tab, 9, false)); const auto tr = tab.withTrimmedLeft (in).withTrimmedRight (10); g.setColour (col::brass); { float mx = tab.getX() + lead; const float my = tab.getY() + 8; if (c.locked) { g.fillRect (mx, my - 1, 8.f, 6.f); juce::Path arch; arch.addCentredArc (mx + 4, my - 1, 2.6f, 3.6f, 0, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true); g.strokePath (arch, juce::PathStrokeType (1.4f)); mx += 13; } if (tied) { for (float dx : { 3.5f, 9.f }) g.strokePath (hexagon ({ mx + dx, my }, 4.2f), juce::PathStrokeType (1.3f)); } }
    g.setColour (t.mute ? col::dim : col::skin); g.setFont (bold); g.drawText (c.name, tr, Just::centredLeft, true); if (mw > 0) { g.setColour (col::brass); g.setFont (plain); g.drawText (more, tr.withTrimmedLeft (nw + 10), Just::centredLeft, true); }
    if (sel && ! c.midi) { g.setColour (col::skin); for (float q : { (float) (a + (double) c.fadeIn / v.fpp), (float) (b - (double) c.fadeOut / v.fpp) - 8 }) g.fillPath (mitre ({ q, Y, 8, 8 }, 4)); } if (sel) { g.setColour (col::skin); g.drawRect (Rectangle<float> ((float) a, Y, (float) (b - a), H), 2.f); }
    else { g.setColour (col::edge); g.fillRect ((float) a, Y, 1.f, H); g.fillRect ((float) b - 1, Y, 1.f, H); }
}

/** Notes as short bars, high ones on top. */
void TimelineCanvas::paintNotes (Graphics& g, const Track& t, const Clip& c, Rectangle<float> box, float top)
{
    const auto r = box.withTop (top).reduced (0, 3); int lo = 127, hi = 0; for (auto& n : c.notes) { lo = std::min (lo, n.pitch); hi = std::max (hi, n.pitch); } if (c.notes.empty()) { g.setColour (col::text); g.setFont (type (12)); g.drawText ("No notes yet", r.reduced (8, 0), Just::centredLeft); return; }
    const int span = std::max (12, hi - lo + 1); const float h = std::min (6.f, r.getHeight() / (float) span), base = r.getCentreY() + (float) (hi - lo + 1) / 2 * std::min (h * 1.0f, r.getHeight() / (float) span); juce::RectangleList<float> bars; const double from = (double) (c.start - c.offset);
    for (auto& n : c.notes) { const double at = from + (double) n.start; if (at < (double) c.start || at >= (double) c.end()) continue; const float a = (float) x (at), b = (float) x (std::min ((double) c.end(), at + (double) n.length)); bars.addWithoutMerging ({ a, base - (float) (n.pitch - lo + 1) * h, std::max (1.5f, b - a - 1), std::max (1.5f, h - 1) }); } g.setColour (Colour (t.colour).interpolatedWith (col::skin, t.mute ? 0.f : 0.25f).withMultipliedAlpha (t.mute ? 0.5f : 1.f)); g.fillRectList (bars);
}

void TimelineCanvas::paintAutomation (Graphics& g, const Track& t, const String& lane, int y)
{
    const auto info = s.lane (t.id, lane); if (! info) return; const int h = t.height, w = getWidth(); const auto& pts = lanePoints (t, lane); const auto& v = s.view; auto Y = [&] (double value) { return laneY (value, *info, y, h); };
    g.setColour (col::well.withAlpha (0.7f)); g.fillRect (0, y, w, h); g.setColour (col::faint.withAlpha (0.5f)); g.fillRect (0.f, Y (info->value), (float) w, 1.f);
    if (! pts.empty())
    {
        auto value = [&] (double px) { return curveAt (pts, (int64) (v.start + px * v.fpp), info->stepped, info->log); }; juce::Path p; p.startNewSubPath (0, Y (value (0))); float last = Y (value (0));
        for (auto& q : pts) if (const double px = x ((double) q.frame); px >= 0 && px <= w) { if (info->stepped) p.lineTo ((float) px, last); last = Y (q.value); p.lineTo ((float) px, last); } if (info->stepped) p.lineTo ((float) w, last); else p.lineTo ((float) w, Y (value (w)));
        g.setColour (col::brass); g.strokePath (p, juce::PathStrokeType (1.6f)); g.setColour (col::skin);
        // Points shrink when they sit close together, so a written curve stays readable.
        for (size_t i = 0; i < pts.size(); ++i) { const double px = x ((double) pts[i].frame); double gap = 1e9; if (i) gap = std::min (gap, px - x ((double) pts[i - 1].frame)); if (i + 1 < pts.size()) gap = std::min (gap, x ((double) pts[i + 1].frame) - px); if (px > -8 && px < w + 8) g.fillPath (hexagon ({ (float) px, Y (pts[i].value) }, (float) juce::jlimit (1.8, 5.5, gap * 0.4))); }
    }
    // The name of the curve sits on plain lacquer, and the point under the pointer says its value.
    const auto bold = type (12, semibold); const auto label = pts.empty() ? info->label + ", click to add a point" : info->label; const Rectangle<float> tab (6, (float) (y + h) - 23, (float) textWidth (label, bold) + 18, 17); g.setColour (col::edge.withAlpha (0.92f)); g.fillPath (mitre (tab, 6)); g.setColour (col::brass); g.setFont (bold); g.drawText (label, tab, Just::centred);
    if ((isMouseOver() || drag) && hot.track == t.id && hot.point >= 0 && hot.point < (int) pts.size()) { const auto& q = pts[(size_t) hot.point]; const auto text = info->text (q.value); const float tw = (float) textWidth (text, bold) + 14, px = (float) x ((double) q.frame), py = Y (q.value); const Rectangle<float> box (std::min (px + 10, (float) w - tw - 4), juce::jlimit ((float) y + 2, (float) (y + h) - 20, py - 8), tw, 17); g.setColour (col::skin); g.fillPath (mitre (box, 5)); g.setColour (col::ink); g.drawText (text, box, Just::centred); }
}

/** For each clip, where the end of an earlier one that reaches into it lies, or else its own start. */
static std::vector<int64> overlaps (const std::vector<Clip>& v)
{
    std::vector<int64> r; std::vector<size_t> order; for (size_t i = 0; i < v.size(); ++i) { r.push_back (v[i].start); order.push_back (i); } std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return v[a].start < v[b].start; });
    std::vector<size_t> open; for (auto i : order) { const auto& c = v[i]; std::erase_if (open, [&] (size_t o) { return v[o].end() <= c.start; }); for (auto o : open) if (v[o].start < c.start && v[o].end() < c.end()) r[i] = std::max (r[i], v[o].end()); open.push_back (i); } return r;
}

void TimelineCanvas::paint (Graphics& g)
{
    const auto& p = s.project(); const auto& v = s.view; const int w = getWidth(), h = getHeight(); const double sr = p.sampleRate, end = v.start + w * v.fpp, step = tickStep (v.fpp / sr); g.fillAll (col::well);
    if (! s.tempo().empty()) s.tempo().grid (std::max (0.0, v.start), end, 14 * v.fpp, [&] (double f, bool bar) { g.setColour (Colour (bar ? 0xff3a2a21 : 0xff241813)); g.fillRect ((int) x (f), top, 1, h); });
    else { g.setColour (Colour (0xff261a14)); for (double t = std::ceil (v.start / sr / step) * step; t * sr < end; t += step) g.fillRect ((int) x (t * sr), top, 1, h); }
    {
        juce::Graphics::ScopedSaveState state (g); g.reduceClipRegion (0, top, w, h - top); int y = top - scroll; groups.clear(); for (auto& t : p.tracks) for (auto& c : t->clips) if (c.group.isNotEmpty()) ++groups[c.group];
        for (auto& t : p.tracks)
        {
            if (y + t->height > top && y < h)
            {
                if (t->id == s.track) { g.setColour (col::skin.withAlpha (0.035f)); g.fillRect (0, y, w, t->height); } if (t->kind == Track::Kind::bus) { g.setColour (Colour (t->colour).withAlpha (0.06f)); g.fillRect (0, y, w, t->height); }
                const auto heard = playedClips (*t, p.crossfade); const auto laps = overlaps (heard); for (bool second : { false, true }) for (size_t i = 0; i < heard.size(); ++i) paintClip (g, *t, heard[i], y, t->height, laps[i], second); if (auto l = s.lanes.find (t->id); l != s.lanes.end()) paintAutomation (g, *t, l->second, y); g.setColour (col::edge); g.fillRect (0, y + t->height - 1, w, 1);
            } y += t->height;
        }
    }
    if (s.range)
    {
        // On the ruler a selection spans everything. On tracks it is drawn only where it applies, and stronger.
        const float a = (float) x ((double) s.range->start), b = (float) x ((double) s.range->end); auto mark = [&] (float from, float to, float strength) { g.setColour (col::skin.withAlpha (strength)); g.fillRect (a, from, b - a, to - from); g.setColour (col::skin.withAlpha (0.7f)); g.fillRect (a, from, 1.f, to - from); g.fillRect (b - 1, from, 1.f, to - from); };
        if (s.rangeTracks.empty()) mark ((float) ruler, (float) h, 0.09f); else { mark ((float) ruler, (float) top, 0.2f); juce::Graphics::ScopedSaveState state (g); g.reduceClipRegion (0, top, w, h - top); int y = top - scroll; for (auto& t : p.tracks) { if (s.rangeTracks.contains (t->id)) mark ((float) y, (float) (y + t->height - 1), 0.2f); y += t->height; } }
    }
    g.setColour (col::raised); g.fillRect (0, 0, w, ruler); g.setColour (col::base); g.fillRect (0, ruler, w, marks);
    if (p.loopEnd > p.loopStart) { g.setColour (p.loop ? col::brass : col::frame); g.fillPath (slant ({ (float) x ((double) p.loopStart), (float) ruler - 6, std::max (2.f, (float) ((double) (p.loopEnd - p.loopStart) / v.fpp)), 6.f }, 0)); }
    g.setFont (type (12)); const int digits = step >= 1 ? 0 : std::min (5, (int) std::ceil (-std::log10 (step))); for (double t = std::ceil (v.start / sr / step) * step; t * sr < end; t += step) { const int px = (int) x (t * sr); g.setColour (col::faint); g.fillRect (px, 14, 1, 8); g.setColour (col::dim); g.drawText (timeText ((int64) std::llround (t * sr), sr, digits), px + 4, 3, 90, 16, Just::centredLeft); }
    // Tempo changes, with the first tempo shown once there are others.
    if (! p.tempos.empty()) for (auto& q : s.tempo().all()) { const float px = std::max (0.f, (float) x ((double) q.start)); if (px > (float) w || x ((double) q.start) < -60) continue; const auto text = String (q.bpm, q.bpm == std::round (q.bpm) ? 0 : 1); const auto f = type (11.5f, semibold); const Rectangle<float> flag (px, (float) ruler + 2, (float) textWidth (text, f) + 12, (float) marks - 4); g.setColour (col::skin); g.fillPath (slant (flag, 5, false, true)); g.setColour (col::ink); g.setFont (f); g.drawText (text, flag.withTrimmedRight (4), Just::centred); g.setColour (col::skin.withAlpha (0.35f)); g.fillRect (px, (float) top, 1.f, (float) h); } g.setFont (type (12));
    for (auto& m : p.markers)
    {
        const float px = (float) x ((double) m.frame); if (px < -200 || px > (float) w + 6) continue; if (m.kind == Marker::Kind::beat) { g.setColour (col::blue); g.fillRect (px, (float) ruler + 6, 1.f, (float) marks - 6); continue; }
        g.setColour (m.kind == Marker::Kind::sync ? col::green : col::brass); g.fillRect (px, (float) ruler, 1.2f, (float) h); juce::Path f; f.addTriangle (px, (float) ruler + 2, px + 9, (float) ruler + 6.5f, px, (float) ruler + 11); g.fillPath (f); if (m.label.isNotEmpty()) g.drawText (m.label, (int) px + 12, ruler, 180, marks, Just::centredLeft, true);
    }
    if (stretching) { int y = top - scroll; juce::Graphics::ScopedSaveState state (g); g.reduceClipRegion (0, top, w, h - top); for (auto& t : p.tracks) { for (auto& c : t->clips) if (std::find (stretching->clips.begin(), stretching->clips.end(), c.id) != stretching->clips.end()) { const Rectangle<float> r ((float) x ((double) stretching->start), (float) y + 1, (float) ((double) (stretching->end - stretching->start) / v.fpp), (float) t->height - 3); g.setColour (col::skin.withAlpha (0.14f)); g.fillRect (r); g.setColour (col::brass); g.drawRect (r, 2.f); } y += t->height; } }
    if (bubble.isNotEmpty()) { const auto f = type (12, semibold); const float tw = (float) textWidth (bubble, f) + 14; const Rectangle<float> r (juce::jlimit (2.f, (float) w - tw - 2, bubbleAt.x + 12), juce::jlimit ((float) top + 2, (float) h - 20, bubbleAt.y - 24), tw, 18); g.setColour (col::skin); g.fillPath (mitre (r, 5)); g.setColour (col::ink); g.setFont (f); g.drawText (bubble, r, Just::centred); }
    if (s.tall > 0) { const auto text = "Waveforms " + String (juce::roundToInt (dbToGain (s.tall))) + "x taller"; const auto f = type (12, semibold); const Rectangle<float> tag ((float) w - (float) textWidth (text, f) - 24, (float) h - 22, (float) textWidth (text, f) + 18, 17); g.setColour (col::edge.withAlpha (0.92f)); g.fillPath (mitre (tag, 6)); g.setColour (col::brass); g.setFont (f); g.drawText (text, tag, Just::centred); }
    g.setColour (col::edge); g.fillRect (0, top - 1, w, 1); if (dropping) { g.setColour (col::brass); g.drawRect (getLocalBounds(), 2); }
}

/* ---------- pointer ---------- */
void TimelineCanvas::rangeDrag (const MouseEvent& e, std::function<void()> click)
{
    const auto t = targets ({}); const auto a = snapped (frameAt (e.x), t); drag = [this, t, a] (const MouseEvent& m, const String&) { const auto b = snapped (frameAt (m.x), t); s.setRange (Range { std::min (a, b), std::max (a, b) }); }; release = [click] (bool did) { if (! did) click(); };
}

/** Moves the volume line, or one of its points. Inside a selection only the selected stretch moves. */
void TimelineCanvas::lineDrag (const Hit& h, const MouseEvent& e)
{
    const auto was = *s.project().clip (h.clip).second; const int H = s.project().track (h.track)->height, y = h.y; const double origin = (double) (was.start - was.offset); auto text = [] (double db) { return db <= -59.95 ? String ("Silent") : (db > 0 ? "+" : "") + String (db, 1) + " dB"; }; auto round = [] (double db) { const double v = std::round (db * 10) / 10; return std::abs (v) < 0.7 ? 0 : v; };
    if (h.part == Part::linePoint)
    {
        const int i = h.point; const int64 lo = i > 0 ? was.level[(size_t) i - 1].frame + 1 : was.offset, hi = i + 1 < (int) was.level.size() ? was.level[(size_t) i + 1].frame - 1 : was.offset + was.length;
        drag = [=, this] (const MouseEvent& m, const String& k) { const double db = round (lineAt ((float) m.y, y, H)); s.editClip (was.id, [&] (Clip& c) { if (i >= (int) c.level.size()) return; auto& q = c.level[(size_t) i]; q.frame = std::clamp ((int64) (frameAt (m.x) - origin), lo, std::max (lo, hi)); q.value = juce::jlimit (-60.0, 24.0, db - c.gainDb); }, k); bubble = text (db); bubbleAt = m.position; };
    }
    else
    {
        const double here = was.gainDb + (was.level.empty() ? 0 : curveAt (was.level, (int64) (frameAt (e.x) - origin))); const float grab = (float) e.y - lineY (here, y, H); const auto f = (int64) frameAt (e.x); const bool part = s.range && f >= s.range->start && f < s.range->end && s.hasSound() && s.selection().covers (h.track, was); const auto sel = s.selection(); const auto before = s.snapshot();
        drag = [=, this] (const MouseEvent& m, const String& k) { const double to = round (lineAt ((float) m.y - grab, y, H)), by = to - here; if (part) s.edit ([&] (Project& p) { p.tracks = before->tracks; changeVolume (p, sel, by, p.sampleRate); }, k); else s.editClip (was.id, [&] (Clip& c) { c.gainDb = juce::jlimit (-60.0, 24.0, was.gainDb + by); }, k); bubble = text (to); bubbleAt = m.position; };
    }
}

/** Selects sound by dragging, on every track the pointer passes over. `anchor` is the end that stays. */
void TimelineCanvas::soundDrag (int64 anchor, const String& track, std::set<String> keep, std::function<void()> click)
{
    const auto t = targets ({}); const bool wide = keep.empty(); drag = [this, t, anchor, track, keep, wide] (const MouseEvent& m, const String&)
    {
        const auto b = edgeNear (frameAt (m.x), track, t); auto on = keep; if (wide) { const auto& all = s.project().tracks; int y = top - scroll, first = s.project().indexOf (track), last = first; for (int i = 0; i < (int) all.size(); ++i) { if (m.y >= y) last = i; y += all[(size_t) i]->height; } if (last < first) std::swap (first, last); for (int i = first; i <= last; ++i) if (holdsClips (*all[(size_t) i])) on.insert (all[(size_t) i]->id); }
        // Microphones that were grouped are cut together, so their tracks are part of the selection.
        if (wide) { std::set<String> tied; for (auto& id : on) if (const auto* q = s.project().track (id)) for (auto& c : q->clips) if (c.group.isNotEmpty() && c.start < std::max (anchor, b) && c.end() > std::min (anchor, b)) tied.insert (c.group); if (! tied.empty()) for (auto& q : s.project().tracks) if (std::any_of (q->clips.begin(), q->clips.end(), [&] (auto& c) { return c.group.isNotEmpty() && tied.contains (c.group); })) on.insert (q->id); }
        s.setRange (Range { std::min (anchor, b), std::max (anchor, b) }, on);
    }; release = [click] (bool did) { if (! did && click) click(); };
}
/** Where the edge of a selection goes: to a snap target, or else to the nearest point where the wave crosses zero, which is never more than a millisecond and a half away. */
int64 TimelineCanvas::edgeNear (double f, const String& track, const std::vector<int64>& t) const
{
    const auto to = std::max<int64> (0, snapped (f, t)); if (! s.snap || std::abs ((double) to - f) > 0.51) return to; const auto* q = s.project().track (track); if (! q) return to; for (auto& c : q->clips) if (to > c.start && to < c.end()) return zeroNear (c, to, (int) (s.project().sampleRate * 0.0015)); return to;
}

void TimelineCanvas::mouseDown (const MouseEvent& e)
{
    moved = false; scrolls = true; ++dragId; drag = nullptr; release = nullptr; rename.reset(); getParentComponent()->getParentComponent()->grabKeyboardFocus(); const auto h = hit (e.getPosition()); const double f = frameAt (e.x);
    if (e.mods.isMiddleButtonDown()) { scrolls = false; const auto v = s.view; const int y0 = scroll; drag = [this, v, y0] (const MouseEvent& m, const String&) { s.setView ({ v.start - m.getDistanceFromDragStartX() * v.fpp, v.fpp }); scroll = juce::jlimit (0, std::max (0, contentHeight() + 60 - (getHeight() - top)), y0 - m.getDistanceFromDragStartY()); if (onScroll) onScroll(); }; return; }
    if (e.mods.isPopupMenu()) { if (h.clip.isNotEmpty() && ! s.selected (h.clip)) s.selectClips (withMates (s.project(), { h.clip })); if (h.track.isNotEmpty()) s.selectTrack (h.track); menuFor (h, f); return; }
    auto clear = [this, f] { s.seek ((int64) f); s.selectClips ({}); s.setRange ({}); };
    if (h.part == Part::ruler || h.part == Part::marks) { rangeDrag (e, [this, f] { s.seek ((int64) f); s.setRange ({}); }); return; }
    if (h.part == Part::marker) { int64 from = 0; for (auto& m : s.project().markers) if (m.id == h.marker) from = m.frame; auto t = targets ({}); std::erase (t, from); drag = [this, t, from, id = h.marker, grab = rawAt (e.x)] (const MouseEvent& m, const String& k) { const auto to = std::max<int64> (0, snapped ((double) from + rawAt (m.x) - grab, t)); s.editMarker (id, [to] (Marker& q) { q.frame = to; }, k); }; release = [this, from] (bool did) { if (! did) s.seek (from); }; return; }
    if (h.part == Part::tempo) { const int64 from = s.project().tempos[(size_t) h.point].frame; const auto t = targets ({}); drag = [this, t, from, i = h.point, grab = rawAt (e.x)] (const MouseEvent& m, const String& k) { double f = (double) from + rawAt (m.x) - grab, best = f, near_ = 8 * s.view.fpp; for (auto q : t) if (std::abs ((double) q - f) < near_) { near_ = std::abs ((double) q - f); best = (double) q; } s.moveTempo (i, std::max<int64> (0, (int64) best), k); }; release = [this, from] (bool did) { if (! did) s.seek (from); }; return; }
    if (h.part == Part::nothing) { rangeDrag (e, clear); return; }
    if (h.part == Part::rangeStart || h.part == Part::rangeEnd) { soundDrag (h.part == Part::rangeEnd ? s.range->start : s.range->end, h.track, s.rangeTracks, {}); return; }
    // Shift and a click stretch the selection to the pointer.
    if (e.mods.isShiftDown() && s.range && (h.part == Part::clip || h.part == Part::lane)) { const auto r = *s.range; const auto at = edgeNear (f, h.track, targets ({})); const auto anchor = std::abs (at - r.start) < std::abs (at - r.end) ? r.end : r.start; soundDrag (anchor, h.track, s.rangeTracks, {}); s.setRange (Range { std::min (anchor, at), std::max (anchor, at) }, s.rangeTracks); return; }
    s.selectTrack (h.track); if (h.part == Part::point) { pointDrag (h, e); return; } if (h.part == Part::lane) { soundDrag (edgeNear (f, h.track, targets ({})), h.track, {}, clear); return; }
    if (s.splitTool) { s.split (snapped (f, targets ({})), h.clip); return; }
    const auto mates = withMates (s.project(), { h.clip }); auto ids = s.clips;
    if (e.mods.isCommandDown() && e.mods.isAltDown() && (h.part == Part::clip || h.part == Part::header || h.part == Part::line)) { if (! s.selected (h.clip)) s.selectClips (mates); slideDrag (h, e); return; }
    const bool many = e.mods.isShiftDown() || e.mods.isCommandDown(); if (many) { if (s.selected (h.clip)) std::erase_if (ids, [&] (auto& id) { return std::find (mates.begin(), mates.end(), id) != mates.end(); }); else ids.insert (ids.end(), mates.begin(), mates.end()); } else if (! s.selected (h.clip)) ids = mates; else if (ids.front() != h.clip) { std::erase (ids, h.clip); ids.insert (ids.begin(), h.clip); } s.selectClips (ids); if (std::find (ids.begin(), ids.end(), h.clip) == ids.end()) return;
    if (h.part == Part::line || h.part == Part::linePoint) { scrolls = false; lineDrag (h, e); return; }
    if (h.part == Part::header || (h.part == Part::clip && (many || e.mods.isAltDown()))) { clipDrag (h, e); return; } if (h.part != Part::clip) { edgeDrag (h, e.mods.isAltDown()); return; }
    soundDrag (edgeNear (f, h.track, targets ({})), h.track, {}, [this, f, mates] { s.selectClips (mates); s.setRange ({}); if (! s.playing()) s.seek ((int64) f); });
}

/** Whether one of these clips is locked. A drag then only says so. */
bool TimelineCanvas::refuse (const std::vector<String>& ids)
{
    if (std::none_of (ids.begin(), ids.end(), [this] (auto& id) { const auto* c = s.project().clip (id).second; return c && c->locked; })) return false;
    scrolls = false; drag = [this, told = false] (const MouseEvent&, const String&) mutable { if (! told) s.say (help::keys ("This clip is locked. Ctrl+L unlocks it.")); told = true; drag = [] (const MouseEvent&, const String&) {}; }; return true;
}

void TimelineCanvas::edgeDrag (const Hit& h, bool stretch)
{
    // Clips grouped with this one follow where their edge lies in the same place.
    std::vector<Clip> was { *s.project().clip (h.clip).second }; const bool left = h.part == Part::left || h.part == Part::fadeIn, fade = h.part == Part::fadeIn || h.part == Part::fadeOut; stretch = stretch && ! fade && ! was[0].midi;
    for (auto& id : withMates (s.project(), { h.clip })) if (const auto& c = *s.project().clip (id).second; id != h.clip && (left ? c.start == was[0].start : c.end() == was[0].end()) && (! stretch || (! c.midi && c.length == was[0].length && c.speed == was[0].speed))) was.push_back (c);
    std::vector<String> ids; for (auto& c : was) ids.push_back (c.id); if (! fade && refuse (ids)) return; const auto t = targets ({ ids.begin(), ids.end() });
    if (stretch)
    {
        // The sound is only made anew when the edge is let go. Until then a frame shows where it will reach.
        auto speed = std::make_shared<double> (was[0].speed); drag = [this, c = was[0], ids, t, left, speed] (const MouseEvent& m, const String&)
        {
            const double full = (double) c.length * c.speed; const auto shortest = (int64) std::ceil (full / 4), longest = std::min ((int64) (full * 4), left ? c.end() : std::numeric_limits<int64>::max()); const auto f = snapped (frameAt (m.x), t); const auto len = std::clamp (left ? c.end() - f : f - c.start, shortest, std::max (shortest, longest));
            *speed = full / (double) len; stretching = { ids, left ? c.end() - len : c.start, left ? c.end() : c.start + len }; bubble = String (*speed * 100, 1) + " % speed, " + timeText (len, s.project().sampleRate, 2); bubbleAt = m.position; repaint();
        }; release = [this, ids, left, speed, before = was[0].speed] (bool did) { stretching.reset(); repaint(); if (did && *speed != before) for (auto& id : ids) s.stretchClip (id, *speed, left); }; return;
    }
    drag = [this, was, t, part = h.part] (const MouseEvent& m, const String& k)
    {
        const auto f = snapped (frameAt (m.x), t); s.edit ([&] (Project& p) { for (auto& o : was) if (auto* q = p.editClip (o.id).second)
        {
            auto& c = *q; if (part == Part::fadeIn) c.fadeIn = std::clamp<int64> (f - c.start, 0, c.length - c.fadeOut); else if (part == Part::fadeOut) c.fadeOut = std::clamp<int64> (c.end() - f, 0, c.length - c.fadeIn);
            else { c.start = o.start; c.offset = o.offset; c.length = o.length; c.fadeIn = o.fadeIn; c.fadeOut = o.fadeOut; Session::trim (c, part == Part::left ? std::min (f, o.end() - 32) : o.start, part == Part::right ? std::max (f, o.start + 32) : o.end()); }
        } }, k + ":" + was[0].id);
    };
}

/** Moves the sound inside its clip, while the clip stays where it is. */
void TimelineCanvas::slideDrag (const Hit& h, const MouseEvent& e)
{
    scrolls = false; std::vector<Clip> was; std::vector<String> ids; for (auto& id : withMates (s.project(), { h.clip })) if (const auto* c = s.project().clip (id).second; c && ! c->midi) { was.push_back (*c); ids.push_back (id); } if (was.empty() || refuse (ids)) return;
    int64 lo = std::numeric_limits<int64>::min(), hi = std::numeric_limits<int64>::max(); for (auto& c : was) { lo = std::max (lo, c.offset + c.length - c.source.frames); hi = std::min (hi, c.offset); }
    drag = [this, was, lo, hi, grab = rawAt (e.x)] (const MouseEvent& m, const String& k)
    {
        const auto by = std::clamp ((int64) std::llround (rawAt (m.x) - grab), std::min<int64> (lo, 0), std::max<int64> (hi, 0)); s.edit ([&] (Project& p) { for (auto& o : was) if (auto* c = p.editClip (o.id).second) c->offset = o.offset - by; }, k);
        bubble = lo == 0 && hi == 0 ? String ("Trim the clip first, so that there is more sound to bring in") : "Sound " + String (std::abs ((double) by / s.project().sampleRate * 1000), 0) + (by < 0 ? " ms earlier" : " ms later"); bubbleAt = m.position; repaint();
    };
}

void TimelineCanvas::clipDrag (const Hit& h, const MouseEvent& e)
{
    struct State { ProjectPtr from; std::vector<String> ids; String lead; int64 start = 0; std::vector<int64> t; bool ready = false; }; auto st = std::make_shared<State>(); st->from = s.snapshot(); if (refuse ({ h.clip })) return; for (auto& id : s.clips) if (const auto* c = s.project().clip (id).second; c && ! c->locked) st->ids.push_back (id); st->lead = h.clip; st->start = s.project().clip (h.clip).second->start; const bool many = e.mods.isShiftDown() || e.mods.isCommandDown();
    drag = [this, st, grab = rawAt (e.x)] (const MouseEvent& m, const String& key)
    {
        if (! st->ready)
        {
            st->ready = true; if (m.mods.isAltDown()) { std::map<String, String> made; for (auto& i : st->ids) made[i] = newId(); s.askPlugins(); s.edit ([&] (Project& p) { for (auto& [a, b] : made) if (auto [t, c] = p.editClip (a); c) { Clip n = twinOf (*c); n.id = b; t->clips.push_back (n); } std::vector<Clip*> copies; for (auto& [a, b] : made) copies.push_back (p.editClip (b).second); freeCopies (copies); }, key); st->from = s.snapshot(); for (auto& i : st->ids) i = made[i]; st->lead = made[st->lead]; s.selectClips (st->ids); } st->t = targets ({ st->ids.begin(), st->ids.end() });
        }
        const auto& from = *st->from; int64 first = std::numeric_limits<int64>::max(), len = 0; int lo = 9999, hi = 0, home = 0; for (int i = 0; i < (int) from.tracks.size(); ++i) for (auto& c : from.tracks[(size_t) i]->clips) { if (std::find (st->ids.begin(), st->ids.end(), c.id) == st->ids.end()) continue; first = std::min (first, c.start); lo = std::min (lo, i); hi = std::max (hi, i); if (c.id == st->lead) { home = i; len = c.length; } }
        const double want = (double) st->start + rawAt (m.x) - grab; const auto a = snapped (want, st->t), b = snapped (want + (double) len, st->t) - len; const bool sa = std::abs ((double) a - want) > 0.6, sb = std::abs ((double) b - want) > 0.6; const auto to = sa && (! sb || std::abs ((double) a - want) <= std::abs ((double) b - want)) ? a : b; const auto d = std::max (-first, to - st->start);
        int y = top - scroll, at = (int) from.tracks.size() - 1; for (int i = 0; i < (int) from.tracks.size(); ++i) { y += from.tracks[(size_t) i]->height; if (m.y < y) { at = i; break; } } int by = juce::jlimit (-lo, (int) from.tracks.size() - 1 - hi, at - home); for (int i = lo; i <= hi; ++i) if (from.tracks[(size_t) (i + by)]->kind != from.tracks[(size_t) i]->kind) by = 0;
        s.edit ([&] (Project& p) { p.tracks = from.tracks; std::vector<std::pair<int, Clip>> moving; for (int i = lo; i <= hi; ++i) { auto* t = p.edit (p.tracks[(size_t) i]->id); for (auto& c : t->clips) if (std::find (st->ids.begin(), st->ids.end(), c.id) != st->ids.end()) moving.emplace_back (i + by, c); std::erase_if (t->clips, [&] (auto& c) { return std::find (st->ids.begin(), st->ids.end(), c.id) != st->ids.end(); }); } for (auto& [i, c] : moving) { c.start += d; p.edit (p.tracks[(size_t) i]->id)->clips.push_back (c); } }, key);
    }; release = [this, many, id = h.clip] (bool did) { if (! did && ! many) s.selectClips (withMates (s.project(), { id })); };
}

void TimelineCanvas::pointDrag (const Hit& h, const MouseEvent& e)
{
    const String lane = s.lanes[h.track]; const auto info = s.lane (h.track, lane); if (! info) return; const int H = s.project().track (h.track)->height; const bool adds = lane == "volume" || lane == "pan";
    auto value = [=, info = *info] (int y) { const double v = info.at (1 - (double) (y - h.y - 7) / (H - 14)); return adds && std::abs (v) < (info.hi - info.lo) / 60 ? 0 : v; }; auto frame = std::make_shared<int64> ((int64) frameAt (e.x)); auto sort = [] (std::vector<AutoPoint>& p) { std::sort (p.begin(), p.end(), [] (auto& a, auto& b) { return a.frame < b.frame; }); };
    if (h.point >= 0) *frame = lanePoints (*s.project().track (h.track), lane)[(size_t) h.point].frame; else s.editTrack (h.track, [&] (Track& t) { auto& p = lanePoints (t, lane); p.push_back ({ *frame, value (e.y) }); sort (p); });
    auto mark = [this, id = h.track, lane, frame] { const auto& p = lanePoints (*s.project().track (id), lane); hot = { Part::point, id, {}, {}, -1, 0 }; for (int i = 0; i < (int) p.size(); ++i) if (p[(size_t) i].frame == *frame) hot.point = i; repaint(); }; mark();
    drag = [this, id = h.track, lane, value, frame, sort, mark] (const MouseEvent& m, const String& k) { int64 to = (int64) frameAt (m.x); const auto& all = lanePoints (*s.project().track (id), lane); while (std::any_of (all.begin(), all.end(), [&] (auto& q) { return q.frame == to && to != *frame; })) ++to; s.editTrack (id, [&] (Track& t) { auto& p = lanePoints (t, lane); for (auto& q : p) if (q.frame == *frame) { q.frame = to; q.value = value (m.y); break; } sort (p); }, k); *frame = to; mark(); };
}

void TimelineCanvas::mouseDrag (const MouseEvent& e)
{
    if (! drag) return; if (! moved && e.getDistanceFromDragStart() < 3) return; moved = true; const auto f = drag; f (e, "drag" + String (dragId) + "t");
    if (! scrolls) return; last = std::make_unique<MouseEvent> (e); const int from = e.getMouseDownX(); if ((e.x > getWidth() - 24 && e.x > from) || (e.x < 24 && e.x < from && s.view.start > 0)) { if (! isTimerRunning()) startTimerHz (30); } else stopTimer();
}
void TimelineCanvas::timerCallback()
{
    // The further the pointer is over the edge, the faster it goes. To the right it stops a little after the end of the song.
    if (! drag || ! last) { stopTimer(); return; } const int over = last->x < 24 ? last->x - 24 : last->x - (getWidth() - 24); const double wide = getWidth() * s.view.fpp, limit = std::max (s.view.start, (double) s.project().end() - wide * 0.7), to = juce::jlimit (0.0, limit, s.view.start + juce::jlimit (-60, 60, over) * 0.6 * s.view.fpp); if (to == s.view.start) return;
    s.setView ({ to, s.view.fpp }); const auto f = drag; const auto e = *last; f (e, "drag" + String (dragId) + "t");
}
void TimelineCanvas::mouseUp (const MouseEvent&) { stopTimer(); last.reset(); if (bubble.isNotEmpty()) { bubble.clear(); repaint(); } const auto r = std::exchange (release, nullptr); drag = nullptr; if (r) r (moved); }
void TimelineCanvas::mouseExit (const MouseEvent&) { hoverX = -1; s.setHint ({}); }
String TimelineCanvas::hintFor (const Hit& h) const
{
    if (h.part == Part::left || h.part == Part::right) return "Drag to trim. Alt+drag to stretch."; if (h.part == Part::fadeIn || h.part == Part::fadeOut) return "Drag to fade"; if (h.part == Part::header) return "Drag to move. Alt+drag to copy. Ctrl+Alt+drag to slide the sound inside."; if (h.part == Part::line) return "Drag to change the volume. Double-click to add a point."; if (h.part == Part::linePoint) return "Drag to move the point. Double-click to remove it.";
    if (h.part == Part::clip) return "Drag to select sound. Alt+Left and Alt+Right jump from stroke to stroke."; if (h.part == Part::ruler) return "Drag to select time on all tracks"; return {};
}
void TimelineCanvas::mouseMove (const MouseEvent& e)
{
    const auto h = hit (e.getPosition()); using C = juce::MouseCursor; hoverX = e.x; s.setHint (hintFor (h)); if (const int now = h.part == Part::point ? h.point : -1; now != hot.point || (now >= 0 && h.track != hot.track)) { hot = h; hot.point = now; repaint(); } setMouseCursor (s.splitTool && (h.part == Part::clip || h.part == Part::header) ? C::CrosshairCursor : h.part == Part::clip ? C::IBeamCursor : h.part == Part::header ? C::DraggingHandCursor : h.part == Part::line ? C::UpDownResizeCursor : h.part == Part::linePoint ? C::PointingHandCursor : h.part == Part::rangeStart || h.part == Part::rangeEnd ? C::LeftRightResizeCursor : h.part == Part::left || h.part == Part::right ? C::LeftRightResizeCursor : h.part == Part::fadeIn || h.part == Part::fadeOut || h.part == Part::marker || h.part == Part::tempo ? C::PointingHandCursor : h.part == Part::point ? (h.point >= 0 ? C::DraggingHandCursor : C::CrosshairCursor) : C::NormalCursor);
}
void TimelineCanvas::mouseDoubleClick (const MouseEvent& e) {
    const auto h = hit (e.getPosition());
    // On the volume line a double-click adds a point, and on a point takes it away.
    if (h.part == Part::line || h.part == Part::linePoint) { s.editClip (h.clip, [&] (Clip& c) { if (h.part == Part::linePoint) { c.level.erase (c.level.begin() + h.point); if (c.level.size() == 1) { c.gainDb += c.level[0].value; c.level.clear(); } return; } const auto f = (int64) frameAt (e.x) - c.start + c.offset; const double v = c.level.empty() ? 0 : curveAt (c.level, f); c.level.push_back ({ f, v }); std::sort (c.level.begin(), c.level.end(), [] (auto& a, auto& b) { return a.frame < b.frame; }); }); return; }
    if (h.part == Part::marker) renameMarker (h.marker); else if (h.part == Part::marks) s.addMarker (Marker::Kind::section, (int64) frameAt (e.x)); else if (h.part == Part::lane && s.project().track (h.track) && playsNotes (*s.project().track (h.track))) s.addMidiClip (h.track, (int64) frameAt (e.x)); else if (h.clip.isNotEmpty()) if (auto* c = s.project().clip (h.clip).second) s.setRange (Range { c->start, c->end() }, { h.track }); }
void TimelineCanvas::mouseMagnify (const MouseEvent& e, float k) { s.zoom (1 / (double) k, e.x); }
void TimelineCanvas::mouseWheelMove (const MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() && e.mods.isShiftDown()) s.setTall (s.tall + (w.deltaY > 0 || w.deltaX > 0 ? 3 : -3)); else if (e.mods.isCommandDown()) s.zoom (std::exp (-w.deltaY * 1.1), e.x); else if (e.mods.isAltDown()) s.edit ([k = std::exp (w.deltaY * 0.6)] (Project& p) { std::vector<String> ids; for (auto& t : p.tracks) ids.push_back (t->id); for (auto& i : ids) { auto* t = p.edit (i); t->height = juce::jlimit (44, 400, juce::roundToInt (t->height * k)); } }, "heights");
    else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY)) s.setView ({ s.view.start - (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * 500 * s.view.fpp, s.view.fpp }); else { scroll = juce::jlimit (0, std::max (0, contentHeight() + 60 - (getHeight() - top)), scroll - juce::roundToInt (w.deltaY * 260)); if (onScroll) onScroll(); }
}

void TimelineCanvas::renameMarker (const String& id)
{
    String text; int64 f = 0; for (auto& m : s.project().markers) if (m.id == id) { text = m.label; f = m.frame; } rename = std::make_unique<juce::TextEditor>(); addAndMakeVisible (*rename); rename->setBounds (juce::jlimit (0, std::max (0, getWidth() - 170), (int) x ((double) f)), ruler, 170, marks); rename->setFont (type (12)); rename->setText (text, false); rename->selectAll(); rename->grabKeyboardFocus();
    auto done = [this, id] { if (! rename) return; const auto t = rename->getText().trim(); juce::MessageManager::callAsync ([this, w = SafePointer<TimelineCanvas> (this)] { if (w) rename.reset(); }); s.editMarker (id, [t] (Marker& m) { m.label = t; if (m.kind == Marker::Kind::beat && t.isNotEmpty()) m.kind = Marker::Kind::section; }); }; rename->onReturnKey = done; rename->onFocusLost = done; rename->onEscapeKey = [this] { rename->onFocusLost = nullptr; juce::MessageManager::callAsync ([w = SafePointer<TimelineCanvas> (this)] { if (w) w->rename.reset(); }); };
}

void TimelineCanvas::menuFor (const Hit& h, double f)
{
    juce::PopupMenu m; const auto at = (int64) f; auto& S = s;
    // On selected sound the menu is about the selection.
    if (s.range && at >= s.range->start && at < s.range->end && (h.part == Part::clip || h.part == Part::rangeStart || h.part == Part::rangeEnd) && s.rangeTracks.contains (h.track) && s.hasSound()) { showMenu (selectionMenu (s)); return; }
    if (h.clip.isNotEmpty())
    {
        const auto c = *s.project().clip (h.clip).second; const auto id = c.id;
        if (c.midi)
        {
            item (m, "Lock in place", [&S] { S.lockSelected(); }, true, "Ctrl+L", c.locked); item (m, "Group these clips", [&S] { S.groupSelected (true); }, s.clips.size() > 1, "Ctrl+G"); item (m, "Ungroup", [&S] { S.groupSelected (false); }, c.group.isNotEmpty(), "Ctrl+Shift+G"); m.addSeparator(); item (m, "Split here", [&S, id, at] { S.split (at, id); }, true, "S"); item (m, "Duplicate", [&S] { S.duplicateClips(); }, true, "Ctrl+D"); item (m, "Copy", [&S] { S.copyClips(); }, true, "Ctrl+C"); m.addSeparator(); item (m, "Up an octave", [&S, id] { S.editClip (id, [] (Clip& x) { for (auto& n : x.notes) n.pitch = std::min (127, n.pitch + 12); }); }); item (m, "Down an octave", [&S, id] { S.editClip (id, [] (Clip& x) { for (auto& n : x.notes) n.pitch = std::max (0, n.pitch - 12); }); }); item (m, "Turn this track into audio", [&S, t = h.track] { S.bounceTrack (t); }); m.addSeparator(); item (m, "Delete", [&S] { S.deleteSelection(); }, true, "Del", false, true); item (m, "Delete and close the gap", [&S] { S.rippleDelete(); }, true, "Shift+Del", false, true); showMenu (m); return;
        } item (m, "Lock in place", [&S] { S.lockSelected(); }, true, "Ctrl+L", c.locked); item (m, "Group these clips", [&S] { S.groupSelected (true); }, s.clips.size() > 1, "Ctrl+G"); item (m, "Ungroup", [&S] { S.groupSelected (false); }, c.group.isNotEmpty(), "Ctrl+Shift+G"); m.addSeparator(); item (m, "Split here", [&S, id, at] { S.split (at, id); }, true, "S"); item (m, "Duplicate", [&S] { S.duplicateClips(); }, true, "Ctrl+D"); item (m, "Copy", [&S] { S.copyClips(); }, true, "Ctrl+C"); item (m, "Crop to time selection", [&S] { S.cropToRange(); }, s.range.has_value()); item (m, "Delete", [&S] { S.deleteSelection(); }, true, "Del", false, true); item (m, "Delete and close the gap", [&S] { S.rippleDelete(); }, true, "Shift+Del", false, true); m.addSeparator();
        if (! c.takes.empty()) { juce::PopupMenu k; for (int i = 0; i < (int) c.takes.size(); ++i) item (k, c.takes[(size_t) i].name, [&S, id, i] { S.useTake (id, i); }, true, {}, i == c.take); k.addSeparator(); item (k, "Keep only this take", [&S, id] { S.keepTake (id); }); submenu (m, "Take " + String (c.take + 1) + " of " + String ((int) c.takes.size()), k); m.addSeparator(); }
        item (m, "Fade in to here", [&S, id, at] { S.editClip (id, [at] (Clip& x) { x.fadeIn = std::clamp<int64> (at - x.start, 0, x.length - x.fadeOut); }); }); item (m, "Fade out from here", [&S, id, at] { S.editClip (id, [at] (Clip& x) { x.fadeOut = std::clamp<int64> (x.end() - at, 0, x.length - x.fadeIn); }); }); item (m, "Reset volume line", [&S, id] { S.editClip (id, [] (Clip& x) { x.gainDb = 0; x.level.clear(); }); }, c.gainDb != 0 || ! c.level.empty()); item (m, "Clear fades", [&S, id] { S.editClip (id, [] (Clip& x) { x.fadeIn = x.fadeOut = 0; }); }, c.fadeIn || c.fadeOut); m.addSeparator();
        for (auto [label, mode] : { std::pair { "Remove silence...", Slicing::silence }, { "Split at strokes...", Slicing::strokes } }) item (m, label, [&S, id, mode = mode] { S.setRange ({}); auto ids = S.clips; std::erase (ids, id); ids.insert (ids.begin(), id); S.selectClips (ids); S.startSlicing (mode); }); item (m, "Effects on this clip...", [&S, id] { S.selectClips ({ id }); S.showEffects (true); }); item (m, "Reverse", [&S, id] { S.changeRecipe (id, [] (Recipe& r) { r.reversed = ! r.reversed; }); }, true, {}, c.reversed); item (m, "Match loudness to -18 LUFS", [&S, id] { S.matchLoudness (id, -18); }); item (m, "Align to another clip...", [&S, id] { S.openDialog ("align", id); }); item (m, "Find beats", [&S, id] { S.findBeats (id); }); item (m, "Find beats and follow tempo changes", [&S, id] { S.findBeats (id, true); }); item (m, "Separate into stems...", [&S, id = c.mediaId] { S.openDialog ("separate", id); }, s.project().media.contains (c.mediaId));
    }
    else if (h.part == Part::marker)
    {
        const auto id = h.marker; Marker::Kind now {}; for (auto& k : s.project().markers) if (k.id == id) now = k.kind; item (m, "Rename...", [this, id] { renameMarker (id); }); for (auto [k, l] : { std::pair { Marker::Kind::section, "Section" }, { Marker::Kind::sync, "Sync point" }, { Marker::Kind::beat, "Beat" } }) item (m, l, [&S, id, k = k] { S.editMarker (id, [k] (Marker& q) { q.kind = k; }); }, true, {}, now == k); m.addSeparator(); item (m, "Delete marker", [&S, id] { S.removeMarker (id); }, true, {}, false, true);
        item (m, "Delete all beat markers", [&S] { S.edit ([] (Project& p) { std::erase_if (p.markers, [] (auto& q) { return q.kind == Marker::Kind::beat; }); }); }, true, {}, false, true);
    }
    else if (h.part == Part::tempo) { item (m, "Go to this tempo", [&S, i = h.point] { S.seek (S.project().tempos[(size_t) i].frame); }); item (m, "Remove tempo change", [&S, i = h.point] { S.removeTempo (i); }, true, {}, false, true); item (m, "Remove all tempo changes", [&S] { S.edit ([] (Project& p) { p.tempos.clear(); }); }, true, {}, false, true); }
    else if (h.part == Part::point) { const String lane = s.lanes[h.track]; item (m, "Delete point", [&S, h, lane] { S.editTrack (h.track, [&] (Track& t) { auto& p = lanePoints (t, lane); p.erase (p.begin() + h.point); }); }, h.point >= 0, {}, false, true); m.addSeparator(); submenu (m, "Automation", laneMenu (S, h.track)); }
    else
    {
        item (m, "Add section marker", [&S, at] { S.addMarker (Marker::Kind::section, at); }, true, "M"); item (m, "Add sync point", [&S, at] { S.addMarker (Marker::Kind::sync, at); }); item (m, "Change tempo here", [&S, at] { S.addTempo (at); }, ! s.tempo().empty()); item (m, "Paste at playhead", [&S] { S.pasteClips (false); }, true, "Ctrl+V"); item (m, "Paste and make room", [&S] { S.pasteClips (true); }, true, "Ctrl+Shift+V"); m.addSeparator(); item (m, "Loop time selection", [&S] { S.toggleLoop(); }, s.range.has_value(), "L"); item (m, "Clear audio in time selection", [&S] { S.clearRange(); }, s.range.has_value(), {}, false, true); item (m, "Cut time selection out of all tracks", [&S] { S.selectClips ({}); S.rippleDelete(); }, s.range.has_value(), {}, false, true); item (m, "Insert silence of this length on all tracks", [&S] { S.insertSilence(); }, s.range.has_value()); { juce::PopupMenu q; for (int k : { 0, 6, 12, 18, 24, 36 }) item (q, k ? String (juce::roundToInt (dbToGain (k))) + "x" : String ("Normal"), [&S, k] { S.setTall (k); }, true, {}, std::abs (s.tall - k) < 0.1); submenu (m, "Waveform height", q); } item (m, "Soften cuts", [&S] { S.edit ([] (Project& p) { p.softCuts = ! p.softCuts; }); }, true, {}, s.project().softCuts); item (m, "Crossfade overlapping clips", [&S] { S.edit ([] (Project& p) { p.crossfade = ! p.crossfade; }); }, true, {}, s.project().crossfade); item (m, "Zoom to time selection", [&S] { S.zoomToRange(); }, s.range.has_value(), "Z"); m.addSeparator(); if (const auto* t = s.project().track (h.track); t && playsNotes (*t)) item (m, "Add clip for notes", [&S, at, i = h.track] { S.addMidiClip (i, at); }); item (m, "Add track", [&S] { S.addTrack(); }, true, "Ctrl+T"); item (m, "Add instrument", [&S] { S.addTrack (Track::Kind::instrument); }, true, "Ctrl+Shift+T"); item (m, "Add bus", [&S] { S.addTrack (Track::Kind::bus); }, true, "Ctrl+B");
    }
    showMenu (m);
}

void TimelineCanvas::filesDropped (const juce::StringArray& files, int px, int py) { dropping = false; const auto h = hit ({ std::max (0, px), std::max (top, py) }); s.importFiles (files, s.project().tracks.empty() ? 0 : snapped (frameAt (px), targets ({})), h.track); repaint(); }
void TimelineCanvas::itemDropped (const SourceDetails& d) { dropping = false; const auto h = hit (d.localPosition.withY (std::max (top, d.localPosition.y))); s.place (d.description.toString().substring (6), snapped (frameAt (d.localPosition.x), targets ({})), h.track); repaint(); }

/* ---------- track heads ---------- */
TrackHead::TrackHead (Session& x, const String& i) : id (i), s (x)
{
    for (auto* c : std::initializer_list<juce::Component*> { &name, &mute, &solo, &arm, &lane, &more }) addAndMakeVisible (c); name.setEditable (false, false, true); name.setFont (type (13, medium)); name.setBorderSize ({ 0, 0, 0, 0 }); name.setInterceptsMouseClicks (false, true); name.onTextChange = [this] { const auto t = name.getText().trim(); if (t.isNotEmpty()) s.editTrack (id, [t] (Track& q) { q.name = t; }); else refresh(); };
    mute.onColour = col::orange; solo.onColour = col::brass; arm.onColour = col::lacquer; mute.setTooltip ("Mute"); solo.setTooltip ("Solo"); arm.setTooltip ("Arm for recording"); lane.setTooltip ("Automation: choose what moves over time"); mute.onClick = [this] { s.mixTrack (id, [] (Track& t) { t.mute = ! t.mute; }); }; solo.onClick = [this] { s.mixTrack (id, [] (Track& t) { t.solo = ! t.solo; }); }; arm.onClick = [this] { s.setArmed (id, ! arm.getToggleState()); };
    lane.onClick = [this] { showMenu (laneMenu (s, id), &lane); }; more.onClick = [this] { menu(); }; refresh();
}
void TrackHead::refresh()
{
    const auto* t = s.project().track (id); if (! t) return; if (! name.isBeingEdited()) name.setText (t->name, juce::dontSendNotification); name.setColour (juce::Label::textColourId, s.track == id ? col::skin : col::text); mute.on (t->mute); solo.on (t->solo); arm.on (t->armed); arm.setVisible (holdsClips (*t)); const auto l = s.lanes.find (id); lane.on (l != s.lanes.end()); lane.setButtonText ("Auto"); for (auto* b : { &mute, &solo, &arm }) b->setTitle (b->getTooltip() + " " + t->name); repaint();
}
void TrackHead::resized() { auto r = getLocalBounds().withTrimmedLeft (badge + 10).withTrimmedRight (6).withTrimmedTop (6); auto a = r.removeFromTop (20); more.setBounds (a.removeFromRight (24)); name.setBounds (a); r.removeFromTop (3); auto b = r.removeFromTop (21); for (auto* q : { &mute, &solo }) { q->setBounds (b.removeFromLeft (25)); b.removeFromLeft (3); } if (arm.isVisible()) { arm.setBounds (b.removeFromLeft (25)); b.removeFromLeft (3); } lane.setBounds (b.removeFromLeft (42)); }
void TrackHead::paint (Graphics& g)
{
    const auto* t = s.project().track (id); if (! t) return; const bool sel = s.track == id; g.fillAll (sel ? col::raised : col::base); const float h = (float) getHeight() - 1; const Colour tone (t->colour);
    // The badge is the track's wood. It lights from the bottom up with the level.
    const auto panel = slant ({ 0, 0, (float) badge, h }, 13, false); fillInlay (g, panel, tone, 30, { 0, 0 }, t->mute ? 0.8f : 0.5f); const float k = juce::jlimit (0.f, 1.f, (level + 54) / 54);
    if (k > 0.01f) { juce::Graphics::ScopedSaveState st (g); g.reduceClipRegion (0, juce::roundToInt (h * (1 - k)), badge, juce::roundToInt (h * k) + 1); fillInlay (g, panel, tone, 30, { 0, 0 }, 0); } if (t->group) drawGroup (g, t->group, { 14, h - 13 }); if (sel) { g.setColour (col::skin); g.fillRect (0.f, 0.f, 3.f, h); } g.setColour (col::edge); g.fillRect (0, getHeight() - 1, getWidth(), 1);
    if (getHeight() > 74 && t->armed && ! playsNotes (*t))
    {
        // What comes in from the microphone: aim for the bar to end between the two marks.
        const Rectangle<float> bar ((float) badge + 28, 59, (float) (getWidth() - badge - 84), 8); auto at = [&] (double db) { return (float) juce::jlimit (0.0, 1.0, (db + 60) / 60) * bar.getWidth(); }; const double db = gainToDb (input); const bool hot = juce::Time::getMillisecondCounter() < over;
        g.setColour (col::dim); g.setFont (type (12)); g.drawText ("In", badge + 10, 54, 18, 18, Just::centredLeft); g.setColour (col::well); g.fillRect (bar); g.setColour (hot ? col::red : db > -6 ? col::orange : col::green); g.fillRect (bar.withWidth (at (db))); g.setColour (col::skin.withAlpha (0.6f)); for (double q : { -18.0, -6.0 }) g.fillRect (bar.getX() + at (q), bar.getY() - 2, 1.f, bar.getHeight() + 4);
        g.setColour (hot ? col::red.brighter (0.3f) : col::text); g.drawText (hot ? String ("Too loud") : db < -60 ? String ("-") : String (juce::roundToInt (db)) + " dB", (int) bar.getRight() + 5, 54, getWidth() - (int) bar.getRight() - 6, 18, Just::centredLeft);
    }
    else if (getHeight() > 74) { String d = t->volumeDb <= -60 ? String ("Off") : num (t->volumeDb, 1) + " dB"; if (t->pan != 0) d << ", " << juce::roundToInt (std::abs (t->pan) * 100) << (t->pan < 0 ? " L" : " R"); if (! t->effects.empty()) d << ", " << (int) t->effects.size() << (t->effects.size() == 1 ? " effect" : " effects"); if (auto* o = t->output.isEmpty() ? nullptr : s.project().track (t->output)) d << ", to " << o->name; g.setColour (col::dim); g.setFont (type (12)); g.drawText (d, badge + 10, 54, getWidth() - badge - 16, 18, Just::centredLeft, true); }
}
void TrackHead::showLevel() { const auto* t = s.project().track (id); const bool armed = t && t->armed && ! playsNotes (*t);
    if (armed) { input = std::max (s.audio.inputLevel (t->input), t->stereoInput ? s.audio.inputLevel (t->input + 1) : 0.f); if (input >= 0.999f) over = juce::Time::getMillisecondCounter() + 2000; repaint (badge, 52, getWidth() - badge, 22); }
    float now = armed ? (float) gainToDb (input * 0.7) : -90.f; if (auto* m = s.audio.engine().meter (id); ! armed && m && (s.playing() || s.audio.player().monitoring)) now = (float) gainToDb (std::max (m->rms[0].load(), m->rms[1].load())) + 3; now = std::max (now, level - 1.6f); if (std::abs (now - level) > 0.3f && std::max (now, level) > -56) repaint (0, 0, badge, getHeight()); level = now; }
void TrackHead::mouseMove (const MouseEvent& e) { setMouseCursor (e.y > getHeight() - 6 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor); }
void TrackHead::mouseDown (const MouseEvent& e) { s.selectTrack (id); sizing = e.y > getHeight() - 6; startHeight = getHeight(); if (e.mods.isPopupMenu()) menu(); }
void TrackHead::mouseDrag (const MouseEvent& e)
{
    if (sizing) { s.editTrack (id, [h = juce::jlimit (44, 400, startHeight + e.getDistanceFromDragStartY())] (Track& t) { t.height = h; }, "dragheight"); return; } const auto y = e.getEventRelativeTo (getParentComponent()).y; if (e.getDistanceFromDragStart() < 8) return; if (y < getY() - 6) s.moveTrack (id, -1); else if (y > getBottom() + 6) s.moveTrack (id, 1);
}
void TrackHead::menu()
{
    juce::PopupMenu m; auto& S = s; const auto i = id; const auto* t = s.project().track (id); if (! t) return; item (m, "Rename", [w = SafePointer<TrackHead> (this)] { if (w) w->name.showEditor(); }); item (m, "Duplicate", [&S, i] { S.duplicateTrack (i); }); item (m, "Move up", [&S, i] { S.moveTrack (i, -1); }); item (m, "Move down", [&S, i] { S.moveTrack (i, 1); }); m.addSeparator();
    juce::PopupMenu out; item (out, "Master", [&S, i] { S.editTrack (i, [] (Track& q) { q.output.clear(); }); }, true, {}, t->output.isEmpty()); for (auto& b : s.project().tracks) if (b->kind == Track::Kind::bus && b->id != id) item (out, b->name, [&S, i, o = b->id] { S.editTrack (i, [o] (Track& q) { q.output = o; }); }, ! s.project().wouldLoop (id, b->id), {}, t->output == b->id); submenu (m, "Output", out); juce::PopupMenu link; item (link, "None", [&S, i] { S.editTrack (i, [] (Track& q) { q.group = 0; }); }, true, {}, t->group == 0); for (int k = 1; k <= 8; ++k) { String who; for (auto& o : s.project().tracks) if (o->group == k && o->id != id) who << (who.isEmpty() ? ": " : ", ") << o->name; item (link, "Group " + String::charToString ((juce::juce_wchar) ('A' + k - 1)) + who, [&S, i, k] { S.editTrack (i, [k] (Track& q) { q.group = k; }); }, true, {}, t->group == k); } submenu (m, "Group", link);
    if (t->kind == Track::Kind::audio) { item (m, "Hear the input", [&S, i] { const bool on = ! S.project().track (i)->monitor; if (on && ! S.project().track (i)->armed) S.setArmed (i, true); S.editTrack (i, [on] (Track& q) { q.monitor = on; }); }, true, {}, t->monitor); } if (playsNotes (*t)) item (m, "Turn into audio", [&S, i] { S.bounceTrack (i); }, ! t->clips.empty()); item (m, "Show spectrogram", [&S, i] { S.selectTrack (i); S.setSpectro ([] (SpectroSettings& q) { q.mode = SpectroSettings::track; }); }); item (m, "Export this track...", [&S, i] { S.openDialog ("export", "track:" + i); }); m.addSeparator(); item (m, "Delete", [&S, i] { S.removeTrack (i); }, true, {}, false, true); showMenu (m, isMouseOver (true) && ! more.isMouseOver() ? nullptr : &more);
}

/* ---------- the whole panel ---------- */
void Overview::paint (Graphics& g)
{
    g.fillAll (col::edge); const auto& p = s.project(); const double len = length(), k = getWidth() / len; const float h = (float) getHeight() - 6; int n = 0; for (auto& t : p.tracks) n += holdsClips (*t); if (n == 0) return; const float rh = h / (float) n; int i = 0;
    for (auto& t : p.tracks) { if (! holdsClips (*t)) continue; const float y = 3 + rh * (float) i++; for (auto& c : t->clips) { juce::Path b; b.addRectangle ((float) ((double) c.start * k), y, std::max (2.f, (float) ((double) c.length * k) - 1), std::max (1.5f, rh - 1)); g.setColour (Colour (t->colour).withMultipliedAlpha (t->mute ? 0.22f : 0.6f)); g.fillPath (b); } }
    const Rectangle<float> w ((float) (s.view.start * k), 0.5f, std::max (8.f, (float) (s.viewWidth * s.view.fpp * k)), (float) getHeight() - 1); g.setColour (col::edge.withAlpha (0.62f)); g.fillRect (0.f, 0.f, w.getX(), (float) getHeight()); g.fillRect (w.getRight(), 0.f, (float) getWidth(), (float) getHeight()); g.setColour (isMouseOverOrDragging() ? col::brass : col::skin); g.drawRect (w, 1.5f); g.setColour (col::red); g.fillRect ((float) ((double) s.audio.heard() * k) - 0.5f, 0.f, 1.5f, (float) getHeight());
}
void Overview::mouseDown (const MouseEvent& e) { const double k = length() / std::max (1, getWidth()), at = e.x * k, w = s.viewWidth * s.view.fpp; grab = at >= s.view.start && at <= s.view.start + w ? at - s.view.start : w / 2; mouseDrag (e); }
void Overview::mouseDrag (const MouseEvent& e) { s.setView ({ std::max (0.0, e.x * length() / std::max (1, getWidth()) - grab), s.view.fpp }); }

Timeline::Timeline (Session& x) : canvas (x), s (x), overview (x), frames (this, [this] { tick(); })
{
    addAndMakeVisible (heads); addAndMakeVisible (canvas); addAndMakeVisible (playhead); addAndMakeVisible (overview); addAndMakeVisible (addTrack); canvas.onScroll = [this] { canvas.repaint(); layoutHeads(); };
    addTrack.onClick = [this] { juce::PopupMenu m; item (m, "Audio track", [this] { s.addTrack(); }, true, "Ctrl+T"); submenu (m, "Instrument", instrumentMenu (s)); item (m, "Bus", [this] { s.addTrack (Track::Kind::bus); }, true, "Ctrl+B"); showMenu (m, &addTrack); }; s.add (this); sessionChanged (everything);
}
Timeline::~Timeline() { s.remove (this); }
void Timeline::paint (Graphics& g) { g.fillAll (col::base); g.setColour (col::raised); g.fillRect (0, 0, headWidth, TimelineCanvas::top); g.setColour (col::skin); g.setFont (type (13, semibold)); g.drawText ("Tracks", 12, 0, 120, TimelineCanvas::top, Just::centredLeft); g.setColour (col::edge); g.fillRect (0, TimelineCanvas::top - 1, headWidth, 1); }
void Timeline::resized()
{
    auto r = getLocalBounds(); auto bar = r.removeFromBottom (22); bar.removeFromLeft (headWidth); overview.setBounds (bar); auto left = r.removeFromLeft (headWidth); addTrack.setBounds (left.getRight() - 32, (TimelineCanvas::top - 24) / 2, 26, 24); heads.setBounds (left.withTrimmedTop (TimelineCanvas::top)); canvas.setBounds (r); playhead.setBounds (r); layoutHeads();
}
void Timeline::layoutHeads()
{
    const auto& t = s.project().tracks; bool same = rows.size() == (int) t.size(); for (int i = 0; same && i < rows.size(); ++i) same = rows[i]->id == t[(size_t) i]->id;
    if (! same) { juce::OwnedArray<TrackHead> next; for (auto& q : t) { TrackHead* keep = nullptr; for (int i = 0; i < rows.size(); ++i) if (rows[i]->id == q->id) { keep = rows.removeAndReturn (i); break; } next.add (keep ? keep : new TrackHead (s, q->id)); heads.addAndMakeVisible (next.getLast()); } rows.swapWith (next); }
    canvas.scroll = juce::jlimit (0, std::max (0, canvas.contentHeight() + 60 - heads.getHeight()), canvas.scroll); int y = -canvas.scroll; for (int i = 0; i < rows.size(); ++i) { const int h = t[(size_t) i]->height; rows[i]->setBounds (0, y, headWidth, h); y += h; }
}
void Timeline::sessionChanged (int what)
{
    if (what & (projectChange | selectionChange)) { layoutHeads(); for (auto* r : rows) r->refresh(); } if (what & (projectChange | selectionChange | viewChange | toolChange)) canvas.repaint();
    if (what & (projectChange | viewChange | playChange)) overview.repaint();
}

void Timeline::tick()
{
    const double f = (double) s.audio.heard(); if (s.playing() && s.follow && ! canvas.dragging()) if (const double px = canvas.x (f); px > canvas.getWidth() * 0.92 || px < 0) s.setView ({ f - canvas.getWidth() * 0.08 * s.view.fpp, s.view.fpp });
    if (const float px = (float) canvas.x (f); std::abs (px - playhead.x) > 0.3f) { const int a = (int) playhead.x, b = (int) px; playhead.x = px; for (int q : { a, b }) if (q > -10 && q < getWidth() + 10) playhead.repaint (q - 8, 0, 17, playhead.getHeight()); } if (++meterTick % 2 == 0) for (auto* r : rows) r->showLevel(); if (meterTick % 6 == 0 && s.playing()) overview.repaint();
}
void Timeline::Playhead::paint (Graphics& g) { g.setColour (col::edge.withAlpha (0.6f)); g.fillRect (std::round (x) - 1, 0.f, 3.f, (float) getHeight()); g.setColour (col::skin); g.fillRect (std::round (x), 0.f, 1.f, (float) getHeight()); juce::Path p; p.addTriangle (x - 6, 0, x + 7, 0, x + 0.5f, 11); g.setColour (col::red); g.fillPath (p); }
} // namespace yosegi
