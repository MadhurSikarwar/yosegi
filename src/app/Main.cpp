#include "Power.h"
#include "Remote.h"
#include "Shell.h"
#include "core/Cache.h"
#include <BinaryData.h>
#include <windows.h>

#if JUCE_WINDOWS
 #pragma comment(lib, "dwmapi.lib")
extern "C" __declspec (dllimport) long __stdcall DwmSetWindowAttribute (void*, unsigned long, const void*, unsigned long);
#endif

namespace yosegi
{
class MainWindow : public juce::DocumentWindow
{
public:
    explicit MainWindow (Session& s) : DocumentWindow ("Yosegi", ui::col::edge, allButtons), shell (new Shell (s)), session (s)
    {
        setUsingNativeTitleBar (true); setIcon (juce::ImageCache::getFromMemory (BinaryData::icon_png, BinaryData::icon_pngSize)); shell->onTitle = [this] (const String& t) { setName (t + " - Yosegi"); }; setContentOwned (shell, false); setResizable (true, false); setResizeLimits (1060, 640, 10000, 10000); const auto& displays = juce::Desktop::getInstance().getDisplays(); auto room = [&] (juce::Rectangle<int> r) { auto* d = displays.getDisplayForRect (r); return d != nullptr ? d->userBounds.toNearestInt() : juce::Rectangle<int> (1540, 940); }; const auto area = room ({}); centreWithSize (std::min (1540, area.getWidth() * 92 / 100), std::min (940, area.getHeight() * 88 / 100));
        const auto saved = place().loadFileAsString(); const auto was = juce::Rectangle<int>::fromString (saved.trimCharactersAtStart ("fs ")), screen = room (was); const bool fits = ! was.isEmpty() && was.getWidth() <= screen.getWidth() && was.getHeight() <= screen.getHeight(); if (! fits || ! restoreWindowStateFromString (saved)) setFullScreen (true); setVisible (true); shell->onTitle (s.project().name); shell->grabKeyboardFocus(); darken();
    }
    ~MainWindow() override { place().replaceWithText (getWindowStateAsString()); }
    void closeButtonPressed() override { shell->whenSafe ([this] { session.clearAutosave(); juce::JUCEApplication::quit(); }); }
    Shell* shell;

private:
    Session& session;
    /** Makes the Windows title bar match the app. */
    void darken()
    {
       #if JUCE_WINDOWS
        const int dark = 1; const juce::uint32 bar = 0x001b212d; DwmSetWindowAttribute (getWindowHandle(), 20, &dark, sizeof (dark)); DwmSetWindowAttribute (getWindowHandle(), 35, &bar, sizeof (bar)); // the colour is blue, green, red
       #endif
    }
    static juce::File place() { return Folders::home().getChildFile ("window.txt"); }
};

class App : public juce::JUCEApplication
{
public:
    const String getApplicationName() override { return "Yosegi"; }
    const String getApplicationVersion() override { return YOSEGI_VERSION; }
    bool moreThanOneInstanceAllowed() override { return looks() || hosts(); } // the one that only looks at a plugin, or runs one, is nobody's window
    void initialise (const String& args) override
    {
        if (looks()) { juce::MessageManager::callAsync ([q = juce::File (args.fromFirstOccurrenceOf (lookAtPluginSwitch, false, false).trim().unquoted())] { TerminateProcess (GetCurrentProcess(), (UINT) lookAtPlugin (q)); }); return; }
        if (hosts()) { hostPlugin (args.fromFirstOccurrenceOf (pluginHostSwitch, false, false).trim()); return; }
        juce::LookAndFeel::setDefaultLookAndFeel (&look); clearTemporary(); // left over only after a crash
        session = std::make_unique<Session>(); window = std::make_unique<MainWindow> (*session); if (const auto e = session->audio.open(); e.isNotEmpty()) session->say (e, true, "Audio settings", [this] { session->openDialog ("audio", {}); });
        trimCache ((int64) (session->cacheGB * 1073741824.0)); const juce::File f (args.unquoted()); if (args.isNotEmpty() && f.existsAsFile()) session->open (f); else if (! session->autosaves().empty()) session->openDialog ("recover", {}); else { try { toolPath ("ffmpeg"); toolPath ("ffprobe"); } catch (const std::exception&) { session->openDialog ("extras", {}); } }
        session->tellUnfinishedRecording(); session->checkExtras(); power = std::make_unique<PowerWatch> ([this] { if (session) session->sleeps(); }, [this] { if (session) session->wakes(); });
    }
    void anotherInstanceStarted (const String& args) override { if (window) window->toFront (true); if (const juce::File f (args.unquoted()); args.isNotEmpty() && f.existsAsFile()) window->shell->open (f); }
    void systemRequestedQuit() override { if (window) window->closeButtonPressed(); else quit(); }
    void shutdown() override { power.reset(); if (session && session->plugins.stuck()) TerminateProcess (GetCurrentProcess(), 0); /* a plugin holds the sound, and waiting for it would take forever */ window.reset(); session.reset(); juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }

private:
    static bool looks() { return getCommandLineParameters().startsWith (lookAtPluginSwitch); } static bool hosts() { return getCommandLineParameters().startsWith (pluginHostSwitch); }
    ui::Look look; std::unique_ptr<Session> session; std::unique_ptr<MainWindow> window; std::unique_ptr<PowerWatch> power;
};
} // namespace yosegi

START_JUCE_APPLICATION (yosegi::App)
