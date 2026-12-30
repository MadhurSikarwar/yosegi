// Installs and removes Yosegi for the current user, and fetches FFmpeg, without which it can open nothing. Nothing here needs administrator rights.
// Options: /quiet, /to <folder>, /noshortcuts, /noregistry, /remove, and with /quiet, which leaves both out otherwise: /ffmpeg, /separation
#include "app/Look.h"
#include "core/Media.h"
#include "core/System.h"

using namespace yosegi::ui;
using juce::File; using juce::Graphics; using juce::String; using Just = juce::Justification;

namespace
{
const char* const uninstaller = "Remove Yosegi.exe"; const char* const listName = "installed.txt"; /* what has been put there, one file on each line */ const String keyRoot ("HKEY_CURRENT_USER\\Software\\"), uninstallKey (keyRoot + "Microsoft\\Windows\\CurrentVersion\\Uninstall\\Yosegi\\"), classes (keyRoot + "Classes\\");
File self() { return File::getSpecialLocation (File::currentExecutableFile); }
File defaultFolder() { return File::getSpecialLocation (File::windowsLocalAppData).getChildFile ("Programs").getChildFile ("Yosegi"); }
std::vector<File> links() { return { File::getSpecialLocation (File::userDesktopDirectory).getChildFile ("Yosegi.lnk"), File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Microsoft\\Windows\\Start Menu\\Programs\\Yosegi.lnk") }; }

struct Options { File to = defaultFolder(); bool quiet = false, shortcuts = true, registry = true, remove = false, ffmpeg = false, songs = false; /* what separates songs */ };
Options read (const String& line)
{
    Options o; const auto a = juce::StringArray::fromTokens (line, " ", "\""); for (int i = 0; i < a.size(); ++i) { const auto v = a[i].unquoted(); if (v == "/quiet") o.quiet = true; else if (v == "/noshortcuts") o.shortcuts = false; else if (v == "/noregistry") o.registry = false; else if (v == "/remove") o.remove = true; else if (v == "/ffmpeg") o.ffmpeg = true; else if (v == "/separation") o.songs = true; else if (v == "/to" && i + 1 < a.size()) o.to = File (a[++i].unquoted()); } return o;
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
    const auto list = o.to.getChildFile (listName); juce::MemoryBlock listed; const bool hadList = list.loadFileAsData (listed); const auto was = exe.existsAsFile() ? installed (o.to) : juce::StringArray(); for (auto& n : was) if (const auto f = within (o.to, n); f.existsAsFile()) { const auto to = half.getChildFile (n); if (to.getParentDirectory().createDirectory().failed() || ! f.copyFileTo (to)) { half.deleteRecursively(); stage.deleteRecursively(); return "The version before could not be kept, so nothing was changed. Is the disk full?"; } }
    // Its list also names what is about to be added. If this is broken off, whoever puts the version before back then knows what else has to go, and so do the installers of earlier versions.
    if (half.isDirectory()) { auto all = was; all.mergeArray (names, true); all.removeString (listName); if (! half.getChildFile (listName).replaceWithText (all.joinIntoString ("\r\n") + "\r\n")) { half.deleteRecursively(); stage.deleteRecursively(); return "The version before could not be kept, so nothing was changed. Is the disk full?"; } } if (half.isDirectory() && ! rename (half, before)) { half.deleteRecursively(); stage.deleteRecursively(); return "The version before could not be kept, so nothing was changed."; }
    if (const auto bad = place (stage, o.to, names); bad.isNotEmpty())
    {
        // Back to what was there: its files, none of the new ones that are in their places already, and its own list.
        takeBack(); if (! before.exists()) { for (auto& n : names) if (! was.contains (n, true) && ! stage.getChildFile (n).existsAsFile()) within (o.to, n).deleteFile(); if (hadList) list.replaceWithData (listed.getData(), listed.getSize()); else list.deleteFile(); } stage.deleteRecursively(); return "This file could not be written: " + bad;
    }
    for (auto& n : was) if (! names.contains (n, true)) if (const auto f = within (o.to, n); f != File()) f.deleteFile(); // parts of the version before that this one does not have
    // From here on there is nothing to take back any more, and one step says so. If it were deleted file by file under its name, half of it could be left, and would be taken back.
    clear (stage); if (before.isDirectory() && rename (before, half)) clear (half);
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
    auto all = installed (o.to); if (const auto b = o.to.getChildFile (".before"); b.isDirectory()) all.mergeArray (installed (b), true); /* also after an upgrade that was broken off */ for (auto& n : all) if (const auto f = within (o.to, n); f != File()) f.deleteFile(); for (auto* n : { ".new", ".before", ".before.part" }) o.to.getChildFile (n).deleteRecursively(); removeEmpty (o.to); if (o.shortcuts) for (auto& l : links()) l.deleteFile();
    if (o.registry) { using R = juce::WindowsRegistry; R::deleteKey (uninstallKey.dropLastCharacters (1)); for (auto* k : { "Yosegi.Project\\shell\\open\\command", "Yosegi.Project\\shell\\open", "Yosegi.Project\\shell", "Yosegi.Project\\DefaultIcon", "Yosegi.Project", ".yosegi" }) R::deleteKey (classes + k); yosegi::Cage::remove(); /* where FFmpeg has worked: a name in the registry and an empty folder */ } return {};
}

/** What comes from the internet: FFmpeg always, and what separates songs for those who want it. */
enum class Extra { ffmpeg, songs };
/** Runs the setup that has just been installed, for one of them. Of FFmpeg it takes the version that Yosegi is tested with, so that it is the same on every computer. What is there already is not fetched again. Returns what went wrong, in the words of the script. */
String fetchExtra (Extra which, const File& folder, const yosegi::Job& job, const std::function<void (const String&)>& say)
{
    const auto shell = File::getSpecialLocation (File::windowsSystemDirectory).getChildFile ("WindowsPowerShell\\v1.0\\powershell.exe").getFullPathName(), script = folder.getChildFile ("helper").getChildFile ("setup.ps1").getFullPathName(); String last;
    try { yosegi::runTool ({ shell, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script, "-Part", which == Extra::ffmpeg ? "ffmpeg" : "separation", "-Own" }, job, [&] (const String& l) { if (l.trim().isEmpty()) return; last = l.trim(); say (last); }); return {}; }
    catch (const yosegi::Cancelled&) { return "It was skipped."; } catch (const std::exception& e) { return last.isNotEmpty() ? last : String::fromUTF8 (e.what()); }
}

class Page : public juce::Component, private juce::Thread
{
public:
    enum class Stage { ask, fetching, done };
    explicit Page (Options x) : Thread ("FFmpeg"), o (std::move (x))
    {
        setSize (640, 420); for (auto* c : std::initializer_list<juce::Component*> { &go, &cancel, &where, &shortcuts, &songs }) addAndMakeVisible (c); songs.setToggleState (o.songs, juce::dontSendNotification); shortcuts.setToggleState (o.shortcuts, juce::dontSendNotification); show (Stage::ask);
        cancel.onClick = [this] { if (stage == Stage::fetching) { signalThreadShouldExit(); cancel.setEnabled (false); } else if (missing()) open(); else juce::JUCEApplication::quit(); };
        where.onClick = [this] { chooser = std::make_unique<juce::FileChooser> ("Install in", o.to.getParentDirectory()); chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& c) { if (c.getResult() != File()) { o.to = c.getResult().getFileName() == "Yosegi" ? c.getResult() : c.getResult().getChildFile ("Yosegi"); repaint(); } }); };
        go.onClick = [this]
        {
            if (missing()) { fetch(); return; } if (stage == Stage::done) { open(); return; }
            o.songs = songs.getToggleState(); o.shortcuts = o.remove || shortcuts.getToggleState(); error = o.remove ? remove (o) : install (o); if (error.isNotEmpty()) { repaint(); return; }
            if (o.remove) show (Stage::done); else fetch();
        };
    }
    ~Page() override { stopThread (20000); }
    /** Also for the pictures in the tests. */
    void show (Stage s, const String& what = {}, Extra which = Extra::ffmpeg)
    {
        stage = s; note = what; at = which; songs.setVisible (s == Stage::ask && ! o.remove); const bool ask = s == Stage::ask, done = s == Stage::done; where.setVisible (ask && ! o.remove); shortcuts.setVisible (ask && ! o.remove); cancel.setEnabled (true);
        cancel.setButtonText (ask ? "Cancel" : ! done ? "Skip" : missing() ? "Open Yosegi" : "Close"); go.setVisible (ask || (done && ! o.remove)); go.setButtonText (missing() ? "Try again" : done ? "Open Yosegi" : o.remove ? "Remove" : "Install"); setTitle (words().first); resized(); repaint();
    }
    void resized() override { auto r = getLocalBounds().withTrimmedTop (180).reduced (40, 28); auto b = r.removeFromBottom (32); if (go.isVisible()) { go.setBounds (b.removeFromRight (124)); b.removeFromRight (10); } cancel.setBounds (b.removeFromRight (missing() ? 124 : 90)); shortcuts.setBounds (b.withHeight (30)); r.removeFromTop (64); where.setBounds (r.removeFromTop (26).removeFromRight (124)); r.removeFromTop (10); songs.setBounds (r.removeFromTop (30)); }
    void paint (Graphics& g) override
    {
        g.fillAll (col::base); drawLid (g, getLocalBounds().removeFromTop (150).toFloat(), 0); const auto plate = juce::Rectangle<float> (180, 28, 280, 94); g.setColour (col::edge); g.fillPath (mitre (plate, 16)); auto w = wordmark (38); w.applyTransform (juce::AffineTransform::translation (plate.getCentreX() - w.getBounds().getWidth() / 2 - w.getBounds().getX(), plate.getCentreY() - 19)); g.setColour (col::skin); g.fillPath (w); const auto [head, text] = words();
        auto r = getLocalBounds().withTrimmedTop (180).reduced (40, 0); g.setColour (col::skin); g.setFont (type (21, semibold)); g.drawText (head, r.removeFromTop (30), Just::centredLeft); g.setFont (type (14)); g.setColour (error.isEmpty() ? col::text : col::red.brighter (0.35f)); g.drawFittedText (error.isNotEmpty() ? error : text, r.removeFromTop (stage == Stage::done ? 66 : 44), Just::topLeft, 3, 1.f); g.setFont (type()); g.setColour (col::dim);
        if (stage == Stage::ask && ! o.remove) g.drawText (o.to.getFullPathName(), 40, where.getY(), getWidth() - 220, where.getHeight(), Just::centredLeft, true);
        if (stage != Stage::fetching) return; auto bar = juce::Rectangle<float> (40, 272, (float) getWidth() - 80, 10); g.setColour (col::edge); g.fillRect (bar); g.setColour (col::brass); if (const double part = partOf (note); part > 0) g.fillRect (bar.withWidth (bar.getWidth() * (float) part)); g.setColour (col::dim); g.drawText (note, 40, 290, getWidth() - 80, 22, Just::centredLeft, true);
    }
    /** How much is there, from what the setup says: "Downloading FFmpeg, 34 of 264 MB". Unpacking comes after all of it. */
    static double partOf (const String& l) { const auto n = l.fromLastOccurrenceOf (", ", false, false); const double all = n.fromFirstOccurrenceOf (" of ", false, false).getDoubleValue(); return l.startsWith ("Unpacking") ? 1 : l.endsWith (" MB") && all > 0 ? juce::jlimit (0.0, 1.0, n.getDoubleValue() / all) : 0; }

private:
    /** Installed, but without something that was wanted. */
    bool missing() const { return stage == Stage::done && ! o.remove && note.isNotEmpty(); }
    /** The headline and what stands below it. */
    std::pair<String, String> words() const
    {
        if (o.remove) return stage == Stage::ask ? std::pair<String, String> { "Remove Yosegi?", "Your projects, recordings and settings will stay." } : std::pair<String, String> { "Yosegi was removed", "Your projects, recordings and settings are still there." };
        if (stage == Stage::ask) return { "Record, mix and master, all on your own computer", "For this user only, without administrator rights. FFmpeg, which Yosegi needs to open and save files, comes along from the internet (264 MB)." };
        const bool extra = at == Extra::songs;
        if (stage == Stage::fetching) return extra ? std::pair<String, String> { "Yosegi is ready. Now separating songs", "This takes a while. You can skip it and use Yosegi. In Yosegi it can be set up at any time." } : std::pair<String, String> { "Yosegi is installed. Now FFmpeg", "Yosegi needs it to open and save files. This happens only once. If the connection is lost, it goes on from there." };
        if (missing()) return extra ? std::pair<String, String> { "Yosegi is ready, but cannot separate songs yet", note + " Everything else works. Yosegi offers it again when you want to separate a song." } : std::pair<String, String> { "Yosegi is installed, but FFmpeg is missing", note + " Without it no sound can be opened or saved. Yosegi also offers it when it starts." };
        return { "Yosegi is ready", extra ? "Everything is there. For the first song that you separate, Yosegi fetches the model that you choose." : "Everything it needs is there." };
    }
    void open() { o.to.getChildFile ("Yosegi.exe").startAsProcess(); juce::JUCEApplication::quit(); }
    void fetch() { stopThread (20000); show (Stage::fetching, "Getting ready..."); startThread(); }
    void run() override
    {
        yosegi::Job job; job.cancelled = [this] { return threadShouldExit(); }; auto later = [w = me] (auto f) { juce::MessageManager::callAsync ([w, f] { if (w) f (*w); }); }; String wrong; auto last = Extra::ffmpeg;
        for (auto which : { Extra::ffmpeg, Extra::songs })
        {
            if (which == Extra::songs && ! o.songs) break; last = which; later ([which] (Page& p) { p.show (Stage::fetching, "Getting ready...", which); });
            wrong = fetchExtra (which, o.to, job, [&] (const String& l) { later ([l] (Page& p) { if (p.stage == Stage::fetching) { p.note = l; p.repaint(); } }); }); if (wrong.isNotEmpty()) break;
        }
        later ([wrong, last] (Page& p) { p.show (Stage::done, wrong, last); });
    }
    Options o; Button go { "Install", Button::Style::primary }, cancel { "Cancel" }, where { "Change folder..." }; juce::ToggleButton shortcuts { "Shortcuts on the desktop and in the Start menu" }, songs { "Also set up separating songs into instruments (400 MB, or 3 GB with an NVIDIA card)" }; std::unique_ptr<juce::FileChooser> chooser; String error, note; /* what the setup says, or in the end what went wrong with it */ Stage stage = Stage::ask; Extra at = Extra::ffmpeg; const SafePointer<Page> me { this };
};

#ifndef YOSEGI_SETUP_PAGE_ONLY // the tests of the window only look at the page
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
        if (o.quiet) { auto e = o.remove ? remove (o) : install (o); int code = e.isEmpty() ? 0 : 1; for (auto [which, wanted] : { std::pair { Extra::ffmpeg, o.ffmpeg }, std::pair { Extra::songs, o.songs } }) if (code == 0 && wanted && ! o.remove) { e = fetchExtra (which, o.to, {}, [] (const String& l) { std::cout << l << std::endl; }); if (e.isNotEmpty()) code = 3; /* Yosegi is there, and this is not */ } if (e.isNotEmpty()) std::cerr << e << std::endl; setApplicationReturnValue (code); quit(); return; }
        window = std::make_unique<Window> (o);
    }
    void shutdown() override { window.reset(); juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }

private:
    struct Window : juce::DocumentWindow { explicit Window (const Options& o) : DocumentWindow ("Yosegi Setup", col::edge, closeButton) { setUsingNativeTitleBar (true); setContentOwned (new Page (o), true); setResizable (false, false); centreWithSize (getWidth(), getHeight()); setVisible (true); } void closeButtonPressed() override { juce::JUCEApplication::quit(); } };
    Look look; std::unique_ptr<Window> window;
};
#endif
} // namespace
#ifndef YOSEGI_SETUP_PAGE_ONLY
START_JUCE_APPLICATION (SetupApp)
#endif
