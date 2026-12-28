// The page of the installer, without the installer: what it shows at each stage. Installing is tried on GitHub only, see tests/released.ps1.
#define YOSEGI_SETUP_PAGE_ONLY 1
#include "setup/Setup.cpp"

/** A picture of each stage, with its name. On the thread of the window. */
std::vector<std::pair<juce::String, juce::Image>> setupPages()
{
    std::vector<std::pair<String, juce::Image>> r; Options o; o.to = File ("C:\\Users\\You\\AppData\\Local\\Programs\\Yosegi"); auto take = [&] (const String& name, bool remove, Page::Stage s, const String& note) { auto x = o; x.remove = remove; Page p (x); p.show (s, note); r.push_back ({ name, p.createComponentSnapshot (p.getLocalBounds(), true, 1.25f) }); };
    take ("ask", false, Page::Stage::ask, {}); take ("fetching", false, Page::Stage::fetching, "Downloading FFmpeg, 97 of 264 MB"); take ("ready", false, Page::Stage::done, {}); take ("without", false, Page::Stage::done, "FFmpeg could not be downloaded. Check the connection to the internet, then try again. What is there already is kept."); take ("remove", true, Page::Stage::ask, {}); return r;
}
/** How far it is, by a line of the setup. */
double setupPart (const juce::String& line) { return Page::partOf (line); }
