#pragma once
#include <functional>
#include <juce_core/juce_core.h>

namespace yosegi
{
/** Hears from the system that the computer goes to sleep, and that it has woken up. Both functions are called on the thread of the window.
    Windows gives a program about two seconds before it sleeps, and the others more. So the first one is waited for, but never longer than that. */
class PowerWatch
{
public:
    PowerWatch (std::function<void()> goesToSleep, std::function<void()> hasWokenUp);
    ~PowerWatch();
    /** False when the system does not tell. Then sleep is noticed only by a sound card that has stopped. */
    bool hears() const { return handle != nullptr; }

private:
    struct Inside; std::shared_ptr<Inside> inside; void* handle = nullptr;
    JUCE_DECLARE_NON_COPYABLE (PowerWatch)
};
} // namespace yosegi
