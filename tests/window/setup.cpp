// The page of the installer, without the installer: what it shows at each stage. Installing is tried on GitHub only, see tests/released.ps1.
#define YOSEGI_SETUP_PAGE_ONLY 1
#include "setup/Setup.cpp"

/** A picture of each stage, with its name. On the thread of the window. */
std::vector<std::pair<juce::String, juce::Image>> setupPages()
{
    std::vector<std::pair<String, juce::Image>> r; Options o; o.to = File ("C:\\Users\\You\\AppData\\Local\\Programs\\Yosegi"); auto take = [&] (const String& name, bool remove, Page::Stage s, const String& note, Extra which = Extra::ffmpeg) { auto x = o; x.remove = remove; Page p (x); p.show (s, note, which); r.push_back ({ name, p.createComponentSnapshot (p.getLocalBounds(), true, 1.25f) }); };
    take ("ask", false, Page::Stage::ask, {}); take ("fetching", false, Page::Stage::fetching, "Downloading FFmpeg, 97 of 264 MB"); take ("ready", false, Page::Stage::done, {}); take ("without", false, Page::Stage::done, "FFmpeg could not be downloaded. Check the connection to the internet, then try again. What is there already is kept."); take ("songs", false, Page::Stage::fetching, "Downloading PyTorch, 1210 of 2630 MB", Extra::songs); take ("without-songs", false, Page::Stage::done, "Failed: Downloading PyTorch. Check the connection to the internet, then try again. What is there already is kept.", Extra::songs); take ("ready-songs", false, Page::Stage::done, {}, Extra::songs); take ("remove", true, Page::Stage::ask, {}); return r;
}
/** What a screen reader says for the buttons that can be seen, first at the beginning and then after each change. */
juce::StringArray setupNames()
{
    juce::StringArray r; Page p { Options() }; auto say = [&] { juce::StringArray n; for (auto* c : p.getChildren()) if (auto* b = dynamic_cast<yosegi::ui::Button*> (c); b && b->isVisible()) n.add (static_cast<juce::Component*> (b)->createAccessibilityHandler()->getTitle()); r.add (n.joinIntoString (", ")); };
    say(); p.show (Page::Stage::fetching); say(); p.show (Page::Stage::done, "No connection."); say(); p.show (Page::Stage::done); say(); return r;
}
/** How far it is, by a line of the setup. */
double setupPart (const juce::String& line) { return Page::partOf (line); }
