#include "Power.h"
#include <juce_events/juce_events.h>
#if JUCE_WINDOWS
#include <windows.h>
#include <powrprof.h>
#pragma comment (lib, "powrprof.lib")

namespace yosegi
{
struct PowerWatch::Inside
{
    std::function<void()> sleeps, wakes; std::atomic<bool> over { false }; DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS how {};
    std::weak_ptr<Inside> self;

    /** Windows calls this on a thread of its own. */
    static ULONG CALLBACK heard (PVOID context, ULONG kind, PVOID)
    {
        const auto me = static_cast<Inside*> (context)->self.lock(); if (! me || me->over) return 0;
        if (kind == PBT_APMSUSPEND)
        {
            auto done = std::make_shared<juce::WaitableEvent>();
            juce::MessageManager::callAsync ([me, done] { if (! me->over) me->sleeps(); done->signal(); });
            done->wait (1500);
        }
        else if (kind == PBT_APMRESUMEAUTOMATIC) juce::MessageManager::callAsync ([me] { if (! me->over) me->wakes(); }); // comes after every sleep, whoever ended it
        return 0;
    }
};

PowerWatch::PowerWatch (std::function<void()> goesToSleep, std::function<void()> hasWokenUp) : inside (std::make_shared<Inside>())
{
    inside->self = inside; inside->sleeps = std::move (goesToSleep); inside->wakes = std::move (hasWokenUp); inside->how = { &Inside::heard, inside.get() };
    HPOWERNOTIFY h = nullptr; if (PowerRegisterSuspendResumeNotification (DEVICE_NOTIFY_CALLBACK, &inside->how, &h) == ERROR_SUCCESS) handle = h;
}
PowerWatch::~PowerWatch() { inside->over = true; if (handle) PowerUnregisterSuspendResumeNotification (static_cast<HPOWERNOTIFY> (handle)); }
} // namespace yosegi
#elif JUCE_MAC
#include <IOKit/IOMessage.h>
#include <IOKit/pwr_mgt/IOPMLib.h>

namespace yosegi
{
struct PowerWatch::Inside
{
    std::function<void()> sleeps, wakes; io_connect_t root = 0; IONotificationPortRef port = nullptr; io_object_t notifier = 0;

    /** macOS calls this on the thread of the window, and waits for the answer for half a minute at most. */
    static void heard (void* context, io_service_t, natural_t kind, void* number)
    {
        auto* me = static_cast<Inside*> (context); const auto id = reinterpret_cast<intptr_t> (number);
        if (kind == kIOMessageCanSystemSleep) IOAllowPowerChange (me->root, id);
        else if (kind == kIOMessageSystemWillSleep) { me->sleeps(); IOAllowPowerChange (me->root, id); }
        else if (kind == kIOMessageSystemHasPoweredOn) me->wakes();
    }
    ~Inside() { if (! port) return; CFRunLoopRemoveSource (CFRunLoopGetMain(), IONotificationPortGetRunLoopSource (port), kCFRunLoopCommonModes); IODeregisterForSystemPower (&notifier); IOServiceClose (root); IONotificationPortDestroy (port); }
};

PowerWatch::PowerWatch (std::function<void()> goesToSleep, std::function<void()> hasWokenUp) : inside (std::make_shared<Inside>())
{
    inside->sleeps = std::move (goesToSleep); inside->wakes = std::move (hasWokenUp); inside->root = IORegisterForSystemPower (inside.get(), &inside->port, &Inside::heard, &inside->notifier); if (inside->root == 0) { inside->port = nullptr; return; }
    CFRunLoopAddSource (CFRunLoopGetMain(), IONotificationPortGetRunLoopSource (inside->port), kCFRunLoopCommonModes); handle = inside->port;
}
PowerWatch::~PowerWatch() = default;
} // namespace yosegi
#else
#include <time.h>

namespace yosegi
{
/** Linux tells it only over D-Bus, which not every computer has. But one of its clocks stands still during sleep and another does not. So it is noticed within a second after waking up, and then both functions are called, one after the other. */
struct PowerWatch::Inside : juce::Timer
{
    std::function<void()> sleeps, wakes; double apart = 0; static double at (clockid_t c) { timespec t {}; clock_gettime (c, &t); return (double) t.tv_sec + (double) t.tv_nsec * 1e-9; } static double slept() { return at (CLOCK_BOOTTIME) - at (CLOCK_MONOTONIC); }
    void timerCallback() override { const double now = slept(); if (now - apart > 1) { sleeps(); wakes(); } apart = now; }
};
PowerWatch::PowerWatch (std::function<void()> goesToSleep, std::function<void()> hasWokenUp) : inside (std::make_shared<Inside>()) { inside->sleeps = std::move (goesToSleep); inside->wakes = std::move (hasWokenUp); inside->apart = Inside::slept(); inside->startTimer (1000); handle = inside.get(); }
PowerWatch::~PowerWatch() = default;
} // namespace yosegi
#endif
