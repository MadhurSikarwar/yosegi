#include "Power.h"
#include <juce_events/juce_events.h>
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
