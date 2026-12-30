#include "Look.h"
#include <BinaryData.h>

namespace yosegi::ui
{
using namespace juce;

static Typeface::Ptr face (Weight w)
{
    static const Typeface::Ptr f[] { Typeface::createSystemTypefaceFor (BinaryData::IBMPlexSansCondensedRegular_ttf, BinaryData::IBMPlexSansCondensedRegular_ttfSize), Typeface::createSystemTypefaceFor (BinaryData::IBMPlexSansCondensedMedium_ttf, BinaryData::IBMPlexSansCondensedMedium_ttfSize),
        Typeface::createSystemTypefaceFor (BinaryData::IBMPlexSansCondensedSemiBold_ttf, BinaryData::IBMPlexSansCondensedSemiBold_ttfSize) };
    return f[w];
}
Font type (float size, Weight w) { return Font (FontOptions (face (w)).withPointHeight (size)); }
int textWidth (const String& s, const Font& f) { return (int) std::ceil (GlyphArrangement::getStringWidth (f, s)); }

String timeText (int64 frames, double rate, int decimals)
{
    const double s = std::max (0.0, (double) frames / rate); const auto unit = std::pow (10.0, decimals); auto ticks = (int64) std::llround (s * unit); const auto perMin = (int64) (60 * unit); const auto m = ticks / perMin; ticks %= perMin;
    return String (m) + ":" + (decimals ? String ((double) ticks / unit, decimals).paddedLeft ('0', decimals + 3) : String (ticks).paddedLeft ('0', 2));
}

void draw (Graphics& g, Icon icon, Rectangle<float> r, Colour c)
{
    const auto b = r.withSizeKeepingCentre (14, 14); const float x = b.getX(), y = b.getY(); Path p; g.setColour (c); auto stroke = [&] (float w = 1.6f) { g.strokePath (p, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded)); };
    switch (icon)
    {
        case Icon::none: break;
        case Icon::play: p.addTriangle (x + 3, y + 1.5f, x + 12.5f, y + 7, x + 3, y + 12.5f); g.fillPath (p); break;
        case Icon::pause: g.fillRect (x + 2.5f, y + 2, 3.2f, 10.f); g.fillRect (x + 8.3f, y + 2, 3.2f, 10.f); break;
        case Icon::stop: g.fillRect (x + 2.5f, y + 2.5f, 9.f, 9.f); break;
        case Icon::start: g.fillRect (x + 1.5f, y + 2, 2.f, 10.f); p.addTriangle (x + 12.5f, y + 2, x + 12.5f, y + 12, x + 4.5f, y + 7); g.fillPath (p); break;
        case Icon::record: g.fillEllipse (x + 2, y + 2, 10, 10); break;
        case Icon::loop: p.startNewSubPath (x + 4, y + 11); p.lineTo (x + 3.5f, y + 11); p.addArc (x + 0.8f, y + 3, 5.5f, 8, MathConstants<float>::pi, MathConstants<float>::twoPi); p.lineTo (x + 10, y + 3); p.startNewSubPath (x + 8, y + 0.8f); p.lineTo (x + 10.4f, y + 3); p.lineTo (x + 8, y + 5.2f); p.startNewSubPath (x + 10.3f, y + 3); p.addArc (x + 7.8f, y + 3, 5.5f, 8, 0.2f, MathConstants<float>::pi); p.lineTo (x + 6, y + 11); stroke (1.5f); break;
        case Icon::undo: case Icon::redo: { p.startNewSubPath (x + 4.5f, y + 1.8f); p.lineTo (x + 1.5f, y + 4.8f); p.lineTo (x + 4.5f, y + 7.8f); p.startNewSubPath (x + 1.8f, y + 4.8f); p.lineTo (x + 8.5f, y + 4.8f); p.addArc (x + 5.2f, y + 4.8f, 7, 7, 0, MathConstants<float>::pi); p.lineTo (x + 5, y + 11.8f); if (icon == Icon::redo) p.applyTransform (AffineTransform::scale (-1, 1, b.getCentreX(), 0)); stroke(); break; }
        case Icon::close: p.startNewSubPath (x + 3, y + 3); p.lineTo (x + 11, y + 11); p.startNewSubPath (x + 11, y + 3); p.lineTo (x + 3, y + 11); stroke(); break;
        case Icon::plus: g.fillRect (x + 6.1f, y + 1.5f, 1.8f, 11.f); g.fillRect (x + 1.5f, y + 6.1f, 11.f, 1.8f); break;
        case Icon::minus: g.fillRect (x + 1.5f, y + 6.1f, 11.f, 1.8f); break;
        case Icon::split: g.fillRect (x + 6.3f, y, 1.4f, 14.f); g.fillRect (x, y + 4, 4.6f, 6.f); g.fillRect (x + 9.4f, y + 4, 4.6f, 6.f); break;
        case Icon::arrow: p.startNewSubPath (x + 3, y + 1); p.lineTo (x + 11.5f, y + 8); p.lineTo (x + 7.6f, y + 8.4f); p.lineTo (x + 9.6f, y + 12.4f); p.lineTo (x + 7.6f, y + 13.3f); p.lineTo (x + 5.7f, y + 9.3f); p.lineTo (x + 3, y + 11.8f); p.closeSubPath(); g.fillPath (p); break;
        case Icon::more: for (float d : { 1.5f, 6.f, 10.5f }) g.fillEllipse (x + d, y + 6, 2.2f, 2.2f); break;
        case Icon::click: p.startNewSubPath (x + 4.5f, y + 1.5f); p.lineTo (x + 9.5f, y + 1.5f); p.lineTo (x + 12, y + 12.5f); p.lineTo (x + 2, y + 12.5f); p.closeSubPath(); p.startNewSubPath (x + 7, y + 9.5f); p.lineTo (x + 11.5f, y + 3.5f); stroke (1.4f); break;
    }
}

/* ---------- widgets ---------- */
void Button::paintButton (Graphics& g, bool over, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f); const bool lit = getToggleState(), off = ! isEnabled(), seg = style == Style::segment, bare = style == Style::quiet; const Path shape = seg ? slant (r, 7, ! first, ! last) : mitre (r, style == Style::tag ? 6.f : 8.f); Colour fill = col::raised, rim = col::line, ink_ = col::text;
    if (style == Style::primary) { fill = off ? col::raised : over ? col::red : col::lacquer; rim = off ? col::line : fill; ink_ = col::skin; }
    else if (lit) { fill = rim = onColour; ink_ = onColour.getPerceivedBrightness() > 0.62f ? col::ink : col::skin; if (bare && icon == Icon::none) { fill = rim = Colours::transparentBlack; ink_ = col::brass; } }
    else if (bare) { fill = over && ! off ? col::hover : Colours::transparentBlack; rim = Colours::transparentBlack; }
    else if (over && ! off) { fill = col::hover; rim = col::frame; ink_ = col::skin; }
    if (off) { if (lit && ! fill.isTransparent()) fill = rim = fill.withAlpha (0.4f); /* its label is still read against it */ else ink_ = col::faint; } if (down && ! off) fill = fill.isTransparent() ? col::well : fill.darker (0.35f);
    g.setColour (fill); g.fillPath (shape); if (! rim.isTransparent()) { g.setColour (rim); g.strokePath (shape, PathStrokeType (1)); } if (hasKeyboardFocus (false)) { g.setColour (col::brass); g.strokePath (shape, PathStrokeType (1.5f)); }
    if (icon != Icon::none) draw (g, icon, r, ink_);
    else { g.setColour (ink_); g.setFont (type (style == Style::tag ? 12.f : 13.f, style == Style::primary || style == Style::tag || lit ? semibold : regular)); g.drawText (getButtonText(), getLocalBounds().reduced (style == Style::tag || seg ? 2 : 6, 0), Justification::centred, true); }
}

NumberBox::NumberBox()
{
    setEditable (true, true, false); setJustificationType (Justification::centredRight); setFont (type()); setColour (textColourId, col::text); setColour (backgroundColourId, col::well); setColour (textWhenEditingColourId, col::skin); setColour (backgroundWhenEditingColourId, col::well); setBorderSize ({ 0, 4, 0, 5 });
}
String NumberBox::format (double v) const { if (v == 0 && forNothing.isNotEmpty()) return forNothing; auto s = num (v, digits); if (s.containsChar ('.')) s = s.trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); if (s == "-0") s = "0"; return unit.isEmpty() ? s : s + " " + unit; }
TextEditor* NumberBox::createEditorComponent()
{
    auto* e = Label::createEditorComponent(); e->setJustification (Justification::centredRight); e->setText (num (value, digits), false); MessageManager::callAsync ([w = SafePointer<TextEditor> (e)] { if (w) w->selectAll(); }); return e;
}
void NumberBox::textWasEdited()
{
    const auto t = getText().trim().replaceCharacter (',', '.'); if (t.isEmpty() || ! t.containsAnyOf ("0123456789")) { setText (format (value), dontSendNotification); return; }
    double v = t.getDoubleValue(); if (t.endsWithIgnoreCase ("k") || t.endsWithIgnoreCase ("khz")) v *= 1000; value = jlimit (min, max, v); setText (format (value), dontSendNotification); if (onValue) onValue (value);
}

Control::Control (Kind k) : kind (k)
{
    setSliderStyle (k == Kind::bar ? LinearHorizontal : k == Kind::knob ? RotaryVerticalDrag : LinearVertical); setTextBoxStyle (NoTextBox, false, 0, 0); setSliderSnapsToMousePosition (k == Kind::bar); setMouseDragSensitivity (180); setVelocityModeParameters (0.6, 0, 0.06, true, ModifierKeys::shiftModifier);
    setWantsKeyboardFocus (true); setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
}
void Control::setSpec (double min, double max, double def, double step, bool log)
{
    if (kind == Kind::fader)
    {
        // Travel follows the ear: fine around unity, coarse near silence.
        setNormalisableRange ({ min, max, [] (double, double, double p) { return p <= 0.004 ? -60.0 : p < 0.35 ? -60 + p / 0.35 * 40 : -20 + (p - 0.35) / 0.65 * 32; }, [] (double, double, double db) { return db <= -60 ? 0.0 : db < -20 ? (db + 60) / 40 * 0.35 : 0.35 + (db + 20) / 32 * 0.65; }, [step] (double lo, double hi, double v) { return jlimit (lo, hi, std::round (v / step) * step); } });
    }
    else if (log) setNormalisableRange ({ min, max, [] (double lo, double hi, double p) { return lo * std::pow (hi / lo, p); }, [] (double lo, double hi, double v) { return std::log (v / lo) / std::log (hi / lo); }, [step] (double lo, double hi, double v) { return jlimit (lo, hi, std::round (v / step) * step); } });
    else setRange (min, max, step);
    zero = min < 0 && max > 0 ? 0 : min; setDoubleClickReturnValue (true, def);
}
static int gestures = 0;
void Control::startedDragging() { gesture = ++gestures; }
void Control::valueChanged() { if (onEdit) onEdit (getValue(), isMouseButtonDown() ? "drag" + String (gesture) : "step" + getName()); }
void Control::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) { if (e.mods.isAltDown() || kind == Kind::fader) Slider::mouseWheelMove (e, w); else Component::mouseWheelMove (e, w); } // plain scrolling belongs to the panel

ParamRow::ParamRow (const String& n, double min, double max, double def, double step, const String& unit, bool log) : name (n)
{
    const int digits = step >= 1 ? 0 : step >= 0.1 ? 1 : 2; slider.setSpec (min, max, def, step, log); slider.setTitle (n); slider.setName (n); box.setTitle (n + " value"); box.setRange (min, max, digits, unit); addAndMakeVisible (slider); addAndMakeVisible (box);
    slider.onEdit = [this] (double v, const String& k) { box.setValue (v); if (onCommit) { if (! slider.isMouseButtonDown()) onCommit (v); } else if (onEdit) onEdit (v, k); };
    slider.onDragEnd = [this] { if (onCommit) onCommit (slider.getValue()); }; box.onValue = [this] (double v) { slider.setValue (v, dontSendNotification); if (onCommit) onCommit (v); else if (onEdit) onEdit (v, "typed" + name); };
}
void ParamRow::resized() { auto r = getLocalBounds(); r.removeFromLeft (labelWidth); box.setBounds (r.removeFromRight (boxWidth).withSizeKeepingCentre (boxWidth, 20)); slider.setBounds (r.withTrimmedRight (8)); }
void ParamRow::paint (Graphics& g) { auto r = getLocalBounds().removeFromLeft (labelWidth - 4); if (automated) { g.setColour (col::brass); g.fillPath (hexagon ({ 4.f, (float) getHeight() / 2 }, 4)); r.removeFromLeft (12); } g.setColour (automated ? col::brass : col::dim); g.setFont (type()); g.drawText (name, r, Justification::centredLeft, true); }

Segments::Segments (const StringArray& labels, const String& name)
{
    setTitle (name); for (int i = 0; i < labels.size(); ++i) { auto* b = buttons.add (new Button (labels[i], Button::Style::segment)); b->onClick = [this, i] { if (onPick) onPick (i); }; addAndMakeVisible (b); }
}
void Segments::show (int k) { for (int i = 0; i < buttons.size(); ++i) { buttons[i]->on (i == k); buttons[i]->first = i == 0; buttons[i]->last = i + 1 == buttons.size(); } }
void Segments::resized() { const int n = buttons.size(); for (int i = 0; i < n; ++i) { const int a = getWidth() * i / n, b = getWidth() * (i + 1) / n; buttons[i]->setBounds (a, 0, b - a + (i + 1 < n ? 6 : 0), getHeight()); } } // neighbours overlap by their slanted ends

/* ---------- look and feel ---------- */
Look::Look()
{
    setDefaultSansSerifTypeface (face (regular)); const std::pair<int, Colour> all[] { { ResizableWindow::backgroundColourId, col::base }, { PopupMenu::backgroundColourId, col::raised }, { PopupMenu::textColourId, col::text }, { TextEditor::backgroundColourId, col::well }, { TextEditor::textColourId, col::skin }, { TextEditor::highlightColourId, col::brassDeep }, { TextEditor::highlightedTextColourId, col::skin }, { TextEditor::outlineColourId, col::line }, { TextEditor::focusedOutlineColourId, col::brass }, { CaretComponent::caretColourId, col::brass },
        { ComboBox::textColourId, col::text }, { Label::textColourId, col::text }, { ToggleButton::textColourId, col::text }, { TooltipWindow::backgroundColourId, col::raised }, { ListBox::backgroundColourId, col::well }, { ListBox::textColourId, col::text }, { ListBox::outlineColourId, col::line }, { ScrollBar::thumbColourId, col::frame }, { DocumentWindow::textColourId, col::text }, { TextButton::buttonColourId, col::raised }, { TextButton::textColourOffId, col::text }, { TableHeaderComponent::backgroundColourId, col::raised }, { TableHeaderComponent::textColourId, col::dim }, { TableHeaderComponent::outlineColourId, col::line } };
    for (auto& [id, c] : all) setColour (id, c);
}
Typeface::Ptr Look::getTypefaceForFont (const Font& f) { return f.getTypefaceName() == Font::getDefaultSansSerifFontName() ? face (f.isBold() ? semibold : regular) : LookAndFeel_V4::getTypefaceForFont (f); }

void Look::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s)
{
    auto* c = dynamic_cast<Control*> (&s); const Colour wood = ! s.isEnabled() ? col::faint : c ? c->wood : col::brass;
    if (s.isVertical())
    {
        const float cx = (float) x + (float) w / 2; g.setColour (col::edge); g.fillRect (cx - 2, (float) y, 4.f, (float) h); for (double db : { 12., 6., 0., -6., -12., -24., -40. }) { const float Y = (float) s.getPositionOfValue (db); g.setColour (db == 0 ? col::dim : col::line); g.fillRect (cx - (db == 0 ? 12.f : 8.f), Y, db == 0 ? 24.f : 16.f, 1.f); }
        // The cap is a stack of slats in the track's wood.
        const Rectangle<float> cap (cx - 13, pos - 9, 26, 18); const auto shape = mitre (cap, 6); g.setColour (col::edge); g.fillPath (mitre (cap.expanded (1.5f), 7)); g.setColour (wood.interpolatedWith (col::skin, s.isMouseOverOrDragging() ? 0.35f : 0.12f)); g.fillPath (shape); { Graphics::ScopedSaveState st (g); g.reduceClipRegion (shape); g.setColour (wood.interpolatedWith (col::ink, 0.55f)); g.fillRect (cap.withHeight (4.5f)); g.fillRect (cap.withTop (cap.getBottom() - 4.5f)); } g.setColour (col::skin); g.fillRect (cap.withSizeKeepingCentre (26, 2)); return;
    }
    const float cy = (float) y + (float) h / 2, zero = (float) s.getPositionOfValue (c ? c->zero : s.getMinimum()), lo = std::min (zero, pos), hi = std::max (zero, pos); Path lit, rest; for (float q = (float) x; q < (float) (x + w) - 2; q += 5) { const Rectangle<float> r (q, cy - 3.5f, 4.4f, 7); const float m = q + 2.2f; (m >= lo && m <= hi ? lit : rest).addPath (slant (r, 2.4f)); } g.setColour (col::line); g.fillPath (rest); g.setColour (wood); g.fillPath (lit);
    const auto thumb = slant (Rectangle<float> (pos - 5, cy - 8, 10, 16), 4); g.setColour (col::edge); g.strokePath (thumb, PathStrokeType (2.5f)); g.setColour (s.hasKeyboardFocus (false) ? col::brass : s.isEnabled() ? col::skin : col::faint); g.fillPath (thumb);
}

/** A turned inlay: a ring of wedges that lights up to the value, around a six-petalled star that turns with it. */
void Look::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto b = Rectangle<int> (x, y, w, h).toFloat().withSizeKeepingCentre ((float) std::min (w, h), (float) std::min (w, h)).reduced (1); const auto c = b.getCentre(); const float R = b.getWidth() / 2, a = a0 + pos * (a1 - a0); auto* k = dynamic_cast<Control*> (&s); const float z = a0 + (float) s.valueToProportionOfLength (k ? k->zero : s.getMinimum()) * (a1 - a0), lo = std::min (a, z), hi = std::max (a, z); const Colour wood = k ? k->wood : col::brass;
    const int n = R > 13 ? 21 : 13; Path lit, rest; for (int i = 0; i < n; ++i) { const float q0 = a0 + (a1 - a0) * (float) i / (float) n, q1 = a0 + (a1 - a0) * (float) (i + 1) / (float) n, m = (q0 + q1) / 2, gap = 0.035f; Path p; p.addPieSegment (b, q0 + gap, q1 - gap, 1 - std::min (0.3f, 4.5f / R)); (m >= lo && m <= hi && hi - lo > 0.02f ? lit : rest).addPath (p); } g.setColour (s.hasKeyboardFocus (false) ? col::frame : col::line); g.fillPath (rest); g.setColour (wood); g.fillPath (lit);
    const float r = R - std::min (R * 0.36f, 6.5f); g.setColour (col::edge); g.fillPath (hexagon (c, r + 0.8f, a)); for (int i = 0; i < 6; ++i) { const float q = a + MathConstants<float>::pi * (float) i / 3; Path p; p.startNewSubPath (c); p.lineTo (c.getPointOnCircumference (r, q - MathConstants<float>::pi / 6)); p.lineTo (c.getPointOnCircumference (r, q + MathConstants<float>::pi / 6)); p.closeSubPath(); const auto m = p.getBounds().getCentre(); p.applyTransform (AffineTransform::scale (0.88f, 0.88f, m.x, m.y)); g.setColour (i == 0 ? col::red : i & 1 ? Colour (0xffcdb58c) : col::skin); g.fillPath (p); }
}

void Look::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& c)
{
    const auto p = mitre (Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f), 7); g.setColour (col::well); g.fillPath (p); g.setColour (c.hasKeyboardFocus (true) ? col::brass : c.isMouseOver (true) ? col::frame : col::line); g.strokePath (p, PathStrokeType (1)); const float x = (float) w - 13, y = (float) h / 2; Path t; t.addTriangle (x - 4.5f, y - 2.5f, x + 4.5f, y - 2.5f, x, y + 4); g.setColour (c.isEnabled() ? col::brass : col::faint); g.fillPath (t);
}
void Look::positionComboBoxText (ComboBox& c, Label& l) { l.setBounds (4, 1, c.getWidth() - 23, c.getHeight() - 2); l.setBorderSize ({ 0, 4, 0, 0 }); l.setFont (type()); }
void Look::drawPopupMenuBackground (Graphics& g, int w, int h) { g.fillAll (col::base); Path band; band.addRectangle (0.f, 0.f, 6.f, (float) h); fillInlay (g, band, col::red, 12); g.setColour (col::frame); g.drawRect (0, 0, w, h); }
/** An entry may have a second line, which says what it is for. It is as wide as it has to be, but breaks before it becomes wider than this. */
static constexpr int entryWidth = 430;
static int linesOf (const String& what) { const auto f = type (12); return what.isEmpty() ? 0 : juce::jlimit (1, 3, 1 + textWidth (what, f) / (entryWidth - 24)); }
void Look::getIdealPopupMenuItemSize (const String& t, bool sep, int, int& w, int& h)
{
    if (sep) { h = 9; w = 50; return; } const auto name = t.upToFirstOccurrenceOf ("\n", false, false), what = t.fromFirstOccurrenceOf ("\n", false, false);
    h = 26 + (what.isEmpty() ? 0 : 15 * linesOf (what) + 1); w = std::max (textWidth (name, type()) + 48, std::min (entryWidth, textWidth (what, type (12)) + 52));
}
void Look::drawPopupMenuItem (Graphics& g, const Rectangle<int>& area, bool sep, bool active, bool lit, bool ticked, bool sub, const String& all, const String& key, const Drawable*, const Colour* given)
{
    const auto t = all.upToFirstOccurrenceOf ("\n", false, false), what = all.fromFirstOccurrenceOf ("\n", false, false);
    if (sep) { g.setColour (col::line); g.fillRect (area.withTrimmedLeft (14).withTrimmedRight (6).withSizeKeepingCentre (area.getWidth() - 20, 1)); return; } auto r = area.withTrimmedLeft (9).withTrimmedRight (4); if (lit && active) { g.setColour (col::skin); g.fillPath (slant (r.toFloat(), 7)); } if (what.isNotEmpty()) { g.setColour ((! active ? col::faint : lit ? col::ink : col::dim).withMultipliedAlpha (lit && active ? 0.8f : 1.f)); g.setFont (type (12)); g.drawFittedText (what, r.withTrimmedLeft (18).withTrimmedRight (16).withTrimmedTop (23), Justification::topLeft, 3, 1.f); r = r.removeFromTop (26); } g.setColour (! active ? col::faint : lit ? col::ink : given ? *given : col::text); g.setFont (type()); r.removeFromLeft (4);
    auto mark = r.removeFromLeft (14); if (ticked) g.fillPath (hexagon (mark.toFloat().getCentre(), 3.5f)); if (sub) { Path p; const auto a = r.removeFromRight (14).toFloat().getCentre(); p.addTriangle (a.x - 2, a.y - 4, a.x + 3, a.y, a.x - 2, a.y + 4); g.fillPath (p); }
    if (key.isNotEmpty()) { const auto c = ! active ? col::faint : lit ? col::ink : given ? *given : col::text; g.setColour (c.withMultipliedAlpha (0.6f)); g.drawText (key, r.removeFromRight (textWidth (key, type()) + 8), Justification::centredRight); g.setColour (c); } g.drawText (t, r, Justification::centredLeft, true);
}
void Look::drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool)
{
    auto r = b.getLocalBounds(); const auto box = r.removeFromLeft (16).toFloat().withSizeKeepingCentre (14, 14); const bool on = b.getToggleState();
    if (b.getRadioGroupId() != 0) { const auto m = box.getCentre(); g.setColour (col::well); g.fillPath (hexagon (m, 8)); g.setColour (on || b.hasKeyboardFocus (false) ? col::brass : over ? col::frame : col::line); g.strokePath (hexagon (m, 7.3f), PathStrokeType (1.5f)); if (on) g.fillPath (hexagon (m, 4)); r.removeFromLeft (6); g.setColour (b.isEnabled() ? col::text : col::faint); g.setFont (type()); g.drawText (b.getButtonText(), r, Justification::centredLeft, true); return; }
    const auto cutBox = mitre (box, 5); g.setColour (on ? col::brass : col::well); g.fillPath (cutBox); g.setColour (b.hasKeyboardFocus (false) || on ? col::brass : over ? col::frame : col::line); g.strokePath (cutBox, PathStrokeType (1));
    if (on) { Path p; p.startNewSubPath (box.getX() + 3, box.getCentreY()); p.lineTo (box.getX() + 6, box.getBottom() - 3.5f); p.lineTo (box.getRight() - 2.5f, box.getY() + 3.5f); g.setColour (col::ink); g.strokePath (p, PathStrokeType (2)); } r.removeFromLeft (6); g.setColour (b.isEnabled() ? col::text : col::faint); g.setFont (type()); g.drawText (b.getButtonText(), r, Justification::centredLeft, true);
}
void Look::drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int w, int h, bool vertical, int at, int size, bool over, bool down) { if (size <= 0) return; const auto r = vertical ? Rectangle<int> (x, at, w, size) : Rectangle<int> (at, y, size, h); g.setColour (over || down ? col::dim : col::frame.withAlpha (0.7f)); g.fillPath (mitre (r.toFloat().reduced (2), 4)); }
void Look::fillTextEditorBackground (Graphics& g, int w, int h, TextEditor&) { g.setColour (col::well); g.fillRoundedRectangle (0, 0, (float) w, (float) h, 2); }
void Look::drawTextEditorOutline (Graphics& g, int w, int h, TextEditor& e) { if (dynamic_cast<Label*> (e.getParentComponent()) && ! e.hasKeyboardFocus (true)) return; g.setColour (e.hasKeyboardFocus (true) ? col::brass : col::line); g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1, (float) h - 1, 2, 1); }
Rectangle<int> Look::getTooltipBounds (const String& t, Point<int> p, Rectangle<int> area) { const int w = std::min (340, textWidth (t, type (12.5f)) + 18), lines = 1 + textWidth (t, type (12.5f)) / 322; return Rectangle<int> (p.x > area.getCentreX() ? p.x - w - 10 : p.x + 14, p.y > area.getCentreY() ? p.y - 10 - 18 * lines - 6 : p.y + 16, w, 18 * lines + 6).constrainedWithin (area); }
void Look::drawTooltip (Graphics& g, const String& t, int w, int h) { g.fillAll (col::skin); g.setColour (col::ink); g.setFont (type (12.5f, medium)); g.drawFittedText (t, 8, 2, w - 16, h - 4, Justification::centredLeft, 6, 1.f); }
void Look::drawLabel (Graphics& g, Label& l)
{
    const auto bg = l.findColour (Label::backgroundColourId); if (! bg.isTransparent()) { g.setColour (bg); g.fillRoundedRectangle (l.getLocalBounds().toFloat(), 2); if (l.isEditable() && l.isMouseOver()) { g.setColour (col::line); g.drawRoundedRectangle (l.getLocalBounds().toFloat().reduced (0.5f), 2, 1); } }
    if (l.isBeingEdited()) return; g.setColour (l.findColour (Label::textColourId).withMultipliedAlpha (l.isEnabled() ? 1.f : 0.5f)); g.setFont (l.getFont()); g.drawText (l.getText(), l.getBorderSize().subtractedFrom (l.getLocalBounds()), l.getJustificationType(), true);
}
void Look::drawLevelMeter (Graphics& g, int w, int h, float level) { const auto r = Rectangle<float> (0, (float) h / 2 - 3, (float) w, 6); g.setColour (col::well); g.fillRect (r); g.setColour (level > 0.95f ? col::red : col::green); g.fillRect (r.withWidth (r.getWidth() * jlimit (0.f, 1.f, std::sqrt (level)))); }
void Look::drawButtonBackground (Graphics& g, juce::Button& b, const Colour&, bool over, bool down) { const auto r = b.getLocalBounds().toFloat().reduced (0.5f); g.setColour (down ? col::well : over ? col::hover : col::raised); g.fillPath (mitre (r, 8)); g.setColour (b.hasKeyboardFocus (false) ? col::brass : col::line); g.strokePath (mitre (r, 8), PathStrokeType (1)); }
} // namespace yosegi::ui
