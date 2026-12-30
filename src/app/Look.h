#pragma once
#include "Inlay.h"
#include "core/Dsp.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

/** Colours, type and controls shared by every panel. The ornament itself is in Inlay.h. */
namespace yosegi::ui
{
namespace col
{
/** Black lacquer in four depths, pale wood for text, gold wood for values, vermilion lacquer for the one thing to press. */
inline const juce::Colour well { 0xff120b09 }, base { 0xff1b1310 }, raised { 0xff2d211b }, hover { 0xff403026 }, line { 0xff4c392d }, frame { 0xff80634e }, edge { 0xff0a0605 }, skin { 0xfffbeccb }, text { 0xffdfcfb0 }, dim { 0xffb8a285 }, faint { 0xff84705b },
    brass { 0xffecae2e }, brassDeep { 0xff8a5f1c }, red { 0xffd8432b }, lacquer { 0xffc4321d }, orange { 0xffe97b2a }, green { 0xff9fb03c }, blue { 0xff3aa59b }, ink { 0xff1a0d0a };
}

enum Weight { regular, medium, semibold };
juce::Font type (float size = 13.f, Weight = regular);
int textWidth (const juce::String&, const juce::Font&);

enum class Icon { none, play, pause, stop, start, loop, record, undo, redo, close, plus, minus, split, arrow, more, click };
void draw (juce::Graphics&, Icon, juce::Rectangle<float>, juce::Colour);

/** Text or icon button. */
class Button : public juce::Button
{
public:
    enum class Style { normal, quiet, primary, tag, segment };
    /** It has no title of its own, so that a screen reader always says what stands on it, also when that changes. */
    explicit Button (const juce::String& label = {}, Style s = Style::normal) : juce::Button (label), style (s) { setWantsKeyboardFocus (true); setMouseClickGrabsKeyboardFocus (false); }
    Button (Icon i, const juce::String& name, Style s = Style::quiet) : juce::Button (name), icon (i), style (s) { setTitle (name); setTooltip (name); setMouseClickGrabsKeyboardFocus (false); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    int idealWidth() const { return icon != Icon::none ? 26 : textWidth (getButtonText(), type()) + 20; }
    juce::Button* on (bool state) { setToggleState (state, juce::dontSendNotification); return this; }
    Icon icon = Icon::none; Style style; juce::Colour onColour = col::skin; bool first = false, last = false; // ends of a row of segments stay straight
};

/** A number that can be typed. Accepts units, and k for thousands. */
class NumberBox : public juce::Label
{
public:
    NumberBox();
    void setRange (double lo, double hi, int decimals, const juce::String& unitText) { min = lo; max = hi; digits = decimals; unit = unitText; }
    void setValue (double v) { value = v; if (! isBeingEdited()) setText (format (v), juce::dontSendNotification); }
    juce::String format (double) const;
    juce::String forNothing; // what stands there instead of a zero, where a zero means that nothing has been set
    std::function<void (double)> onValue;

private:
    double value = 0, min = -1e12, max = 1e12; int digits = 1; juce::String unit;
    juce::TextEditor* createEditorComponent() override;
    void textWasEdited() override;
};

/** Slider that resets on double-click and tells when a gesture begins, so one drag becomes one undo step. */
class Control : public juce::Slider
{
public:
    enum class Kind { bar, knob, fader };
    explicit Control (Kind);
    void setSpec (double min, double max, double def, double step, bool log = false);
    void show (double v) { if (! isMouseButtonDown()) setValue (v, juce::dontSendNotification); }
    /** Called with the new value and a key that is the same for the whole gesture. */
    std::function<void (double, const juce::String& gesture)> onEdit;
    /** Called for a right click, which never moves the control. */
    std::function<void()> onMenu;
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::Slider::mouseDown (e); else if (onMenu) onMenu(); }
    void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::Slider::mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::Slider::mouseUp (e); }
    Kind kind; double zero = 0; juce::Colour wood = col::brass;

private:
    int gesture = 0; void startedDragging() override; void valueChanged() override; void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
};

/** Name, slider and number in one row. */
class ParamRow : public juce::Component
{
public:
    ParamRow (const juce::String& name, double min, double max, double def, double step, const juce::String& unit, bool log = false);
    void show (double v) { slider.show (v); box.setValue (v); }
    std::function<void (double, const juce::String& gesture)> onEdit;
    /** For values that are expensive to apply: called once when the control is let go. */
    std::function<void (double)> onCommit;
    void resized() override; void paint (juce::Graphics&) override;
    Control slider { Control::Kind::bar }; NumberBox box; int labelWidth = 92, boxWidth = 76;
    /** Marks a value that a curve moves. */
    void setAutomated (bool on) { if (automated != on) { automated = on; repaint(); } }
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && slider.onMenu) slider.onMenu(); }

private:
    juce::String name; bool automated = false;
};

/** Choices side by side, one of them active. */
class Segments : public juce::Component
{
public:
    explicit Segments (const juce::StringArray& labels, const juce::String& name = {});
    void show (int index); void setTooltip (const juce::String& t) { for (auto* b : buttons) b->setTooltip (t); } void resized() override; std::function<void (int)> onPick; juce::OwnedArray<Button> buttons;
};

/** Drop-down with typed values behind the labels. */
class Choice : public juce::ComboBox
{
public:
    explicit Choice (const juce::String& name) : juce::ComboBox (name) { setTitle (name); }
    void setItems (const juce::StringArray& labels) { clear (juce::dontSendNotification); for (int i = 0; i < labels.size(); ++i) addItem (labels[i], i + 1); }
    void show (int index) { setSelectedId (index + 1, juce::dontSendNotification); }
    int index() const { return getSelectedId() - 1; }
};

/** Draggable divider between panels. */
class Divider : public juce::Component
{
public:
    Divider (bool upright, const juce::String& name) : vertical (upright) { setTitle (name); setMouseCursor (upright ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor); setRepaintsOnMouseActivity (true); }
    std::function<int()> get; std::function<void (int)> set; int sign = 1;
    void paint (juce::Graphics& g) override { g.fillAll (isMouseOverOrDragging() ? col::brassDeep : col::edge); }
    void mouseDown (const juce::MouseEvent&) override { from = get(); }
    void mouseDrag (const juce::MouseEvent& e) override { const auto d = e.getEventRelativeTo (getParentComponent()).getOffsetFromDragStart(); set (from + sign * (vertical ? d.x : d.y)); }

private:
    bool vertical; int from = 0;
};

class Look : public juce::LookAndFeel_V4
{
public:
    Look();
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return 6; }
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return type(); }
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawPopupMenuBackground (juce::Graphics&, int, int) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>&, bool, bool, bool, bool, bool, const juce::String&, const juce::String&, const juce::Drawable*, const juce::Colour*) override;
    void getIdealPopupMenuItemSize (const juce::String&, bool, int, int&, int&) override;
    juce::Font getPopupMenuFont() override { return type(); }
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int, int, int, int, bool, int, int, bool, bool) override;
    int getDefaultScrollbarWidth() override { return 10; }
    void fillTextEditorBackground (juce::Graphics&, int, int, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int, int, juce::TextEditor&) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return type(); }
    void drawLevelMeter (juce::Graphics&, int, int, float) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
};

/** A number with exactly this many decimals. (JUCE prints all of them when asked for none.) */
inline juce::String num (double v, int decimals) { return decimals > 0 ? juce::String (v, decimals) : juce::String ((int64) std::llround (v)); }
/** Minutes, seconds and as many decimals as asked for. */
juce::String timeText (int64 frames, double rate, int decimals = 3);
} // namespace yosegi::ui
