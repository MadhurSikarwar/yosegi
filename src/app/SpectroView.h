#pragma once
#include "Session.h"

namespace yosegi
{
/** Spectrogram under the timeline, sharing its time axis. Regions drawn on it can be lowered, raised or removed. */
class SpectroView : public juce::Component, private Session::Listener
{
public:
    explicit SpectroView (Session&); ~SpectroView() override; void paint (juce::Graphics&) override; void resized() override;
    /** Level in dB under a point in time and frequency, or NaN. For the readout and the window tests. */
    double levelAt (double frame, double hz) const; /** Also while an analysis is only planned: what is shown until then is out of date. */ bool busy() const { return pending || dueAt != 0; }

private:
    struct Canvas : juce::Component { explicit Canvas (SpectroView& v) : o (v) { setTitle ("Spectrogram"); setOpaque (true); } SpectroView& o; void paint (juce::Graphics&) override; void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override; void mouseMove (const juce::MouseEvent&) override; void mouseExit (const juce::MouseEvent&) override { o.s.setHint ({}); } void dab (juce::Point<int>, bool begins); void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override; bool moved = false; };
    struct Overlay : juce::Component { explicit Overlay (SpectroView& v) : o (v) { setInterceptsMouseClicks (false, false); } SpectroView& o; void paint (juce::Graphics&) override; };
    struct RegionBar : juce::Component { explicit RegionBar (SpectroView&); SpectroView& o; ui::NumberBox low, high, db; ui::Control level { ui::Control::Kind::bar }; ui::Button apply { "Lower", ui::Button::Style::primary }, repair { "Repair" }, remove { "Remove" }, loop { "Loop" }, close { ui::Icon::close, "Clear region" }; double gain = -12; bool editable = true; void refresh(); void resized() override; void paint (juce::Graphics&) override; };
    /** The analysed stretch now on screen. base is the timeline position of the analysed file's first frame. */
    struct Loaded { std::shared_ptr<const Spectrogram> data; int64 base = 0, from = 0, to = 0, limitA = 0, limitB = 0; String key; };
    struct Bounced { std::shared_ptr<juce::TemporaryFile> hold; juce::File file; String key; int64 from = 0, to = 0; };

    Session& s; Canvas canvas { *this }; Overlay overlay { *this }; RegionBar bar { *this }; ui::Segments mode { { "Clip", "Track", "Master", "Live" }, "Spectrogram source" }; ui::Choice scale { "Scale" }, fft { "FFT size" }, hop { "Hop" }, window { "Window" }, channel { "Channel" }; ui::NumberBox dark, bright, low, high, size; ui::Segments tool { { "Box", "Brush" }, "Spectrogram tool" }; /** The outline of a painted area, on a view that puts frame f at x (f). */ juce::Path painted (const std::vector<Dab>&, const std::function<float (double)>& x) const;
    Loaded loaded; Bounced bounced; juce::Image image; bool imageStale = true; std::atomic<bool> pending { false }; std::atomic<int> generation { 0 }; juce::uint32 dueAt = 0; juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1) }; String message; juce::VBlankAttachment frames; juce::Point<int> mouse { -1, -1 }; float playX = -1;
    std::vector<float> liveWindow, liveCol; std::unique_ptr<FFT> liveFft; int64 livePos = 0; int liveSize = 0;

    void sessionChanged (int) override; void tick(); void schedule (int ms); void load(); void render(); void showLive(); void refreshControls(); float yOf (double hz) const; double hzAt (float y) const; void paintColumn (juce::Image::BitmapData&, int x, const std::function<float (int bin)>&, int bins, double binsPerHz) const; void loopRegion();
};
} // namespace yosegi
