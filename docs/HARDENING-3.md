# The third pass

A third review, of commit `75886518f3de1a59e3124c0e671794099539f537`, named fifteen subjects. This page says what was true, what was changed, how it is tested, what the tests said, and what remains. The passes before are in [HARDENING.md](HARDENING.md) and [HARDENING-2.md](HARDENING-2.md).

It is not a claim that Yosegi is free of mistakes. **Reproduced** means that the old version was built and did it. **Read** means that the source shows it. **Theoretical** means that it could happen and nobody has seen it. What is said here about tests holds for `3782e98`. The plugin processes were joined after that, and "After the join" says how little has been run since.

## The most important finds

Most of these were in none of the lists. They came up while the code around them was tested.

| | What | How bad | How it is known | Commit |
|---|---|---|---|---|
| A | **Saving could delete a recording.** What earlier saves left behind was looked for with a pattern made from the name of the project, and a pattern is taken apart at commas. Saving `take.wav, edited.yosegi` deleted `take.wav` beside it, if that was older than an hour | Critical, rare | Reproduced with `7588651` | `dcd7746` |
| B | **Saving could replace a project that nobody had seen.** A program that saves by putting a new file in the place of the old one was not noticed between the comparison and the replacement. On drives that cannot replace an open file the old one was let go of first | High | Reproduced: 3 of 6 saves replaced something unseen, against a program that saves all the time | `39d251c` |
| C | **An export went on when a plugin crashed**, and sounded different from there on. If a plugin was not there at all, the result did not say so | High for whoever it hits | Read | `8198732` |
| D | A copy of a track or a clip had the settings of its plugins from the last save, and not those that were heard | Medium | Reproduced by its test, before it was mended | `3782e98` |
| E | A clip whose edit could not be made again while a project was opened was silent, without a word | Medium | Read | `8198732` |
| F | A video was made by reading its picture again in full size for every moment. With 108 megapixels that took 7.4 GB of memory | Medium | Measured | `d972984` |
| G | "Extract the original sound" failed for AIFF files and for videos with samples of that kind | Medium | Found by a test of all formats | `d972984` |
| H | One data race: the thread that reads ahead read the rate of the project while the window could change it | Low | ThreadSanitizer | `b18fb9e` |

## All fifteen subjects

| | Subject | Was it so? | Done |
|---|---|---|---|
| 1 | Plugins outside of Yosegi | Yes | Built and tested on a branch of its own, and joined after `3782e98`. **Switched off** until somebody switches it on. Not all tests have been run since |
| 2 | Locks in the sound callback | Theoretical. There were four, not the two that the second report names | `c6da0e1` |
| 3 | The race in the fallback of saving | Yes, and also outside of the fallback. A and B above | `39d251c`, `dcd7746` |
| 4 | FFmpeg has all rights of the user | Yes | `d972984`, `3fb285c`, `d99912a` |
| 5 | Installer and releases | No fault found. Provenance, a complete check and real upgrades were missing | `4b66d16`, `7d99957` |
| 6 | The cache | Partly, see below | `2a6e3ac` |
| 7 | More tests for races and memory | Yes, H came from that | `b18fb9e`, `3d01baf` |
| 8 | Dependencies, models, updates | Nothing new is known about what Yosegi uses. The reader of models was laxer than the format | `5a6fdd2` |
| 9 | Fidelity | One weakness found and left as it is: stretching loses some level | `9145249` |
| 10 | Real hardware | Tried where this computer allows it, see below | `3d01baf` |
| 11, 12 | Workflows and what is said when something fails | C, D and E above, and Stop had no effect while a long recording was copied | `8198732`, `a947e39`, `3782e98` |
| 13 | Release gates | See the end | |
| 14 | How it is built | [ARCHITECTURE.md](ARCHITECTURE.md), [FIDELITY.md](FIDELITY.md), [RELEASE.md](RELEASE.md) | |
| 15 | A last look at everything | A was found in it, and that the cage was given up for a whole run after one busy moment | `dcd7746`, `179071c` |

## In detail

### 1. Plugins

The work for this was done side by side with everything else here, on a branch of its own, and was joined at the end. [PLUGINS.md](PLUGINS.md) is its page. Unless somebody switches it on, plugins run inside Yosegi, as they did after the second pass.

Each plugin can run in a process of its own, with shared memory for sound, notes and controls, and two pipes for everything else. A plugin that crashes or hangs is heard dry with the same delay, and is started again with its last settings, three times at most. It keeps faults apart and not rights: it is no sandbox. It is **switched off** until somebody switches it on, in the menu for adding an effect, under "VST3 plugins".

New for plugins inside as well: an export never goes on with a plugin that has failed, and names the ones that are not there. Bypassed ones do not matter.

### 2. The sound callback (`src/core/Realtime.h`, `src/app/Audio.*`, `src/core/Loudness.*`, `src/core/Engine.cpp`)

- **What was there:** a lock around previews and the reference song, one around the notes of keyboards, one in JUCE's writer of recordings, which wakes its thread through a mutex, and a reset of the loudness that was not safe. A jump in a clip with very many notes looked at all of them.
- **What is there now:** the sound thread gets a complete `Scene` that nobody changes any more, and what it lets go of is freed by the thread that gives. Notes come through a ring for any number of keyboards. The disk thread comes by itself. Notes that sound at a place are found by halving, and there are at most 1024 events in a block.
- **One lock is left:** JUCE's `AudioDeviceManager` holds its own around every block. Others only take it while a device opens or closes.
- **What it brings: nothing that can be measured on this computer.** Old and new were compared under the same load, three runs each at normal priority and three with the window thread at the lowest: median 0.02 to 0.04 ms, 95 % 0.05 to 0.07, 99 % 0.05 to 0.12, 99.9 % 0.07 to 0.6, longest 0.1 to 2.5 ms, and none of about 3750 blocks of 2.67 ms late, in both. No memory was asked for in either. The locks were a risk on paper. They are gone, and it costs nothing.
- **Tests:** the group `contention` of the window tests, `realtime: a jump finds the notes that sound` with 500,000 notes, and the sound card's whole side under ThreadSanitizer.

### 3. Saving (`src/core/Media.cpp: writeSafely`, `src/core/System.cpp: replaceHeld, putBack, leftBeside`)

[ARCHITECTURE.md](ARCHITECTURE.md) lists all steps, what lies on the disk after each, and what cannot be promised.

- **Cause.** Windows cannot replace *a certain file and no other*. The old file was held against writing, but not against being replaced itself. First the gap was made as small as possible, which was not enough: with a program that saves all the time, 5 to 12 of about 300 saves were still lost.
- **Now** a project is saved in two steps. The file that was compared is moved aside while it is held, and the new one takes the name only if that is free. If the program ends in between, opening the project gives the file its name back.
- **Tests** (`processes:`): a stranger that writes into the file, and one that replaces it, with hundreds of saves on both sides and nothing lost. The program ended at each of seven steps, for three ways of replacing. 25 programs ended at random moments. Files that may only be read. Backups that fail. On NTFS, over the network protocol of Windows with `\\localhost`, and in CI on real drives with FAT32 and exFAT.

### 4. FFmpeg (`src/core/System.cpp: Cage, Process`, `src/core/Media.cpp: runMedia, mediaCaged`)

Three ways were tried with FFmpeg 8.1.1 and 9.1:

| | Files of the user by name | Network | Output |
|---|---|---|---|
| Low integrity | reads all, writes none | not tried | the same bytes |
| Restricted token | none | open | the same bytes |
| **AppContainer** | none | none | the same bytes |

- FFmpeg gets its files already open. It cannot open others, list folders, reach the network, start programs, see the settings of the user or write to the registry. It has at most 4 GB of memory. The groups that end it with Yosegi are as before, and it still does not start without one.
- **Fitness is tried once** with a sound of our own. A build that cannot do it works as before, and Yosegi says so. A trial that fails for a passing reason, such as a full disk, is not remembered.
- **Not done:** a limit for the processor, because conversions should be quick, and there is a watch over progress. Python with Demucs is not in the cage: it reads only what Yosegi made or checked, and needs the driver of the card.
- **Tests** (`cage:`): 33 files of 17 kinds, with two and with six channels, are read, decoded and taken out the same with and without it. Everything that Yosegi writes with six kinds of pictures is the same. A program that tries to read, change, delete, create, look around, start, connect, and open the process of Yosegi does all of it outside and none of it inside.
- **Found on the way:** F and G, and that MP3, FLAC and AAC files with more than 4 MB of artwork are only recognised by their names. The encoder for videos starts as many threads as there are processors, 150 MB each. It gets four now, which is as fast.

### 5. Installer and releases (`scripts/package.ps1`, `scripts/verify.ps1`, `tests/upgrade.ps1`)

- CI builds the version of `7588651`, installs it, opens a project with it, upgrades, ends thirty upgrades by force at random moments, goes back to the old version, and removes it. Projects, recordings and settings are compared after each step.
- Every installer comes with a provenance file, and `verify.ps1` compares everything: checksum, archive, each file with the provenance and with the source, what would be downloaded with the list of parts, and signatures. A certificate that somebody made for themselves does not pass.
- **The programs are reproducible.** 287 of 10 million bytes differed between two folders, from two causes: a date in the PNG library of JUCE, and a number that the compiler makes from the path of a file. Two documented options take care of both. CI builds everything twice and compares.
- **Nothing is signed.** There is no certificate, and [RELEASE.md](RELEASE.md) says what the owner has to do to get one.

### 6. The cache (`src/core/Cache.*`, `StoredDialog` in `src/app/Dialogs.cpp`)

| Question | Answer |
|---|---|
| A change that keeps length and time | Was not noticed during one run. Now it is, except on FAT drives |
| A file changed while it is played | Not possible, it is held. Tested |
| Several programs, a list that does not fit, a program that ends while it writes, eviction of what is open | Was right already. Tested |
| What a program was writing when it ended | Stayed for ever. It goes after a day now |
| Checking everything, and mending | New: "Stored sounds" in the File menu. A damaged copy whose recording is gone is never dropped |
| Do 20 GB hold? | Decoded recordings do not count, and nothing said so. The dialog shows both and can remove copies whose recordings are in their place. They are not removed on their own, because a recording may lie on a disk that is not connected |
| A full disk | Long work asks for its room first. Below 2 GB Yosegi says so, and before a recording when there is room for less than half an hour |
| Somebody who can write into the folder | Can write a fitting list too. The lists find accidents, not attacks. Nothing in the cache can run |

### 7. Races and memory

- ThreadSanitizer runs `Audio.cpp` and the job queue as well now, with a card, plugins and a window that are not real: three rounds of recording, previews, keys from two keyboards, new projects, changes of rate and block size, and jobs that are held, stopped and thrown away, at random moments. Before H was mended it reported it in the first run. Now there are no reports.
- **What it cannot see:** the window, the cache, `System.cpp`, and plugins, because those need Windows. They ran with AddressSanitizer, and with several threads and programs at once. That finds less. **No report does not mean no race.**

### 8. Dependencies

- All versions were compared with osv.dev and the NVD on 2026-12-26 with `scripts/lock.py --check`. FFmpeg 9.1 has 28 known problems, all in filters that Yosegi does not use. Nothing else has any.
- **The reader of models** checks the bytes that it uses, and not a file that could be another one a moment later. It refuses names that are there twice, gaps, overlaps, sizes that overflow, and bytes that nobody speaks of. CI compares it with the library of the format on 20,000 files, most of them damaged: 7208 are read by both, with the same numbers, 12,791 by neither, and one only by the library. The library itself is not used, because it would be one more package in every installation for 60 lines.
- **Updates:** nothing is updated without being asked for. After the start, Yosegi says when the FFmpeg it uses has faults that are known.

### 9. Fidelity

[FIDELITY.md](FIDELITY.md) has the numbers, also for eight recordings of the owner. What is played is what is exported, to the last bit. Strokes stay where they are to a hundredth of a millisecond in every format.

**Stretching loses level**, 0.1 to 1.35 LU on real recordings and 2.3 on a drone. It was so before. It is not changed here, because existing projects would sound different.

### 10. Real, on GitHub's computers, or only simulated

| Case | How |
|---|---|
| Nine pairs of driver and output, changed while the song goes on, and two recordings of the microphone, one across a change of the block size | **Real**, on this computer: Realtek and Bluetooth headphones, with WASAPI shared, exclusive and low latency, and DirectSound. They brought 44.1 and 48 kHz and blocks of 480 to 2560 samples; in shared mode there was no choice beyond that. Silence was played, and what was recorded was measured and deleted |
| A graphics card without any free memory, one that fills up halfway, and none | **Real**, GTX 1660 Ti with PyTorch 2.14.1. The network was the one of Demucs with random numbers in it, because no model was downloaded. All stems were whole, and the switch to the processor in the middle differs from the processor alone by less than −126 dB |
| Little memory | **Real** limits from Windows, 24 to 200 MB. With enough, everything passed. With too little it failed with a message, and nothing crashed |
| A disk that is full, FAT32, exFAT | **Real** drives, on GitHub's computers |
| A network drive | The real protocol, with a server on the same computer |
| Programs ended by force while they save, install or convert | **Real** |
| A device that is pulled out, sleep and waking up | **Only simulated.** Nobody pulled a cable |
| A network drive that goes away | Not tried |
| Loss of power | **Not tried.** Ending a program is not the same |

### 11 and 12. Workflows

Every workflow in the list of the review is walked through by the window tests, with a real window and a simulated card. Two of them had no test before: duplicating a track, which showed D at once, and copying recordings next to the project. New since the second pass: C, D, E, copies of long recordings that can be stopped and are never left half under their real name, "Stored sounds", the messages about full disks and old versions, and preferences of another version that stay when this one saves its own.

## What ran

[All runs on GitHub](https://github.com/MadhurSikarwar/yosegi/actions) are public. Up to `7b9e94f`, `main` moved only to commits whose own run had passed in all nine jobs. The join of the plugin processes was put on `main` before its run. [The run of `3782e98`](https://github.com/MadhurSikarwar/yosegi/actions/runs/51968767062) passed in all nine.

This table is about `3782e98`.

| Check | Where | Result |
|---|---|---|
| Engine tests | Here and on GitHub | 182 of 182. There were 158 before |
| Window tests | Here and on GitHub | All 49 groups, 506 checks with those of the import counted in each of four parts |
| Engine tests under AddressSanitizer | GitHub | Passed. One half of one test cannot run there, because it needs a library beside the compiler |
| Window tests under AddressSanitizer | Here, and new on GitHub | No memory error of Yosegi in any of the 49 groups, in the last run on GitHub either. In the group with plugins that crash, which the second pass had left out, a test used a session that it had closed before. 12 checks here and 7 there gave up waiting in such a slow build; at full speed all pass |
| Engine tests under UBSan, with clang | GitHub | Passed |
| Engine, player, sound card's side and jobs under ThreadSanitizer, AddressSanitizer and UBSan | GitHub, and here | No reports. The code before H has one |
| All tests with a JUCE that watches shared strings | Here | Nothing between two threads of Yosegi, except one name that is made once and only copied after that |
| Fuzzing | GitHub, ten minutes with every push | Nothing found |
| `/analyze` with warnings as errors | GitHub | Clean |
| Tests of the separation script, with the library of the model format | GitHub | Passed |
| Install, use, upgrade from `7588651`, break off thirty times, go back, remove | GitHub | Passed |
| The same programs from two folders | GitHub, and here | The same to the last bit |
| Saving on FAT32 and exFAT, against a program that saves too | GitHub | About 1000 saves on each, none lost |
| Fidelity with eight recordings of the owner | Here | Passed |
| An hour of sound | Here | Passed: 50 MB at most, 0 of 225,000 blocks late, and every step stops within 0.4 s. In the first run Stop took 3.5 s while a long recording was copied, see 11 |

**No test was switched off.** These were changed, and why:

- The tests where another program saves the same file ask that both get their turn. On slow computers the other one saved so often that Yosegi hardly did, so it pauses longer. What counts, that nothing is lost, is as strict as before.
- The first ruler for fidelity was wrong in three places and was made better, not looser. [FIDELITY.md](FIDELITY.md) explains every limit.

## Before and after

Both versions were built with the same compiler and ran in turns on the same computer, three times each, while another build was going on now and then. The middle of the three:

| | `7588651` | Now |
|---|---|---|
| Ten seconds of a block with 13 tracks, edited 63 times a second: median, 99.9 %, longest | 1.04, 1.85, 2.07 ms | 1.06, 1.85, 2.12 ms |
| Import ten minutes, the first time | 1.20 s | 1.31 s, with 0.13 s for the one trial of the cage |
| Import them again | 0.20 s | 0.20 s |
| A chain of effects, 20 s | 0.66 s | 0.67 s |
| Slower with the same pitch, 20 s | 1.15 s | 1.21 s |
| WAV with 24 bits | 1.10 s | 1.25 s |
| MP3 with 320 kbit/s | 3.49 s | 3.73 s |
| AAC with 256 kbit/s | 2.41 s | 2.03 s |
| Opus with 192 kbit/s | 1.32 s | 1.02 s |
| MP3 at -14 LUFS | 15.5 s | 16.7 s |
| Opus at -14 LUFS | 4.90 s | 4.61 s |
| A video with a cover of 12 megapixels, ten seconds | 3.3 s | 1.3 s |
| The same with 108 megapixels at 3840x2160: memory of FFmpeg | 7.4 GB | 1.1 GB |

The best of three goes the other way in about half of the rows, and none of the differences is larger than those between runs of the same version, except for the two of the video.

**The sound is the same.** A recording of 36 seconds went through both versions: as it is, in pieces, with effects, slower, higher, like a tape, edited in the spectrum, and as WAV, FLAC, MP3, AAC and Opus with and without a loudness. All 24 results are the same to the last bit, except for the random number that every Opus file carries.

### After the join

Run here on the joined version, and passed: the window tests of plugins, inside and outside (`plugins`, `faulty`, `untrusted`, and all `apart-` groups but `apart-speed`), and the engine tests of processes, the cage, the messages to plugins, delays and files. Two tests had failed at first. The new one, about plugins on other tracks, had not told Yosegi of its plugin. The one about drives of other kinds, over a network path, asks that both of two programs get to save. The other one got 50 turns and Yosegi 2. It now waits longer between its turns, as it would over a network, and has to get 5 of them there and not 20. That nothing of it may be lost is unchanged.

After these runs one line changed, which reads the two settings for plugins at the start. It was compiled and not tested. **Not run on the joined version:** the other engine and window tests, the sanitizers, the search for races, the hour of sound, the comparison of the sound, installing and upgrading.

## What remains

- **The joined version has not been through all tests.** See above.
- **Plugins run inside Yosegi** until somebody switches the other way on. There, too, they keep the rights of the user. It is no sandbox.
- **Nothing is signed.** Only the owner can get a certificate.
- **Stretching loses level**, up to 1.35 LU on real recordings.
- **FAT32 and exFAT** have no journal and no rights. A loss of power can harm the folder, whatever Yosegi does.
- **A real loss of power, sleep, a pulled cable and a network drive that goes away** have not been tried.
- **ThreadSanitizer cannot see what needs Windows.**
- **The cage depends on the build of FFmpeg.** The one that the setup installs works, and so does the one from winget. Others are told of.
- **An older FFmpeg stays in use** until somebody presses Update. That is said now.
- One lock around each block belongs to JUCE.
- Another Yosegi that has only the history of a project open does not keep its copies from being removed. They are made again when that project is opened next.

### What should come next

1. Run all tests on the joined version. Then let the plugin processes be used for a while, and make them the usual way.
2. A certificate, a workflow of its own for releases, and attestations by GitHub.
3. Make up for the level that stretching loses, with a version in each clip, so that existing projects stay as they are.
4. An afternoon with real accidents: pull the cable of a sound card, close the lid, pull out a memory stick while saving, switch off the power of a spare computer.

## Is it ready?

| Gate | |
|---|---|
| All jobs of CI pass on the very commit | Yes, for `3782e98`. **Not known for the join of the plugin processes**, which went to `main` before its run |
| No known critical or high mistake is open | Yes. A, B and C are mended and have tests |
| No reproducible loss of data | Yes, within the limits under 3 |
| No finds of sanitizers | Yes |
| No program that Yosegi cannot end | Yes |
| The sound is ready in time | Yes: 0 of 225,000 blocks late with eight tracks and 25 effects |
| Fidelity | Yes, with one known weakness |
| Memory stays bounded for an hour of sound | Yes, 50 MB at most in any step |
| Old projects open | Yes, tested with the version before |
| Installing and upgrading | Yes |
| Limits are written down | Here, and in the other pages |

**For use and for testing by others: yes for `3782e98`, and for the joined version once its tests have passed.** The version before should be replaced because of A alone. **For handing out widely: not before it is signed**, because Windows warns about it until then, and rightly so. Whoever uses plugins should know that a bad one can still do harm.
