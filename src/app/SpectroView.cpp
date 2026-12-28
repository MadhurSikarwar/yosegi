#include "SpectroView.h"
#include "Timeline.h"
#include "core/Stretch.h"

namespace yosegi
{
using namespace ui; using juce::Graphics; using juce::Colour; using juce::MouseEvent; using juce::Rectangle; using Just = juce::Justification;
constexpr int liveHop = 512;

/** Lacquer, plum, rose, orange, gold, pale wood. Lightness rises evenly, so louder is always lighter, also without seeing the colours. */
static const std::array<juce::uint32, 256>& ramp()
{
    static const auto t = [] { std::array<juce::uint32, 256> a; const Colour c[] { Colour (0xff0a0605), Colour (0xff2c1a3d), Colour (0xff8a2a4c), Colour (0xffdb5c2b), Colour (0xfff3b53a), Colour (0xfffff3d6) }; for (int i = 0; i < 256; ++i) { const float p = (float) i / 255 * 5; const int k = std::min (4, (int) p); a[(size_t) i] = c[k].interpolatedWith (c[k + 1], p - (float) k).getARGB(); } return a; }(); return t;
}
static String hzText (double f) { return f >= 1000 ? num (f / 1000, f >= 10000 ? 1 : 2) + " kHz" : num (f, f < 100 ? 1 : 0) + " Hz"; }
static String noteName (double f) { static const char* n[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; const double m = 69 + 12 * std::log2 (f / 440); const int k = juce::roundToInt (m), c = juce::roundToInt ((m - k) * 100); return String (n[((k % 12) + 12) % 12]) + String ((int) std::floor (k / 12.0) - 1) + (c ? (c > 0 ? " +" : " ") + String (c) : String()); }

/* ---------- layout and controls ---------- */
SpectroView::SpectroView (Session& x) : s (x), frames (this, [this] { tick(); })
{
    for (auto* c : std::initializer_list<juce::Component*> { &canvas, &overlay, &mode, &tool, &size, &scale, &fft, &hop, &window, &channel, &dark, &bright, &low, &high }) addAndMakeVisible (c); addChildComponent (bar); overlay.setAlwaysOnTop (true); bar.setAlwaysOnTop (true); auto set = [this] (auto f) { s.setSpectro (f); };
    const char* tips[] { "The selected clip, before effects", "The selected track, after its effects", "The whole mix, after mastering", "What is playing now" }; for (int i = 0; i < 4; ++i) mode.buttons[i]->setTooltip (tips[i]); mode.onPick = [set] (int i) { set ([i] (SpectroSettings& q) { q.mode = (SpectroSettings::Mode) i; }); };
    scale.setItems ({ "Logarithmic", "Linear" }); scale.onChange = [this, set] { set ([log = scale.index() == 0] (SpectroSettings& q) { q.log = log; if (log) q.low = std::max (20.0, q.low); }); }; fft.onChange = [this, set] { set ([n = 256 << fft.index()] (SpectroSettings& q) { q.fft = n; }); }; hop.onChange = [this, set] { set ([n = 1 << hop.index()] (SpectroSettings& q) { q.overlap = n; }); };
    juce::StringArray w; for (int i = 0; i < 6; ++i) w.add (windowLabel ((Window) i)); window.setItems (w); window.onChange = [this, set] { set ([i = window.index()] (SpectroSettings& q) { q.window = (Window) i; }); }; channel.setItems ({ "Left and right", "Left", "Right", "Side (L - R)" }); channel.onChange = [this, set] { set ([i = channel.index()] (SpectroSettings& q) { q.channel = i; }); };
    for (auto [b, n] : { std::pair { &dark, "Darkest level in dB" }, { &bright, "Brightest level in dB" }, { &low, "Lowest frequency" }, { &high, "Highest frequency" } }) { b->setTitle (n); b->setTooltip (n); } dark.onValue = [set] (double v) { set ([v] (SpectroSettings& q) { q.min = std::min (v, q.max - 6); }); }; bright.onValue = [set] (double v) { set ([v] (SpectroSettings& q) { q.max = std::max (v, q.min + 6); }); }; low.onValue = [set] (double v) { set ([v] (SpectroSettings& q) { q.low = juce::jlimit (q.log ? 10.0 : 0.0, q.high - 40, v); }); }; high.onValue = [this, set] (double v) { set ([v, top = s.project().sampleRate / 2.0] (SpectroSettings& q) { q.high = juce::jlimit (q.low + 40, top, v); }); };
    tool.setTooltip ("Box selects a rectangle. Brush paints over a squeak, a cough or a single note."); tool.onPick = [this, set] (int i) { set ([i] (SpectroSettings& q) { q.brush = i == 1; }); s.setRegion ({}); }; size.setTitle ("Brush size"); size.setTooltip ("Brush size. Alt+scroll on the spectrogram changes it."); size.setRange (4, 80, 0, "px"); size.onValue = [set] (double v) { set ([v] (SpectroSettings& q) { q.size = v; }); };
    s.add (this); refreshControls();
}
SpectroView::~SpectroView() { s.remove (this); ++generation; pool.removeAllJobs (true, 10000); if (bounced.key.isNotEmpty()) bounced.file.deleteFile(); }
void SpectroView::refreshControls()
{
    const auto& q = s.spectro; const double sr = s.project().sampleRate; juce::StringArray f, h; for (int n = 256; n <= 16384; n *= 2) f.add (String (n) + " (" + num (n / sr * 1000, n < 1024 ? 1 : 0) + " ms)"); for (int n = 1; n <= 16; n *= 2) h.add (String (q.fft / n) + " (" + String (juce::roundToInt ((1 - 1.0 / n) * 100)) + "% overlap)"); fft.setItems (f); hop.setItems (h); fft.show ((int) std::log2 (q.fft / 256)); hop.show ((int) std::log2 (q.overlap)); mode.show (q.mode); tool.show (q.brush ? 1 : 0); size.setValue (q.size); size.setVisible (q.brush); tool.setEnabled (q.mode != SpectroSettings::live); scale.show (q.log ? 0 : 1); window.show ((int) q.window); channel.show (q.channel);
    dark.setRange (-160, 20, 0, {}); bright.setRange (-160, 20, 0, {}); low.setRange (0, sr / 2, 0, {}); high.setRange (0, sr / 2, 0, {}); dark.setValue (q.min); bright.setValue (q.max); low.setValue (q.low); high.setValue (q.high); hop.setEnabled (q.mode != SpectroSettings::live); channel.setEnabled (q.mode != SpectroSettings::live); bar.setVisible (s.region.has_value() && q.mode != SpectroSettings::live && canvas.getHeight() > 60); bar.refresh();
}
void SpectroView::resized()
{
    auto r = getLocalBounds(); auto l = r.removeFromLeft (headWidth).reduced (8, 6); canvas.setBounds (r); overlay.setBounds (r); const int barW = std::min (getWidth() - 12, 640); bar.setBounds (std::min (r.getX() + 46, getWidth() - 6 - barW), r.getBottom() - 42, barW, 34); mode.setBounds (l.removeFromTop (24)); l.removeFromTop (4); const int h = juce::jlimit (21, 28, l.getHeight() / 8); { auto q = l.removeFromTop (h).withTrimmedLeft (66).withSizeKeepingCentre (l.getWidth() - 66, 21); size.setBounds (q.removeFromRight (56)); q.removeFromRight (4); tool.setBounds (q); } for (auto* c : std::initializer_list<juce::Component*> { &scale, &fft, &hop, &window, &channel }) { c->setBounds (l.removeFromTop (h).withTrimmedLeft (66).withSizeKeepingCentre (l.getWidth() - 66, 21)); } for (auto [a, b] : { std::pair { &dark, &bright }, { &low, &high } }) { auto q = l.removeFromTop (h).withTrimmedLeft (66).withSizeKeepingCentre (l.getWidth() - 66, 20); a->setBounds (q.removeFromLeft (q.getWidth() / 2 - 2)); q.removeFromLeft (4); b->setBounds (q); } imageStale = true; schedule (60); refreshControls();
}
void SpectroView::paint (Graphics& g)
{
    g.fillAll (col::base); g.setColour (col::dim); g.setFont (type()); auto l = getLocalBounds().removeFromLeft (headWidth).reduced (8, 6).withTrimmedTop (28); const int h = juce::jlimit (21, 28, l.getHeight() / 8); for (auto* n : { "Tool", "Scale", "FFT size", "Hop", "Window", "Channel", "Level, dB", "Range, Hz" }) g.drawText (n, l.removeFromTop (h).withWidth (64), Just::centredLeft);
}

/* ---------- frequency axis ---------- */
float SpectroView::yOf (double f) const { const auto& q = s.spectro; const double p = q.log ? std::log (std::max (1e-3, f) / q.low) / std::log (q.high / q.low) : (f - q.low) / (q.high - q.low); return (float) ((1 - p) * canvas.getHeight()); }
double SpectroView::hzAt (float y) const { const auto& q = s.spectro; const double p = 1 - (double) y / std::max (1, canvas.getHeight()); return q.log ? q.low * std::pow (q.high / q.low, p) : q.low + p * (q.high - q.low); }

/** Colours one column of pixels. A pixel that spans several bins shows the loudest, so thin partials do not vanish. */
void SpectroView::paintColumn (juce::Image::BitmapData& bmp, int px, const std::function<float (int)>& db, int bins, double perHz) const
{
    const auto& q = s.spectro; const int h = bmp.height; const double f0 = canvas.getHeight() / (double) h, scaleDb = 255 / (q.max - q.min); double lowEdge = hzAt ((float) (h * f0)) * perHz;
    for (int y = h - 1; y >= 0; --y)
    {
        const double upEdge = hzAt ((float) (y * f0)) * perHz; float v = -200; if (upEdge - lowEdge <= 1) { const double c = (lowEdge + upEdge) / 2; const int i = (int) c; const float t = (float) (c - i); if (i + 1 < bins) v = db (i) * (1 - t) + db (i + 1) * t; } else { v = -200; for (int i = (int) lowEdge, e = std::min (bins - 1, (int) std::ceil (upEdge)); i <= e; ++i) v = std::max (v, db (i)); } lowEdge = upEdge;
        *reinterpret_cast<juce::uint32*> (bmp.getPixelPointer (px, y)) = upEdge >= bins ? 0xff0a0605 : ramp()[(size_t) juce::jlimit (0, 255, (int) ((v - q.min) * scaleDb))];
    }
}
void SpectroView::render()
{
    imageStale = false; const float k = (float) juce::Component::getApproximateScaleFactorForComponent (this); const int w = std::max (1, juce::roundToInt ((float) canvas.getWidth() * k)), h = std::max (1, juce::roundToInt ((float) canvas.getHeight() * k)); if (image.getWidth() != w || image.getHeight() != h) image = juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType()); const auto& v = s.view; const auto& d = loaded.data; juce::Image::BitmapData bmp (image, juce::Image::BitmapData::writeOnly);
    parallel (w, [&] (int64 a, int64 b)
    {
        std::vector<float> col; for (int64 px = a; px < b; ++px)
        {
            const double f = v.start + (double) px / k * v.fpp; if (! d || f < (double) loaded.limitA || f > (double) loaded.limitB) { for (int y = 0; y < h; ++y) *reinterpret_cast<juce::uint32*> (bmp.getPixelPointer ((int) px, y)) = 0xff0a0605; continue; }
            const double c = (f - (double) loaded.base - (double) d->start) / d->framesPerCol; const int i = juce::jlimit (0, d->cols - 1, (int) std::floor (c)), j = std::min (d->cols - 1, i + 1); const float t = (float) juce::jlimit (0.0, 1.0, c - i); const float *p = d->col (i), *q = d->col (j); const double pixelCols = v.fpp / k / d->framesPerCol;
            if (pixelCols > 1.5) { const int e = std::min (d->cols - 1, (int) (c + pixelCols)); col.assign (p, p + d->bins); for (int n = i + 1; n <= e; ++n) { const float* r = d->col (n); for (int m = 0; m < d->bins; ++m) col[(size_t) m] = std::max (col[(size_t) m], r[m]); } paintColumn (bmp, (int) px, [&] (int n) { return col[(size_t) n]; }, d->bins, (double) d->fft / s.project().sampleRate); }
            else paintColumn (bmp, (int) px, [&] (int n) { return p[n] * (1 - t) + q[n] * t; }, d->bins, (double) d->fft / s.project().sampleRate);
        }
    });
}

/* ---------- analysis ---------- */
void SpectroView::schedule (int ms) { dueAt = juce::Time::getMillisecondCounter() + (juce::uint32) ms; if (dueAt == 0) dueAt = 1; }

/** Works out which audio belongs on screen and analyses a stretch around the visible part on another thread. */
void SpectroView::load()
{
    dueAt = 0; const auto& q = s.spectro; if (q.mode == SpectroSettings::live || canvas.getWidth() < 20 || canvas.getHeight() < 20) { message.clear(); return; } const auto& p = s.project(); const auto& v = s.view; const double span = canvas.getWidth() * v.fpp; auto nothing = [this] (const String& m) { ++generation; pending = false; loaded = {}; message = m; imageStale = true; canvas.repaint(); };
    Source src; int64 base = 0, a = 0, b = 0; std::shared_ptr<Render> render; String key; const auto file = Folders::temporary().getChildFile ("view-" + newId() + ".f32"); const bool dry = s.original();
    if (q.mode == SpectroSettings::clip) { const auto* c = s.selectedClip(); if (! c) { nothing (p.end() ? "Select a clip to see its spectrogram, or switch to Track or Master." : String()); return; } src = dry ? c->dry : c->source; base = c->start - c->offset; a = c->start; b = c->end(); }
    else
    {
        const auto target = q.mode == SpectroSettings::master ? String ("master") : s.track; if (q.mode == SpectroSettings::track && target == "master") { nothing ("Select a track to see its spectrogram."); return; } if (! p.end()) { nothing ({}); return; } const int64 from = (int64) std::max (0.0, v.start), to = std::min ((double) p.end(), v.start + span) > v.start ? (int64) std::min ((double) p.end(), v.start + span) : from; if (to <= from) { nothing ({}); return; }
        // Only what changes the sound counts, so renaming or resizing a track does not start a render.
        String sound; for (auto& t : p.tracks) { Track x = *t; x.name.clear(); x.colour = 0; x.height = 0; x.armed = x.monitor = false; Project one; one.id = {}; one.add (x); sound << juce::JSON::toString (toVar (one)["tracks"], true); } { Project one; one.master = p.master; sound << juce::JSON::toString (toVar (one)["master"], true); } const auto k = cacheKey (sound + target + String ((int) dry));
        if (bounced.key == k && bounced.from <= from && bounced.to >= to) { src = { bounced.file.getFullPathName(), bounced.to - bounced.from, 2 }; base = a = bounced.from; b = bounced.to; } else { a = (int64) std::max (0.0, v.start - span * 0.5); b = (int64) std::min ((double) p.end(), v.start + span * 1.5); base = a; key = k; render = std::make_shared<Render> (p, target, &s.plugins, dry); }
    }
    const int64 va = std::max (a, (int64) v.start), vb = std::min (b, (int64) (v.start + span)); if (vb <= va) { message.clear(); if (loaded.data) { loaded.limitA = loaded.limitB = 0; imageStale = true; canvas.repaint(); } return; } const int step = std::clamp ((int) v.fpp, 1, std::max (1, q.fft / q.overlap)); const auto want = src.path + "|" + String (q.fft) + "|" + String (q.overlap) + "|" + String ((int) q.window) + "|" + String (q.channel);
    if (! render && loaded.data && loaded.key == want && loaded.base == base && loaded.from <= va && loaded.to >= vb && loaded.data->framesPerCol <= std::max ((double) step, v.fpp * 1.8)) { loaded.limitA = a; loaded.limitB = b; message.clear(); imageStale = true; canvas.repaint(); return; }
    const int64 la = std::max (a, va - (int64) (span * 0.5)), lb = std::min (b, vb + (int64) (span * 0.5)); SpectrogramRequest rq { la - base, lb - base, juce::jlimit (16, 8192, (int) ((double) (lb - la) / v.fpp * 1.3)), q.fft, step, q.window, q.channel }; const int gen = ++generation; pending = true; if (render) message = q.mode == SpectroSettings::master ? "Rendering the mix..." : "Rendering the track..."; else if (! loaded.data) message = "Analysing..."; canvas.repaint();
    pool.addJob ([this, src, rq, render, key, file, gen, base, a, b, la, lb, want, w = SafePointer<SpectroView> (this)]() mutable
    {
        if (gen != generation) return; auto stale = [this, gen] { return gen != generation.load(); }; std::shared_ptr<Spectrogram> out; String error;
        try { if (render) { bounceToFile (*render, a, b, file, {}, { {}, stale }); src = { file.getFullPathName(), b - a, 2 }; } if (const auto f = PcmFile::open (src)) out = std::make_shared<Spectrogram> (analyse (*f, rq, stale)); else error = "The audio for this clip is missing"; } catch (const Cancelled&) {} catch (const std::exception& e) { error = e.what(); }
        juce::MessageManager::callAsync ([w, out, error, gen, key, file, a, b, base, la, lb, want, src, rendered = render]() mutable
        {
            rendered.reset(); if (! w || gen != w->generation) { if (key.isNotEmpty()) file.deleteFile(); return; } w->pending = false; w->message = error; if (key.isNotEmpty()) { w->bounced.file.deleteFile(); w->bounced = { {}, file, key, a, b }; } if (out) w->loaded = { out, base, la, lb, a, b, src.path + want.fromFirstOccurrenceOf ("|", true, false) }; w->imageStale = true; w->canvas.repaint();
        });
    });
}
void SpectroView::sessionChanged (int what)
{
    if (what & (projectChange | selectionChange | spectroChange)) refreshControls(); const auto m = s.spectro.mode; if (what & (viewChange | spectroChange)) { imageStale = true; canvas.repaint(); } if (what & (projectChange | selectionChange | spectroChange | viewChange)) schedule (m == SpectroSettings::clip ? 60 : (what & projectChange) ? 600 : 180);
    if (what & spectroChange && m != SpectroSettings::live) liveFft.reset();
}

/** Two new columns per kilosample, scrolled in from the right. */
void SpectroView::showLive()
{
    const auto& q = s.spectro; const auto& tap = s.track == "master" ? s.audio.engine().masterTap : s.audio.engine().trackTap; const int n = std::min (q.fft, 8192), w = std::max (1, canvas.getWidth()), h = std::max (1, canvas.getHeight()); if (! liveFft || liveFft->size != n || image.getWidth() != w || image.getHeight() != h) { liveFft = std::make_unique<FFT> (n); image = juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType()); image.clear (image.getBounds(), Colour (0xff0a0605)); livePos = tap.written; } if (! s.playing()) return;
    const auto now = tap.written.load(); int cols = (int) std::min<int64> (w, (now - livePos) / liveHop); if (cols <= 0) return; if (cols > 40) { cols = 40; livePos = now - 40 * liveHop; } liveWindow = makeWindow (q.window, n); double sum = 0; for (float v : liveWindow) sum += v; const float gain = (float) (4 / (sum * sum)); image.moveImageSection (0, 0, cols, 0, w - cols, h); juce::Image::BitmapData bmp (image, juce::Image::BitmapData::readWrite); std::vector<float> re ((size_t) n), im ((size_t) n), all ((size_t) (n + cols * liveHop + liveHop)); const auto back = now - (livePos + cols * liveHop); tap.latest (all.data(), (int) all.size());
    for (int c = 0; c < cols; ++c) { const auto end = (int64) all.size() - back - (int64) (cols - 1 - c) * liveHop; for (int i = 0; i < n; ++i) { const auto k = end - n + i; re[(size_t) i] = k >= 0 ? all[(size_t) k] * liveWindow[(size_t) i] : 0; im[(size_t) i] = 0; } liveFft->forward (re.data(), im.data()); liveCol.resize ((size_t) n / 2 + 1); for (size_t k = 0; k < liveCol.size(); ++k) liveCol[k] = 10 * std::log10 ((re[k] * re[k] + im[k] * im[k]) * gain + 1e-16f); paintColumn (bmp, w - cols + c, [this] (int k) { return liveCol[(size_t) k]; }, n / 2 + 1, (double) n / s.project().sampleRate); }
    livePos += (int64) cols * liveHop; canvas.repaint();
}
void SpectroView::tick()
{
    if (! isShowing() || getHeight() < 20) return; if (s.spectro.mode == SpectroSettings::live) showLive(); else if (dueAt && (int) (juce::Time::getMillisecondCounter() - dueAt) >= 0) load(); const float x = s.spectro.mode == SpectroSettings::live ? -5 : (float) (((double) s.audio.heard() - s.view.start) / s.view.fpp); const auto m = canvas.isMouseOver() ? canvas.getMouseXYRelative() : juce::Point<int> (-1, -1); if (std::abs (x - playX) > 0.3f || m != mouse) { playX = x; mouse = m; overlay.repaint(); }
}

double SpectroView::levelAt (double frame, double hz) const
{
    const auto& d = loaded.data; if (! d || frame < (double) loaded.limitA || frame > (double) loaded.limitB) return NAN; const int c = juce::roundToInt ((frame - (double) loaded.base - (double) d->start) / d->framesPerCol), b = juce::roundToInt (hz * d->fft / s.project().sampleRate); return c >= 0 && c < d->cols && b >= 0 && b < d->bins ? d->col (c)[b] : NAN;
}

/* ---------- drawing and pointer ---------- */
juce::Path SpectroView::painted (const std::vector<Dab>& v, const std::function<float (double)>& x) const
{
    // One oval for every third of the brush along the way, each as large as what it will reach.
    juce::Path p; p.setUsingNonZeroWinding (true); for (size_t i = 0; i < v.size(); ++i)
    {
        const auto &b = v[i], &a = b.begins || i == 0 ? b : v[i - 1]; const double far = std::hypot ((double) (b.frame - a.frame) / std::max (1.0, b.reach), std::log2 (b.hz / a.hz) / std::max (0.001, b.octaves)); const int n = juce::jlimit (1, 400, (int) std::ceil (far * 3));
        for (int k = &a == &b ? n : 1; k <= n; ++k) { const double u = (double) k / n, f = (double) a.frame + u * (double) (b.frame - a.frame), hz = a.hz * std::pow (b.hz / a.hz, u); p.addEllipse (Rectangle<float>::leftTopRightBottom (x (f - b.reach), yOf (hz * std::exp2 (b.octaves)), x (f + b.reach), yOf (hz * std::exp2 (-b.octaves)))); }
    } return p;
}
void SpectroView::Canvas::dab (juce::Point<int> at, bool begins)
{
    auto& s = o.s; at = getLocalBounds().getConstrainedPoint (at); const double r = s.spectro.size, hz = std::max (1.0, o.hzAt ((float) at.y)), up = std::max (hz * 1.0001, o.hzAt ((float) (at.y - r))); auto q = s.region && ! s.region->path.empty() ? *s.region : Region(); const Dab d { (int64) std::max (0.0, s.view.start + at.x * s.view.fpp), hz, r * s.view.fpp, std::log2 (up / hz), begins };
    // Points closer than a fifth of the brush add nothing.
    if (! begins && ! q.path.empty()) { const auto& l = q.path.back(); if (std::hypot ((double) (d.frame - l.frame) / d.reach, std::log2 (d.hz / l.hz) / d.octaves) < 0.2) return; } q.paint (d); s.setRegion (q);
}
void SpectroView::Canvas::mouseMove (const MouseEvent&) { const auto& q = o.s.spectro; o.s.setHint (q.mode == SpectroSettings::live ? String() : q.brush ? "Paint over a sound, then lower, repair or remove it. Alt+scroll changes the brush." : "Drag a box around a sound, then lower, repair or remove it."); }
void SpectroView::Canvas::paint (Graphics& g)
{
    auto& s = o.s; const auto& q = s.spectro; const auto& v = s.view; const bool live = q.mode == SpectroSettings::live; if (! live && o.imageStale) o.render(); g.setImageResamplingQuality (Graphics::lowResamplingQuality); if (o.image.isValid()) g.drawImage (o.image, getLocalBounds().toFloat()); else g.fillAll (Colour (0xff0a0605)); const int w = getWidth(), h = getHeight(); g.setFont (type (11));
    std::vector<double> marks; if (q.log) marks = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 40000, 80000 }; else { double step = 20000; for (double t : { 50., 100., 200., 500., 1000., 2000., 5000., 10000., 20000. }) if ((q.high - q.low) / t * 22 < h) { step = t; break; } for (double f = std::ceil (q.low / step) * step; f <= q.high; f += step) marks.push_back (f); }
    for (double f : marks) if (f >= q.low && f <= q.high) { const int y = (int) o.yOf (f); g.setColour (col::skin.withAlpha (0.08f)); g.fillRect (0, y, w, 1); if (y > 7 && y < h - 6) { g.setColour (col::edge.withAlpha (0.75f)); g.fillRect (0, y - 7, 32, 14); g.setColour (col::text); g.drawText (f >= 1000 ? String (f / 1000) + "k" : String (f), 4, y - 7, 30, 14, Just::centredLeft); } }
    if (! live)
    {
        auto x = [&v] (double f) { return (float) ((f - v.start) / v.fpp); }; if (s.range) { g.setColour (col::skin.withAlpha (0.07f)); g.fillRect (x ((double) s.range->start), 0.f, (float) ((double) (s.range->end - s.range->start) / v.fpp), (float) h); }
        if (const auto* c = q.mode == SpectroSettings::clip && ! s.original() ? s.selectedClip() : nullptr) if (auto m = s.project().media.find (c->mediaId); m != s.project().media.end()) for (auto& e : c->edits) { const double k = pitchFactor (*c); const float a = x (fromMedia (*c, m->second.source.frames, (double) e.start)), b = x (fromMedia (*c, m->second.source.frames, (double) e.end)), t = o.yOf (std::min (q.high, e.high * k)), d = o.yOf (std::max (q.low, e.low * k)); juce::Path p, dash; if (e.path.empty()) p.addRectangle (Rectangle<float>::leftTopRightBottom (std::min (a, b), t, std::max (a, b), d)); else { auto v2 = e.path; for (auto& q2 : v2) { q2.hz *= k; q2.reach /= c->speed; } const auto frames = m->second.source.frames; for (auto& q2 : v2) q2.frame = (int64) fromMedia (*c, frames, (double) q2.frame); g.setColour (col::skin.withAlpha (0.16f)); g.fillPath (o.painted (v2, x)); } const float len[] { 4, 3 }; juce::PathStrokeType (1).createDashedStroke (dash, p, len, 2); g.setColour (col::skin.withAlpha (0.65f)); g.fillPath (dash); if (std::abs (b - a) > 44) g.drawText (e.heal ? "Repaired" : e.gainDb <= -96 ? "Removed" : (e.gainDb > 0 ? "+" : "") + String (e.gainDb, 1) + " dB", (int) std::min (a, b) + 4, (int) t + 1, 80, 13, Just::centredLeft); }
        if (s.region && ! s.region->path.empty()) { g.setColour (col::blue.withAlpha (0.55f)); g.fillPath (o.painted (s.region->path, x)); }
        else if (s.region) { const auto r = Rectangle<float>::leftTopRightBottom (x ((double) s.region->start), o.yOf (std::min (q.high, s.region->high)), x ((double) s.region->end), o.yOf (std::max (q.low, s.region->low))); g.setColour (col::brass.withAlpha (0.14f)); g.fillRect (r); g.setColour (col::brass); g.drawRect (r, 1.5f); }
    }
    if (o.message.isNotEmpty()) { g.setFont (type (13.5f)); const auto free = getLocalBounds().withTrimmedLeft (36); const int tw = textWidth (o.message, type (13.5f)) + 4, across = std::max (60, std::min (tw, free.getWidth() - 32)), lines = juce::jlimit (1, 4, (tw * 11 / 10 + across - 1) / across); const auto r = free.withSizeKeepingCentre (across + 24, 10 + 18 * (tw <= across ? 1 : lines)); g.setColour (col::well.withAlpha (0.88f)); g.fillRect (r); g.setColour (col::text); g.drawFittedText (o.message, r.reduced (12, 0), Just::centred, tw <= across ? 1 : lines, 1.0f); }
}
void SpectroView::Overlay::paint (Graphics& g)
{
    auto& s = o.s; const int w = getWidth(), h = getHeight(); if (o.playX >= 0 && o.playX <= (float) w) { g.setColour (col::skin); g.fillRect (std::round (o.playX), 0.f, 1.f, (float) h); } if (o.mouse.x < 0) return; const auto m = o.mouse; const double hz = o.hzAt ((float) m.y); g.setColour (col::skin.withAlpha (0.35f)); if (s.spectro.brush && s.spectro.mode != SpectroSettings::live) { const float r = (float) s.spectro.size; const Rectangle<float> ring ((float) m.x - r, (float) m.y - r, r * 2, r * 2); g.setColour (col::edge); g.drawEllipse (ring.expanded (1.2f), 1.2f); g.setColour (col::skin); g.drawEllipse (ring, 1.4f); } else { g.fillRect (m.x, 0, 1, h); g.fillRect (0, m.y, w, 1); }
    String t; if (s.spectro.mode == SpectroSettings::live) t = String ((double) (w - m.x) * liveHop / s.project().sampleRate, 2) + " s ago, " + hzText (hz) + " (" + noteName (hz) + ")"; else { const double f = s.view.start + m.x * s.view.fpp, db = o.levelAt (f, hz); t = timeText ((int64) f, s.project().sampleRate) + ", " + hzText (hz) + " (" + noteName (hz) + ")" + (std::isfinite (db) ? ", " + String (db, 1) + " dB" : ""); } const int tw = textWidth (t, type (12.5f)) + 16; const Rectangle<int> r (w - tw - 8, 6, tw, 20); g.setColour (col::well.withAlpha (0.88f)); g.fillRect (r); g.setColour (col::skin); g.setFont (type (12.5f)); g.drawText (t, r, Just::centred);
}
void SpectroView::Canvas::mouseDown (const MouseEvent& e)
{
    moved = false; auto& s = o.s; if (! e.mods.isPopupMenu()) { if (s.spectro.brush && s.spectro.mode != SpectroSettings::live) dab (e.getPosition(), true); return; } juce::PopupMenu m; auto range = [&s] (double a, double b) { return [&s, a, b] { s.setSpectro ([&] (SpectroSettings& q) { q.low = a; q.high = std::min (b, s.project().sampleRate / 2.0); }); }; }; item (m, "Show all frequencies", range (30, 20000)); item (m, "Bass, 30 to 300 Hz", range (30, 300)); item (m, "Voice, 80 Hz to 8 kHz", range (80, 8000)); item (m, "Drums, 40 Hz to 6 kHz", range (40, 6000)); item (m, "Air, 4 to 20 kHz", range (4000, 20000)); m.addSeparator(); item (m, "Loop this region", [this] { o.loopRegion(); }, s.region.has_value()); item (m, "Clear region", [&s] { s.setRegion ({}); }, s.region.has_value()); showMenu (m);
}
void SpectroView::Canvas::mouseDrag (const MouseEvent& e)
{
    auto& s = o.s; if (s.spectro.brush && s.spectro.mode != SpectroSettings::live && ! e.mods.isPopupMenu()) { moved = true; dab (e.getPosition(), false); return; } if (e.mods.isPopupMenu() || s.spectro.mode == SpectroSettings::live || (! moved && e.getDistanceFromDragStart() < 4)) return; moved = true; const auto a = e.getMouseDownPosition(), b = getLocalBounds().getConstrainedPoint (e.getPosition()); auto f = [&s] (int x) { return (int64) std::max (0.0, s.view.start + x * s.view.fpp); }; s.setRegion (Region { std::min (f (a.x), f (b.x)), std::max (f (a.x), f (b.x)), o.hzAt ((float) std::max (a.y, b.y)), o.hzAt ((float) std::min (a.y, b.y)) });
}
void SpectroView::Canvas::mouseUp (const MouseEvent& e) { auto& s = o.s; if (moved || e.mods.isPopupMenu() || s.spectro.mode == SpectroSettings::live || s.spectro.brush) return; s.setRegion ({}); s.seek ((int64) std::max (0.0, s.view.start + e.x * s.view.fpp)); }
void SpectroView::Canvas::mouseWheelMove (const MouseEvent& e, const juce::MouseWheelDetails& w)
{
    auto& s = o.s; if (e.mods.isAltDown()) { s.setSpectro ([&] (SpectroSettings& q) { q.size = juce::jlimit (4.0, 80.0, std::round (q.size * std::exp (w.deltaY * 0.8))); }); return; } if (e.mods.isCommandDown()) { s.zoom (std::exp (-w.deltaY * 1.1), e.x); return; } if (e.mods.isShiftDown()) { s.setView ({ s.view.start - w.deltaY * 500 * s.view.fpp, s.view.fpp }); return; } // plain scrolling zooms frequency around the pointer
    const auto q = s.spectro; auto F = [&] (double v) { return q.log ? std::log (v) : v; }; auto I = [&] (double v) { return q.log ? std::exp (v) : v; }; const double u = 1 - (double) e.y / getHeight(), c = F (o.hzAt ((float) e.y)), span = (F (q.high) - F (q.low)) * std::exp (-w.deltaY * 0.8), top = s.project().sampleRate / 2.0; const double lo = juce::jlimit (q.log ? 10.0 : 0.0, top * 0.9, I (c - span * u)), hi = juce::jlimit (lo + 40, top, I (c + span * (1 - u))); s.setSpectro ([&] (SpectroSettings& x) { x.low = lo; x.high = hi; });
}
void SpectroView::loopRegion() { if (const auto r = s.region) s.edit ([r] (Project& p) { p.loopStart = r->start; p.loopEnd = r->end; p.loop = true; }); }

/* ---------- region bar ---------- */
SpectroView::RegionBar::RegionBar (SpectroView& v) : o (v)
{
    for (auto* c : std::initializer_list<juce::Component*> { &low, &high, &level, &db, &apply, &repair, &remove, &loop, &close }) addAndMakeVisible (c); repair.setTooltip ("Bring it down to the level of the sound just before and after. Good for squeaks, coughs and bumps."); repair.onClick = [this] { o.s.applyRegion (0, true); }; auto& s = o.s; low.setTitle ("Region low frequency"); high.setTitle ("Region high frequency"); low.setRange (0, 96000, 0, "Hz"); high.setRange (0, 96000, 0, "Hz"); low.onValue = [&s] (double x) { if (auto r = s.region) { r->low = std::min (x, r->high - 5); s.setRegion (r); } }; high.onValue = [&s] (double x) { if (auto r = s.region) { r->high = std::max (x, r->low + 5); s.setRegion (r); } };
    level.setSpec (-48, 24, 0, 0.5); level.setValue (gain, juce::dontSendNotification); level.setTitle ("Region gain"); db.setTitle ("Region gain in dB"); db.setRange (-96, 24, 1, "dB"); level.onEdit = [this] (double x, const String&) { gain = x; refresh(); }; db.onValue = [this] (double x) { gain = x; refresh(); }; apply.onClick = [this] { o.s.applyRegion (gain); }; remove.onClick = [this] { o.s.applyRegion (-96); }; loop.onClick = [this] { o.loopRegion(); }; close.onClick = [this] { o.s.setRegion ({}); }; refresh();
}
void SpectroView::RegionBar::refresh()
{
    auto& s = o.s; const auto* t = s.selectedTrack(); editable = s.spectro.mode == SpectroSettings::clip ? s.selectedClip() != nullptr : s.spectro.mode == SpectroSettings::track && t && t->kind == Track::Kind::audio; if (s.region) { low.setValue (s.region->low); high.setValue (s.region->high); low.setVisible (s.region->path.empty()); high.setVisible (s.region->path.empty()); } db.setValue (gain); level.show (gain); apply.setButtonText (gain > 0 ? "Raise" : "Lower"); apply.setEnabled (gain != 0); for (auto* c : std::initializer_list<juce::Component*> { &level, &db, &apply, &repair, &remove }) c->setVisible (editable); repaint();
}
void SpectroView::RegionBar::resized() { auto r = getLocalBounds().reduced (7, 5); low.setBounds (r.removeFromLeft (66)); r.removeFromLeft (20); high.setBounds (r.removeFromLeft (66)); r.removeFromLeft (10); close.setBounds (r.removeFromRight (24)); r.removeFromRight (4); loop.setBounds (r.removeFromRight (48)); r.removeFromRight (6); remove.setBounds (r.removeFromRight (64)); r.removeFromRight (6); repair.setBounds (r.removeFromRight (58)); r.removeFromRight (6); apply.setBounds (r.removeFromRight (58)); r.removeFromRight (6); db.setBounds (r.removeFromRight (64)); r.removeFromRight (6); level.setBounds (r); }
void SpectroView::RegionBar::paint (Graphics& g) { const auto r = getLocalBounds().toFloat().reduced (0.5f); g.setColour (col::raised); g.fillPath (mitre (r, 10)); g.setColour (col::brass); g.strokePath (mitre (r, 10), juce::PathStrokeType (1)); g.setColour (col::dim); g.setFont (type()); if (low.isVisible()) g.drawText ("to", 73, 0, 20, getHeight(), Just::centred); else { g.setColour (col::blue); g.fillEllipse (14, (float) getHeight() / 2 - 5, 10, 10); g.setColour (col::skin); g.drawText ("Painted area", 32, 0, 130, getHeight(), Just::centredLeft); } if (! editable) g.drawText ("Switch to Clip, or to an audio track, to change this region", 172, 0, getWidth() - 260, getHeight(), Just::centredLeft, true); }
} // namespace yosegi
