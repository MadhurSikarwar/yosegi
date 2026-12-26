# The fourth pass

This pass looked at commit `da66d6cfae21e460eff1aa5beaaf5941b8175d93`, the `main` in which plugins had just got processes of their own. This page says what was looked at, what was true, what was changed, what the tests said and what remains. The passes before are in [HARDENING.md](HARDENING.md), [HARDENING-2.md](HARDENING-2.md) and [HARDENING-3.md](HARDENING-3.md).

It is no claim that Yosegi is free of mistakes. **Reproduced** means that the version before did it in a test. **Read** means that the source shows it. **Tried** means that it was run and did what it should. Each point has one of these classes: FIXED, VERIFIED, PARTIALLY FIXED, NOT REPRODUCIBLE, BLOCKED, REQUIRES MANUAL TESTING, DEFERRED WITH JUSTIFICATION.

## The most important finds

| | What | How bad | Commit |
|---|---|---|---|
| 1.1 | **The only version of a project that was left could be deleted**, when saving had been broken off and the version aside could not get its name back | Critical, rare | `2733c91` |
| 6.5 | **Copying recordings beside a project saved another project unasked**, if that was opened before the copying was done | High | `534390a` |
| 6.4 | **"Find beats" wrote its tempo and its markers into another project**, in the same way | High | `534390a` |
| 4.1 | **FFmpeg ran with all rights of the user after three failures of the cage**, without a word | High | `a15df21` |
| 3.3 | **At the end of a loop some tracks played what lies before the loop**, when clips had effects with different delays | Medium | `b5c90fe` |
| 2.1 | **A timer that Windows does not set stopped the sound for a tenth of a second for each plugin that hangs** | Medium, rare | `fd7bda7` |
| 6.2 | **More than 400 sounds in view were drawn over and over**, 8000 times a second | Medium | `fa31956` |
| 5.1, 5.2 | Stretched sound lost up to 2.3 LU, and settings of effects jumped with a click | Medium | `4e30323`, `4cc8611` |

Those that nobody had on a list are 3.3, 5.2, 6.2, 6.4, 6.5 and 6.6. They came up while the code around them was tested.

**Two faults were brought in by this pass itself, and found by it:** 8.6 and 9.3. Neither reached `main`.

## Everything that was looked at

### Before anything else

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 0.1 | CI on `main` was red: the test with two programs that save one file counted saves in a fixed time, and GitHub's computer managed 5 where more than 5 were wanted | FIXED | `5a36493` | The run of `bb5b43b` | `processes: somebody else who saves the same file`, `processes: drives of other kinds`. Both sides now go on until each has saved a fixed number of times |
| 0.2 | "The complete tests have not been run on the joined version" | VERIFIED | `5a36493` | Run here and in all nine jobs on GitHub, before anything was changed. Nothing was wrong with the join | All |

### Saving and recovery

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 1.1 | **The only surviving version of a project could be deleted.** When a save had been broken off between its two renames and the version aside could not get its name back, the next save ignored that and deleted it, because a renamed file keeps its age and so looked older than an hour | FIXED | `2733c91` | Reproduced | `recovery: a version that cannot be put back is not thrown away` |
| 1.2 | Of several versions that lay aside one was brought back and the others were deleted without a word | FIXED | `2733c91` | Reproduced | `recovery: of several versions that lie aside none is lost` |
| 1.3 | A version that lay aside while the project was there was deleted, although the backup was an older one | FIXED | `2733c91` | Reproduced | `recovery: a version beside a project that is there is kept` |
| 1.4 | When the backup could not be made, the version before was lost, in every way tried | FIXED | `2733c91` | Reproduced, six cases of six | `recovery: a backup that cannot be made costs no version`, `files: saving leaves a whole file, whatever happens` |
| 1.5 | When the old version could not get its name back, the message said that what was saved before is unchanged. It lay under another name that nobody was told | FIXED | `2733c91` | Read | `saving` in the window tests |
| 1.6 | A recovery copy that nobody had looked at was written over when it could not be put aside | FIXED | `2733c91` | Read | Not tested by itself |

### The thread of the sound card, and waiting for plugins

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 2.1 | **A timer that Windows does not set stopped the sound for a tenth of a second for each plugin that hangs.** What `SetWaitableTimer` said was ignored | FIXED | `fd7bda7` | Reproduced: 445.6 ms for a block of 5.3, with four plugins. Now 4.3 | `apart-deadlines` |
| 2.2 | When the time for waiting was used up, each further plugin still cost 0.1 ms of watching | FIXED | `fd7bda7` | Reproduced: 3.2 ms for a block of 1.33, with 24 that hang. Now 1.1 | `apart-deadlines` |
| 2.3 | In a block that was more than four blocks late, every plugin got half a block again | FIXED | `fd7bda7` | Reproduced: 10.7 ms more, with eight that hang. Now none | `apart-deadlines` |
| 2.4 | Waiting in vain is not counted in the shared time | VERIFIED | | It was counted, because all time since the block began was taken off. Now it is counted by itself as well | `apart: all waiting in one block ends at the same moment` |
| 2.5 | Being woken again and again makes the waiting longer than its limit | VERIFIED | `fd7bda7` | Read: the timer was set once for each block, so it did not. Now the moment is settled at the first call | `apart-work`, the program that signals all the time |
| 2.6 | A plugin for which Windows has no timer did not start | FIXED | `fd7bda7` | Read | `apart-deadlines` |
| 2.7 | The thread of the sound card asks the system for nothing: no memory, no lock, no waiting, no file, no thread | VERIFIED for everything of Yosegi that needs no Windows | `9e4b9d8` | A watch under Linux that counts it, and is tried itself. Yosegi: 0 of each. JUCE: one lock of its own for each block, and memory 9 times in 1454 blocks, when a card is opened with longer blocks | The kind `calm` of the race build, in CI. Under Windows: `contention` |
| 2.8 | Everything together at 64 to 1024 frames and 44.1 to 192 kHz, also with three of eight plugins that hang, and 32 frames | VERIFIED | `fd7bda7` | Tried: 60 combinations of size, rate and hanging plugins, and six with every core busy. The waiting ended in time in every one. Of 49,100 blocks 303 were late, 287 of them with 32 frames at 192 kHz, which last 0.17 ms | `apart-matrix`, when it is named |

### Plugins

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 3.1 | **Plugins were not told tempo, position, bar, loop or whether the song plays** | FIXED | `b5c90fe` | Read | `transport.cpp`, `apart-song` |
| 3.2 | An export told plugins that they are heard while they work, so one that reads from the disk may leave sounds out | FIXED | `b5c90fe` | Read. Not tried with a sample library | `apart-song` |
| 3.3 | **At the end of a loop, tracks whose clips have effects with different delays played what lies before the loop**, for as long as the longest delay. Curves behind a delay had the same fault | FIXED | `b5c90fe` | Reproduced: 7296 wrong samples in four rounds. Not in any list | `transport: a loop plays all of itself, whatever delay its effects have` |
| 3.4 | It was all or nothing: every plugin inside, or every one outside. Some need the process of their host | FIXED | `b92631e` | Read. It was on the list of what is missing | `apart-places` |
| 3.5 | A card said "Not loaded" or nothing. That a plugin is being started again, does not answer or has crashed was only said once, in passing | FIXED | `b92631e` | Read | `apart-places` |
| 3.6 | Starting and ending, crashes, hanging, limits for starting again, settings, curves, changing delays, notes, windows, several of one kind, shared memory, processes left behind, playing and exporting, projects opened after a crash, removing while it plays, other cards and rates | VERIFIED | | Each one has a test that was there or is new. [PLUGINS.md](PLUGINS.md) says which | `apart-` groups, `plugins`, `faulty`, `endurance` |
| 3.7 | Plugins that were bought: with a login, a dongle, a large library, a window made by a browser, or that share one process | REQUIRES MANUAL TESTING | | There are none on this computer. Nothing is claimed about them | |
| 3.8 | A process for each plugin as the usual way | DEFERRED WITH JUSTIFICATION | | Because of 3.7 | |

### FFmpeg, and files in and out

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 4.1 | **FFmpeg ran without the cage after three failures in a row, unnoticed** | FIXED | `a15df21` | Reproduced by the tests that were there | `cage: without it nothing runs, unless somebody has allowed that` |
| 4.2 | An FFmpeg that cannot work in the cage was used as it is, with one message | FIXED | `a15df21` | Read. Strict is the usual way now, and the other one has to be chosen | `cage: an FFmpeg that cannot work in it is told from one that could not be tried`, `stored` |
| 4.3 | When Windows did not make a cage once, it was never asked again until the program ended | FIXED | `a15df21` | Read | `cage: without it nothing runs, unless somebody has allowed that` |
| 4.4 | A file whose path has more than 259 letters was "not found" | FIXED: it is said why | `616a3d7` | Reproduced | `pipeline: names in every script, and folders that are very deep` |
| 4.5 | Videos with an unsteady rate of pictures, two sounds in one file, ten rates, names in every script | VERIFIED | `616a3d7` | Tried | `pipeline:` |
| 4.6 | Sound that begins later than its picture, or has a hole, moves forward: Yosegi puts its pieces one after the other | DEFERRED WITH JUSTIFICATION: Yosegi shows no pictures, and recordings in projects would move against each other if they were read in another way now | | Tried: 0.7 s of delay are gone, and what follows a hole of 1 s follows at once | `pipeline: sound that begins later than the picture, or has a hole` |
| 4.7 | Damaged files, a missing or unsuitable FFmpeg, a full disk, stopping, exports that are broken off, tags and covers, exact lengths | VERIFIED | | Tests that were there, run again | `convert:`, `files:`, `hard:`, `untrusted:`, `exporting` |

### Sound

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 5.1 | **Stretched sound lost up to 2.3 LU.** The cause that was written down was wrong: it is the split into two layers, and not the overlap of pieces | FIXED, for clips that are stretched from now on | `4e30323` | Reproduced, and the first explanation disproved by its own correction | `fidelity: stretching that keeps the level` |
| 5.2 | **Settings of effects jumped with a click**: 45 of 216 jumps from one end of a setting to the other | FIXED | `4cc8611` | Reproduced with the version before. The memory of the filters did not fit the new settings. Settings that stay give the same bits as before, in 373 of 382 cases, and the other nine are 5.3 | `signals: settings change without a click` |
| 5.3 | EQ bands that follow the sound added a little noise of their own, for the same reason | FIXED. It changes what they sound like, by 0.02 dB at most | `4cc8611` | Measured with a pure tone: 86, 90 and 66 dB below it before, 103, 98 and 106 now | `signals:` |
| 5.4 | Every effect gives the same whatever the size of the blocks, silence out of silence, comes to an end, and gives numbers at every setting. Gain, panning and sums are exact | VERIFIED | `4cc8611` | Tried with every effect and every setting | `signals:` |

### Memory, caches and work in the background

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 6.1 | A set of stems counted as in use, and stayed damaged in the cache, when something else had one of its files open for a moment | FIXED | `2733c91` | Failed in 2 of 4 runs of the test that was there | `cache: everything is looked through, and what can be is mended` |
| 6.2 | **A project with more than 400 sounds in view drew their waveforms over and over**, on four processors, for as long as it was open | FIXED | `fa31956` | Reproduced: 16040 times in two seconds. Now none | `many` |
| 6.3 | Memory, handles, windows, threads and programs do not grow with the work | VERIFIED | `0d5e092` | 16 rounds: 99 MB after the second, 101 MB after the last. 960 seeks, 96 projects opened, 64 plugins ended and started again, 16 exports that are all the same | `endurance` |
| 6.4 | **"Find beats" changed whatever project was open when it was done.** It erased the beat markers and wrote over the tempo | FIXED | `534390a` | Reproduced: a project with 77 BPM had 120 and 24 markers of another one | `late` |
| 6.5 | **Copying the recordings beside a project saved whatever project was open when it was done**, over its file and unasked | FIXED | `534390a` | Reproduced | `late` |
| 6.6 | Aligning, switching takes, loudness, noise, rooms, the reference and searching a folder did not look either whether everything is still as it was | FIXED | `534390a` | Read, and reproduced for aligning and loudness | `late`, `takes`, `compare`, `lost` |
| 6.7 | Work in the background could reach a dialog that is gone, or go on after the end of the program | NOT REPRODUCIBLE | | Read: every place that starts a job was looked at. All pointers to dialogs know when those are gone, and the jobs end with the project window | The window tests under AddressSanitizer |
| 6.8 | An hour of sound from import to export | VERIFIED | | Run here: 51 MB at most in any step, every step stops within 0.2 s, 0 of 225,000 blocks late | `stress` |

### The code

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 7.1 | Long functions and lines with many things in them | PARTIALLY FIXED | | New code is written so that it can be read. Saving (`Saving.cpp`), the way of clips through the engine, waiting for plugins, the cage and the results of jobs were taken apart where they were touched. The rest is as dense as it was, on purpose: nobody should have to look for a changed sound among moved lines | Everything |

### Sound cards, sleep and Windows

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 8.1 | A sound card that stopped was not noticed, and when none was left, none was opened again | FIXED, tried with a simulated card. REQUIRES MANUAL TESTING with a real one | `aee74b2` | Read | `unplugged` |
| 8.2 | A take whose card was gone at its end was placed too late | FIXED | `aee74b2` | Read | `unplugged` |
| 8.3 | A recording went on at another rate, so that the rest of the file played too fast or too slow | FIXED | `aee74b2` | Read | `unplugged` |
| 8.4 | A recording that was going on when the program ended said of itself that it is empty | FIXED | `aee74b2` | Read | `unplugged` |
| 8.5 | Nothing was done when the computer went to sleep or woke up | FIXED, tried without sleeping. REQUIRES MANUAL TESTING | `aee74b2` | Read | `unplugged` |
| 8.6 | **A plugin that hangs was taken for a dead sound card, and the window stood still for ever.** This pass had brought that in itself, with 8.1 | FIXED | `86f4d3f` | Reproduced. Found by running all groups again, and not only those beside the change | `faulty` |
| 8.7 | A recording that was cut off by the end of the program lay on the disk, and nobody said so | FIXED | `3748d9d` | Read | `unplugged` |
| 8.8 | Without any sound card at the start, one that was plugged in later was not used | FIXED | `f97fd7d` | Read | `card-later` |
| 8.9 | Other sizes of the display while Yosegi is open, 75 to 200 % | VERIFIED | `bb51791` | Tried | `scaling` |
| 8.10 | A cable, a Bluetooth headset, a lid, an ASIO card and a drive that is pulled out, for real | REQUIRES MANUAL TESTING | | Imitated as far as that goes. Nobody has done it with real ones | `unplugged`, `devices`, `recovery:` |

### CI and releases

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 9.1 | There was no workflow for a release | FIXED, but signing, attesting and the draft have never run. BLOCKED by a certificate and a tag, which only the owner can make | `d3264ef` | Its dry run on GitHub built, packed, installed, started and removed Yosegi | `tests/released.ps1` |
| 9.2 | Nothing tried what people do for hours: seeking, undoing, swapping effects, saving, exporting and switching projects | FIXED | `0d5e092` | 12 rounds in about 40 seconds, with limits for growth, late blocks and different exports | `endurance`, `stress` |
| 9.3 | The search for races did not build any more, because a new file was missing in its list | FIXED | `9e4b9d8` | The run of `d3264ef`. This pass had brought it in with `b5c90fe` | The job `races` |
| 9.4 | Where Demucs is installed, two tests fetched its models from the network with every run | FIXED | `6fdcbb6` | Noticed when the network was gone. The runs of this pass had done it as well | `model:`, `separation` |
| 9.5 | A failure in the window tests on GitHub did not say what had failed: nine harmless lines about "apart-failing" took its place | FIXED | `1bfbc6d` | The run of `8341321`, tried again here with a program that fails | |
| 9.6 | **The installer said that Yosegi is open when a virus scanner held the file for a moment.** Right after an upgrade that was broken off, the next one could fail for that | FIXED for this version. The one before stays as it is | `1bfbc6d` | Suspected from the run of `8341321`, in which the earlier installer failed once in thirty tries. Read: it looked once and did not try again | `tests/upgrade.ps1`, on GitHub |
| 9.7 | The window tests failed once on GitHub, in the run of `8341321`, whose code had passed in the run before | NOT REPRODUCIBLE | | What failed is not known, because of 9.5. All groups passed here and in the run before. One test that this pass had added did expect a quick computer, and does not any more | |

## What was suspected and is not so

- **Stretching loses level because pieces overlap with different phases.** That stood in FIDELITY.md. Making up for just that brought back 0.1 LU of 2. The cause is the split into a sustained part and one with attacks (5.1).
- **Waiting in vain for a plugin is not counted**, and **being woken for nothing makes the waiting longer** (2.4, 2.5).
- **Yosegi asks for memory on the thread of the sound card.** There were nine requests in the first count, and all of them were JUCE's own, when a card is opened with longer blocks (2.7).
- **Work in the background reaches dialogs that are gone** (6.7).
- **Memory, handles or threads grow with the work** (6.3).
- **The join of the plugin processes broke something else** (0.2).

## Before and after

`da66d6c` and this version, built with the same compiler, on the same computer (Ryzen 5 4600H, 12 threads, 16 GB, Windows 11).

| What | Before | Now |
|---|---|---|
| A block of 5.3 ms with four plugins that hang, while Windows sets no timer | 445.6 ms | 4.3 ms |
| The same, when the timer is set and does not ring | 444.9 ms | 17 to 19 ms, one tick of Windows' clock |
| Watching in a block of 1.33 ms with 24 plugins that hang | 3.2 ms | 1.1 ms |
| More time for a block that is late already, with eight that hang | 10.7 ms | none |
| Wrong samples in four rounds of a loop, with clips behind different delays | 7296 | 0 |
| Waveforms drawn in two seconds with 448 sounds in view | 16040 | 0 |
| Settings that jump with a click, of 216 | 45 | 0 |
| Loudness lost by stretching a drone with many partials | 1.73 to 2.28 LU | 0.32 LU at most |
| One block of all 22 effects, one after the other | 511.9 µs | 514.2 µs |

**What did not change**, measured with `yosegi_tests bench`, both versions in turns, two runs each, the better one counts:

| | Before | Now |
|---|---|---|
| Played as it is | 117 ms | 118 ms |
| Cut into pieces and put together | 114 ms | 116 ms |
| A chain of effects, 20 s | 362 ms | 374 ms |
| Slower with the same pitch, 20 s | 690 ms | 703 ms |
| Two semitones higher, 20 s | 848 ms | 840 ms |
| WAV with 24 bits | 754 ms | 717 ms |
| MP3 with 320 kbit/s | 2276 ms | 2257 ms |
| AAC with 256 kbit/s | 1356 ms | 1349 ms |
| Opus with 192 kbit/s | 774 ms | 758 ms |
| MP3 at -14 LUFS | 8998 ms | 9126 ms |
| Opus at -14 LUFS | 3031 ms | 3140 ms |
| Import ten minutes, the first time | 887 ms | 876 ms |
| Import them again | 111 ms | 108 ms |
| Ten seconds of a block of 10 ms with 13 tracks, edited 63 times a second: median, 99.9 %, longest | 0.96, 1.89, 1.94 ms | 0.90, 2.03, 2.11 ms |

**The sound is the same.** A sound of 20 seconds went through both versions: as it is, in pieces, with effects, slower, higher, like a tape, edited in the spectrum, and as WAV, FLAC, MP3, AAC and Opus with and without a loudness. All 16 results are the same to the last bit.

**An hour of stereo sound**, from import to export: importing 5.0 s, inspecting 20.2 s, editing its spectrum 64.7 s, stretching 116.6 s, converting to MP3 with a loudness 229.6 s. No step took more than 51 MB of memory or went on for more than 0.2 s after it was stopped. Ten minutes of eight tracks with 25 effects: a block takes 0.12 ms, 99.9 % take less than 0.34, and none of 225,000 took longer than the 2.7 ms that there are.

**A long evening** (`endurance`), 16 rounds with 960 seeks, 1920 steps of undo and redo, 64 plugins ended and started again, 16 exports and 96 projects opened: 99 MB of memory after the second round and 101 MB after the last, 798 handles and 794, 49 pens and pictures and 49, 65 threads and 61. None of 6164 blocks was late, and all 16 exports were the same.

**Plugins outside** (`apart-matrix`), eight of them, and the same with three that hang: 60 combinations of 32 to 1024 frames and 44.1 to 192 kHz, and six with every core of the computer busy. The waiting ended in time in every one of them. 303 of 49,100 blocks were late: 287 with 32 frames at 192 kHz, twelve with 64 at 192, three with 32 at 96, and one with 128 at 48. The cost of plugins outside is what it was: ten in a row with 128 frames, one block later, take 0.29 ms at 99.9 %, and a quarter of the block is 0.67.

## Sound

[FIDELITY.md](FIDELITY.md) has all measurements and limits. New in this pass:

- **Stretching** keeps the level, for clips that are stretched from now on. Those in projects from before sound as they did, to the last bit, until somebody switches it on. Attacks change by less than 0.4 dB, balance by less than 0.08 dB, and the length is the same to the sample. **It was only measured with sounds that were made for the test.** The recordings of the owner may be read again only when he says so.
- **Every setting of every effect** was tried with silence, impulses, sweeps, noise, strokes and tones that are far too loud, in blocks of 1, 7, 64 and 128 frames and of every size in turn.
- **Existing projects** give the same bits as long as nothing changes while they play. EQ bands that follow the sound differ by 0.02 dB at most and are cleaner. Settings with curves move without clicks, loops behind different delays play their end, and plugins that follow the beat know where it is.
- **A sound card with another rate** gets a tone with a level that is right to 0.09 dB, 89.8 dB above everything else.

## What ran

The program is that of `6fdcbb6`. After it only the installer, two tests, one script for CI and pages were changed (9.5 to 9.7).

| Check | Where | Result |
|---|---|---|
| Engine tests | Here, and on GitHub | 215 of 215, and the four that need the computer to themselves. There were 190 before. The one with the real Demucs is left out where its model is not on the computer |
| Window tests | Here, and on GitHub | All 64 groups. `many` has limits of time that it does not keep while three other lists run beside it. Alone it passed. `apart-matrix` and `apart-speed` ran alone |
| The same as before anything was changed | Here | 189 of 190 engine tests, and all window groups. The one that failed is 6.1 |
| Engine, player, sound card's side and jobs under ThreadSanitizer, AddressSanitizer and UBSan | Here, and on GitHub | No report |
| What the thread of the sound card asks for | Here, and on GitHub | Yosegi: nothing |
| Separation with the real Demucs | Here, before `6fdcbb6` | Passed. Each of those runs fetched its model from the network, which nobody had agreed to. That is why the test does not do it any more |
| An hour of stereo, and three | Here | Passed. Three hours: 149 MB at most, for the waveform, and 56 for everything else, every step stops within 0.4 s, and 0 of 225,000 blocks late |
| All nine jobs of CI: tests, installing, upgrading, FAT32 and exFAT, a full disk, AddressSanitizer, UBSan, fuzzing, races, the same bits twice, the compiler's own analysis | GitHub | All nine passed for `6fdcbb6`, in [run 52000351714](https://github.com/MadhurSikarwar/yosegi/actions/runs/52000351714). The next run, of a commit that only changed pages, failed in two of them: see 9.6 and 9.7 |
| Building, packing, installing, starting and removing a release | GitHub, on a computer that had never seen it | Passed. Signing, attesting and the draft were left out, as they are in every trial |
| The real sound cards of this computer (`cards`), a graphics card without free memory, and the recordings of the owner | | **Not run in this pass**, because the owner was asked and has not answered |

**No test was switched off or made easier.** Changed were: the test with two programs that save one file, which now counts saves and no longer time (0.1). One for the cage, which counted every FFmpeg on the computer and now counts its own. One of the plugins that hang, which left them suspended for the measurement after it. And one that said that a version replaced by another program in the middle of a save has to survive, which can only be promised from the fifth step on.

## Files that were changed

| Where | What |
|---|---|
| `src/core/Saving.*` (new), `System.*`, `Cache.cpp`, `src/app/SessionFiles.cpp` | Saving and recovery |
| `src/core/Patience.h`, `src/app/Remote.*` | Waiting for plugins |
| `src/core/SongTime.*` (new), `Engine.*`, `Player.cpp`, `Crossing.h`, `Tempo.*`, `src/app/Plugins.*`, `PluginHost.cpp` | Where the song is, loops, and where each plugin runs |
| `src/core/Media.*`, `System.*`, `src/app/Dialogs.cpp`, `Shell.cpp` | The cage |
| `src/core/Leveller.*` (new), `Stretch.*`, `Spectral.*`, `Model*` | Stretching |
| `src/core/Dsp.h`, `Glide.h` (new), `Fx.cpp`, `Repair.cpp`, `Room.cpp` | Settings that change |
| `src/app/Audio.*`, `Power.*` (new), `Session.*`, `Main.cpp` | Sound cards, sleep, recordings that were cut off |
| `src/app/Session.*`, `src/core/Pcm.h` | Results that come late, and waveforms |
| `src/app/Inspector.cpp` | "Keep the level when stretching", "Where it runs", and how a plugin is doing |
| `tests/recovery.cpp`, `transport.cpp`, `signals.cpp`, `pipeline.cpp`, `race/calm.*`, `released.ps1`, `window/held.cpp` (all new), and most others | Tests |
| `.github/workflows/release.yml` (new), `ci.yml`, `scripts/sign.ps1`, `scripts/package.ps1` | Releases |

## How it is built now

[ARCHITECTURE.md](ARCHITECTURE.md) has all of it. What is new, in short:

- **Saving** is a class that knows what it has done, and never throws a version away that it cannot vouch for. Recovering has three answers: there was nothing to do, it worked, or it did not and here is where the version lies.
- **Time in the song** travels with each block, through the delays of all effects, to every plugin, inside or outside.
- **All waiting in one block of the sound card** ends at one moment that is settled when the block begins.
- **FFmpeg** runs in the cage or not at all, unless somebody has chosen otherwise.
- **Filters** know their last samples, and settings glide.
- **Each result of long work** asks whether its project is still open and its clip still the same.
- **The sound card is watched**, sleep is heard of, and a recording is written down on the disk until it is in a project.

## What remains

- **Plugins of other makers.** Only Vital and five demonstrations of JUCE have ever been tried. That is why a process for each of them is still off.
- **Real hardware.** See below.
- **Nothing is signed.** Signing, attesting and making the draft of a release have never run.
- **Plugins are in no sandbox**, wherever they run. They may do whatever the user may do.
- **One lock around each block belongs to JUCE**, and so do the few requests for memory when a card is opened.
- **Sound that begins later than its picture, or has a hole,** moves forward when it is imported (4.6).
- **Paths with more than 259 letters** cannot be opened. That is said now.
- **Stretching** keeps up to 0.75 LU of its loss for a voice at twice the speed, and a gliding bass comes out up to 0.6 LU louder than without the correction.
- **With blocks of 32 frames at 192 kHz**, which last 0.17 ms, about a tenth comes too late when plugins run outside.
- **Waveforms** take 49 MB for an hour of stereo, for as long as the project is open.
- **ThreadSanitizer and the watch over the sound thread cannot see what needs Windows**: the window, the cache and the processes of plugins.
- **FAT32 and exFAT** have no journal. A loss of power can harm the folder, whatever Yosegi does.
- **Most of the code is as dense as it was** (7.1).

### What only somebody with the hardware can try

1. Pull the cable of a USB sound card while it plays, and while it records. Do the same with a Bluetooth headset, by switching it off.
2. Close the lid in the middle of a song and of a recording, and open it a minute later.
3. An ASIO card with 64 frames, with ten plugins outside.
4. Pull out a memory stick while a project is being saved to it.
5. Switch off the power of a spare computer while it saves.
6. The plugins that you have bought: with "Run each in a process of its own", open their windows, log in, save, open again, export.
7. Stretch some of your own tabla recordings, and listen to the strokes with "Keep the level when stretching" on and off.
8. Move the window between two screens with different scales.

### What a release still needs

| | Who |
|---|---|
| A certificate, or an account with a signing service, and its variables on GitHub ([RELEASE.md](RELEASE.md)) | The owner |
| The environment `release` on GitHub, with somebody who has to agree | The owner |
| A licence file in the repository. JUCE is used under the AGPLv3, which decides what is possible ([THIRD-PARTY.md](THIRD-PARTY.md)) | The owner |
| A tag, which starts the workflow for the first time in earnest | The owner |

### What should come next

1. The list above, with real hardware and plugins. If the plugins behave, make their own processes the usual way.
2. A certificate and a first release.
3. Waveforms with 16 bits instead of 32, once somebody works with many hours of sound at once.

## Is it ready?

| Gate | |
|---|---|
| All jobs of CI pass on the very commit | Yes, for `6fdcbb6`, and not for the commit after it (9.6, 9.7). `main` only moves to a commit whose own run has passed: [all runs](https://github.com/MadhurSikarwar/yosegi/actions) |
| No known critical or high mistake is open | Yes. All that were found are mended and have tests |
| No reproducible loss of data | Yes, within the limits under "What remains" |
| No finds of sanitizers | Yes |
| The sound is ready in time | Yes: 0 of 225,000 blocks late with eight tracks and 25 effects |
| Existing projects sound the same | Yes, to the last bit, apart from what was mended: loops behind different delays (3.3), settings that jump (5.2), EQ bands that follow the sound (5.3, by 0.02 dB at most), and plugins that follow the beat, which now know it (3.1) |
| Memory stays bounded | Yes, for hours of sound and for hours of work |
| Installing and upgrading | Yes |
| Tried with real accidents of hardware | **No** |
| Tried with plugins that people buy | **No** |
| Signed | **No** |

**For your own work: yes.** It should replace the version before because of 1.1, 6.4 and 6.5 alone. Save often all the same, and keep the plugins that you rely on for a first try on a copy of a project.

**For testing by others: yes**, with a word about the warning of Windows.

**For handing out widely: not yet.** It needs a signature, and an afternoon with real sound cards and real plugins.
