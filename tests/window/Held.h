#pragma once
#include <cstdint>

namespace yosegi::test
{
/** What this program holds on to at one moment. What grows with every round of the same work is lost each time. */
struct Held
{
    std::int64_t memory = 0;                                      // bytes that belong to this program alone
    int handles = 0, drawing = 0, windows = 0, threads = 0;       // of Windows: files and events, pens and pictures, windows and menus
    int programs = 0;                                             // that it has started and that still run
    double cpu = 0;                                               // seconds of all processors since it began
};
Held held();
/** Ends a program that this one has started, the hard way, and waits until it is gone. */
bool endProgram (int id);
} // namespace yosegi::test
