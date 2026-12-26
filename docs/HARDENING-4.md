# The fourth pass

**This is a running log while the pass is going on.** It began at commit `da66d6c3` of `main`. The passes before are in [HARDENING.md](HARDENING.md), [HARDENING-2.md](HARDENING-2.md) and [HARDENING-3.md](HARDENING-3.md).

**Reproduced** means that the version before did it in a test. **Read** means that the source shows it. **Suspected** means that nobody has seen it. Each point has one of these classes: FIXED, VERIFIED, PARTIALLY FIXED, NOT REPRODUCIBLE, BLOCKED, REQUIRES MANUAL TESTING, DEFERRED WITH JUSTIFICATION.

## Log

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 0.1 | CI on `main` was red: the test with two programs that save one file counted saves in a fixed time, and GitHub's computer managed 5 where more than 5 were wanted | FIXED | `5a36493` | The run of `bb5b43b` | `processes: somebody else who saves the same file`, `processes: drives of other kinds`. Both sides now go on until each has saved a fixed number of times |
| 1.1 | **The only surviving version of a project could be deleted.** When a save had been broken off between its two renames and the version aside could not get its name back, the next save ignored that and deleted it, because a renamed file keeps its age and so looked older than an hour | FIXED | `2733c91` | Reproduced | `recovery: a version that cannot be put back is not thrown away` |
| 1.2 | Of several versions that lay aside one was brought back and the others were deleted without a word | FIXED | `2733c91` | Reproduced | `recovery: of several versions that lie aside none is lost` |
| 1.3 | A version that lay aside while the project was there was deleted, although the backup was an older one | FIXED | `2733c91` | Reproduced | `recovery: a version beside a project that is there is kept` |
| 1.4 | When the backup could not be made, the version before was lost, in every way tried | FIXED | `2733c91` | Reproduced, six cases of six | `recovery: a backup that cannot be made costs no version`, `files: saving leaves a whole file, whatever happens` |
| 1.5 | When the old version could not get its name back, the message said that what was saved before is unchanged. It lay under another name that nobody was told | FIXED | `2733c91` | Read | `saving` in the window tests |
| 1.6 | A recovery copy that nobody had looked at was written over when it could not be put aside | FIXED | `2733c91` | Read | Not tested by itself |
| 2.1 | **A timer that Windows does not set stopped the sound for a tenth of a second for each plugin that hangs.** What `SetWaitableTimer` said was ignored | FIXED | `fd7bda7` | Reproduced: 445.6 ms for a block of 5.3, with four plugins. Now 4.3 | `apart-deadlines` |
| 2.2 | When the time for waiting was used up, each further plugin still cost 0.1 ms of watching | FIXED | `fd7bda7` | Reproduced: 3.2 ms for a block of 1.33, with 24 that hang. Now 1.1 | `apart-deadlines` |
| 2.3 | In a block that was more than four blocks late, every plugin got half a block again | FIXED | `fd7bda7` | Reproduced: 10.7 ms more, with eight that hang. Now none | `apart-deadlines` |
| 2.4 | Waiting in vain is not counted in the shared time | VERIFIED | | It was counted, because all time since the block began was taken off. Now it is counted by itself as well | `apart: all waiting in one block ends at the same moment` |
| 2.5 | Being woken again and again makes the waiting longer than its limit | VERIFIED | `fd7bda7` | Read: the timer was set once for each block, so it did not. Now the moment is settled at the first call | `apart-work`, the program that signals all the time |
| 2.6 | A plugin for which Windows has no timer did not start | FIXED | `fd7bda7` | Read | `apart-deadlines` |
| 2.7 | The thread of the sound card asks the system for nothing: no memory, no lock, no waiting, no file, no thread | VERIFIED for everything of Yosegi that needs no Windows | `9e4b9d8` | A watch under Linux that counts it, and is tried itself. Yosegi: 0 of each. JUCE: one lock of its own for each block, and memory 9 times in 1454 blocks, when a card is opened with longer blocks | The kind `calm` of the race build, in CI. Under Windows: `contention` |
| 3.1 | **Plugins were not told tempo, position, bar, loop or whether the song plays** | FIXED | `b5c90fe` | Read | `transport.cpp`, `apart-song` |
| 3.2 | An export told plugins that they are heard while they work, so one that reads from the disk may leave sounds out | FIXED | `b5c90fe` | Read. Not tried with a sample library | `apart-song` |
| 3.3 | **At the end of a loop, tracks whose clips have effects with different delays played what lies before the loop**, for as long as the longest delay. Curves behind a delay had the same fault | FIXED | `b5c90fe` | Reproduced: 7296 wrong samples in four rounds. Not in any list | `transport: a loop plays all of itself, whatever delay its effects have` |
| 4.1 | **FFmpeg ran without the cage after three failures in a row, unnoticed** | FIXED | `a15df21` | Reproduced by the tests that were there | `cage: without it nothing runs, unless somebody has allowed that` |
| 4.2 | An FFmpeg that cannot work in the cage was used as it is, with one message | FIXED | `a15df21` | Read. Strict is the usual way now, and the other one has to be chosen | `cage: an FFmpeg that cannot work in it is told from one that could not be tried`, `stored` |
| 4.3 | When Windows did not make a cage once, it was never asked again until the program ended | FIXED | `a15df21` | Read | `cage: without it nothing runs, unless somebody has allowed that` |
| 4.4 | A file whose path has more than 259 letters was "not found" | FIXED: it is said why | `616a3d7` | Reproduced | `pipeline: names in every script, and folders that are very deep` |
| 4.5 | Videos with an unsteady rate of pictures, two sounds in one file, ten rates, names in every script | VERIFIED | `616a3d7` | Tried | `pipeline:` |
| 4.6 | Sound that begins later than its picture, or has a hole, moves forward: Yosegi puts its pieces one after the other | DEFERRED WITH JUSTIFICATION: Yosegi shows no pictures, and recordings in projects would move against each other if they were read in another way now | | Tried: 0.7 s of delay are gone, and what follows a hole of 1 s follows at once | `pipeline: sound that begins later than the picture, or has a hole` |
| 5.1 | **Stretched sound lost up to 2.3 LU.** The cause that was written down was wrong: it is the split into two layers, and not the overlap of pieces | FIXED, for clips that are stretched from now on | `4e30323` | Reproduced, and the first explanation disproved by its own correction | `fidelity: stretching that keeps the level` |
| 5.2 | **Settings of effects jumped with a click**: 51 of 210 jumps from one end of a setting to the other | FIXED | `4cc8611` | Reproduced. The memory of the filters did not fit the new settings. Settings that stay give the same bits as before, in 373 of 382 cases, and the other nine are 5.3 | `signals: settings change without a click` |
| 5.3 | EQ bands that follow the sound added a little noise of their own, for the same reason | FIXED. It changes what they sound like, by 0.02 dB at most | `4cc8611` | Measured with a pure tone: 86, 90 and 66 dB below it before, 103, 98 and 106 now | `signals:` |
| 5.4 | Every effect gives the same whatever the size of the blocks, silence out of silence, comes to an end, and gives numbers at every setting. Gain, panning and sums are exact | VERIFIED | `4cc8611` | Tried with every effect and every setting | `signals:` |
| 8.1 | A sound card that stopped was not noticed, and when none was left, none was opened again | FIXED, tried with a simulated card. REQUIRES MANUAL TESTING with a real one | `aee74b2` | Read | `unplugged` |
| 8.2 | A take whose card was gone at its end was placed too late | FIXED | `aee74b2` | Read | `unplugged` |
| 8.3 | A recording went on at another rate, so that the rest of the file played too fast or too slow | FIXED | `aee74b2` | Read | `unplugged` |
| 8.4 | A recording that was going on when the program ended said of itself that it is empty | FIXED | `aee74b2` | Read | `unplugged` |
| 8.5 | Nothing was done when the computer went to sleep or woke up | FIXED, tried without sleeping. REQUIRES MANUAL TESTING | `aee74b2` | Read | `unplugged` |
| 6.1 | A set of stems counted as in use, and stayed damaged in the cache, when something else had one of its files open for a moment | FIXED | `2733c91` | Failed in 2 of 4 runs of the test that was there | `cache: everything is looked through, and what can be is mended` |
| 6.2 | **A project with more than 400 sounds in view drew their waveforms over and over**, on four processors, for as long as it was open | FIXED | `fa31956` | Reproduced: 16040 times in two seconds. Now none | `many` |
| 6.3 | Memory, handles, windows, threads and programs do not grow with the work | VERIFIED | `0d5e092` | 16 rounds: 99 MB after the second, 101 MB after the last. 960 seeks, 96 projects opened, 64 plugins ended and started again, 16 exports that are all the same | `endurance` |
| 9.1 | There was no workflow for a release | FIXED, but signing, attesting and the draft have never run. BLOCKED by a certificate and a tag, which only the owner can make | `d3264ef` | Its dry run on GitHub built, packed, installed, started and removed Yosegi | `tests/released.ps1` |

## What ran before anything was changed

The version of `main` with only point 0.1 in it, on the development computer: 189 of 190 engine tests. The one that failed is 6.1. All 58 window groups passed, except for four checks of time that failed while another build was running, and passed alone.
