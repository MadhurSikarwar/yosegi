#include "Inspector.h"
#include "Help.h"
#include "Timeline.h"

namespace yosegi
{
using namespace ui; using juce::Graphics; using juce::Colour; using juce::MouseEvent; using Just = juce::Justification;
constexpr int rowH = 24, gap = 12;

/** Effects of one family share a wood: tone, dynamics, space, repair and plugins. */
static Colour family (FxType t)
{
    switch (t)
    {
        case FxType::eq: case FxType::bass: case FxType::clarity: case FxType::saturation: case FxType::amp: return Colour (woodColour (1));
        case FxType::compressor: case FxType::multiband: case FxType::limiter: case FxType::gate: case FxType::deesser: case FxType::transient: return Colour (woodColour (5));
        case FxType::reverb: case FxType::room: case FxType::delay: case FxType::chorus: case FxType::width: return Colour (woodColour (0));
        case FxType::hum: case FxType::denoise: case FxType::declick: case FxType::declip: case FxType::pitch: case FxType::gain: return Colour (woodColour (4));
        case FxType::synth: case FxType::sampler: return Colour (woodColour (2));
        case FxType::plugin: break;
    }
    return Colour (woodColour (3));
}

/* ---------- effects ---------- */
class Inspector::FxCard : public juce::Component
{
public:
    FxCard (Session& x, Inspector& o, const String& t, const Effect& e) : track (t), id (e.id), kind (e.type), s (x), owner (o)
    {
        const auto& sp = spec (kind); for (auto* c : std::initializer_list<juce::Component*> { &power, &fold, &more }) addAndMakeVisible (c); help::explain (*this, help::effect (kind)); auto tell = [this] (juce::Component& c, const char* key) { const auto t = help::control (kind, key); help::explain (c, t); for (auto* k : c.getChildren()) help::explain (*k, t); }; power.onClick = [this] { s.editEffect (track, id, [] (Effect& q) { q.bypass = ! q.bypass; }); }; power.setTitle (String (sp.label) + " on"); fold.setTitle ("Show or hide " + String (sp.label)); fold.onClick = [this] { open = ! open; layoutChildren(); owner.layoutPage(); }; more.onClick = [this] { menu(); };
        if (kind == FxType::eq) { eq = std::make_unique<EqGraph> (s, track, id); eq->onHeight = [this] { owner.layoutPage(); }; addAndMakeVisible (*eq); }
        if (kind == FxType::sampler) { extra = std::make_unique<ui::Button> ("Load a sound..."); extra->onClick = [this] { s.openDialog ("sample", track + ":" + id); }; } if (kind == FxType::room) { extra = std::make_unique<ui::Button> ("Load a room recording..."); extra->onClick = [this] { s.openDialog ("room", track + ":" + id); }; } if (kind == FxType::denoise) { extra = std::make_unique<ui::Button> ("Learn noise"); extra->onClick = [this] { s.learnNoise (track, id); }; } if (kind == FxType::plugin) { extra = std::make_unique<ui::Button> ("Open window"); extra->onClick = [this] { auto* live = s.audio.engine().processor (id); if (Plugins::isOff (live)) { Plugins::startAgain (live); return; } if (auto* q = effect()) if (! s.plugins.showWindow (*q, live)) s.say ((live ? String() : String ("This plugin is not loaded. ")) + s.plugins.lastError, true); }; } if (extra) addAndMakeVisible (*extra);
        for (size_t i = 0; i < sp.params.size(); ++i)
        {
            const auto& p = sp.params[i]; if (p.options.size() > 4) { juce::StringArray n; for (auto* q : p.options) n.add (q); auto* g = new Choice (p.label); g->setItems (n); g->onChange = [this, i, g] { s.editEffect (track, id, [&] (Effect& q) { q.params[i] = g->index(); }); }; lists.add (g); tell (*g, p.key); addAndMakeVisible (g); controls.push_back (g); continue; }
            if (! p.options.empty()) { juce::StringArray n; for (auto* q : p.options) n.add (q); auto* g = new Segments (n, p.label); g->onPick = [this, i] (int k) { s.editEffect (track, id, [&] (Effect& q) { q.params[i] = k; }); }; choices.add (g); tell (*g, p.key); addAndMakeVisible (g); controls.push_back (g); continue; }
            auto* r = new ParamRow (p.label, p.min, p.max, p.def, p.step, p.unit, p.log); r->onEdit = [this, i] (double v, const String& k) { if (s.automated (track, lane (i))) s.writeLane (track, lane (i), v, k); else s.editEffect (track, id, [&] (Effect& q) { q.params[i] = v; }, k + "p" + String ((int) i)); }; r->slider.onMenu = [this, i] { automationMenu (lane (i)); }; r->slider.wood = family (kind); rows.add (r); tell (*r, p.key); addAndMakeVisible (r); controls.push_back (r);
        }
        if ((kind == FxType::compressor || kind == FxType::gate) && s.project().track (track)) { side = std::make_unique<Choice> ("Sidechain"); side->onChange = [this] { const int k = side->index(); s.editEffect (track, id, [&] (Effect& q) { q.sidechain = k > 0 ? sources[(size_t) k - 1] : String(); }); }; addAndMakeVisible (*side); }
        refresh();
    }
    String lane (size_t param) const { return "fx:" + id + ":" + spec (kind).params[param].key; }
    void automationMenu (const String& name)
    {
        juce::PopupMenu m; auto& S = s; const auto t = track; const bool has = s.automated (t, name); if (const auto i = s.lane (t, name)) m.addSectionHeader (i->label); item (m, has ? "Show its curve" : "Automate", [&S, t, name] { S.showLane (t, name); if (! S.automated (t, name)) if (const auto i = S.lane (t, name)) S.writeLane (t, name, i->value, "new"); }, t != "master" && s.project().track (t)); item (m, "Remove automation", [&S, t, name] { S.clearLane (t, name); }, has, {}, false, true); showMenu (m);
    }
    const Effect* effect() const { if (auto* fx = s.project().effectsOf (track)) for (auto& e : *fx) if (e.id == id) return &e; return nullptr; }
    int index() const { int i = 0; if (auto* fx = s.project().effectsOf (track)) for (auto& e : *fx) { if (e.id == id) return i; ++i; } return 0; }
    void refresh()
    {
        const auto* e = effect(); if (! e) return; off = e->bypass; label = kind == FxType::plugin ? e->pluginName : String (spec (kind).label); size_t r = 0, c = 0, l = 0; for (size_t i = 0; i < e->params.size(); ++i) if (spec (kind).params[i].options.size() > 4) lists[(int) l++]->show (juce::roundToInt (e->params[i])); else if (spec (kind).params[i].options.empty()) { rows[(int) r]->setAutomated (s.automated (track, lane (i))); rows[(int) r++]->show (e->params[i]); } else choices[(int) c++]->show (juce::roundToInt (e->params[i])); if (eq) eq->refresh(); if (kind == FxType::delay) { const bool synced = e->get ("sync") > 0.5; rows[0]->setEnabled (! synced); rows[0]->setAlpha (synced ? 0.45f : 1.f); }
        if (kind == FxType::sampler) status = e->impulse.frames > 0 ? juce::File (e->impulsePath).getFileNameWithoutExtension() : String ("No sound loaded yet"); if (kind == FxType::room) status = e->impulse.frames > 0 ? juce::File (e->impulsePath).getFileNameWithoutExtension() : e->get ("room") > 7.5 ? String ("None loaded, using the plate") : String(); if (kind == FxType::denoise) { extra->setButtonText (s.range ? "Learn from selection" : "Learn from quiet parts"); extra->setEnabled (track != "master"); status = e->noise ? "Profile learned" : track == "master" ? "Put this on a track to learn noise" : "No profile yet, so this does nothing"; } if (kind == FxType::plugin) status = Plugins::condition (s.audio.engine().processor (id));
        if (side) { sources.clear(); juce::StringArray n { "This track" }; int at = 0; for (auto& t : s.project().tracks) if (t->id != track) { sources.push_back (t->id); n.add (t->name); if (t->id == e->sidechain) at = n.size() - 1; } side->setItems (n); side->show (at); } repaint();
    }
    int idealHeight() const { if (! open) return 34; int h = 34 + 8; if (eq) h += eq->idealHeight() + 6; if (extra) h += 30; for (auto* c : controls) h += tall (c) ? rowH + 4 : rowH; if (side) h += rowH + 4; return h + 6; }
    void resized() override { layoutChildren(); }
    void layoutChildren()
    {
        auto r = getLocalBounds(); auto h = r.removeFromTop (34); h.removeFromLeft (26); power.setBounds (h.removeFromLeft (28)); more.setBounds (h.removeFromRight (28).reduced (2, 4)); fold.setButtonText (open ? "Hide" : "Show"); fold.setBounds (h.removeFromRight (46).reduced (0, 5)); header = h; r = r.reduced (gap, 0).withTrimmedTop (8);
        for (auto* c : controls) c->setVisible (open); if (eq) { eq->setVisible (open); eq->setBounds (r.removeFromTop (eq->idealHeight())); r.removeFromTop (6); } if (extra) { extra->setVisible (open); auto q = r.removeFromTop (30).withTrimmedBottom (6); extra->setBounds (q.removeFromLeft (extra->idealWidth() + 12)); statusArea = q.withTrimmedLeft (8); }
        for (auto* c : controls) if (tall (c)) c->setBounds (r.removeFromTop (rowH + 4).withTrimmedLeft (92).reduced (0, 3)); else c->setBounds (r.removeFromTop (rowH)); if (side) { side->setVisible (open); side->setBounds (r.removeFromTop (rowH + 4).withTrimmedLeft (92).reduced (0, 3)); }
    }
    void paint (Graphics& g) override
    {
        g.fillAll (col::base); g.setColour (col::raised); g.fillRect (0, 0, getWidth(), 34); const auto wood = family (kind); fillInlay (g, slant ({ 0, 0, 28, 34 }, 12, false), wood, 20, { 0, 0 }, off ? 0.78f : 0.1f); const auto dot = power.getBounds().toFloat().getCentre(); g.setColour (off ? col::faint : wood); if (off) g.strokePath (hexagon (dot, 6), juce::PathStrokeType (1.8f)); else g.fillPath (hexagon (dot, 7)); g.setColour (off ? col::dim : col::skin); g.setFont (type (13.5f, semibold)); g.drawText (off ? label + " (off)" : label, header, Just::centredLeft, true);
        if (shownGr < -0.05f) { const auto b = juce::Rectangle<float> (56, 6).withCentre ({ (float) header.getRight() - 32, 17 }); g.setColour (col::well); g.fillRect (b); g.setColour (col::brass); g.fillRect (b.withLeft (b.getRight() - b.getWidth() * std::min (1.f, -shownGr / 24))); }
        if (open) { g.setFont (type()); g.setColour (col::dim); for (auto* c : controls) if (tall (c)) g.drawText (c->getTitle(), gap, c->getY(), 88, c->getHeight(), Just::centredLeft, true); if (side) g.drawText ("Listens to", gap, side->getY(), 88, side->getHeight(), Just::centredLeft); if (extra) g.drawText (status, statusArea, Just::centredLeft, true); } g.setColour (col::line); g.fillRect (0, getHeight() - 1, getWidth(), 1); if (target) { g.setColour (col::brass); g.fillRect (0, 0, getWidth(), 2); }
    }
    void tick()
    {
        if (kind == FxType::plugin)
        {
            auto* live = s.audio.engine().processor (id); const bool off_ = Plugins::isOff (live); if (off_ != std::exchange (asleep, off_)) { extra->setButtonText (off_ ? "Start again" : "Open window"); layoutChildren(); }
            if (auto now = Plugins::condition (live); now != status) { status = now; repaint (statusArea); }
        }
        // Controls follow their curves.
        if (const auto* t = s.project().track (track); t && ! t->lanes.empty()) { int r = 0; const auto& ps = spec (kind).params; for (size_t i = 0; i < ps.size(); ++i) if (ps[i].options.empty()) { if (const auto& p = lanePoints (*t, lane (i)); ! p.empty() && r < rows.size()) rows[r]->show (curveAt (p, s.audio.heard(), false, ps[i].log)); ++r; } }
        if (kind != FxType::compressor && kind != FxType::limiter && kind != FxType::gate && kind != FxType::multiband && kind != FxType::deesser) return; const float now = s.playing() ? s.audio.engine().reduction (id) : 0.f, next = std::min (now, shownGr * 0.9f); if (std::abs (next - shownGr) > 0.05f) { shownGr = next; repaint (header); } }
    void mouseDown (const MouseEvent& e) override { if (e.mods.isPopupMenu() && e.y < 34) menu(); }
    void mouseDrag (const MouseEvent& e) override
    {
        // Dragging the title moves the effect in the chain.
        if (e.getMouseDownY() > 34 || e.getDistanceFromDragStart() < 6) return; const int y = e.getEventRelativeTo (getParentComponent()).y; if (y < getY() - 4 && index() > 0) s.moveEffect (track, id, index() - 1); else if (y > getBottom() + 4) s.moveEffect (track, id, index() + 1);
    }
    void mouseDoubleClick (const MouseEvent& e) override { if (e.y < 34) fold.triggerClick(); }
    void menu()
    {
        juce::PopupMenu m; auto& S = s; const auto t = track, i = id; const int at = index(), n = (int) s.project().effectsOf (track)->size(); if (kind == FxType::synth || kind == FxType::sampler || (kind == FxType::plugin && at == 0 && s.project().track (track) && playsNotes (*s.project().track (track)))) submenu (m, "Use another instrument", instrumentMenu (s, [&S, t, i] (Effect e) { S.plugins.closeWindow (i); S.editTrack (t, [&] (Track& q) { for (auto& x : q.effects) if (x.id == i) x = e; std::erase_if (q.lanes, [&] (auto& l) { return effectLane (l.target).first == i; }); }); })); item (m, "Move up", [&S, t, i, at] { S.moveEffect (t, i, at - 1); }, at > 0); item (m, "Move down", [&S, t, i, at] { S.moveEffect (t, i, at + 1); }, at + 1 < n); item (m, "Reset values", [&S, t, i] { S.editEffect (t, i, [] (Effect& e) { const auto d = makeEffect (e.type); e.params = d.params; if (e.type == FxType::eq) e.bands = d.bands; }); }, kind != FxType::plugin); if (const auto* e = effect(); e && kind == FxType::plugin) submenu (m, "Where it runs", placeMenu (*e)); m.addSeparator(); item (m, "Remove", [&S, t, i] { S.removeEffect (t, i); }, true, {}, false, true); showMenu (m, &more);
    }
    const String track, id; const FxType kind;

private:
    juce::PopupMenu placeMenu (const Effect& e)
    {
        using Place = Plugins::Place; juce::PopupMenu m; const auto now = s.plugins.placeOf (e);
        auto choice = [&] (const String& text, Place p) { item (m, text, [&S = s, e, p] { S.setPluginPlace (e, p); }, true, {}, now == p); };
        choice (s.plugins.apart ? "Like the others, in a process of its own" : "Like the others, inside Yosegi", Place::likeOthers); m.addSeparator();
        choice ("Always inside Yosegi", Place::inside); choice ("Always in a process of its own", Place::ownProcess); return m;
    }
    struct Dot : juce::Button { Dot() : juce::Button ({}) { setTooltip ("Turn on or bypass"); } void paintButton (Graphics&, bool, bool) override {} };
    Session& s; Inspector& owner; Dot power; ui::Button fold { "Hide", ui::Button::Style::quiet }, more { Icon::more, "Effect menu" }; std::unique_ptr<EqGraph> eq; std::unique_ptr<ui::Button> extra; std::unique_ptr<Choice> side; std::vector<String> sources; juce::OwnedArray<ParamRow> rows; juce::OwnedArray<Segments> choices; juce::OwnedArray<Choice> lists; static bool tall (juce::Component* c) { return dynamic_cast<ParamRow*> (c) == nullptr; } std::vector<juce::Component*> controls; bool open = true, off = false, target = false; String label, status; juce::Rectangle<int> header, statusArea; float shownGr = 0; bool asleep = false; // a plugin that stays off
};

class Inspector::FxPage : public Page
{
public:
    FxPage (Session& x, Inspector& o, const String& t) : s (x), owner (o), track (t) { refresh(); }
    void refresh() override
    {
        const auto* fx = s.project().effectsOf (track); if (! fx) return; bool same = cards.size() == (int) fx->size(); for (int i = 0; same && i < cards.size(); ++i) same = cards[i]->id == (*fx)[(size_t) i].id;
        if (! same) { juce::OwnedArray<FxCard> next; for (auto& e : *fx) { FxCard* keep = nullptr; for (int i = 0; i < cards.size(); ++i) if (cards[i]->id == e.id && cards[i]->kind == e.type) { keep = cards.removeAndReturn (i); break; } next.add (keep ? keep : new FxCard (s, owner, track, e)); addAndMakeVisible (next.getLast()); } cards.swapWith (next); owner.layoutPage(); } for (auto* c : cards) c->refresh(); repaint();
    }
    int idealHeight() const override { int h = 0; for (auto* c : cards) h += c->idealHeight(); return cards.isEmpty() ? 100 : h; }
    void resized() override { int y = 0; for (auto* c : cards) { const int h = c->idealHeight(); c->setBounds (0, y, getWidth(), h); y += h; } }
    void paint (Graphics& g) override { if (! cards.isEmpty()) return; g.setColour (col::dim); g.setFont (type()); g.drawFittedText (track == "master" ? "No effects on the master. The Gentle master preset adds glue compression and a true-peak limiter." : ! s.project().track (track) ? "No effects on this clip yet. What you add here is heard on this clip only, before the effects of its track." : "No effects here yet. Start from a preset for this kind of sound and adjust from there, or add effects one by one.", getLocalBounds().reduced (12, 14), Just::topLeft, 4, 1.f); }
    void tick() { for (auto* c : cards) c->tick(); }

private:
    Session& s; Inspector& owner; const String track; juce::OwnedArray<FxCard> cards;
};

/* ---------- forms ---------- */
/** Rows of labelled controls under small headings. */
struct Form : juce::Component
{
    struct Line { juce::Component* c; String label; int height; bool heading, note; }; std::vector<Line> lines; juce::OwnedArray<juce::Component> owned;
    template <typename T> T* row (const String& label, T* c, int h = 28) { owned.add (c); addAndMakeVisible (c); lines.push_back ({ c, label, h, false, false }); return c; } void heading (const String& t) { lines.push_back ({ nullptr, t, 30, true, false }); } void note (const String& t, int h) { lines.push_back ({ nullptr, t, h, false, true }); }
    int height() const { int h = 8; for (auto& l : lines) h += l.height; return h + 8; }
    void resized() override { auto r = getLocalBounds().reduced (gap, 8); for (auto& l : lines) { auto q = r.removeFromTop (l.height); if (l.c) l.c->setBounds (l.label.isEmpty() ? q.reduced (0, 2) : q.withTrimmedLeft (92).reduced (0, 2)); } }
    void paint (Graphics& g) override { auto r = getLocalBounds().reduced (gap, 8); for (auto& l : lines) { auto q = r.removeFromTop (l.height); if (l.heading) { g.setColour (col::line); g.fillRect (0, q.getY() + 3, getWidth(), 1); } if (l.label.isEmpty()) continue; g.setFont (l.heading ? type (13, semibold) : type (l.note ? 12.5f : 13.f)); g.setColour (l.heading ? col::skin : col::dim); if (l.note) g.drawFittedText (l.label, q, Just::topLeft, 5, 1.f); else g.drawText (l.label, q.withTrimmedTop (l.heading ? 5 : 0).withWidth (l.heading ? q.getWidth() : 88), Just::centredLeft, true); } }
};
struct Buttons : juce::Component { juce::OwnedArray<ui::Button> b; ui::Button* add (const String& t, std::function<void()> f) { auto* x = b.add (new ui::Button (t)); x->onClick = std::move (f); addAndMakeVisible (x); return x; } void resized() override { auto r = getLocalBounds(); for (auto* x : b) { x->setBounds (r.removeFromLeft (std::min (r.getWidth(), x->idealWidth() + 4))); r.removeFromLeft (6); } } };
struct Colours : juce::Component { std::function<void (juce::uint32)> pick; juce::uint32 now = 0; void paint (Graphics& g) override { for (int i = 0; i < 8; ++i) { const auto c = makeTrack ({}, i).colour; const auto r = juce::Rectangle<float> ((float) i * 28 + 1, 1, 25, 25); fillInlay (g, mitre (r, 7), Colour (c), 18, r.getTopLeft(), c == now ? 0.f : 0.25f); if (c == now) { g.setColour (col::skin); g.strokePath (mitre (r, 7), juce::PathStrokeType (2)); } } } void mouseDown (const MouseEvent& e) override { if (const int i = e.x / 28; i >= 0 && i < 8) pick (makeTrack ({}, i).colour); } };
struct NameField : juce::TextEditor { std::function<void (const String&)> done; NameField() { setFont (type()); setIndents (6, 4); onReturnKey = [this] { giveAwayKeyboardFocus(); }; onFocusLost = [this] { if (getText().trim().isNotEmpty()) done (getText().trim()); }; } void show (const String& t) { if (! hasKeyboardFocus (true)) setText (t, false); } };

class Inspector::TrackPage : public Page
{
public:
    TrackPage (Session& x, const String& t) : s (x), id (t)
    {
        addAndMakeVisible (form); auto edit = [this] (auto f) { return [this, f] (double v, const String& k) { s.editTrack (id, [&] (Track& q) { f (q, v); }, k); }; }; name = form.row ("Name", new NameField); name->setTitle ("Track name"); name->done = [this] (const String& v) { s.editTrack (id, [&] (Track& q) { q.name = v; }); }; colours = form.row ("Wood", new Colours, 31); colours->pick = [this] (juce::uint32 c) { s.editTrack (id, [c] (Track& q) { q.colour = c; }); };
        form.heading ("Level"); in = form.row ({}, new ParamRow ("Input gain", -24, 24, 0, 0.1, "dB")); in->onEdit = edit ([] (Track& q, double v) { q.inputGainDb = v; }); vol = form.row ({}, new ParamRow ("Volume", -60, 12, 0, 0.1, "dB")); vol->onEdit = [this] (double v, const String& k) { s.mixTrack (id, [v] (Track& q) { q.volumeDb = v <= -60 ? -120 : v; }, k); }; pan = form.row ({}, new ParamRow ("Pan", -100, 100, 0, 1, "")); pan->onEdit = edit ([] (Track& q, double v) { q.pan = v / 100; }); group = form.row ("Group", new Choice ("Group")); { juce::StringArray n { "None" }; for (char k = 'A'; k <= 'H'; ++k) n.add ("Group " + String::charToString ((juce::juce_wchar) k)); group->setItems (n); } group->onChange = [this] { s.editTrack (id, [k = group->index()] (Track& q) { q.group = k; }); }; group->setTooltip ("Tracks in one group move their faders, mutes and solos together. Hold Ctrl to move only one.");
        if (s.project().track (id)->kind == Track::Kind::audio)
        {
            form.heading ("Recording"); input = form.row ("Input", new Choice ("Recording input")); input->onChange = [this] { const int i = input->index(); s.editTrack (id, [i] (Track& q) { q.stereoInput = i % 3 == 2; q.input = i / 3 * 2 + (i % 3 == 1); }); if (s.project().track (id)->armed) s.setArmed (id, true); }; auto* b = form.row ({}, new Buttons, 30); arm = b->add ("Arm", [this] { s.setArmed (id, ! s.project().track (id)->armed); }); arm->onColour = col::red; hear = b->add ("Hear the input", [this] { const bool on = ! s.project().track (id)->monitor; if (on && ! s.project().track (id)->armed) s.setArmed (id, true); s.editTrack (id, [on] (Track& q) { q.monitor = on; }); }); form.note ("Use headphones when you hear the input, or the speakers will feed back.", 34);
        }
        form.heading ("Automation"); auto* a = form.row ({}, new Buttons, 30); auto lane = [this] (const char* l) { const auto it = s.lanes.find (id); s.showLane (id, it != s.lanes.end() && it->second == l ? String() : String (l)); }; a->add ("Volume", [lane] { lane ("volume"); }); a->add ("Pan", [lane] { lane ("pan"); }); a->add ("Mute", [lane] { lane ("mute"); }); a->add ("Clear all", [this] { s.editTrack (id, [] (Track& q) { q.volume.clear(); q.panning.clear(); q.lanes.clear(); }); }); form.note ("Right-click any effect setting to automate it, or use Auto on the track. Moving an automated control while playing draws its curve.", 50);
        form.heading ("Track"); auto* c = form.row ({}, new Buttons, 30); c->add ("Duplicate", [this] { s.duplicateTrack (id); }); c->add ("Export...", [this] { s.openDialog ("export", "track:" + id); }); c->add ("Delete", [this] { juce::MessageManager::callAsync ([&S = s, i = id] { S.removeTrack (i); }); }); refresh();
    }
    void refresh() override { const auto* t = s.project().track (id); if (! t) return; name->show (t->name); colours->now = t->colour; colours->repaint(); in->show (t->inputGainDb); vol->show (std::max (-60.0, t->volumeDb)); pan->show (t->pan * 100); group->show (t->group); if (input) { juce::StringArray n; auto* d = s.audio.devices.getCurrentAudioDevice(); const int k = std::max (2, d ? d->getActiveInputChannels().countNumberOfSetBits() : 2); for (int i = 0; i + 1 < k + 1 && i < 32; i += 2) { n.add ("Input " + String (i + 1)); n.add ("Input " + String (i + 2)); n.add ("Inputs " + String (i + 1) + " and " + String (i + 2)); } input->setItems (n); input->show (t->input / 2 * 3 + (t->stereoInput ? 2 : t->input % 2)); arm->on (t->armed); hear->on (t->monitor); } }
    int idealHeight() const override { return form.height(); } void resized() override { form.setBounds (getLocalBounds()); }

private:
    Session& s; const String id; Form form; NameField* name; Colours* colours; ParamRow *in, *vol, *pan; Choice *group, *input = nullptr; ui::Button *arm = nullptr, *hear = nullptr;
};

class Inspector::ClipPage : public Page
{
public:
    ClipPage (Session& x, const String& c) : s (x), id (c) { addAndMakeVisible (form); if (clip() && clip()->midi) buildNotes(); else build(); }
    const Clip* clip() const { return s.project().clip (id).second; }
    void build()
    {
        const auto* c = clip(); if (! c) return; edits = c->edits; const double sr = s.project().sampleRate; cut = cutMode(); if (cut >= 0) buildCut(); name = form.row ("Name", new NameField); name->setTitle ("Clip name"); name->done = [this] (const String& v) { s.editClip (id, [&] (Clip& q) { q.name = v; }); }; start = form.row ("Starts at", new NumberBox); start->setRange (0, 1e7, 4, "s"); start->setTitle ("Clip start"); start->onValue = [this, sr] (double v) { s.editClip (id, [&] (Clip& q) { q.start = (int64) std::llround (v * sr); }); };
        lock = form.row ({}, new juce::ToggleButton ("Locked in place")); lock->onClick = [this] { s.editClip (id, [on = lock->getToggleState()] (Clip& q) { q.locked = on; }); };
        if (! c->takes.empty()) { take = form.row ("Take", new Choice ("Take")); take->onChange = [this] { s.useTake (id, take->index()); }; form.note ("Split the clip and pick a take for each piece to build the best version.", 34); }
        form.heading ("Level"); gain = form.row ({}, new ParamRow ("Gain", -48, 24, 0, 0.1, "dB")); gain->onEdit = [this] (double v, const String& k) { s.editClip (id, [v] (Clip& q) { q.gainDb = v; }, k); }; auto* b = form.row ({}, new Buttons, 30); b->add ("Match to -18 LUFS", [this] { s.matchLoudness (id, -18); }); b->add ("-23", [this] { s.matchLoudness (id, -23); }); b->add ("-14", [this] { s.matchLoudness (id, -14); }); b->add ("Reset", [this] { s.editClip (id, [] (Clip& q) { q.gainDb = 0; q.level.clear(); }); }); form.note ("Drag the line on the clip to change its volume. Double-click the line to add a point.", 34);
        if (cut < 0) buildCut(); form.heading ("Fades"); const double len = std::max (10.0, (double) c->length / sr * 1000); in = form.row ({}, new ParamRow ("Fade in", 0, len, 0, 1, "ms")); out = form.row ({}, new ParamRow ("Fade out", 0, len, 0, 1, "ms")); in->onEdit = [this, sr] (double v, const String& k) { s.editClip (id, [&] (Clip& q) { q.fadeIn = std::clamp<int64> ((int64) (v / 1000 * sr), 0, q.length - q.fadeOut); }, k); }; out->onEdit = [this, sr] (double v, const String& k) { s.editClip (id, [&] (Clip& q) { q.fadeOut = std::clamp<int64> ((int64) (v / 1000 * sr), 0, q.length - q.fadeIn); }, k); }; curve = form.row ("Shape", new Segments ({ "Linear", "Equal power", "Smooth" }, "Fade shape")); curve->onPick = [this] (int i) { s.editClip (id, [i] (Clip& q) { q.curve = (FadeCurve) i; }); };
        form.heading ("Speed and pitch"); speed = form.row ({}, new ParamRow ("Speed", 25, 400, 100, 0.01, "%", true)); speed->onCommit = [this] (double v) { s.changeRecipe (id, [v] (Recipe& r) { r.speed = v / 100; }); }; pitch = form.row ({}, new ParamRow ("Pitch", -24, 24, 0, 0.01, "st")); pitch->onCommit = [this] (double v) { s.changeRecipe (id, [v] (Recipe& r) { r.semitones = v; }); }; keep = form.row ({}, new juce::ToggleButton ("Keep pitch when speed changes")); keep->onClick = [this] { s.changeRecipe (id, [on = keep->getToggleState()] (Recipe& r) { r.keepPitch = on; }); }; even = form.row ({}, new juce::ToggleButton ("Keep the level when stretching")); even->onClick = [this] { s.changeRecipe (id, [on = even->getToggleState()] (Recipe& r) { r.even = on; }); }; rev = form.row ({}, new juce::ToggleButton ("Reversed")); rev->onClick = [this] { s.changeRecipe (id, [on = rev->getToggleState()] (Recipe& r) { r.reversed = on; }); }; form.note ("1 st is a semitone and 0.01 st is one cent. Attacks keep their place when the speed changes.", 34);
        form.heading ("Spectral edits"); if (c->edits.empty()) form.note ("Drag a box on the spectrogram, or paint with the brush, to lower, repair or remove a single sound.", 34);
        for (size_t i = 0; i < c->edits.size(); ++i)
        {
            const auto& e = c->edits[i]; auto* q = form.row ({}, new Buttons, 28); q->add (String (juce::roundToInt (e.low)) + " to " + String (juce::roundToInt (e.high)) + " Hz at " + timeText ((int64) (e.start / c->speed), sr, 2), [this, i] { reveal (i); }); q->add ("Remove", [this, k = e.id] { s.changeRecipe (id, [&] (Recipe& r) { std::erase_if (r.edits, [&] (auto& w) { return w.id == k; }); }); }); if (e.heal) { form.note ("Repaired: brought down to the sound around it.", 20); continue; } auto* l = form.row ({}, new ParamRow ("Level", -60, 24, 0, 0.1, "dB")); l->show (std::max (-60.0, e.gainDb)); l->onCommit = [this, k = e.id] (double v) { s.changeRecipe (id, [&] (Recipe& r) { for (auto& w : r.edits) if (w.id == k) w.gainDb = v <= -60 ? -96 : v; }); };
        } refresh();
    }
    int cutMode() const { return s.slicing && s.slicing->of (id) ? (int) s.slicing->mode : -1; }
    void buildCut()
    {
        using Z = Slicing; form.heading (cut == Z::silence ? "Remove silence" : cut == Z::strokes ? "Split at strokes" : "Cut up"); auto* b = form.row ({}, new Buttons, 30); if (cut < 0) { b->add ("Remove silence...", [this] { s.startSlicing (Z::silence); }); b->add ("Split at strokes...", [this] { s.startSlicing (Z::strokes); }); return; }
        auto row = [this] (const char* label, double lo, double hi, double def, double step, const char* unit, double Z::*what, double scale) { auto* r = form.row ({}, new ParamRow (label, lo, hi, def, step, unit)); r->onEdit = [this, what, scale] (double v, const String&) { s.changeSlicing ([&] (Z& z) { z.*what = v / scale; if (what == &Z::threshold) z.picked = true; }); }; cuts.push_back ({ r, [this, what, scale] { return s.slicing ? (*s.slicing).*what * scale : 0; } }); };
        if (cut == Z::silence) { row ("Quieter than", -80, 0, -45, 0.5, "dB", &Z::threshold, 1); row ("For at least", 20, 2000, 250, 10, "ms", &Z::gap, 1000); row ("Keep before", 0, 500, 20, 5, "ms", &Z::before, 1000); row ("Keep after", 0, 1000, 120, 5, "ms", &Z::after, 1000); close = form.row ({}, new juce::ToggleButton ("Close the gaps")); close->onClick = [this] { s.changeSlicing ([on = close->getToggleState()] (Z& z) { z.close = on; }); }; }
        else { row ("Sensitivity", 0, 100, 50, 1, "%", &Z::sensitivity, 1); row ("Shortest", 20, 1000, 60, 5, "ms", &Z::shortest, 1000); }
        go = b->add ("Listening...", [this] { s.applySlicing(); }); go->style = ui::Button::Style::primary; bar = b; b->add ("Cancel", [this] { s.stopSlicing(); }); form.note (cut == Z::silence ? "The dark parts on the clip will go. Every piece can still be pulled open again." : "The clip will be split at every line. Pieces play on as before until you move them.", 34);
    }
    void refreshCut()
    {
        if (cut < 0 || ! s.slicing || ! go) return; for (auto& [r, get] : cuts) r->show (get()); if (close) close->setToggleState (s.slicing->close, juce::dontSendNotification); const auto& z = *s.slicing; const int n = z.pieces(); const double gone = (double) z.removed() / s.project().sampleRate; const bool some = cut == Slicing::silence ? gone > 0.001 && n > 0 : n > (int) z.parts.size();
        const auto text = ! z.ready() ? String ("Listening...") : cut == Slicing::silence ? (n == 0 ? String ("All of it is quieter") : some ? "Take out " + String (gone, 1) + " s" : String ("No silence found")) : some ? "Split into " + String (n) : String ("No strokes found"); go->setEnabled (z.ready() && some); if (go->getButtonText() != text) { go->setButtonText (text); bar->resized(); }
    }
    void buildNotes()
    {
        const double sr = s.project().sampleRate; name = form.row ("Name", new NameField); name->setTitle ("Clip name"); name->done = [this] (const String& v) { s.editClip (id, [&] (Clip& q) { q.name = v; }); }; start = form.row ("Starts at", new NumberBox); start->setRange (0, 1e7, 4, "s"); start->setTitle ("Clip start"); start->onValue = [this, sr] (double v) { s.editClip (id, [&] (Clip& q) { q.start = (int64) std::llround (v * sr); }); };
        form.heading ("Notes"); gain = form.row ({}, new ParamRow ("Loudness", -24, 24, 0, 0.1, "dB")); gain->onEdit = [this] (double v, const String& k) { s.editClip (id, [v] (Clip& q) { q.gainDb = v; }, k); }; auto* b = form.row ({}, new Buttons, 30); for (auto [l, by] : { std::pair { "-12", -12 }, { "-1", -1 }, { "+1", 1 }, { "+12", 12 } }) b->add (l, [this, by = by] { s.editClip (id, [by] (Clip& q) { for (auto& n : q.notes) n.pitch = juce::jlimit (0, 127, n.pitch + by); }); }); form.note ("Moves every note up or down by semitones.", 20); auto* c = form.row ({}, new Buttons, 30); c->add ("Turn into audio", [this] { if (auto* t = s.project().clip (id).first) s.bounceTrack (t->id); }); form.note ("Notes are edited in the piano roll under the timeline.", 20); refresh();
    }
    void reveal (size_t i) { const auto* c = clip(); const auto m = c ? s.project().media.find (c->mediaId) : s.project().media.end(); if (! c || m == s.project().media.end()) return; const auto& e = c->edits[i]; const double a = fromMedia (*c, m->second.source.frames, (double) e.start), b = fromMedia (*c, m->second.source.frames, (double) e.end), k = pitchFactor (*c); s.setSpectro ([] (SpectroSettings& q) { q.mode = SpectroSettings::clip; }); s.setRegion (Region { (int64) std::min (a, b), (int64) std::max (a, b), e.low * k, e.high * k }); s.seek ((int64) std::min (a, b)); }
    bool stale() const { const auto* c = clip(); return c && (cut != cutMode() || ! (c->edits == edits) || c->takes.empty() != (take == nullptr)); }
    void refresh() override { refreshCut(); const auto* c = clip(); if (! c || ! name) return; const double sr = s.project().sampleRate; name->show (c->name); if (take) { juce::StringArray n; for (auto& k : c->takes) n.add (k.name); take->setItems (n); take->show (c->take); } start->setValue ((double) c->start / sr); gain->show (c->gainDb); if (c->midi) return; in->show ((double) c->fadeIn / sr * 1000); out->show ((double) c->fadeOut / sr * 1000); curve->show ((int) c->curve); speed->show (c->speed * 100); pitch->show (c->semitones); lock->setToggleState (c->locked, juce::dontSendNotification); keep->setToggleState (c->keepPitch, juce::dontSendNotification); even->setToggleState (c->evenLevel, juce::dontSendNotification); even->setEnabled (c->speed != 1 || c->semitones != 0); rev->setToggleState (c->reversed, juce::dontSendNotification); }
    int idealHeight() const override { return form.height(); } void resized() override { form.setBounds (getLocalBounds()); }

private:
    Session& s; const String id; Form form; std::vector<SpectralEdit> edits; NameField* name = nullptr; NumberBox* start = nullptr; ParamRow *gain = nullptr, *in = nullptr, *out = nullptr, *speed = nullptr, *pitch = nullptr; Choice* take = nullptr; Segments* curve = nullptr; juce::ToggleButton *lock = nullptr, *keep = nullptr, *even = nullptr, *rev = nullptr, *close = nullptr;
    int cut = -1; std::vector<std::pair<ParamRow*, std::function<double()>>> cuts; ui::Button* go = nullptr; Buttons* bar = nullptr; // the settings for cutting up, while they are open
};

/* ---------- the panel ---------- */
Inspector::Inspector (Session& x) : s (x), frames (this, [this] { if (auto* p = dynamic_cast<FxPage*> (page.get())) p->tick(); })
{
    for (auto* t : { "Effects", "Track", "Clip" }) { auto* b = tabs.add (new ui::Button (t, ui::Button::Style::quiet)); addAndMakeVisible (b); b->onClick = [this, i = tabs.size() - 1] { showTab (i); }; } for (auto* b : { &bypass, &presets, &add }) addAndMakeVisible (b); addAndMakeVisible (view); view.setScrollBarsShown (true, false);
    bypass.onClick = [this] { const auto* fx = s.project().effectsOf (s.effectOwner()); if (! fx) return; const bool all = std::all_of (fx->begin(), fx->end(), [] (auto& e) { return e.bypass; }); s.editChain (s.effectOwner(), [all] (auto& q) { for (auto& e : q) e.bypass = ! all; }); }; scope.onPick = [this] (int i) { s.clipScope = i == 1; s.notify (selectionChange); }; scope.setTooltip ("Work on the effects of the whole track, or of the chosen clip alone"); addChildComponent (scope); s.onShowEffects = [this] { showTab (0); }; s.onShowClip = [this] { showTab (2); view.setViewPosition (0, 0); }; presets.onClick = [this] { presetMenu(); }; add.onClick = [this] { addMenu(); }; s.add (this); rebuild();
}
Inspector::~Inspector() { s.remove (this); s.onShowEffects = nullptr; s.onShowClip = nullptr; view.setViewedComponent (nullptr, false); }
void Inspector::showTab (int i) { tab = i; rebuild(); }
/** Shows which tab is open, and which can be opened for what is chosen now. */
void Inspector::markTabs (int open) { const auto* t = s.selectedTrack(); for (int i = 0; i < 3; ++i) { tabs[i]->on (i == open); tabs[i]->setEnabled (i == 0 || (i == 1 && t && t->kind != Track::Kind::master) || (i == 2 && s.selectedClip())); } }
void Inspector::sessionChanged (int what)
{
    if (! (what & (projectChange | selectionChange))) return; const auto* t = s.selectedTrack(); const bool clip = s.selectedClip() != nullptr; const int at = tab == 2 && ! clip ? 0 : tab == 1 && (! t || t->kind == Track::Kind::master) ? 0 : tab; const auto want = String (at) + ":" + (at == 2 ? s.clips.front() : at == 0 ? s.effectOwner() : s.track); markTabs (at);
    auto* c = dynamic_cast<ClipPage*> (page.get()); if (want != shown || (c && c->stale())) { juce::MessageManager::callAsync ([w = SafePointer<Inspector> (this)] { if (w) w->rebuild(); }); return; } if (page) page->refresh(); if (const auto* fx = s.project().effectsOf (s.effectOwner())) { const bool all = ! fx->empty() && std::all_of (fx->begin(), fx->end(), [] (auto& e) { return e.bypass; }); bypass.setButtonText (all ? "Turn all on" : "Bypass all"); bypass.setEnabled (! fx->empty()); } { const auto* chosen = s.selectedClip(); const bool two = at == 0 && chosen && ! chosen->midi; if (scope.isVisible() != two) { scope.setVisible (two); resized(); } scope.show (s.scopedClip() ? 1 : 0); } repaint();
}
void Inspector::rebuild()
{
    const auto* t = s.selectedTrack(); if (! t) return; const bool clip = s.selectedClip() != nullptr, master = t->kind == Track::Kind::master; const int at = (tab == 2 && ! clip) || (tab == 1 && master) ? 0 : tab; shown = String (at) + ":" + (at == 2 ? s.clips.front() : at == 0 ? s.effectOwner() : s.track); view.setViewedComponent (nullptr, false); page.reset();
    if (at == 0) page = std::make_unique<FxPage> (s, *this, s.effectOwner()); else if (at == 1) page = std::make_unique<TrackPage> (s, s.track); else page = std::make_unique<ClipPage> (s, s.clips.front()); view.setViewedComponent (page.get(), false); markTabs (at); for (auto* b : { &bypass, &presets, &add }) b->setVisible (at == 0); resized(); sessionChanged (projectChange);
}
void Inspector::layoutPage() { if (! page) return; const int h = page->idealHeight(), w = view.getWidth() - (h > view.getHeight() ? 10 : 0); if (page->getWidth() == w && page->getHeight() == h) page->resized(); else page->setSize (w, h); }
void Inspector::resized()
{
    auto r = getLocalBounds(); auto t = r.removeFromTop (TimelineCanvas::top).withTrimmedBottom (1).reduced (6, 8); for (auto* b : tabs) { b->setBounds (t.removeFromLeft (b->idealWidth() + 6)); t.removeFromLeft (2); } if (add.isVisible()) { auto h = r.removeFromTop (36).reduced (8, 5); add.setBounds (h.removeFromRight (add.idealWidth())); h.removeFromRight (6); presets.setBounds (h.removeFromRight (presets.idealWidth())); h.removeFromRight (4); bypass.setBounds (h.removeFromRight (76)); h.removeFromRight (4); const int w = std::min (112, h.getWidth()); scope.setBounds (h.removeFromLeft (w).withSizeKeepingCentre (w, 24)); } view.setBounds (r); layoutPage();
}
void Inspector::paint (Graphics& g) { g.fillAll (col::base); g.setColour (col::line); g.fillRect (0, TimelineCanvas::top - 1, getWidth(), 1); for (auto* b : tabs) if (b->getToggleState()) { g.setColour (col::brass); g.fillPath (slant ({ (float) b->getX() + 4, (float) TimelineCanvas::top - 5, (float) b->getWidth() - 8, 4 }, 4)); } if (add.isVisible()) if (auto* t = s.selectedTrack()) { g.setColour (col::skin); g.setFont (type (13, semibold)); if (! scope.isVisible()) g.drawText (t->name, 12, TimelineCanvas::top, bypass.getX() - 16, 36, Just::centredLeft, true); g.setColour (col::line); g.fillRect (0, TimelineCanvas::top + 35, getWidth(), 1); } }

void Inspector::presetMenu()
{
    juce::PopupMenu m; std::map<String, juce::PopupMenu> groups; std::vector<String> order; auto put = [&] (const ChainPreset& p) { if (! groups.contains (p.group)) order.push_back (p.group); item (groups[p.group], p.name, [this, p] { s.loadChain (s.effectOwner(), p.effects); s.say ("Loaded " + p.name); }); }; for (auto& p : factoryPresets()) put (p); const auto mine = s.chainPresets(); for (auto& p : mine) put (p); for (auto& g : order) submenu (m, g, groups[g]); m.addSeparator();
    item (m, "Save this chain...", [this] { s.openDialog ("savechain", s.effectOwner()); }, s.project().effectsOf (s.effectOwner()) && ! s.project().effectsOf (s.effectOwner())->empty()); if (s.scopedClip() && s.clips.size() > 1) item (m, "Use these on every chosen clip", [this] { const auto fx = s.scopedClip()->effects; const auto first = s.scopedClip()->id; s.edit ([&] (Project& p) { for (auto& id : s.clips) if (id != first) if (auto* c = p.editClip (id).second; c && ! c->midi) c->effects = cloneEffects (fx); }); }); if (! mine.empty()) { juce::PopupMenu d; for (auto& p : mine) item (d, p.name, [this, n = p.name] { s.deletePreset ("chain", n); s.say ("Deleted " + n); }, true, {}, false, true); submenu (m, "Delete", d); } showMenu (m, &presets);
}
void Inspector::addMenu()
{
    juce::PopupMenu m; for (auto& f : allSpecs()) if (f.type != FxType::plugin && f.type != FxType::synth && f.type != FxType::sampler) item (m, f.label, [this, t = f.type] { s.addEffect (s.effectOwner(), makeEffect (t)); }, true, {}, false, false, help::effect (f.type)); m.addSeparator(); std::map<String, juce::PopupMenu> makers; for (auto& d : s.plugins.known.getTypes()) if (! d.isInstrument) item (makers[d.manufacturerName.isEmpty() ? String ("Other") : d.manufacturerName], d.name, [this, d] { s.addEffect (s.effectOwner(), Plugins::effectFor (d)); }); juce::PopupMenu vst; for (auto& [n, p] : makers) submenu (vst, n, p); if (! makers.empty()) vst.addSeparator();
    item (vst, makers.empty() ? "Find VST3 plugins" : "Look again", [this] { s.findPlugins(); }); item (vst, "Run each in a process of its own", [this] { s.setPluginsApart (! s.plugins.apart); }, true, {}, s.plugins.apart); item (vst, "Do not wait for them (adds delay)", [this] { s.setPluginsLater (! oneBlockLater); }, s.plugins.apart, {}, oneBlockLater); submenu (m, "VST3 plugins", vst); showMenu (m, &add);
}
} // namespace yosegi
