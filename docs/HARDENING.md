# What was hardened, and what remains

A review of version `53e1a83` listed eighteen findings. Each was checked against the source first, and where it could be, reproduced with a build of that version. This is what was true, what was changed, and how it is tested. It is not a claim that Yosegi is free of mistakes.

A second pass followed. [HARDENING-2.md](HARDENING-2.md) says what it found, also in what is written here. Of "What remains" below, it settled PyTorch, FFmpeg, ThreadSanitizer, the meters, the quick checksums of the cache and the strict ceiling, and plugins in part.

**Reproduced** means that the old version was built and did it. **Read** means that the source shows it. Tests are named by their beginning: `untrusted`, `files`, `stems`, `peaks`, `realtime` and `stress` belong to `yosegi_tests`, and names in quotes to `yosegi_window_tests`.

## Security and memory

| | Finding | Severity | Was it so? | Commit |
|---|---|---|---|---|
| 1 | A project runs any VST3 file that it names | Critical | Reproduced: opening a project loaded the plugin next to it, while the list of plugins was empty | `4b507b5` |
| 2 | A project chooses where its recovery copy is written and deleted | High | Reproduced: leaving a project with the id `..\..\victim` deleted that file | `6305e4b`, `ebd0f8b` |
| 3 | Lengths of cached sounds overflow | High | Reproduced: a sound of 1000 frames passed for 2^61, and reading it crashed | `bdad4ca` |
| 4 | Settings of an export overrun buffers | High | Reproduced: six channels crashed, and so did a quality of 100000000 | `1f16bff` |
| 5 | Projects are read without limits | High | Reproduced: ids twice, a clip that ends at a negative time, a gain of 1e300, a transform of 7 samples. 24 buses that feed each other took 2.2 s, and each more doubled that | `6305e4b` |

1. **Plugins** (`Plugins.cpp`, `Engine.cpp`, `Session*.cpp`). The description in the project, with its path, went to JUCE, which loaded that file. Now a project only names a plugin, and it is looked up among those that a scan found here. One that is missing is left out, keeps its place and its settings, and starts once it is found. Settings say how much memory they need, up to 2 GB for one letter of text. That is now compared with the text, and 64 MB is the most. A plugin that ended Yosegi while it was starting stays off. *Tests:* "untrusted" puts a plugin next to a project and checks that Windows never loaded it.
2. **Recovery copies** (`Media.cpp: recoveryFile`, `SessionFiles.cpp`). The id became a file name as it was. Ids that are not plain names get new ones, the file lies in its folder whatever the id is, and a link is replaced instead of followed. *Tests:* `untrusted: names…`, "untrusted" with files that must survive, and a real hard link. The part with a symbolic link is written but did not run here, because this account may not make them.
3. **Sound caches** (`Pcm.cpp`, `Media.cpp: present`). Sizes were multiplied without a check. They are checked first, then against the file and against what Windows mapped. No pointer outside is formed. The number of channels belongs to the key of an open file: before, asking for one channel gave two. *Tests:* `untrusted: sound files…`.
4. **Encoder** (`Encode.cpp`). A corrected copy of the settings was made and then not used. It is now, and what cannot be meant is refused. Values that are no numbers do not reach the resampler. *Tests:* `files: settings…`.
5. **Projects** (`ModelJson.cpp`). Every number has a range, every list a length, every value a type. Two things came up that the review did not name: a project made Yosegi ask other computers on the network for files, which tells them who is asking, and the search for circles never ended with many buses. *Tests:* `untrusted`, and `yosegi_fuzz`.

## Reliability

| | Finding | Severity | Was it so? | Commit |
|---|---|---|---|---|
| 6 | Programs are started and ended loosely | High | Reproduced for playlists: a text file named `.wav` made FFmpeg open others. The rest read | `0162500` |
| 7 | Saving can lose data | Medium | Reproduced: the `.part` file of somebody else was deleted, and so was a recovery copy that nobody had looked at | `e632517` |
| 8 | Two exports can take the same name | Medium | Read | `e632517`, `00f85d6` |
| 9 | The stem cache trusts names and sizes | Medium | Read | `7b4b88e` |
| 10 | Old edited clips are taken for new ones | High | Reproduced: a recording of 500 Hz became one of 300, and the clip an octave higher still played 1000 | `7b4b88e` |

6. **Programs** (`System.cpp`, `Media.cpp: runTool`, `onlyFile`). There was no shell and quoting was right. But PowerShell was started by its name alone and Python looked for modules in the current folder first, and both could be the folder of a project that somebody was sent. Pausing Demucs held only the small program that starts Python, not Python. Now programs start by their full path in their own folder, form a group that is held and ended together, inherit only their pipe, and are given up after ten minutes without progress. Failure, silence, too much output and stopping are told apart. *Tests:* `files: programs…`, `files: a list…`.
7. **Saving** (`writeSafely`, `Session::save`). Files are read back before they take their name, two savers wait for each other, and a failed save costs nothing. A project changed elsewhere is replaced only after asking. Opening, saving or leaving a project deleted a recovery copy that nobody had looked at, and does no more. *Tests:* `files: saving…` with eight writers at once, a held, a read-only and a missing target; "saving".
8. **Names** (`moveToFree`, `putInPlace`). A file takes a free name when it is finished, in one step. *Tests:* `files: two…` with 24 at once, and four extractions from one film.
9. **Stems** (`Separate.cpp`). The folder is named after content, rate, channels, length, model, passes and script, holds a list with a checksum for each stem, and gets its name when it is complete. Only one separation runs at a time. Stems and edited clips keep to 20 GB. *Tests:* `stems`, with a stand-in for Python that crashes, stops short and hangs.
10. **Edited clips** (`SessionFiles.cpp`, `Spectral.cpp`, `Session.cpp`). They already had names made from the recording and the edit, but a project was believed when it said which file belonged to a clip. Names are now worked out again. A clip changed while its recording is read again keeps the newer change. *Tests:* "stale", `stems: a project…`.

## Sound and performance

| | Finding | Severity | Was it so? | Commit |
|---|---|---|---|---|
| 11 | Long spectral edits take gigabytes | High | Read: 4 GB for an hour of stereo | `214feb5` |
| 12 | Separation takes gigabytes, and starts over when the graphics card is full | Medium | Measured: memory grew with the length | `eb04c65` |
| 13 | Peaks above the ceiling in the finished file | Medium | Reproduced: an AAC file with +1.90 dBTP for a ceiling of -1 | `00f85d6` |
| 14 | Clipping at the very end is not counted | Low | Reproduced: 0 of 10 samples | `00f85d6` |
| 15 | Real-time safety | Medium | Read. See below | `7a8b31a` |

11. **Spectral edits** work in place with a ring of one window. 96 edits of every kind gave the same bits as before. Twenty minutes take 1 MB instead of about 1.4 GB. *Tests:* `stems: a long edit…`.
12. **Separation** (`helper/separate.py`) reads and writes in pieces. The stems differ from the old ones by less than -144 dB. When the card is full, or calculates what is no number, the processor goes on from the same piece. *Tests:* `tests/helper`, and the real network on a GTX 1660 Ti. A card that is really full was not produced, only simulated.
13. **Ceiling** (`Encode.cpp: underCeiling`). With a loudness target the finished file is measured and, if it is above the ceiling, made again with a lower limiter, up to three times. The last time everything is turned down by the rest, which is said. Without a target nothing changes. *Tests:* `peaks`, checked with FFmpeg's meter as well.
14. **Inspector** (`Inspect.cpp`). A run of flat samples that lasts to the end is counted. *Tests:* `peaks: a recording…`.
15. **Audio thread** (`Engine.cpp`, `Audio.cpp`). It took no memory before and takes none now, which a test counts with every effect. Three things were wrong: opening a project of another rate held the lock of the sound card while waiting for a disk, a value that is no number stayed in filters and meters until the program ended, and a sound card with one channel got only the left side at another rate. *Tests:* `realtime`. Reading goes through mapped files that a second thread touches ahead, so a jump on a slow disk can still be heard.

## Setup and leftovers

| | Finding | Severity | Was it so? | Commit |
|---|---|---|---|---|
| 16 | The app and the setup look for Python in different places | Medium | Read: only the setup knew `YOSEGI_HOME` | `7b4b88e`, `e042747` |
| 17 | Packages are installed without being pinned | Medium | Read: 3 of 30 | `e042747` |
| 18 | One run deletes the temporary files of another | Low | Read | `7b4b88e`, `5f5b7f4` |

16. The order is the same in both now: `YOSEGI_PYTHON`, `YOSEGI_HOME`, the folder of the user.
17. Every package has a version and a SHA-256, the environment is made beside its place and moved there once it works, and `docs/sbom.cdx.json` lists what Yosegi is made of. All ways through the setup ran, except the download of 3 GB itself.
18. Temporary files lie in a folder with a lock for each run. *Tests:* `stems: temporary files…`.

## Checks by machine

| Check | Result |
|---|---|
| Engine tests, normal build | 134 of 134. There were 106 before |
| Speed tests, alone | 4 of 4 |
| Window tests, normal build | All 42 groups, 434 checks with those of the import counted in each part |
| Engine tests under AddressSanitizer | All pass. The first run found a race of its own: conversions at the same time changed one shared file name (`5f5b7f4`) |
| Window tests under AddressSanitizer | No access outside of memory in 42 groups. 15 of about 420 checks failed on limits of time that such a build cannot keep. The groups for saving and inspecting passed when they ran alone |
| Fuzzing under AddressSanitizer | 237,597 damaged inputs in 17 minutes, nothing found. Earlier it stopped twice at a check of the fuzzer itself that was too strict |
| `/analyze` with warnings as errors | Clean. Four null checks were added or made plain, and three kinds of warning are turned off because they are about style or false for nested functions |
| Tests of the separation script | 10 of 10 |
| Known problems of the Python packages | 66 at osv.dev for the versions in use. See below |

**Written but not run:** the workflow in `.github/workflows/ci.yml` has never run on GitHub, and UBSan needs clang-cl, which is not on the machine where this was made. The setup was not run with its real download.

## An hour of sound

Stereo at 48 kHz on a Ryzen 5 4600H with 16 GB and a GTX 1660 Ti. Memory is what the step added. FFmpeg's own is not in it.

| Step | Time | Most memory | Most disk | Gone after a stop |
|---|---|---|---|---|
| Import | 1.9 s | 1 MB | 1.3 GB | 475 ms |
| Inspect | 11.8 s | 11 MB | 1.3 GB | |
| Draw the waveform | 0.8 s | 49 MB | | |
| Edit the spectrum, once for all of it and once as a repair | 63.7 s | 5 MB | 1.3 GB | 128 ms |
| Stretch by a tenth | 105.6 s | 50 MB | 2.5 GB | 32 ms |
| Convert to MP3 with a loudness and a ceiling | 197.2 s | 4 MB | 5.4 GB | 206 ms |
| Play ten minutes of eight tracks with 25 effects | 30.5 s | 0 MB | | |

While playing, a block of 128 samples took 0.13 ms, 99.9 % of them less than 0.50, and none of 225,000 longer than the 2.7 ms it lasts. That was measured without a sound card, at the priority that one has.

Separating an hour on the graphics card took 353 s and at most 2957 MB of committed memory, of which PyTorch itself takes most: one minute takes 2944 MB. The old script went from 2985 MB for one minute to 3354 for ten, and was not tried with an hour. The graphics card needed 863 MB and got all of it back.

## What remains

- **Plugins run inside Yosegi.** One that was found on this computer can still crash it, or do whatever a program can do. Running each in a process of its own would change how sound, settings and windows reach it, and is a project of its own. It should come with a limit on how long a block may take, and a window that belongs to the other process.
- **CVE-2026-3087 of Python** is about `shutil.unpack_archive()`, which can write outside its folder when it unpacks a ZIP file. The Python that separation runs in is never asked to do that. Its own archive is unpacked by the setup, and checked against its SHA-512 before.
- **PyTorch 2.6.0** has known problems. The serious one, running programs from a model file, is met by comparing the models with their SHA-256 before they are opened. The others need calls that Yosegi does not make. Moving to a newer version takes a download of 3 GB and a comparison of the stems, and `scripts/lock.py` is made for it.
- **The installer is not signed.** Windows cannot tell who made it. `package.ps1` writes its SHA-256 beside it, which only helps if that is published somewhere else. Signing needs a certificate in the name of whoever publishes it.
- **FFmpeg** is installed in whatever version winget offers, and reads files from anywhere with the rights of the user. It is kept to one file, but not in a sandbox.
- **`contentHash` and `cacheKey` are quick, not cryptographic.** They tell files apart that differ by accident. Somebody who can write into the cache could make two alike, but could then change the sound itself as well.
- **Pausing** uses a call that Windows does not document.
- **ThreadSanitizer** does not exist for this compiler. Races are found only where AddressSanitizer or a test happens to meet them.
- **The meters** are read by the interface while the audio thread writes them, without a lock. A picture can be a block old, and nothing else depends on it.
- **A strict ceiling** can cost up to three more encodes.
- **Network folders** that were chosen or allowed once stay allowed. They are listed in `places.txt` in the folder of Yosegi.
