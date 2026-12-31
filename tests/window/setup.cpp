// The page of the installer, without the installer: what it shows at each stage. Installing is tried on GitHub only, see tests/released.ps1.
#define YOSEGI_SETUP_PAGE_ONLY 1
#include "setup/Setup.cpp"

static std::vector<Download> leftBehind() { return { { "FFmpeg", "Opens and saves files", {}, 462000000 }, { "Tools", "PyTorch and Python, for separating songs", {}, 1310000000 }, { "Models", "Fast, Voice, Six stems", {}, 1010000000 } }; }
/** A picture of each stage, with its name. On the thread of the window. */
std::vector<std::pair<juce::String, juce::Image>> setupPages()
{
    std::vector<std::pair<String, juce::Image>> r; Options o; o.to = File ("C:\\Users\\You\\AppData\\Local\\Programs\\Yosegi"); auto picture = [&] (const String& name, Page& p) { r.push_back ({ name, p.createComponentSnapshot (p.getLocalBounds(), true, 1.25f) }); };
    auto take = [&] (const String& name, bool remove, Page::Stage s, const String& note, Extra which = Extra::ffmpeg, const String& model = {}) { auto x = o; x.remove = remove; Page p (x, 0); p.show (s, note, which, model); picture (name, p); };
    take ("ask", false, Page::Stage::ask, {}); take ("fetching", false, Page::Stage::fetching, "Downloading FFmpeg, 97 of 264 MB"); take ("ready", false, Page::Stage::done, {}); take ("without", false, Page::Stage::done, "FFmpeg could not be downloaded. Check the connection to the internet, then try again. What is there already is kept."); take ("songs", false, Page::Stage::fetching, "Downloading PyTorch, 1210 of 2630 MB", Extra::songs); take ("without-songs", false, Page::Stage::done, "Failed: Downloading PyTorch. Check the connection to the internet, then try again. What is there already is kept.", Extra::songs); take ("ready-songs", false, Page::Stage::done, {}, Extra::songs); take ("remove", true, Page::Stage::ask, {});
    take ("model", false, Page::Stage::fetching, "Downloading SCNet XL, 97 of 214 MB", Extra::model, "High quality"); take ("without-model", false, Page::Stage::done, "The models for Fast, High quality and Voice are missing. The model could not be downloaded (The read operation timed out). Check the connection, then try again.", Extra::model); take ("ready-model", false, Page::Stage::done, {}, Extra::model);
    // What was found on the computer: nothing, all of it, and one that is too old. Then what would be left behind.
    auto look = [&] (const String& name, const yosegi::FFmpegSupport& f, bool tools, bool open) { auto x = o; x.songs = open; Page p (x, 0); Page::Here h; h.ffmpeg = f; h.looked = true; h.tools = tools; p.found (h); picture (name, p); };
    yosegi::FFmpegSupport good; good.works = good.caged = good.used = true; good.version = "9.1"; auto old = good; old.version = "8.1.1"; old.old = true; look ("nothing-here", {}, false, false); look ("all-here", good, true, false); look ("old-here", old, false, true);
    { auto x = o; x.remove = true; Page p (x, 0); p.found (leftBehind()); picture ("remove-downloads", p); p.show (Page::Stage::fetching, "Deleting python..."); picture ("removing-downloads", p); p.show (Page::Stage::done, "Not deleted, because it is in use or was skipped: Tools. It is in C:\\Users\\You\\.yosegi."); picture ("removed-downloads", p); }
    take ("not-trusted", false, Page::Stage::done, "The models for Fast and High quality are missing. This computer does not trust the connection to github.com (certificate has expired). Are its date and time right? If so, a virus scanner or this network may stand in between.", Extra::model);
    o.songs = true; { Page p (o, 0); picture ("list", p); } { Page p (o, 5991); picture ("list-card", p); } return r;
}
/** What a screen reader says for the buttons that can be seen, first at the beginning and then after each change. */
juce::StringArray setupNames()
{
    juce::StringArray r; Page p { Options(), 0 }; auto say = [&] { juce::StringArray n; for (auto* c : p.getChildren()) if (auto* b = dynamic_cast<yosegi::ui::Button*> (c); b && b->isVisible()) n.add (static_cast<juce::Component*> (b)->createAccessibilityHandler()->getTitle()); r.add (n.joinIntoString (", ")); };
    say(); p.show (Page::Stage::fetching); say(); p.show (Page::Stage::done, "No connection."); say(); p.show (Page::Stage::done); say(); return r;
}
/** How far it is, by a line of the setup. */
double setupPart (const juce::String& line) { return Page::partOf (line); }

/** What the list of models offers, before and after its box is ticked, on a computer with a card of so many MB. The options are those of the command line, and `press` names the boxes that are pressed then. */
juce::StringArray setupList (const juce::String& line, int card, const juce::StringArray& press)
{
    juce::StringArray r; Page p (read (line), card); auto boxes = [&] { std::vector<juce::ToggleButton*> n; for (auto* c : p.getChildren()) if (auto* b = dynamic_cast<juce::ToggleButton*> (c); b && b->isVisible()) n.push_back (b); return n; };
    auto say = [&] { juce::StringArray n; for (auto* b : boxes()) if (b->getTitle().isNotEmpty()) n.add (b->getTitle() + (b->getToggleState() ? " on" : " off") + (b->isEnabled() ? "" : ", fixed")); r.add (String (p.getHeight()) + ": " + n.joinIntoString (" / ")); if (! n.isEmpty()) r.add (p.sum()); }; say();
    for (auto& name : press) { for (auto* b : boxes()) if (b->getButtonText().startsWith (name)) { b->setToggleState (! b->getToggleState(), juce::dontSendNotification); b->onClick(); break; } } if (! press.isEmpty()) say(); return r;
}
/** A window with the page, at the lower edge of the screen and never shown: how much taller it gets with the list, and whether all of it is still on the screen. */
juce::String setupWindow()
{
    juce::DocumentWindow w ("Yosegi Setup", juce::Colours::black, juce::DocumentWindow::closeButton); w.setUsingNativeTitleBar (true); auto* p = new Page (Options(), 0); w.setContentOwned (p, true); w.setResizable (false, false); const auto screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.toNearestInt(); w.setTopLeftPosition (screen.getX() + 60, screen.getBottom() - w.getHeight()); const int before = w.getHeight();
    for (auto* c : p->getChildren()) if (auto* b = dynamic_cast<juce::ToggleButton*> (c); b && b->getButtonText().startsWith ("Also set up")) { b->setToggleState (true, juce::dontSendNotification); b->onClick(); break; }
    return String (w.getHeight() - before) + " taller, " + (screen.contains (w.getBounds()) ? "on the screen" : "not on the screen: " + w.getBounds().toString() + " of " + screen.toString());
}
/** What the installer makes of its options: which models, and what is wrong with them. */
juce::String setupOptions (const juce::String& line) { const auto o = read (line); return String (o.songs ? "songs " : "") + o.models.joinIntoString (",") + "|" + o.wrong; }

/** The page as it fetches, from a folder that looks like an installed Yosegi. */
static std::unique_ptr<Page> running;
void setupRun (const juce::File& to, const juce::String& models) { auto o = read ("/models " + models); o.to = to; running = std::make_unique<Page> (o, 0); running->show (Page::Stage::done, "Not yet."); }
/** Presses a button of it. */
void setupPress (const juce::String& name) { if (running) for (auto* c : running->getChildren()) if (auto* b = dynamic_cast<yosegi::ui::Button*> (c); b && b->isVisible() && b->getButtonText() == name) { b->onClick(); return; } }
/** Its headline and which buttons there are. */
juce::String setupSays() { if (! running) return {}; juce::StringArray n { running->getTitle() }; for (auto* c : running->getChildren()) if (auto* b = dynamic_cast<yosegi::ui::Button*> (c); b && b->isVisible()) n.add (b->getButtonText()); return n.joinIntoString (" | ") + " | " + running->said(); }
void setupEnd() { running.reset(); }

/** What the page says about this computer: each line that can be seen, as a screen reader says it, with its note. */
static juce::String linesOf (Page& p) { juce::StringArray n; for (auto* c : p.getChildren()) if (auto* l = dynamic_cast<Page::Line*> (c); l && l->isVisible()) n.add (l->getTitle() + " (" + l->note + ")"); return n.joinIntoString (" / "); }
juce::String setupFound (const juce::String& version, bool works, bool caged, bool old, bool tools, bool open)
{
    auto o = read (open ? "/separation" : ""); o.to = File::getSpecialLocation (File::tempDirectory).getChildFile ("no Yosegi is here"); Page p (o, 0); const auto before = linesOf (p); Page::Here h; h.looked = true; h.tools = tools; h.ffmpeg.version = version; h.ffmpeg.works = works; h.ffmpeg.caged = caged; h.ffmpeg.old = old; p.found (h); return before + " # " + linesOf (p) + (open ? " # " + p.sum() : String());
}
/** The page looks for itself, at the FFmpeg and the Python that the tests work with. */
void setupLook (const juce::File& to) { auto o = Options(); o.to = to; running = std::make_unique<Page> (o, 0); running->look(); }
juce::String setupLines() { return running ? linesOf (*running) : juce::String(); }
/** The page that removes, as it looks at what was downloaded. With `tick`, all of that goes as well. */
void setupRemove (const juce::File& to) { auto o = read ("/remove /noshortcuts /noregistry"); o.to = to; running = std::make_unique<Page> (o, 0); running->look(); }
void setupTick() { if (running) for (auto* c : running->getChildren()) if (auto* b = dynamic_cast<juce::ToggleButton*> (c); b && b->isVisible()) { b->setToggleState (! b->getToggleState(), juce::dontSendNotification); b->onClick(); return; } }
/** Which version of FFmpeg the installer takes for the right one, and how large it is. */
juce::String setupVersion() { return String (ffmpegVersion) + " " + String (ffmpegBytes); }
