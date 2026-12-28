#pragma once
#include "Dialogs.h"
#include "Inspector.h"
#include "MediaPanel.h"
#include "Mixer.h"
#include "PianoRoll.h"
#include "SpectroView.h"
#include "Start.h"
#include "Timeline.h"

namespace yosegi
{
/** Everything inside the window: toolbar, panels, status bar, messages and dialogs. */
class Shell : public juce::Component, public juce::DragAndDropContainer, private Session::Listener
{
public:
    explicit Shell (Session&); ~Shell() override; void paint (juce::Graphics&) override; void resized() override; bool keyPressed (const juce::KeyPress&) override; bool keyStateChanged (bool) override;
    void showDialog (std::unique_ptr<DialogBody>); void closeDialog(); DialogBody* dialog() const { return frame ? frame->body.get() : nullptr; }
    /** Runs the action once unsaved changes have been saved or given up. */
    void whenSafe (std::function<void()>); void open (const juce::File&); void save (bool as, std::function<void()> then = {}); std::function<void (const String&)> onTitle;
    MediaPanel media; Timeline timeline; SpectroView spectro; PianoRoll piano; Inspector inspector; Transport transport; Mixer mixer; Start start;

private:
    /** A hint says what a thing is called, and what it is for. */
    struct Tips : juce::TooltipWindow { using juce::TooltipWindow::TooltipWindow; String getTipFor (juce::Component&) override; };
    /** Looks what lies under the mouse, for the line at the bottom. */
    struct Watch : juce::Timer { explicit Watch (Shell& x) : shell (x) { startTimerHz (8); } void timerCallback() override; Shell& shell; juce::Component::SafePointer<juce::Component> last; };
    struct Status : juce::Component { String about; /* what lies under the mouse */ explicit Status (Session& x) : s (x) {} Session& s; juce::OwnedArray<ui::Button> stops; std::vector<int> ids; void refresh(); void paint (juce::Graphics&) override; void resized() override; };
    struct Notices : juce::Component { explicit Notices (Session& x) : s (x) { setInterceptsMouseClicks (false, true); } Session& s; juce::OwnedArray<ui::Button> actions; std::vector<juce::Rectangle<int>> boxes; void refresh(); void paint (juce::Graphics&) override; };
    struct Name : juce::Component, juce::SettableTooltipClient { String text; void paint (juce::Graphics& g) override { g.setColour (ui::col::skin); g.setFont (ui::type (13.5f, ui::semibold)); g.drawText (text, getLocalBounds(), juce::Justification::centredLeft, true); } };
    using B = ui::Button; Session& s; B file { "File" }, undo { ui::Icon::undo, "Undo (Ctrl+Z)" }, redo { ui::Icon::redo, "Redo (Ctrl+Y)" }, arrow { ui::Icon::arrow, "Select tool (V)" }, cut { ui::Icon::split, "Split tool (C)" }, snap { "Snap", B::Style::quiet }, follow { "Follow", B::Style::quiet }, split { "Split", B::Style::quiet }, twin { "Duplicate", B::Style::quiet }, crop { "Crop", B::Style::quiet }, align { "Align...", B::Style::quiet }, beats { "Find beats", B::Style::quiet }, cutSound { "Cut", B::Style::quiet }, copySound { "Copy", B::Style::quiet }, deleteSound { "Delete", B::Style::quiet }, closeGap { "Close gap", B::Style::quiet }, volume { "Volume", B::Style::quiet }, fadeIn { "Fade in", B::Style::quiet }, fadeOut { "Fade out", B::Style::quiet }, soundFx { "Effects...", B::Style::quiet }, more { "More...", B::Style::quiet }, fit { "Fit", B::Style::quiet }, out { ui::Icon::minus, "Zoom out (-)" }, in { ui::Icon::plus, "Zoom in (+)" }, exportButton { "Export", B::Style::primary }; Name name; juce::Rectangle<int> brand; Status status { s }; Notices notices { s };
    int leftW = 236, rightW = 372, spectroH = 208, bottomH = 284; bool fitted = true; /* heights follow the window until a divider is dragged */ ui::Divider d1 { true, "Media width" }, d2 { true, "Inspector width" }, d3 { false, "Spectrogram height" }, d4 { false, "Mixer height" }; std::unique_ptr<DialogFrame> frame; std::unique_ptr<juce::FileChooser> chooser; Tips tips { this, 600 };
    void sessionChanged (int) override; bool soundTools = false; std::map<int, int> played; int octave = 60; Watch watch { *this }; bool playLetter (const juce::KeyPress&); void fileMenu(); void request (const String& name, const String& arg); void loadLayout(); void saveLayout() const;
};
} // namespace yosegi
