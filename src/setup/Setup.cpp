// Installs and removes Yosegi for the current user, and fetches FFmpeg, without which it can open nothing. Nothing here needs administrator rights.
// Options: /quiet, /to <folder>, /noshortcuts, /noregistry, /remove, and with /quiet, which leaves these out otherwise: /ffmpeg, /separation (what separates songs), /models <name,name> (that and these models)
#include "app/Look.h"
#include "core/Media.h"
#include "core/Separate.h"
#include "core/System.h"

using namespace yosegi::ui;
using juce::File; using juce::Graphics; using juce::String; using Just = juce::Justification;

int nvidiaMemory(); // Card.cpp

namespace
{
const char* const uninstaller = "Remove Yosegi.exe"; const char* const listName = "installed.txt"; /* what has been put there, one file on each line */ const String keyRoot ("HKEY_CURRENT_USER\\Software\\"), uninstallKey (keyRoot + "Microsoft\\Windows\\CurrentVersion\\Uninstall\\Yosegi\\"), classes (keyRoot + "Classes\\");
File self() { return File::getSpecialLocation (File::currentExecutableFile); }
File defaultFolder() { return File::getSpecialLocation (File::windowsLocalAppData).getChildFile ("Programs").getChildFile ("Yosegi"); }
std::vector<File> links() { return { File::getSpecialLocation (File::userDesktopDirectory).getChildFile ("Yosegi.lnk"), File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Microsoft\\Windows\\Start Menu\\Programs\\Yosegi.lnk") }; }

struct Options { File to = defaultFolder(); bool quiet = false, shortcuts = true, registry = true, remove = false, ffmpeg = false, songs = false; /* what separates songs */ juce::StringArray models; /* the keys of those that are wanted now */ String wrong; /* with what was asked for */ };
Options read (const String& line)
{
    Options o; const auto a = juce::StringArray::fromTokens (line, " ", "\"");
    auto models = [&] (const String& names)
    {
        o.songs = true; auto all = juce::StringArray::fromTokens (names, ",", {}); all.trim(); all.removeEmptyStrings(); juce::StringArray known; for (auto& m : yosegi::separationModels()) known.add (m.key);
        for (auto& n : all) if (known.contains (n)) o.models.addIfNotAlreadyThere (n); else o.wrong = "There is no model with the name " + n + ". These are there: " + known.joinIntoString (", "); if (all.isEmpty()) o.wrong = "No model was named after /models. These are there: " + known.joinIntoString (", ");
    };
    for (int i = 0; i < a.size(); ++i) { const auto v = a[i].unquoted(); if (v == "/quiet") o.quiet = true; else if (v == "/noshortcuts") o.shortcuts = false; else if (v == "/noregistry") o.registry = false; else if (v == "/remove") o.remove = true; else if (v == "/ffmpeg") o.ffmpeg = true; else if (v == "/separation") o.songs = true; else if (v == "/models") models (i + 1 < a.size() ? a[++i].unquoted() : String()); else if (v == "/to" && i + 1 < a.size()) o.to = File (a[++i].unquoted()); } return o;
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

/** What comes from the internet: FFmpeg always, and what separates songs for those who want it, with the models that they have chosen. */
enum class Extra { ffmpeg, songs, model };
/** Runs the setup that has just been installed, for one of them. Of FFmpeg it takes the version that Yosegi is tested with, so that it is the same on every computer. What is there already is not fetched again. Returns what went wrong, in the words of the script. */
String fetchExtra (Extra which, const File& folder, const yosegi::Job& job, const std::function<void (const String&)>& say)
{
    const auto shell = File::getSpecialLocation (File::windowsSystemDirectory).getChildFile ("WindowsPowerShell\\v1.0\\powershell.exe").getFullPathName(), script = folder.getChildFile ("helper").getChildFile ("setup.ps1").getFullPathName(); String last;
    try { yosegi::runTool ({ shell, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script, "-Part", which == Extra::ffmpeg ? "ffmpeg" : "separation", "-Own" }, job, [&] (const String& l) { if (l.trim().isEmpty()) return; last = l.trim(); say (last); }); return {}; }
    catch (const yosegi::Cancelled&) { return "It was skipped."; } catch (const std::exception& e) { return last.isNotEmpty() ? last : String::fromUTF8 (e.what()); }
}
/** What a model is called for people: by what it is for, as in Yosegi, or by its own name. */
String called (const yosegi::SeparationModel& m) { for (auto& p : yosegi::separationPresets()) if (String (p.model) == m.key) return p.label; return m.label; }
String fetchModel (const yosegi::SeparationModel& m, const File& folder, const yosegi::Job& job, const std::function<void (const String&)>& say)
{
    const int all = juce::roundToInt ((double) m.size() / 1e6); int before = -1; auto mine = job; mine.progress = [&] (double p, const String& l) { const int n = (int) (p * all); if (! l.containsChar ('(')) { if (p < 1 && l.isNotEmpty()) say (l + "..."); } else if (n != before) say ("Downloading " + String (m.label) + ", " + String (before = n) + " of " + String (all) + " MB"); };
    try { yosegi::getModel (m, mine, folder.getChildFile ("helper")); return {}; } catch (const yosegi::Cancelled&) { return "It was skipped."; } catch (const std::exception& e) { const auto t = String::fromUTF8 (e.what()).trim(); return t.endsWithChar ('.') ? t : t + "."; }
}
/** How far it came: what was the last, and what went wrong with it. */
struct Fetched { Extra at = Extra::ffmpeg; String wrong; };
/** Fetches all that is wanted. Without FFmpeg or what all models need, the rest waits. Of the models each comes by itself, so that one that cannot be had does not keep the others away. */
Fetched fetchAll (const Options& o, bool ffmpeg, const yosegi::Job& job, const std::function<void (Extra, const String& name)>& begin, const std::function<void (const String&)>& say)
{
    for (auto which : { Extra::ffmpeg, Extra::songs }) if (which == Extra::ffmpeg ? ffmpeg : o.songs) { begin (which, {}); if (const auto e = fetchExtra (which, o.to, job, say); e.isNotEmpty()) return { which, e }; }
    if (! o.songs) return {}; if (o.models.isEmpty()) return { Extra::songs, {} }; juce::StringArray without; String why; auto over = [&] { return job.cancelled && job.cancelled(); };
    for (auto& key : o.models) if (const auto* m = yosegi::separationModel (key)) { String e = "It was skipped."; if (! over()) { begin (Extra::model, called (*m)); e = fetchModel (*m, o.to, job, say); } if (e.isEmpty()) continue; without.add (called (*m)); if (why.isEmpty()) why = e; }
    if (without.isEmpty()) return { Extra::model, {} }; const bool one = without.size() == 1; const auto last = without[without.size() - 1]; without.remove (without.size() - 1); return { Extra::model, (one ? "The model for " + last + " is missing. " : "The models for " + without.joinIntoString (", ") + " and " + last + " are missing. ") + why };
}

class Page : public juce::Component, private juce::Thread
{
public:
    enum class Stage { ask, fetching, done };
    /** What stands in the list: a purpose, as in Yosegi, and the model for it. */
    struct Row { String label, note; const yosegi::SeparationModel& model; bool here = false; juce::ToggleButton box; };
    /** `card` is the memory of an NVIDIA card in MB, or 0 without one. */
    Page (Options x, int nvidia) : Thread ("FFmpeg"), o (std::move (x)), card (nvidia), error (o.wrong)
    {
        songs.setButtonText (offer + " (" + shared() + ", and the models that you choose)"); for (auto* c : std::initializer_list<juce::Component*> { &go, &cancel, &where, &shortcuts, &songs }) addAndMakeVisible (c); shortcuts.setToggleState (o.shortcuts, juce::dontSendNotification);
        songs.onClick = [this] { if (songs.getToggleState() && rows.isEmpty()) list(); arrange(); }; if (o.songs) { songs.setToggleState (true, juce::dontSendNotification); if (! o.remove) list(); } show (Stage::ask);
        cancel.onClick = [this] { if (stage == Stage::fetching) { signalThreadShouldExit(); cancel.setEnabled (false); } else if (missing()) open(); else juce::JUCEApplication::quit(); };
        where.onClick = [this] { chooser = std::make_unique<juce::FileChooser> ("Install in", o.to.getParentDirectory()); chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& c) { if (c.getResult() != File()) { o.to = c.getResult().getFileName() == "Yosegi" ? c.getResult() : c.getResult().getChildFile ("Yosegi"); repaint(); } }); };
        go.onClick = [this]
        {
            if (missing()) { fetch(); return; } if (stage == Stage::done) { open(); return; }
            o.songs = songs.getToggleState(); o.shortcuts = o.remove || shortcuts.getToggleState(); if (! rows.isEmpty()) { o.models.clear(); for (auto* q : rows) if (q->box.getToggleState() && ! q->here) o.models.add (q->model.key); }
            error = o.remove ? remove (o) : install (o); if (error.isNotEmpty()) { repaint(); return; }
            if (o.remove) show (Stage::done); else fetch();
        };
    }
    ~Page() override { stopThread (20000); }
    /** Also for the pictures in the tests. */
    void show (Stage s, const String& what = {}, Extra which = Extra::ffmpeg, const String& model = {})
    {
        stage = s; note = what; at = which; if (which == Extra::model) name = model; songs.setVisible (s == Stage::ask && ! o.remove); const bool ask = s == Stage::ask, done = s == Stage::done; where.setVisible (ask && ! o.remove); shortcuts.setVisible (ask && ! o.remove); cancel.setEnabled (true);
        cancel.setButtonText (ask ? "Cancel" : ! done ? "Skip" : missing() ? "Open Yosegi" : "Close"); go.setVisible (ask || (done && ! o.remove)); go.setButtonText (missing() ? "Try again" : done ? "Open Yosegi" : o.remove ? "Remove" : "Install"); setTitle (words().first); arrange();
    }
    void resized() override
    {
        auto r = getLocalBounds().withTrimmedTop (top()).reduced (40, 28); auto b = r.removeFromBottom (32); if (go.isVisible()) { go.setBounds (b.removeFromRight (124)); b.removeFromRight (10); } cancel.setBounds (b.removeFromRight (missing() ? 124 : 90)); shortcuts.setBounds (b.withHeight (30)); r.removeFromTop (64); where.setBounds (r.removeFromTop (26).removeFromRight (124)); r.removeFromTop (10); songs.setBounds (r.removeFromTop (30));
        r.removeFromLeft (22); for (auto* q : rows) q->box.setBounds (r.removeFromTop (rowHeight)); r.removeFromTop (6); below = r;
    }
    void paint (Graphics& g) override
    {
        const float lid = (float) top() - 30, size = opened() ? 22.f : 38.f; g.fillAll (col::base); drawLid (g, getLocalBounds().toFloat().removeFromTop (lid), 0); const auto plate = juce::Rectangle<float> (0, 0, size * 7.4f, size * 2.47f).withCentre ({ 320, lid / 2 }); g.setColour (col::edge); g.fillPath (mitre (plate, size * 0.42f)); auto w = wordmark (size); w.applyTransform (juce::AffineTransform::translation (plate.getCentreX() - w.getBounds().getWidth() / 2 - w.getBounds().getX(), plate.getCentreY() - size / 2)); g.setColour (col::skin); g.fillPath (w); const auto [head, text] = words();
        auto r = getLocalBounds().withTrimmedTop (top()).reduced (40, 0); g.setColour (col::skin); g.setFont (type (21, semibold)); g.drawText (head, r.removeFromTop (30), Just::centredLeft); g.setFont (type (14)); g.setColour (error.isEmpty() ? col::text : col::red.brighter (0.35f)); g.drawFittedText (error.isNotEmpty() ? error : text, r.removeFromTop (stage == Stage::done ? 66 : 44), Just::topLeft, 3, 1.f); g.setFont (type()); g.setColour (col::dim);
        if (stage == Stage::ask && ! o.remove) g.drawText (o.to.getFullPathName(), 40, where.getY(), getWidth() - 220, where.getHeight(), Just::centredLeft, true);
        if (opened())
        {
            for (auto* q : rows) { auto l = q->box.getBounds().withTrimmedLeft (122); g.setFont (type (12.5f)); g.setColour (q->here ? col::faint : col::text); g.drawText (q->here ? String ("is here") : yosegi::megabytes (q->model.size()), l.removeFromRight (56), Just::centredRight); g.setColour (q->here ? col::faint : col::dim); g.drawText (q->note, l, Just::centredLeft, true); }
            auto l = below; g.setFont (type (12.5f, medium)); g.setColour (col::skin); g.drawText (sum(), l.removeFromTop (18), Just::centredLeft, true); g.setFont (type (12.5f)); g.setColour (col::dim); g.drawFittedText (unsettled(), l.removeFromTop (34), Just::topLeft, 2, 1.f);
        }
        if (stage != Stage::fetching) return; auto bar = juce::Rectangle<float> (40, 272, (float) getWidth() - 80, 10); g.setColour (col::edge); g.fillRect (bar); g.setColour (col::brass); if (const double part = partOf (note); part > 0) g.fillRect (bar.withWidth (bar.getWidth() * (float) part)); g.setColour (col::dim); g.drawText (note, 40, 290, getWidth() - 80, 22, Just::centredLeft, true);
    }
    /** What the chosen models will cost, in words. */
    String sum() const
    {
        juce::int64 models = 0; for (auto* q : rows) if (q->box.getToggleState() && ! q->here) models += q->model.size(); const juce::int64 all = models + (tools ? 0 : card > 0 ? 3000000000 : 400000000), room = models + (tools ? 0 : card > 0 ? 9000000000 : 3000000000);
        if (all == 0) return "Nothing more has to be downloaded for this."; return "Downloads " + yosegi::megabytes (all) + (tools ? String() : ", " + shared() + " of it for all models together") + ". Takes " + yosegi::megabytes (room) + " of room.";
    }
    /** The last that was heard from the setup, or in the end what went wrong with it. */
    const String& said() const { return note; }
    juce::OwnedArray<Row> rows; // empty until somebody wants to separate songs
    /** How much is there, from what the setup says: "Downloading FFmpeg, 34 of 264 MB". Unpacking comes after all of it. */
    static double partOf (const String& l) { const auto n = l.fromLastOccurrenceOf (", ", false, false); const double all = n.fromFirstOccurrenceOf (" of ", false, false).getDoubleValue(); return l.startsWith ("Unpacking") ? 1 : l.endsWith (" MB") && all > 0 ? juce::jlimit (0.0, 1.0, n.getDoubleValue() / all) : 0; }

private:
    static constexpr int rowHeight = 28;
    /** What all models need, once. helper/setup.ps1 says the same. */
    String shared() const { return card > 0 ? "3 GB" : "400 MB"; }
    bool opened() const { return stage == Stage::ask && ! o.remove && songs.getToggleState(); }
    /** Where the words begin. The lid is lower while the list is open, so that the window fits on a small screen. */
    int top() const { return opened() ? 104 : 180; }
    /** Makes the list. The ones that are on this computer already stay, whatever is chosen here, so they cannot be unticked. */
    void list()
    {
        tools = yosegi::separationPython().existsAsFile(); if (tools) songs.setButtonText (offer + " (only the models that you choose are missing)"); bool any = false; auto put = [&] (const String& label, const String& text, const yosegi::SeparationModel& m) { auto* q = rows.add (new Row { label, text, m, yosegi::modelIsHere (m) }); any |= q->here; };
        for (auto& p : yosegi::separationPresets()) if (auto* m = yosegi::separationModel (p.model)) put (p.label, p.note, *m); for (auto& key : o.models) if (auto* m = yosegi::separationModel (key); m && called (*m) == m->label) put (m->label, m->note, *m);
        // Somebody who has named models gets those. Otherwise the one that suits most people, or the better one where a card has the memory for it. Those of Demucs are never chosen for anybody, because their makers have not settled their licence.
        const String first (card >= 5500 ? "scnet_xl" : "scnet"); const bool named = ! o.models.isEmpty();
        for (auto* q : rows)
        {
            auto& b = q->box; b.setButtonText (q->label); b.setTitle (q->label + ", " + (q->here ? String ("is here") : yosegi::megabytes (q->model.size()))); b.setHelpText (q->note); b.setToggleState (q->here || (named ? o.models.contains (q->model.key) : ! any && first == q->model.key), juce::dontSendNotification); b.setEnabled (! q->here); b.onClick = [this] { repaint(); }; addChildComponent (b);
        }
    }
    String unsettled() const { juce::StringArray n; for (auto* q : rows) if (String (q->model.licence) != "MIT") n.add (q->label); return n.joinIntoString (" and ") + " use models of Demucs. Their makers have not settled whether they may be used commercially."; }
    /** Makes room for the list, or takes it away again, and keeps the window on the screen. */
    void arrange()
    {
        for (auto* q : rows) q->box.setVisible (opened()); setSize (640, opened() ? 390 + rows.size() * rowHeight : 420); resized(); repaint();
        if (auto* w = getTopLevelComponent(); w != this && w->isOnDesktop()) if (const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (w->getScreenBounds())) { const auto area = d->userBounds.toNearestInt(); w->setBounds (w->getBounds().constrainedWithin (w->getPeer() ? w->getPeer()->getFrameSize().subtractedFrom (area) : area)); }
    }
    /** Installed, but without something that was wanted. */
    bool missing() const { return stage == Stage::done && ! o.remove && note.isNotEmpty(); }
    /** The headline and what stands below it. */
    std::pair<String, String> words() const
    {
        if (o.remove) return stage == Stage::ask ? std::pair<String, String> { "Remove Yosegi?", "Your projects, recordings and settings will stay." } : std::pair<String, String> { "Yosegi was removed", "Your projects, recordings and settings are still there." };
        if (stage == Stage::ask) return { "Record, mix and master, all on your own computer", "For this user only, without administrator rights. FFmpeg, which Yosegi needs to open and save files, comes along from the internet (264 MB)." };
        const bool extra = at != Extra::ffmpeg;
        if (at == Extra::model && stage == Stage::fetching) return { "Yosegi is ready. Now the model for " + name, "You can skip it and use Yosegi. It then comes when you need it first, or with File, Separation models." };
        if (at == Extra::model) return missing() ? std::pair<String, String> { "Yosegi is ready, but not every model is here", note + " Yosegi also fetches a model when you need it first." } : std::pair<String, String> { "Yosegi is ready", "Everything it needs is there, with the models that you have chosen. To separate a song, right-click it under Media in Yosegi." };
        if (stage == Stage::fetching) return extra ? std::pair<String, String> { "Yosegi is ready. Now separating songs", "This takes a while. You can skip it and use Yosegi. In Yosegi it can be set up at any time." } : std::pair<String, String> { "Yosegi is installed. Now FFmpeg", "Yosegi needs it to open and save files. This happens only once. If the connection is lost, it goes on from there." };
        if (missing()) return extra ? std::pair<String, String> { "Yosegi is ready, but cannot separate songs yet", note + " Everything else works. Yosegi offers it again when you want to separate a song." } : std::pair<String, String> { "Yosegi is installed, but FFmpeg is missing", note + " Without it no sound can be opened or saved. Yosegi also offers it when it starts." };
        return { "Yosegi is ready", extra ? "Everything is there. For the first song that you separate, Yosegi fetches the model that you choose." : "Everything it needs is there." };
    }
    void open() { o.to.getChildFile ("Yosegi.exe").startAsProcess(); juce::JUCEApplication::quit(); }
    void fetch() { stopThread (20000); show (Stage::fetching, "Getting ready..."); startThread(); }
    void run() override
    {
        yosegi::Job job; job.cancelled = [this] { return threadShouldExit(); }; auto later = [w = me] (auto f) { juce::MessageManager::callAsync ([w, f] { if (w) f (*w); }); };
        const auto r = fetchAll (o, true, job, [&] (Extra which, const String& model) { later ([which, model] (Page& p) { p.show (Stage::fetching, "Getting ready...", which, model); }); }, [&] (const String& l) { later ([l] (Page& p) { if (p.stage == Stage::fetching) { p.note = l; p.repaint(); } }); });
        later ([r] (Page& p) { p.show (Stage::done, r.wrong, r.at); });
    }
    Options o; Button go { "Install", Button::Style::primary }, cancel { "Cancel" }, where { "Change folder..." }; const String offer { "Also set up separating songs into instruments" }; juce::ToggleButton shortcuts { "Shortcuts on the desktop and in the Start menu" }, songs; juce::Rectangle<int> below; /* the list */ std::unique_ptr<juce::FileChooser> chooser; const int card; bool tools = false; /* what all models need is on this computer */ String error, note, /* what the setup says, or in the end what went wrong with it */ name; /* of the model */ Stage stage = Stage::ask; Extra at = Extra::ffmpeg; const SafePointer<Page> me { this };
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
        if (o.quiet)
        {
            auto e = o.remove ? remove (o) : o.wrong.isNotEmpty() ? o.wrong : install (o); int code = e.isEmpty() ? 0 : 1; if (code == 0 && ! o.remove) if (e = fetchAll (o, o.ffmpeg, {}, [] (Extra, const String&) {}, [] (const String& l) { std::cout << l << std::endl; }).wrong; e.isNotEmpty()) code = 3; /* Yosegi is there, and this is not */
            if (e.isNotEmpty()) std::cerr << e << std::endl; setApplicationReturnValue (code); quit(); return;
        }
        window = std::make_unique<Window> (o);
    }
    void shutdown() override { window.reset(); juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }

private:
    struct Window : juce::DocumentWindow { explicit Window (const Options& o) : DocumentWindow ("Yosegi Setup", col::edge, closeButton) { setUsingNativeTitleBar (true); setContentOwned (new Page (o, nvidiaMemory()), true); setResizable (false, false); centreWithSize (getWidth(), getHeight()); setVisible (true); } void closeButtonPressed() override { juce::JUCEApplication::quit(); } };
    Look look; std::unique_ptr<Window> window;
};
#endif
} // namespace
#ifndef YOSEGI_SETUP_PAGE_ONLY
START_JUCE_APPLICATION (SetupApp)
#endif
