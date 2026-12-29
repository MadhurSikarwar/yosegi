#pragma once
#include <cstdint>
#include <map>
#include <string>

namespace yosegi::test
{
/** What this program holds on to at one moment. What grows with every round of the same work is lost each time. */
struct Held
{
    std::int64_t memory = 0;                                      // bytes that belong to this program alone
    std::int64_t taken = 0, pieces = 0;                           // bytes on the heap that somebody still has, and in how many pieces. Only Windows counts those
    int handles = 0, drawing = 0, windows = 0, threads = 0;       // of Windows: files and events, pens and pictures, windows and menus. Threads are all but those of the pool
    int pool = 0;                                                 // threads that Windows keeps for itself in every program, and makes more and fewer of as it likes
    int programs = 0;                                             // that it has started and that still run
    double cpu = 0;                                               // seconds of all processors since it began
};
Held held();
/** What a thread leaves behind that does nothing at all. The driver of a graphics card may be told of each one, and the one of NVIDIA keeps 184 bytes for it for ever. Pieces of such a size are not counted from then on, and it says which. Only on Windows. */
std::string learnWhatThreadsLeave();
/** For whoever looks for the owner of what is lost: remembers all pieces, and later says what those are like that have come since, how large, how many, and how they begin. A name in there often says enough. Only on Windows. */
void rememberPieces(); void tellPieces();
/** Where the threads of this program begin, and how many in each place: in Yosegi itself, or in a library. Windows keeps a pool of its own ("ntdll.dll") that it makes larger and smaller as it likes. Only on Windows. */
std::map<std::string, int> threadsByOrigin();
/** Ends a program that this one has started, the hard way, and waits until it is gone. */
bool endProgram (int id);
/** The programs that this one has started and that still run, with their names. */
std::string childrenList();
} // namespace yosegi::test
