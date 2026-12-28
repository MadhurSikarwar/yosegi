#pragma once
#include "Look.h"
#include "Session.h"

namespace yosegi
{
/** Adds an entry to a menu. */
void item (juce::PopupMenu&, const String& label, std::function<void()> action, bool enabled = true, const String& key = {}, bool ticked = false, bool danger = false, const String& what = {} /* it is for, where its name alone does not lead to that */);
/** A menu that opens beside its entry. */
void submenu (juce::PopupMenu&, const String& label, const juce::PopupMenu&, bool enabled = true);
void showMenu (juce::PopupMenu, juce::Component* at = nullptr);
/** Built-in sounds and plugin instruments. Without `use`, the chosen one goes on a new track. */
juce::PopupMenu instrumentMenu (Session&, std::function<void (Effect)> use = {});

/** What can be done with a selected stretch of sound. */
juce::PopupMenu selectionMenu (Session&);

constexpr int headWidth = 232;

/** Clips, automation, markers and the ruler. Painted into a buffer that is redrawn only when something changes. */
class TimelineCanvas : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget, private juce::Timer
{
public:
    explicit TimelineCanvas (Session&);
    static constexpr int bar = 17; /* the name bar of a clip, which moves it */ static constexpr int ruler = 26, marks = 18, top = ruler + marks;
    static double linePos (double db); /* of the volume line, from 0 at the bottom to 1 */ int scroll = 0; std::function<void()> onScroll; int contentHeight() const;
    void paint (juce::Graphics&) override; void resized() override;
    void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override; void mouseMove (const juce::MouseEvent&) override; void mouseExit (const juce::MouseEvent&) override; void mouseDoubleClick (const juce::MouseEvent&) override; void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override; void mouseMagnify (const juce::MouseEvent&, float) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; } void fileDragEnter (const juce::StringArray&, int, int) override { dropping = true; repaint(); } void fileDragExit (const juce::StringArray&) override { dropping = false; repaint(); } void filesDropped (const juce::StringArray&, int, int) override;
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("media:"); } void itemDragEnter (const SourceDetails&) override { dropping = true; repaint(); } void itemDragExit (const SourceDetails&) override { dropping = false; repaint(); } void itemDropped (const SourceDetails&) override;
    bool dragging() const { return drag != nullptr; }
    double x (double frame) const { return (frame - s.view.start) / s.view.fpp; }
    double frameAt (double px) const { return std::max (0.0, s.view.start + px * s.view.fpp); }

private:
    enum class Part { ruler, marks, marker, tempo, nothing, lane, header, line, linePoint, rangeStart, rangeEnd, clip, left, right, fadeIn, fadeOut, point };
    struct Hit { Part part = Part::nothing; String track, clip, marker; int point = -1, y = 0; };
    Hit hot; // the automation point under the pointer
    Session& s; bool dropping = false; int hoverX = -1; std::unique_ptr<juce::TextEditor> rename;
    using Drag = std::function<void (const juce::MouseEvent&, const String& key)>; Drag drag; std::function<void (bool moved)> release; bool moved = false; int dragId = 0;
    Hit hit (juce::Point<int>) const; std::vector<int64> targets (const std::set<String>& skip) const; int64 snapped (double frame, const std::vector<int64>&) const;
    /** Up to `lap` the clip crossfades with an earlier one, which stays visible underneath. */ void paintClip (juce::Graphics&, const Track&, const Clip&, int y, int h, int64 lap, bool wave); /* very narrow clips come in two rounds, or each would cover the waveform of the one before */ void paintNotes (juce::Graphics&, const Track&, const Clip&, juce::Rectangle<float>, float top); void paintAutomation (juce::Graphics&, const Track&, const String& lane, int y);
    void rangeDrag (const juce::MouseEvent&, std::function<void()> click); void lineDrag (const Hit&, const juce::MouseEvent&); bool hasLine (const Track&, const Clip&) const; float lineY (double db, int y, int h) const; double lineAt (float py, int y, int h) const; String bubble; juce::Point<float> bubbleAt; /* the value under the pointer during a drag */ void soundDrag (int64 anchor, const String& track, std::set<String> keep, std::function<void()> click); int64 edgeNear (double frame, const String& track, const std::vector<int64>& targets) const; void clipDrag (const Hit&, const juce::MouseEvent&); void edgeDrag (const Hit&, bool stretch); void slideDrag (const Hit&, const juce::MouseEvent&); bool refuse (const std::vector<String>& clipIds);
    /** Scrolls while a drag is held near the edge of the view. */ void timerCallback() override; std::unique_ptr<juce::MouseEvent> last; bool scrolls = true; double rawAt (double px) const { return s.view.start + px * s.view.fpp; }
    struct Stretching { std::vector<String> clips; int64 start = 0, end = 0; }; std::optional<Stretching> stretching; std::map<String, int> groups; /* how many clips each group has, while painting */ String hintFor (const Hit&) const; void pointDrag (const Hit&, const juce::MouseEvent&); void menuFor (const Hit&, double frame); void renameMarker (const String&);
};

/** Name and switches of one track, at the left of its clips. */
class TrackHead : public juce::Component
{
public:
    TrackHead (Session&, const String& trackId); void refresh(); void paint (juce::Graphics&) override; void resized() override; void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseMove (const juce::MouseEvent&) override; void mouseDoubleClick (const juce::MouseEvent&) override { name.showEditor(); }
    const String id; void showLevel(); static constexpr int badge = 46;

private:
    Session& s; juce::Label name; ui::Button mute { "M", ui::Button::Style::tag }, solo { "S", ui::Button::Style::tag }, arm { "R", ui::Button::Style::tag }, lane { "Auto", ui::Button::Style::tag }, more { ui::Icon::more, "Track menu" }; int startHeight = 0; bool sizing = false; float level = -90, input = 0; juce::uint32 over = 0; void menu();
};

/** The whole project in miniature. Dragging it moves the view. */
class Overview : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Overview (Session& x) : s (x) { setTitle ("Overview"); setTooltip ("The whole project. Drag to move, double-click to show everything."); setMouseCursor (juce::MouseCursor::DraggingHandCursor); } void paint (juce::Graphics&) override; void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseDoubleClick (const juce::MouseEvent&) override { s.fit(); }

private:
    Session& s; double grab = 0; double length() const { return std::max ({ (double) s.project().end() * 1.04, s.view.start + s.viewWidth * s.view.fpp, 1.0 }); }
};

class Timeline : public juce::Component, private Session::Listener
{
public:
    explicit Timeline (Session&); ~Timeline() override; void resized() override; void paint (juce::Graphics&) override; TimelineCanvas canvas;

private:
    struct Playhead : juce::Component { explicit Playhead (Timeline& t) : owner (t) { setInterceptsMouseClicks (false, false); } void paint (juce::Graphics&) override; Timeline& owner; float x = -10; };
    struct Heads : juce::Component { void paint (juce::Graphics& g) override { g.fillAll (ui::col::base); } };
    Session& s; Playhead playhead { *this }; Heads heads; juce::OwnedArray<TrackHead> rows; Overview overview; ui::Button addTrack { ui::Icon::plus, "Add track or bus" }; juce::VBlankAttachment frames; int meterTick = 0; float overX = -1;
    void sessionChanged (int) override; void layoutHeads(); void tick();
};
} // namespace yosegi
