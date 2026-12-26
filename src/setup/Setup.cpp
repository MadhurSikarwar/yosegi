// Installs and removes Yosegi for the current user. Nothing here needs administrator rights.
// Options: /quiet, /to <folder>, /noshortcuts, /noregistry, /remove
#include "app/Look.h"
#include "core/System.h"

using namespace yosegi::ui;
using juce::File; using juce::Graphics; using juce::String; using Just = juce::Justification;

namespace
{
const char* const uninstaller = "Remove Yosegi.exe"; const char* const listName = "installed.txt"; /* what has been put there, one file on each line */ const String keyRoot ("HKEY_CURRENT_USER\\Software\\"), uninstallKey (keyRoot + "Microsoft\\Windows\\CurrentVersion\\Uninstall\\Yosegi\\"), classes (keyRoot + "Classes\\");
File self() { return File::getSpecialLocation (File::currentExecutableFile); }
File defaultFolder() { return File::getSpecialLocation (File::windowsLocalAppData).getChildFile ("Programs").getChildFile ("Yosegi"); }
std::vector<File> links() { return { File::getSpecialLocation (File::userDesktopDirectory).getChildFile ("Yosegi.lnk"), File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Microsoft\\Windows\\Start Menu\\Programs\\Yosegi.lnk") }; }

struct Options { File to = defaultFolder(); bool quiet = false, shortcuts = true, registry = true, remove = false; };
Options read (const String& line)
{
    Options o; const auto a = juce::StringArray::fromTokens (line, " ", "\""); for (int i = 0; i < a.size(); ++i) { const auto v = a[i].unquoted(); if (v == "/quiet") o.quiet = true; else if (v == "/noshortcuts") o.shortcuts = false; else if (v == "/noregistry") o.registry = false; else if (v == "/remove") o.remove = true; else if (v == "/to" && i + 1 < a.size()) o.to = File (a[++i].unquoted()); } return o;
}

/** The archive in this program, which package.ps1 has put behind it: the archive, its SHA-256, its length and a mark. */
struct Archive { juce::int64 at = 0, size = 0; String sha; };
Archive archive()
{
    juce::FileInputStream in (self()); const auto all = in.getTotalLength(); if (! in.openedOk() || all < 1024) return {}; auto end = all;
    // A signature comes last in the file. The header of the program says where it begins.
    in.setPosition (0x3c); const juce::int64 head = in.readInt(); if (head <= 0 || head > all - 512) return {}; in.setPosition (head + 24); const bool wide = (juce::uint16) in.readShort() == 0x20b; in.setPosition (head + 24 + (wide ? 112 : 96) + 4 * 8); if (const auto signature = (juce::int64) (juce::uint32) in.readInt(); signature > 0 && signature < all) end = signature;
    juce::uint8 sha[32]; char mark[9] {}; if (end < 1024) return {}; in.setPosition (end - 48); if (in.read (sha, 32) != 32) return {}; const auto n = in.readInt64(); in.read (mark, 8); if (String (mark) != "YOSEGI02" || n <= 0 || n >= end - 48) return {}; return { end - 48 - n, n, String::toHexString (sha, 32, 0) };
}

/** A name from a list, if it lies in the folder. */
File within (const File& folder, const String& name) { if (name.trim().isEmpty() || name.containsAnyOf (":*?\"<>|") || File::isAbsolutePath (name) || juce::StringArray::fromTokens (name, "\\/", {}).contains ("..")) return {}; const auto f = folder.getChildFile (name); return f.isAChildOf (folder) ? f : File(); }
/** What an installed version consists of. Those before 0.2 had no list. */
juce::StringArray installed (const File& folder)
{
    juce::StringArray r; if (const auto l = folder.getChildFile (listName); l.existsAsFile() && l.getSize() < 100000) l.readLines (r); r.removeEmptyStrings(); if (r.isEmpty()) r = { "Yosegi.exe", uninstaller, "Read me.md", "helper\\separate.py", "helper\\setup.ps1", "helper\\requirements.txt", "helper\\requirements-build.txt", "helper\\requirements-cpu.txt", "helper\\requirements-cu124.txt" }; r.addIfNotAlreadyThere (listName); return r;
}
void removeEmpty (const File& folder) { for (auto& f : { folder.getChildFile ("helper"), folder }) if (f.isDirectory() && f.getNumberOfChildFiles (File::findFilesAndDirectories) == 0) f.deleteFile(); }
/** Puts the files from one folder in their places in another, each in one step. Returns what could not be written. */
String place (const File& from, const File& to, juce::StringArray names)
{
    // The program comes last, so whatever is there can be started at any moment.
    if (names.contains ("Yosegi.exe")) { names.removeString ("Yosegi.exe"); names.add ("Yosegi.exe"); } for (auto& n : names) { const auto f = from.getChildFile (n), t = to.getChildFile (n); t.getParentDirectory().createDirectory(); if (yosegi::moveOver (f, t) != 0) return t.getFullPathName(); } return {};
}

/** A virus scanner looks at every new program, and holds it for a moment while it does. So for up to two seconds that is no reason to give up. */
constexpr int patience = 20;
bool canBeReplaced (const File& program)
{
    return yosegi::patiently (patience, [&] (juce::uint32& e) { const juce::FileOutputStream probe (program); if (probe.openedOk()) return true; e = yosegi::lastFileError(); return false; }) == 0;
}
bool clear (const File& folder) { return yosegi::patiently (patience, [&] (juce::uint32&) { return ! folder.exists() || folder.deleteRecursively(); }) == 0; }
bool rename (const File& from, const File& to) { return yosegi::patiently (patience, [&] (juce::uint32&) { return from.moveFileTo (to); }) == 0; }

/** Returns an empty string, or what went wrong. */
String install (const Options& o)
{
    const auto a = archive(); if (a.size == 0) return "This copy of the installer is incomplete. Download it again."; juce::MemoryBlock data; { juce::FileInputStream in (self()); in.setPosition (a.at); if (in.readIntoMemoryBlock (data, a.size) != (size_t) a.size) return "The installer could not be read."; } { yosegi::Sha256 h; h.add (data.getData(), data.getSize()); if (h.text() != a.sha) return "The installer is damaged. Download it again."; }
    const auto exe = o.to.getChildFile ("Yosegi.exe"); if (! o.to.createDirectory()) return "The folder could not be created: " + o.to.getFullPathName(); if (exe.existsAsFile() && ! canBeReplaced (exe)) return "Yosegi is still open. Close it and try again.";
    // One that was broken off, by a power cut perhaps, is taken back before anything else.
    const auto stage = o.to.getChildFile (".new"), before = o.to.getChildFile (".before"), half = o.to.getChildFile (".before.part"); auto files = [] (const File& d) { juce::StringArray r; for (auto& f : d.findChildFiles (File::findFiles, true)) r.add (f.getRelativePathFrom (d)); r.sort (true); return r; }; auto takeBack = [&] { if (! before.isDirectory()) return; auto changed = files (before); for (int i = changed.size(); --i >= 0;) if (o.to.getChildFile (changed[i]).hasIdenticalContentTo (before.getChildFile (changed[i]))) changed.remove (i); if (place (before, o.to, changed).isEmpty()) clear (before); }; takeBack(); clear (stage); clear (half);
    juce::MemoryInputStream stream (data, false); juce::ZipFile zip (stream); if (zip.getNumEntries() == 0) return "The installer is damaged. Download it again."; if (const auto r = zip.uncompressTo (stage, true); r.failed()) { stage.deleteRecursively(); return r.getErrorMessage(); } auto names = files (stage); if (! names.contains ("Yosegi.exe")) { stage.deleteRecursively(); return "The installer is damaged. Download it again."; } if (! stage.getChildFile (listName).replaceWithText (names.joinIntoString ("\r\n") + "\r\n")) { stage.deleteRecursively(); return "The disk is full or cannot be written."; } names.add (listName);
    // What is there is kept until all of the new version is in its place.
    const auto was = exe.existsAsFile() ? installed (o.to) : juce::StringArray(); for (auto& n : was) if (const auto f = within (o.to, n); f.existsAsFile()) { const auto to = half.getChildFile (n); if (to.getParentDirectory().createDirectory().failed() || ! f.copyFileTo (to)) { half.deleteRecursively(); stage.deleteRecursively(); return "The version before could not be kept, so nothing was changed. Is the disk full?"; } } if (half.isDirectory() && ! rename (half, before)) { half.deleteRecursively(); stage.deleteRecursively(); return "The version before could not be kept, so nothing was changed."; }
    if (const auto bad = place (stage, o.to, names); bad.isNotEmpty()) { takeBack(); stage.deleteRecursively(); return "This file could not be written: " + bad; } clear (stage); clear (before);
    for (auto& n : was) if (! names.contains (n, true)) if (const auto f = within (o.to, n); f != File()) f.deleteFile(); // parts of the version before that this one does not have
    const auto remover = o.to.getChildFile (uninstaller);
    if (o.shortcuts) for (auto& l : links()) { l.deleteFile(); if (! exe.createShortcut ("Yosegi audio mixer", l)) return "The shortcut could not be made: " + l.getFullPathName(); }
    if (o.registry)
    {
        using R = juce::WindowsRegistry; const auto path = exe.getFullPathName(), q = "\"" + remover.getFullPathName() + "\""; R::setValue (uninstallKey + "DisplayName", "Yosegi"); R::setValue (uninstallKey + "DisplayVersion", YOSEGI_VERSION); R::setValue (uninstallKey + "Publisher", "Yosegi"); R::setValue (uninstallKey + "DisplayIcon", path); R::setValue (uninstallKey + "InstallLocation", o.to.getFullPathName()); R::setValue (uninstallKey + "UninstallString", q + " /remove"); R::setValue (uninstallKey + "NoModify", (juce::uint32) 1); R::setValue (uninstallKey + "NoRepair", (juce::uint32) 1); R::setValue (uninstallKey + "EstimatedSize", (juce::uint32) (data.getSize() / 400));
        R::setValue (classes + ".yosegi\\", "Yosegi.Project"); R::setValue (classes + "Yosegi.Project\\", "Yosegi project"); R::setValue (classes + "Yosegi.Project\\DefaultIcon\\", path + ",0"); R::setValue (classes + "Yosegi.Project\\shell\\open\\command\\", "\"" + path + "\" \"%1\"");
    } return {};
}

/** Takes away what install put there, and nothing else. Projects, recordings and settings stay. */
String remove (const Options& o)
{
    const auto exe = o.to.getChildFile ("Yosegi.exe"); if (exe.existsAsFile()) { if (! canBeReplaced (exe)) return "Yosegi is still open. Close it and try again."; if (! exe.deleteFile()) return "Yosegi could not be removed from " + o.to.getFullPathName(); }
    for (auto& n : installed (o.to)) if (const auto f = within (o.to, n); f != File()) f.deleteFile(); for (auto* n : { ".new", ".before", ".before.part" }) o.to.getChildFile (n).deleteRecursively(); removeEmpty (o.to); if (o.shortcuts) for (auto& l : links()) l.deleteFile();
    if (o.registry) { using R = juce::WindowsRegistry; R::deleteKey (uninstallKey.dropLastCharacters (1)); for (auto* k : { "Yosegi.Project\\shell\\open\\command", "Yosegi.Project\\shell\\open", "Yosegi.Project\\shell", "Yosegi.Project\\DefaultIcon", "Yosegi.Project", ".yosegi" }) R::deleteKey (classes + k); yosegi::Cage::remove(); /* where FFmpeg has worked: a name in the registry and an empty folder */ } return {};
}

class Page : public juce::Component
{
public:
    explicit Page (Options x) : o (std::move (x))
    {
        setSize (640, 420); for (auto* c : std::initializer_list<juce::Component*> { &go, &cancel, &where, &shortcuts }) addAndMakeVisible (c); shortcuts.setToggleState (o.shortcuts, juce::dontSendNotification); shortcuts.setVisible (! o.remove); where.setVisible (! o.remove); go.setButtonText (o.remove ? "Remove" : "Install"); cancel.onClick = [] { juce::JUCEApplication::quit(); };
        where.onClick = [this] { chooser = std::make_unique<juce::FileChooser> ("Install in", o.to.getParentDirectory()); chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& c) { if (c.getResult() != File()) { o.to = c.getResult().getFileName() == "Yosegi" ? c.getResult() : c.getResult().getChildFile ("Yosegi"); repaint(); } }); };
        go.onClick = [this] { if (done) { o.to.getChildFile ("Yosegi.exe").startAsProcess(); juce::JUCEApplication::quit(); return; } o.shortcuts = o.remove || shortcuts.getToggleState(); error = o.remove ? remove (o) : install (o); if (error.isEmpty()) { done = true; where.setVisible (false); shortcuts.setVisible (false); cancel.setButtonText ("Close"); if (o.remove) go.setVisible (false); else go.setButtonText ("Open Yosegi"); } repaint(); };
    }
    void resized() override { auto r = getLocalBounds().withTrimmedTop (180).reduced (40, 28); auto b = r.removeFromBottom (32); go.setBounds (b.removeFromRight (124)); b.removeFromRight (10); cancel.setBounds (b.removeFromRight (90)); shortcuts.setBounds (b.withHeight (30)); r.removeFromTop (64); where.setBounds (r.removeFromTop (26).removeFromRight (124)); }
    void paint (Graphics& g) override
    {
        g.fillAll (col::base); drawLid (g, getLocalBounds().removeFromTop (150).toFloat(), 0); const auto plate = juce::Rectangle<float> (180, 28, 280, 94); g.setColour (col::edge); g.fillPath (mitre (plate, 16)); auto w = wordmark (38); w.applyTransform (juce::AffineTransform::translation (plate.getCentreX() - w.getBounds().getWidth() / 2 - w.getBounds().getX(), plate.getCentreY() - 19)); g.setColour (col::skin); g.fillPath (w);
        auto r = getLocalBounds().withTrimmedTop (180).reduced (40, 0); g.setColour (col::skin); g.setFont (type (21, semibold)); g.drawText (done ? (o.remove ? "Yosegi was removed" : "Yosegi is ready") : o.remove ? "Remove Yosegi?" : "Record, mix and master, all on your own computer", r.removeFromTop (30), Just::centredLeft); g.setFont (type (14)); g.setColour (error.isEmpty() ? col::text : col::red.brighter (0.35f));
        g.drawFittedText (error.isNotEmpty() ? error : done ? (o.remove ? String ("Your projects, recordings and settings are still there.") : String ("On its first start it offers to add FFmpeg, which it needs to open and save files.")) : o.remove ? String ("Your projects, recordings and settings will stay.") : String ("For this user only, without administrator rights."), r.removeFromTop (44), Just::topLeft, 2, 1.f); if (! done && ! o.remove) { g.setColour (col::dim); g.setFont (type()); g.drawText (o.to.getFullPathName(), 40, where.getY(), getWidth() - 220, where.getHeight(), Just::centredLeft, true); }
    }

private:
    Options o; Button go { "Install", Button::Style::primary }, cancel { "Cancel" }, where { "Change folder..." }; juce::ToggleButton shortcuts { "Shortcuts on the desktop and in the Start menu" }; std::unique_ptr<juce::FileChooser> chooser; String error; bool done = false;
};

class SetupApp : public juce::JUCEApplication
{
public:
    const String getApplicationName() override { return "Yosegi Setup"; } const String getApplicationVersion() override { return YOSEGI_VERSION; }
    void initialise (const String& line) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&look); auto o = read (line);
        if (o.remove)
        {
            // A program cannot delete itself, so the remover works from a copy in the temporary folder.
            if (! line.contains ("/to ")) o.to = self().getParentDirectory(); if (self().getFileName() == uninstaller) { const auto copy = File::getSpecialLocation (File::tempDirectory).getChildFile ("yosegi-remove-" + juce::Uuid().toString().substring (0, 8) + ".exe"); if (self().copyFileTo (copy)) { copy.startAsProcess ("/remove /to \"" + o.to.getFullPathName() + "\"" + (o.quiet ? " /quiet" : "") + (o.shortcuts ? "" : " /noshortcuts") + (o.registry ? "" : " /noregistry")); quit(); return; } }
        }
        if (o.quiet) { const auto e = o.remove ? remove (o) : install (o); if (e.isNotEmpty()) std::cerr << e << std::endl; setApplicationReturnValue (e.isEmpty() ? 0 : 1); quit(); return; }
        window = std::make_unique<Window> (o);
    }
    void shutdown() override { window.reset(); juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }

private:
    struct Window : juce::DocumentWindow { explicit Window (const Options& o) : DocumentWindow ("Yosegi Setup", col::edge, closeButton) { setUsingNativeTitleBar (true); setContentOwned (new Page (o), true); setResizable (false, false); centreWithSize (getWidth(), getHeight()); setVisible (true); } void closeButtonPressed() override { juce::JUCEApplication::quit(); } };
    Look look; std::unique_ptr<Window> window;
};
} // namespace
START_JUCE_APPLICATION (SetupApp)
