# The second pass

A second review, of commit `0421d51`, named thirteen subjects. A third pass followed: [HARDENING-3.md](HARDENING-3.md) says what it found, also in what is written here. The sound callback took four locks and not two, and saving had two more mistakes. Each was checked against the source and, where it could be, reproduced. This page says what was true, what was changed, how it is tested, what the tests said, and what remains. The first pass is in [HARDENING.md](HARDENING.md).

It is not a claim that Yosegi is free of mistakes. Words mean the same as there: **reproduced** means that the old version was built and did it, **read** means that the source shows it. All commits were tested together, as the last one.

## What was found

| | Subject | Was it so? | Commit |
|---|---|---|---|
| 1 | CI: the jobs "helper" and "undefined" fail | Yes, two causes in the code and five more in the tests | `5ad6382`, `d09fed9`, `44c7740`, `bdf5bb7`, `b962043`, `d5ff33f` |
| 2 | Saving at the same time loses data | Yes, reproduced with several programs. One moment without any project file came on top | `ff577ce` |
| 3 | Programs run without being contained | Yes, read, and reproduced by making the job object fail | `d36c583` |
| 4 | Data races | Partly. Three were real, one of them wrote outside of memory | `896a10e`, and the commit "Give every thread its own files" |
| 5 | PyTorch 2.6.0 and its known problems | Yes, 66. Found on top: 229 in FFmpeg 8.1.1 | `8246eb1`, `7d51bf2` |
| 6 | The cache trusts names and sizes | Yes, reproduced for all three kinds | `9ae4ac2` |
| 7 | The ceiling is a goal, not a limit | Yes. Found on top: our meter missed up to 0.7 dB of a sharp stroke | `ec67dae`, `bffd357` |
| 8 | Plugins run inside Yosegi | Yes. Contained in part, and planned in full | `f7b58e4` |
| 9 | Installer, packages and signing | Yes, and six faults that the review did not name | `53ac65a` |
| 10 | Stress tests | Added, see below | `ce2a278` |
| 11 | Sound and speed before and after | Compared, see below | `ce2a278`, `bffd357` |
| 12 | The whole source, once more | Eleven more finds | `fcdb06e`, `45b82f8`, `5f7e0c1` |

### 1. CI

- **helper**: `setup.ps1 -Plan` only says what it would do, but gave up where winget was missing, as on GitHub's computers. It says so now and goes on.
- **undefined**: clang refused the code. A default argument used the defaults of a class nested in the one that was not finished yet, which MSVC lets pass. The type has moved out (`Engine.h: EngineInput`).
- What came to light once these two ran: scripts of mine that split arguments at `=` or ended a program early, a test that took the rights of a new file for granted, an unaligned read in `wmemcmp` of the Windows SDK, and speed tests that shared four processors with three other parts. The speed tests run alone now. **No test was switched off and no limit was raised.** UBSan leaves out three lines that are not Yosegi's, each with its reason in `tests/ubsan-ignore.txt`.
- New jobs: races under ThreadSanitizer, the installer, a disk that is really full, and a comparison of all packages, FFmpeg and JUCE with what is known about them. Every failure is repeated as a note on the run, which can be read without signing in.

### 2. Saving (`Media.cpp: writeSafely`, `System.cpp`, `SessionFiles.cpp`)

- **Cause.** Whether somebody else had changed the file was asked first, and then it was saved. Between the two, another Yosegi could save. In a test with six programs that count in one file, counts were lost.
- **On top:** Windows' `ReplaceFile` is not one step. A program that was ended while it saved left no project file at all in about one of fifty tries.
- **Now** the question and the replacement happen under one lock that all programs respect and that Windows takes away from a program that ends. The new file is written beside, read back, and put in place by a rename that is one step. Whoever finds a file changed gets a question. "Save anyway" keeps the other version under its own name.
- **Tests** (`processes:`, each with several real programs): 90 of 90 counts, 25 programs ended while they save in every run and a whole file each time, five that save at once, and what somebody else saved is found and kept.

### 3. Programs that Yosegi starts (`System.cpp: Process`, `Media.cpp: runTool`)

- **Cause.** When the job object could not be made, the program ran without it. Time limits only knew silence.
- **Now** a program starts inside its job or not at all. Setting the job up is checked, and so is whether it holds the program. A call can have a limit for silence and one for its whole time. There is an end after 24 hours for all (`YOSEGI_TOOL_DEADLINE`), and pauses do not count. Output is kept to 256 MB where all of it is needed, and to the last half megabyte otherwise.
- **Tests:** the job fails in three ways and nothing runs, a program that starts others is ended with all of them, one that ends Yosegi from outside leaves none behind, and there are tests for a crash, for silence, for talk without an end, for one line of three million letters, and for a pause.

### 4. Races (`Engine.h: Published`, `Player.cpp`, `StereoMeter`)

- **Real, and it wrote outside of memory:** the start and end of the loop were two variables. Moving the loop while it played could give a block an end before its start. With the old player, AddressSanitizer reports a write past the end of the buffer within seconds. They are one value now that is taken over as a whole.
- **Real, without harm:** the stereo meter read samples while they were written (2 reports from ThreadSanitizer, 0 now).
- **Found last, by a red run on GitHub:** AddressSanitizer reported a use of freed memory in a run that differed from a green one only in this page. In JUCE, asking Windows about a `const File` rebuilds the text inside it, so two threads may not even read the same one. A loop that does only that crashes within a second. A copy of JUCE that reports every string which threads use in turns while one of them changes it then ran all tests. It found five places in the tests, which are mended. In Yosegi all such strings lie behind a lock, except for one that no test reached and that was found by reading: saving a repaired file in the inspector while another repair was being worked out. That is mended too. Which of the five places it was on GitHub cannot be said, because 425 tries of them here did not repeat it.
- **Rejected:** the other shared values are atomics, or belong to a plan that is swapped as a whole. The callback takes two locks, for a reference song and for notes from a keyboard, each for a few instructions. It takes no memory, which a test counts, and starts no program and touches no window.
- ThreadSanitizer runs on Linux, with the engine and the player as they are and a stand-in for the sound card. The rest of the program is not covered by it.

### 5. What Yosegi is made of

| | Before | Now | Known problems |
|---|---|---|---|
| PyTorch | 2.6.0 | 2.14.1 | 0 (osv.dev) |
| Demucs | 4.0.1 | 4.1.0 | 0 |
| Python packages in all | 30, some of them built during the install | 15, all ready to use | 66 before, 0 now |
| FFmpeg | 8.1.1 | 9.1 | 229 before, 28 now, all in filters that Yosegi never uses |
| JUCE | 9.0.7 | 9.0.7, the newest | 0 (nvd.nist.gov) |

- **Models are no pickles any more.** A pickle can run anything when it is opened. The same networks come as safetensors now, from a fixed revision, and their SHA-256 is compared before they are opened. The reader is forty lines long and knows only numbers. Files that lie about their size are refused.
- The setup installs exactly the files in the lists, by SHA-256, and only packages that run nothing while they are installed. It was run for real, from an empty folder to stems on the graphics card.
- **Older installations go on working.** The app says when a newer version can be installed. The new script also runs with the old PyTorch, with stems that are the same to the last bit, but it downloads the models once more, because their form has changed (80 MB for the usual one).
- CI compares all of this every week, and fails for anything that is not explained. The list of explained problems is empty.

### 6. Cache (`Cache.cpp`)

Every sound has a list beside it, with its SHA-256 and the recipe it was made from. [ARCHITECTURE.md](ARCHITECTURE.md) describes it. *Tests* (`cache:`, `stems:`): a wrong bit in a file of the right size, a file that is cut off, a list of something else, half a list, another recording under the same name, six that ask at once, one that is open while it should be deleted, and sounds from before there were lists.

The 20 GB are **a goal and no hard limit**. Decoded recordings do not count towards them.

### 7. The strict ceiling (`Encode.cpp: underCeiling`)

- **As before, best effort:** the file is written, and a warning says when its true peak is above the ceiling.
- **Strict:** the finished file is read back, and made again quieter until it keeps to the ceiling, up to eight times. If that fails or the file cannot be read back, nothing is written and it is said why. It works for exports, conversions, copies, up to 64 channels, and without a loudness target.
- **A file may lie 0.05 dB above.** Another meter can read up to 0.1 dB more for sound that reaches up to the highest frequency.
- **On top:** the usual four points per sample miss up to 0.7 dB of a sharp stroke, as a tabla has them. A WAV that was said to peak at -1.00 dBTP reached -0.39. Finished files are measured with eight points and a longer filter, and the limiter that exports use hears the same way. The live limiter has not changed.
- *Tests* (`peaks:`): 98 files, from seven kinds of sound and seven formats, with and without a loudness. The highest came out at -0.98 dBTP for a ceiling of -1, FFmpeg's own meter agrees, and what was low enough was left alone.

### 8. Plugins

[PLUGINS.md](PLUGINS.md) says what is protected now, what is not, and how each plugin gets a process of its own, with a measurement that shows that it can work: 0.04 ms there and back, 0.44 at the longest, of the 2.67 a block has. *Tests* (window group `faulty`): a plugin that crashes while it is searched, started, given settings or played, and one that hangs.

### 9. Installer

It checks what it carries, takes a broken upgrade back, removes files that a new version no longer has, and can carry a signature. Before, a damaged download was installed without a word, the uninstaller left files behind, `install.ps1` left out the package lists, so that separation could not be set up, and removing deleted the whole folder, whatever else was in it. *Tests:* `tests/installer.ps1`, for real, on a computer of GitHub's that is thrown away afterwards. **The installer was not run on the computer where this was made.**

**Nothing is signed.** [RELEASE.md](RELEASE.md) has the steps for when there is a certificate.

### 12. Found by reading everything again

Confirmed, and mended:

- A damaged file with presets counted as empty, and the next one saved replaced them all.
- "Save as preset" could take the name of another preset and write over it.
- A MIDI file with a tempo of nothing gave an infinite BPM. Velocities above 127 came through. Its length had no limit.
- A sound card with very long blocks at a low rate, in a project with a high one, made the mix read past the end of its buffer.
- Exporting a MIDI file deleted the one before first.
- Looking for plugins changed a list on one thread while another read it.
- An installed Yosegi without its scripts looked for them in the folder of whoever built it.
- A file that could only be read in part got a checksum of that part.

In theory only, and left as it is:

- A job that does not stop within eight seconds when Yosegi is closed is ended by force.
- Someone who can write into the folder of the user can change the cache, its lists and Yosegi itself.
- The position of the window and the layout are still written in the older way. Losing them costs a second.

clang-tidy looked at all 51 source files. None of its remarks, fewer than a hundred, was a mistake: index arithmetic on small numbers, and constructors that call their own class.

## What ran

[A run on GitHub](https://github.com/MadhurSikarwar/yosegi/actions/runs/51908765724), of commit `7f5bdff`, passed in all seven jobs. The next one, with only this page added, failed under AddressSanitizer, which led to the last find under 4. `main` was moved only after a run of its very commit had passed: [all runs](https://github.com/MadhurSikarwar/yosegi/actions). They use FFmpeg 9.1, and the tests on the development computer used 8.1.1, so both are covered.

| Check | Where | Result |
|---|---|---|
| Engine tests | Here and on GitHub | 158 of 158. There were 134 before |
| Window tests | Here and on GitHub | All 45 groups, 474 checks with those of the import counted in each of four parts. One failed in the full run, because it did not know that an update can be offered. It was mended and its group ran again |
| Engine tests under AddressSanitizer | GitHub, and here | 158 of 158. It found the shared files, see 4 |
| All tests with a JUCE that watches shared strings | Here | Six reports from the engine tests and 42 from the window, all of strings behind a lock or of test threads that wait for each other |
| Window tests under AddressSanitizer | Here | Nothing found in 44 groups. 11 of 454 checks failed on limits of time that such a slow build cannot keep. The two groups with checks that did not look like that passed when they ran alone. The group with plugins that crash on purpose was left out |
| Engine tests under UBSan, with clang | GitHub | 158 of 158 |
| Engine and player under ThreadSanitizer, AddressSanitizer and UBSan | GitHub, and here | No reports. The player before has two, and a write outside of memory |
| Fuzzing | GitHub, ten minutes with every push | Nothing in the last run. Before that it found the velocities of MIDI files |
| `/analyze` with warnings as errors | GitHub | Clean |
| Tests of the separation script | Here and on GitHub | 18 of 18 |
| Known problems of everything Yosegi uses | GitHub, every week | None that is not explained |
| An hour of sound | Here | Passed |

The speed tests keep the limits that they had. One test has a wider limit than before: the AAC encoder of FFmpeg 9.1 takes 72.7 kbps where 64 were asked for, in a recording of four seconds.

### Tried on real hardware, on a computer of GitHub's, or only simulated

| Case | How |
|---|---|
| Separation on a graphics card (GTX 1660 Ti) and on the processor alone | Real |
| Several programs that save, count or export at once, and are ended meanwhile | Real programs |
| A disk that is full | Real, a disk of 48 MB, on GitHub's computer |
| Folders that may only be read, hard links | Real |
| Symbolic links | On GitHub's computer. This account may not make them |
| Install, upgrade, broken upgrade, signature, removal | Real, on GitHub's computer. The signature is from a certificate that nobody trusts, made for the test |
| Recordings of an hour, many tracks with effects | Real sound, without a sound card |
| Plugins that crash or hang | Real crashes, of a plugin made for it. No commercial plugin was tried |
| A graphics card that is full | Simulated |
| Sound cards that change their rate, disappear and come back | Simulated card. No real one was unplugged |
| A computer without FFmpeg | Only on GitHub's computer. Here winget has put one where Yosegi always finds it |
| A power cut | Not tried. Programs were ended instead, which is not the same for what a disk still holds back |

## Before and after

On a Ryzen 5 4600H with 16 GB and a GTX 1660 Ti, Windows 11, one version right after the other. "Before" is `0421d51`.

**Sound.** A minute of synthetic tabla strokes, bayan glides, a drone and a voice (`scripts/compare_stems.py make`), through both versions with the same FFmpeg:

- **The same to the last bit:** playing, cutting into 44 pieces, a chain of EQ, compressor, multiband, reverb and limiter, stretching, shifting pitch, tape speed, spectral edits, and exports as WAV, FLAC at 44.1 kHz, MP3, AAC and Opus.
- **Different, and meant to be:** exports with a loudness target. The WAV before reached -0.39 dBTP for a ceiling of -1. Now it stays below, and strokes are limited that much more.
- **Stems** from the new PyTorch and Demucs lie at least 98 dB below their own level away from the old ones, for all three models, on the graphics card and on the processor. No stroke moved by a sample.

What processing does to that recording, compared with its source. "Below" is how far the difference lies under the sound, and strokes are 1 where every attack stands as it did:

| | Below | Strokes | Below 120 Hz | 8 to 16 kHz | Width |
|---|---|---|---|---|---|
| Played, or cut into 44 pieces | -220 dB | 1.00000 | 0 dB | 0 dB | 0 dB |
| WAV 24-bit | -125 dB | 1.00000 | 0 dB | 0 dB | 0 dB |
| FLAC at 44.1 kHz | -34.1 dB, the tones above 22 kHz | 0.99679 | 0.000 dB | 0.000 dB | -0.002 dB |
| MP3 320 | -33.0 dB | 0.99600 | 0.000 dB | +0.001 dB | -0.002 dB |
| AAC 256 | -37.6 dB | 0.99985 | 0.000 dB | -0.026 dB | +0.004 dB |
| Opus 192 | -24.3 dB | 0.99058 | -0.015 dB | +0.003 dB | -0.021 dB |

CI repeats this with every push and fails when one of them gets worse. That was needed at once, because **FFmpeg 9.1 has another AAC encoder**. With the same thirty seconds, AAC 256 lies 34.1 dB below its source and strokes give 0.99637. With 8.1.1 that was 34.9 dB and 0.99974. MP3 and Opus are the same with both. It is a small step back for AAC in this measure, which says nothing about what an ear hears, and the price for leaving 229 known problems behind.

**Time and memory.**

| | Before | Now | |
|---|---|---|---|
| A block of 10 ms, 13 tracks, while the project is edited 63 times a second | median 0.97 to 1.00 ms, 99.9 % under 1.82 | median 0.98 to 0.99 ms, 99.9 % under 1.89 | No difference beyond chance |
| Ten minutes of eight tracks with 25 effects, blocks of 2.7 ms | 0.13 ms | 0.12 ms, none of 225,000 late | |
| Import ten minutes, the first time | 0.40 s | 0.91 s | Two checksums |
| Import an hour, the first time | 1.9 s | 4.2 s | |
| Inspect an hour | 12.0 s | 17.4 s | The closer look at the peaks |
| Edit the spectrum of an hour | 63.7 s, 5 MB | 58.9 s, 5 MB | |
| Stretch an hour | 109.5 s, 48 MB | 92.3 s, 48 MB | |
| Convert an hour with a loudness | 214.6 s, 4 MB | 196.1 s, 4 MB | |
| A minute as WAV at -14 LUFS | 1.9 s | 2.1 s | |
| Separate a minute, graphics card | 13.2 s, 2945 MB | 8.2 to 10.7 s, 2900 MB | The card itself needs 889 MB instead of 863 |
| Separate 12 seconds, processor | 18.5 s, 2265 MB | 15.4 s, 2220 MB | |

Memory is what the step added, or what the program had committed at most. In the first runs of the hour both versions had about 150 late blocks: the conversion before had pushed the recording out of memory, and the test played it without anybody reading ahead, which Yosegi has a thread for. The test does that as well now.

## What remains

- **Plugins still run inside Yosegi** while they play. A guard is no wall. The plan and its steps are in PLUGINS.md.
- **Nothing is signed.**
- **FFmpeg reads files from anywhere with the rights of the user.** It gets one file, a list of formats and no network, but no sandbox. A list of decoders was tried and does not work: ffprobe refuses films whose picture it may not decode.
- **An older FFmpeg or PyTorch stays in use** until somebody presses Update.
- **ThreadSanitizer covers the engine and the player**, not the window, the jobs or the plugins. Those were only searched for shared strings, once, and by hand.
- **Bad places on a disk** are found when a sound is read for the first time in a run of Yosegi. If its size and time stay the same, it is not read again until the next.
- **Two people who build Yosegi get programs that differ** in a few places. The same programs give the same installer.
- **The benchmark for plugins** has to be repeated on a slow computer before that work goes on.

## Is it ready?

For use and for testing by others: yes. For handing out widely: not before it is signed, because Windows warns about it until then, and rightly so. Whoever uses plugins should know that a bad one can still do harm, less than before.
