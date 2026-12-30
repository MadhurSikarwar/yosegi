# Memory, and everything else that has to be given back

How Yosegi is kept from reading and writing where it should not, and from losing a little with everything that it does. **None of this proves that there is no such fault left.** It says what was looked for, with what, and what came out.

## Who owns what

- **One owner for each thing**, and it goes with its owner: `std::unique_ptr`, `juce::OwnedArray`, members. In all of `src` one class deletes by hand, `Handover` in `core/Realtime.h`, whose purpose is just that.
- **Tracks are shared and never changed** once they are published (`shared_ptr<const Track>`). Nothing in there points back, so there are no circles that keep each other alive.
- **The thread that plays owns nothing.** It gets a finished plan through one pointer and hands the old one back. Whoever made it frees it. That thread takes no memory and gives none back, waits for no lock, opens no file. A test counts that under Linux (`tests/race/calm.cpp`) and finds none.
- **What comes later asks first.** A job that ends when its window is gone finds that out by a `SafePointer` or a token of life, and does nothing.
- **At the end** jobs are stopped, then the window goes, then the session with sound and plugins. A plugin that hangs does not hold that up.

## What watches

| | Finds | Where | How often |
|---|---|---|---|
| AddressSanitizer | Access outside of memory, or to what was given back | Windows: engine and window. Linux: engine and window, also a stack that is gone | Each change |
| LeakSanitizer | Memory that nothing points to any more, at the end of each program | Linux: engine and window. **New** | Each change |
| UBSan | Calculations that have no result | Windows: engine. Linux: the parts that play | Each change |
| ThreadSanitizer | Two threads at the same memory | Linux: engine, player, sound card side, jobs, plugins outside | Each change |
| The same | The same, in **everything that the window tests do** | Linux. **New**, `scripts/races.py` | Every week, because it takes hours |
| Memcheck | Values that nobody has set | Linux: what reads files of others, and what hands memory around. **New** | Every week |
| `yosegi_window_tests cycles` | **Whatever grows with each round** of one kind of work: pieces of memory, bytes, handles, threads, windows, programs. **New** | Windows and Linux | Each change, and ten times as long every week |
| `yosegi_window_tests endurance` | The same for everything at once, while a song plays | Windows and Linux | The same |
| A fuzzer | Projects that bring the reader down | Windows | Ten minutes for each change |
| `tracemalloc` | What the Python helper keeps from song to song | Windows. **New** | Each change |

The two that look for losses are tried themselves: a leak that is made on purpose has to be found.

**Nothing is hidden.** `tests/lsan.txt` and `tests/valgrind.txt` would name each exception with its owner and reason. The search for races leaves one lock out, in one group of tests: the one that a plugin still has when it is crashed on purpose. `long.yml` says why.

## How `cycles` counts

Every kind of work is done many times by itself, so what is lost has a name. Before each count the project is empty again. Letters that were drawn once, lists and the like come with the first rounds, so counting starts after a quarter. The rest is counted in two halves, and the smaller one counts: Windows and its drivers keep something now and then, and a real loss does not leave out half of the rounds. What still looks like a loss is measured twice more, and is one only when it shows every time.

On Windows every single piece on the heap is counted, so a loss of 16 bytes for each round shows. `YOSEGI_CYCLES_TELL=1` prints what the pieces look like. That led to each of the finds below.

### What came out

On Windows 11 here, on 30 December 2026. What is left after each round:

| Work | Rounds | Before the repairs | Now |
|---|---|---|---|
| Projects opened | 62 | not told apart from the driver, see below | **0** |
| Recordings imported and removed | 38 | the same | **0** |
| Effects added and removed | 126 | less than 1 | **0** |
| Tracks and clips added and removed | 126 | **3 pieces, 150 bytes** (tracks alone) | **0** |
| Steps undone and redone | 250 | less than 1 | **0** |
| Spectrograms drawn | 38 | the same as for projects | **0** |
| Exports finished and stopped | 30 | **2 pieces** | **0** |
| Separations stopped | 20 | the same | **0** |
| Sound cards changed | 30 | the same | **0** |
| Recordings made | 38 | **8 pieces, 1300 bytes** | **0** |
| Plugins inside | 112 | 0 pieces, **half a handle** | **0** |
| Plugins in processes of their own | 46 | the same | **0** |
| Their windows, both ways | 38, 14 | the same | **0** |
| The whole window opened and closed | 14 | the same | **0** |

Handles, threads, windows and programs: none more in any row.

### A long evening

`endurance` with 120 rounds, at GitHub on 30 December 2026: 7200 jumps, 14,400 steps of undo and redo, 120 exports, 720 projects opened, and 480 plugins ended by force, which all came back.

| | First round | Last round | Late blocks |
|---|---|---|---|
| Linux | 43 MB, 18 open files, 20 threads | 46 MB, 18 open files, 20 threads | 0 of 20,573 |
| Windows | 53 MB, 512 handles, 21 threads of Yosegi | 50 MB, 504 handles, 21 threads of Yosegi | 0 of 30,183 |

Windows keeps a pool of threads for itself in every program. That went up and down between 14 and 31, and is shown but not counted.

Under LeakSanitizer, all tests of the engine and all 70 groups of the window ended without a loss, with nothing on the list of exceptions. Memcheck found nothing either.

## What was found and repaired

| Severity | Where | What | Why | |
|---|---|---|---|---|
| Medium | `core/Engine.cpp` | About 130 bytes for each track that was ever removed | The master remembered the level of every connection that it ever had, and the master stays for as long as Yosegi runs | FIXED AND VERIFIED, `cycles` |
| Medium | `core/Pcm.cpp` | About 400 bytes for each sound that was ever opened: every edit, export and recording makes new ones | The table of open sounds kept the names of closed ones | FIXED AND VERIFIED, `cycles` |
| Low | `core/Cache.cpp` | About 300 bytes for each file that was ever looked at, up to 20,000 files | Checksums of temporary files were kept after those were gone. It had an end, at about 6 MB. For files outside of Yosegi's folder it is still so, on purpose: asking for them could mean to wait for a drive of the network | FIXED AND VERIFIED, `cycles` |
| Medium | `app/Plugins.cpp` | **Yosegi ended at once when the search for plugins was cancelled** and one of the threads that help with it noticed that first, in a moment of about 20 ms. What had been changed since the last automatic save was lost | That thread told about its progress outside of the place where it takes errors, and to be cancelled is one | FIXED AND VERIFIED, `faulty`. The race detector found it: it makes everything slow, and so the moment long |
| Medium | `app/Plugins.cpp` | **Yosegi stood still for good when somebody closed the window of a plugin that had crashed**, and until the plugin came back when it hung. Only with plugins inside Yosegi whose window waits for their sound thread, as that of many does | Closing a window runs the plugin's own code. That waited for a lock which the crashed thread never gives back | FIXED AND VERIFIED, `faulty`. Such a window is only put out of sight now. A report of the race detector about that lock led to it |
| None | The test programs | One of them ended, or used a text that was given back already, when the X server on Linux answered with an error. That happened rarely | The X library ends a program that does not take such errors. Yosegi takes them, the program for the tests did not | FIXED AND VERIFIED, `safety`. Yosegi was never concerned |
| None | The tests | Five places where a test asked for something from the wrong thread | Nobody had looked | FIXED AND VERIFIED |
| None | The test plugin | One handle for each time that it was loaded | It did not let go of the memory that it shares with the tests. Not a part of Yosegi | FIXED AND VERIFIED |

None of them reached much in an evening: a few hundred kilobytes. All of them would have gone on for ever.

Three of these came to light only because the checks ran many times. One run without a fault says little about what happens rarely. The log of a run says since then where memory was misused, and who had given it back.

## What is not ours

| Whose | What | How that is known |
|---|---|---|
| The driver of NVIDIA (`nvwgf2umx.dll`), on this computer | 184 bytes for each thread that any program with a window starts | The stack of each piece that stayed ends in that library. 200 threads that do nothing leave 200 such pieces, both times. `cycles` tries that first, says so, and leaves out pieces of just that size |

## What was not done

- **Application Verifier and Windows Performance Recorder.** Both need administrator rights here. AddressSanitizer finds what the first one would, and `cycles` counts what the second one would show.
- **Memory of graphics cards.** The helper gives it back after each part and ends after each song, so nothing can add up from song to song. It was not measured over many songs, because no computer at GitHub has a card, and the models are not on this one.
- **Real sound cards and bought plugins** for hours. That takes hands: [MANUAL-TESTS.md](MANUAL-TESTS.md).
