#pragma once
#include "Look.h"
#include "Session.h"

namespace yosegi
{
/** Contents of a dialog. The frame around it draws the title and closes it. */
class DialogBody : public juce::Component
{
public:
    String title; int wantWidth = 460, wantHeight = 200; std::function<void()> close; /** Buttons at the bottom right, last one first. */ juce::OwnedArray<ui::Button> footer; virtual bool canClose() const { return true; } /** Does the dialog's work without asking for a file name. Used by the window tests. */ virtual void runTo (const juce::File&) {} /** The same for several files that go into one folder. */ virtual void runInto (const juce::File&) {}

protected:
    ui::Button* button (const String& label, std::function<void()> run, ui::Button::Style = ui::Button::Style::normal);
};

class DialogFrame : public juce::Component
{
public:
    explicit DialogFrame (std::unique_ptr<DialogBody>); void paint (juce::Graphics&) override; void resized() override; bool keyPressed (const juce::KeyPress&) override; void mouseDown (const juce::MouseEvent&) override; void refit() { resized(); repaint(); } std::unique_ptr<DialogBody> body; std::function<void()> onClose;

private:
    juce::Rectangle<int> box; ui::Button x { ui::Icon::close, "Close" }; void ask() { if (body->canClose()) onClose(); }
};

/** Builds a dialog by name: export, convert, inspect, separate, align, shortcuts, about, recover, audio, savechain, extras. */
std::unique_ptr<DialogBody> makeDialog (Session&, const String& name, const String& arg);
std::unique_ptr<DialogBody> convertDialog (Session&); std::unique_ptr<DialogBody> inspectDialog (Session&, const String& file);
/** "Save changes?" with what to do for each answer. */
std::unique_ptr<DialogBody> saveQuestion (const String& project, std::function<void()> save, std::function<void()> discard);
struct Shortcut { const char* keys; const char* what; }; const std::vector<Shortcut>& shortcuts();
} // namespace yosegi
