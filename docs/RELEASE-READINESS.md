# Is v0.1.0 Beta ready?

This page is the record of the last check before the first public version. It says what was looked at, what was found, what was measured, what nobody has tried, and how the release is made. The check began at commit `45f36a2`, the `main` after the [fourth pass](HARDENING-4.md). Nothing was added but what the check asked for, and the structure is the one from before.

**Tested here** means the development computer: Ryzen 5 4600H with 12 threads, 16 GB, Windows 11, on mains. **Tested on GitHub** means Windows Server 2022 with 4 threads, and Ubuntu for the search for races. **Imitated** means that a test plays the part of the hardware. **Not tried** means just that.

## 1. The release

| | |
|---|---|
| Version | 0.1.0, in `CMakeLists.txt`, `docs/sbom.cdx.json`, the programs and the installer. The workflow stops if they differ |
| Name | Yosegi v0.1.0 Beta, marked as a prerelease |
| Tag | `v0.1.0`. **It has not been made.** That is up to the owner |
| Files | `YosegiSetup.exe`, its SHA-256, its provenance, the list of parts, the page about licences |
| Text | [releases/0.1.0.md](releases/0.1.0.md) |

## 2. The exact revision

The program was changed for the last time in `a8b7379`, and its tests in `8ff3769`. What was measured below was measured with these.

This page came after them, because a page cannot name the commit that it is part of. **The commit to tag is the newest one on `main`.** This shows that nothing but pages has changed in between:

```powershell
git diff --stat 8ff3769 origin/main -- . ":(exclude)docs" ":(exclude)README.md"
```

## 3. What has changed since `45f36a2`

| | What | Commits |
|---|---|---|
| New, off by default | **Preserve source timing when importing**: sound that begins later than its picture, gaps, files whose clock does not begin at zero. Nothing is stretched, and projects from before stay as they are | `50535b6` |
| Safer | **A finished file is compared with what was asked for** before it takes the place of another: type, codec, rate, channels, length, picture, cover, and whether all of it can be read | `b51139e` |
| Fixed | Four faults in opening projects and in plugins that were taken away, see 4 | `729af79`, `baa4b01`, `cac66e6`, `fe6ac42` |
| Fixed | The bar of an export with a cover jumped back. An edit took half a second when a recording was missing that thousands of clips play from | `7e733db`, `a8b7379` |
| Tests | Failures under AddressSanitizer have names, the logs are kept, and the whole way from a phone video to a film is one test | `1d27192`, `7e733db`, `3fb4efb` |
| Release | Marked as a beta, all licence texts in the installer, `README`, release notes, a list for [tests by hand](MANUAL-TESTS.md), and what comes [later](BACKLOG.md) | `23afa6b` |

## 4. What was found, and what became of it

| | How bad | What | State |
|---|---|---|---|
| A | HIGH | **Work that was not saved could go without a question.** A project with files on another computer offers "Allow". That opened it once more, over whatever had been changed in the meantime, and the recovery copy went as well | FIXED in `cac66e6`. The test shows it in the version before |
| B | HIGH | **An export was believed when FFmpeg said that it was done.** A file that was too short, or had another codec, rate or number of channels, would have taken the place of a good one | FIXED in `b51139e`. No such file was ever seen. 20 ways of spoiling one are tried |
| C | MEDIUM | **The project that was ready last was shown, and not the one that was asked for last.** Whoever opened a large one and then a small one had the large one in front of them some seconds later | FIXED in `cac66e6`. Nothing was ever written into the wrong file by that |
| D | MEDIUM | **"Save anyway" could be pressed after another project had been opened**, and wrote that one over the file of the first. What was there before was kept under another name | FIXED in `fe6ac42` |
| E | MEDIUM | **A plugin that was taken away stayed in memory**, with its process, until something else was changed, and that of a closed project until something was played | FIXED in `729af79` and `baa4b01` |
| F | MEDIUM | Sound that begins later than its picture begins at once, without a word | FIXED in `50535b6`: there is a setting, and Yosegi says so when it notices |
| G | LOW | Edits were slow while a recording was missing that has very many clips | FIXED in `a8b7379` |
| H | LOW | The bar of an export with a cover went backwards | FIXED in `7e733db` |

A, C and D came to light because the long test failed three times. Each time it was something else, and each was found out by itself:

1. A cleaning program of the computer's maker emptied the folder for temporary files while the test used it. Yosegi keeps nothing there that it needs.
2. **C.** A and D were found by reading what else opens a project or acts on the one that is open.
3. Two test programs that had been started together took the same name from the clock and worked in the same folder, and the first to end deleted it. The change journal of the drive shows three folders for four programs. They have names of their own now. Yosegi's own names do not come from the clock alone.

After that the test ran four times with 45 rounds each, and nothing failed.

## 5. The hidden failures under AddressSanitizer

The two runs for `45f36a2` were green, although their window tests had said "780 passed, 7 failed" and "778 passed, 6 failed". The job only looked for faults of memory and let the rest pass. It had said so nowhere, and the logs were not kept, so **which checks failed in those two runs cannot be found out any more**. The same program was run here, on four threads, to find out what they must have been:

| | |
|---|---|
| Faults of memory | **None**, in that run and in all later ones |
| Limits of time and memory | 15 of 18 failures. Such a build takes about ten times as long and keeps memory that was given back |
| Tests with a fixed pause | 2: one about scrolling at the edge, one about notes. They wait for the thing itself now, or measure how long the pause really was |
| Something real | 1: the process of a plugin that was not needed any more. That is E above |
| In a second run | 3: a plugin that crashes on purpose was held up for seconds by the report of AddressSanitizer. In the processes of plugins it leaves crashes alone now. Writing out of bounds is still found there, and in Yosegi itself nothing has changed |
| Why the numbers of checks differed | A group that waits in vain ends early, and its other checks are not counted |

What is different now:

- Each failure is an annotation with its name on the page of the run. The logs are kept for 30 days, whatever the result.
- The last line says "N passed, M failed, K slow, X of Y groups complete". `scripts/ci-window.ps1` fails if it is missing, if a group did not come to its end, if it does not fit the exit code, or if AddressSanitizer said anything.
- **Limits of time and memory are marked as such, one by one.** Only under AddressSanitizer they are shown as `SLOW` and do not count. Everywhere else they count like any other check. Nothing that a function does stands in such a mark, and no test was taken out.
- Waiting for something may take five times as long there. It ends as soon as the thing has happened, so that hides nothing.

The result with the finished code:

| | Passed | Failed | Slow | Faults of memory |
|---|---|---|---|---|
| Here, 25 groups: those that had failed, and all that were changed | 427 | **0** | 8 | 0 |

All groups run on GitHub, for each commit, and the result stands on the page of the run. The eight are the drawing of 5000 clips and three edits of them, the timeline and the scrolling of a ten-minute song, stretching it (69 s, 34 without AddressSanitizer), and the late blocks while four plugins at once were ended by force.

## 6. CI

**A page cannot hold the result of the commit that it is part of.** `main` only moves on to a commit for which all nine jobs are green, and the release workflow asks GitHub for that again before it builds anything. So the result for the commit to tag is the newest one [in this list](https://github.com/MadhurSikarwar/yosegi/actions/workflows/ci.yml?query=branch%3Amain). If it is not green, do not make the tag.

The runs before it:

| Run | Commit | Result |
|---|---|---|
| [52025385890](https://github.com/MadhurSikarwar/yosegi/actions/runs/52025385890) | `45f36a2`, the `main` from before | All nine green, with the hidden failures from section 5 |
| [52082254811](https://github.com/MadhurSikarwar/yosegi/actions/runs/52082254811) | `c7686a9` | Seven green. In `tests`, one of 859 checks of the window failed, see below. The one with AddressSanitizer was replaced by the next run before it had ended |
| [52082256878](https://github.com/MadhurSikarwar/yosegi/actions/runs/52082256878), the rehearsal of the release | `c7686a9` | Green: `ready`, `build`, `package`, `tried` |

The check that failed is about a plugin that crashes after a control was turned. Yosegi did what it should: the plugin was started again, had its good settings, and sounded right. But the test also wanted Yosegi to have fetched the bad settings before the crash, and left it 0.8 s for that, while Yosegi asks once a second at most. While that was looked into, clicks turned out to get lost when another window lay on top. Both are certain now, not only likely: 18 runs of the test, six at once, and three with AddressSanitizer, all without a failure.

What ran where:

| | Here | On GitHub |
|---|---|---|
| Engine | All 231 passed, the four that measure time, and `stress` by itself | All but `stress` |
| Window, 69 groups | All passed, in four lists side by side, and `long`, `many`, `contention`, `apart-speed` and `apart-matrix` alone | All but the last two |
| AddressSanitizer | 25 groups of the window | Engine and window, all of it |
| UBSan, fuzzer, compiler's analysis | | Yes |
| Races, on Linux | Passed in all four kinds: ThreadSanitizer, UBSan, AddressSanitizer, and the watch over the thread of the sound card | Yes |
| Two builds with the same bits | | Yes |
| Installing, upgrading, removing, breaking off | **No, on purpose** | Yes |
| Demucs with real models | With those that are there | Its installation, and a stand-in |

## 7. What happens to sound

The same material, measured on GitHub in each run. The numbers are the same as in the fourth pass, to the last digit.

| Way | Strokes against the original | Shift | Loudness |
|---|---|---|---|
| WAV, 24 bits | 1.00000 | 0 samples | 0.000 dB |
| A mix without effects, and the same in pieces | 1.00000, the same bits | 0 | 0.000 dB |
| FLAC at 44.1 kHz | 0.99650 | 0 | 0.000 dB |
| MP3, 320 kbit/s | 0.99569 | 0 | −0.001 dB |
| AAC, 256 kbit/s | 0.99637 | 0 | −0.001 dB |
| Opus, 192 kbit/s | 0.99009 | 0 | +0.008 dB |

Nothing was changed in any effect. All limits are in [FIDELITY.md](FIDELITY.md).

In the test of the whole way, a video of 14 strokes over a song was imported, aligned by itself, mixed, mastered and exported. It was placed 0.6 ms from the truth, no stroke in the finished master was more than 0.1 ms off, and codec, length, tags and cover of the WAV, MP3, AAC and MP4 were right.

## 8. Sound without gaps

Eight tracks with an EQ, a compressor and a reverb each, a bus, and a multiband compressor and a limiter on the master: 28 effects. Milliseconds for one block, three seconds for each row, with nothing else running.

| Rate | Samples | One lasts | p50 | p95 | p99 | Longest | Late |
|---|---|---|---|---|---|---|---|
| 44.1 kHz | 64 | 1.45 | 0.200 | 0.313 | 0.395 | 0.584 | 0 of 2067 |
| | 128 | 2.90 | 0.234 | 0.543 | 0.742 | 1.130 | 0 of 1033 |
| | 256 | 5.80 | 0.662 | 0.988 | 1.077 | 1.638 | 0 of 516 |
| | 512 | 11.61 | 1.120 | 1.561 | 1.701 | 1.939 | 0 of 258 |
| 48 kHz | 64 | 1.33 | 0.131 | 0.307 | 0.375 | 0.766 | 0 of 2250 |
| | 128 | 2.67 | 0.410 | 0.615 | 0.668 | 1.350 | 0 of 1125 |
| | 256 | 5.33 | 0.676 | 1.030 | 1.100 | 1.313 | 0 of 562 |
| | 512 | 10.67 | 0.958 | 1.949 | 2.161 | 2.473 | 0 of 281 |
| 96 kHz | 64 | 0.67 | 0.129 | 0.298 | 0.344 | 0.522 | 0 of 4500 |
| | 128 | 1.33 | 0.237 | 0.533 | 0.601 | 1.453 | **1 of 2250** |
| | 256 | 2.67 | 0.487 | 0.942 | 1.164 | 3.003 | **2 of 1125** |
| | 512 | 5.33 | 1.077 | 1.568 | 1.825 | 2.555 | 0 of 562 |

It takes 10 to 13 % of one core at 44.1 and 48 kHz, and 21 to 23 % at 96. **With every core busy with something else** the same at 44.1 and 48 kHz: 0 late of 8092, and the longest took 0.77 ms with 64 samples.

Plugins, at 48 kHz, 2000 blocks for each row, in milliseconds. "Outside" is a process for each plugin, which is off until it is switched on. The plugin does almost nothing, so this is what hosting costs:

| Plugins | Samples | Inside, p50 / p99 / longest | Outside | Late outside | Processor, inside and outside |
|---|---|---|---|---|---|
| 1 | 64 | 0.026 / 0.075 / 0.195 | 0.057 / 0.211 / 0.584 | 0 | 2 and 7 % of one core |
| 10 in a row | 64 | 0.054 / 0.170 / 0.544 | 0.244 / 0.596 / 1.170 | **3** | 4 and 40 % |
| 10 in a row | 128 | 0.098 / 0.203 / 0.329 | 0.361 / 0.668 / 0.901 | 0 | 4 and 28 % |
| 10 in a row | 256 | 0.150 / 0.318 / 0.399 | 0.639 / 1.176 / 1.460 | 0 | 3 and 27 % |
| 10 in a row | 512 | 0.207 / 0.534 / 0.742 | 1.008 / 2.040 / 2.419 | 0 | 2 and 21 % |
| 16 tracks with 1 | 64 | 0.110 / 0.313 / 0.541 | 0.414 / 0.906 / 1.171 | **4** | 8 and 64 % |
| 16 tracks with 1 | 128 | 0.183 / 0.379 / 0.531 | 0.589 / 1.084 / 1.642 | 0 | 7 and 45 % |
| 8 tracks with 3 | 64 | 0.105 / 0.264 / 0.400 | 0.510 / 1.044 / 1.176 | **30** | 8 and 83 % |
| 8 tracks with 3 | 128 | 0.169 / 0.361 / 0.430 | 0.687 / 1.291 / 1.562 | 0 | 6 and 57 % |
| 8 tracks with 3 | 256 | 0.284 / 0.623 / 0.775 | 1.352 / 2.213 / 2.582 | 0 | 6 and 54 % |

"Late" here means that a plugin did not answer in time and was heard without its effect for that block. The way "one block later" had none in any row.

- The long test: 104,927 blocks of 10 ms in 18 minutes, while projects were opened, plugins ended and mixes exported. **None was late**, and the longest took 8.71 ms. Yosegi took 95 to 105 MB after the first round and 102 or 103 after the last, with 58 threads instead of 65, and no program was left behind.
- While 647 clips, effects and curves were changed in eight seconds, the thread of the sound card took no memory, gave none back, and was never late: 2999 blocks of 2.67 ms, the longest took 0.33.
- **All together**, eight plugins outside at 32 to 1024 samples and 44.1 to 192 kHz, also while three of them hang and with every core busy, in 66 combinations: the waiting ended in time in every one. Of 49,100 blocks 222 were late: 200 with 32 samples at 192 kHz, 20 with 64 samples at 192 kHz, and one each with 32 samples at 48 and 96.
- **What cannot be kept up:** 32 and 64 samples at 192 kHz with plugins outside, and 64 samples at 48 kHz with ten or more plugins outside. Take 128 then, or "one block later". At 96 kHz a block is late now and then.
- **An hour of stereo**, step by step: imported in 4.6 s, inspected in 19, its spectrum edited in 60, stretched in 106, converted to a loudness in 206. No step takes more than 49 MB of memory, and each of them stops within 0.21 s. Converting needs up to 5.4 GB on the drive for a while. Playing ten minutes of eight tracks: 0 of 225,000 blocks of 2.7 ms late.
- **A real sound card was not used for any of this.** A thread asks for the blocks at the pace of one.

## 9. Saving and getting back

Nothing in the way of saving was changed, apart from who may be asked and when (A, C and D).

| | How it was tried | |
|---|---|---|
| Saving is broken off at any step | Every step of saving fails once, and the program is ended by force at random moments | A whole version is always there |
| The version before | Kept as `.bak`. If that cannot be done, it gets a name of its own | Passed |
| Somebody else changes the same file | A second program, on NTFS, a mapped drive and a share: no version was lost in 13,000 saves on GitHub | Passed |
| The disk is full, the drive is gone, the file is read only | A small disk that really is full, and imitated | Passed. It is said, and the work stays |
| Unsaved work | Recovery copy every few seconds. The program ends by force, and the change is there | Passed |
| Another project is opened meanwhile | 1,080 in 180 rounds of the long test, with four in a row without waiting in each, and the new group `opening` | Passed |
| An export fails or is stopped | What was there before stays | Passed |
| Two exports, two Yosegis, one file | | Passed |
| Older projects | Those of earlier versions open as they were | Passed |
| **A power cut, a stick that is pulled** | | **Not tried with real hardware** |

## 10. Plugins

| Plugin | Where | What was tried | |
|---|---|---|---|
| Vital, the only one that is installed here | Inside and outside | Playing notes, its window, its settings (318,000 letters) after saving and opening, the level against inside | Works |
| Five demonstration plugins of JUCE | Inside and outside | The same, in the pass before, and not again | Worked |
| Test plugins that crash, hang, write where they must not, give out no numbers, fill the memory or lie | Outside | Playing, exporting, opening | Contained. Yosegi goes on, and says it |
| Test plugins that crash inside | Inside | | Caught where possible, **not always** |
| **Anything with a login, a dongle or a large library** | | | **Not tried** |

A process for each plugin stays **off by default**. It costs time (see 8), and too few plugins have been tried with it. It protects against faults, and not against a plugin that means harm. More is in [PLUGINS.md](PLUGINS.md).

## 11. The installer

| | |
|---|---|
| Installing, starting, removing, on a computer that never saw it | Passed on GitHub, with the finished file |
| Upgrading from an earlier version, going back, breaking off at 30 random moments | Passed on GitHub |
| Projects, recordings and settings after upgrading and removing | Untouched |
| What is in it | Compared file by file with the provenance, and the scripts and lists with the source |
| Licence texts | In it, as `Licences.txt` |
| **On this computer** | **Never started, on purpose** |

## 12. The release workflow

It was run on GitHub as a rehearsal, with everything but what needs a tag: [52082256878](https://github.com/MadhurSikarwar/yosegi/actions/runs/52082256878) for `c7686a9`, and once more for the commit with this page. The version, the text, the list of parts and the licences fit together, the programs were built from the commit, the installer was packed and checked with `verify.ps1`, and another computer that had never seen it installed, started and removed it.

**Three steps have never run, because they need the tag:** signing, GitHub's attestation, and making the draft. If one of them fails, nothing is public. A draft is seen by nobody but the owner.

## 13. Signing

**Nothing is signed.** There is no certificate, and nobody but the owner can get one. Windows will say "Windows protected your PC" and "Unknown publisher". The name of the release and its text say so, and give the checksum. [RELEASE.md](RELEASE.md) says what signing takes.

## 14. What remains

| | How bad | What | Stands in the way? |
|---|---|---|---|
| 1 | HIGH | **The repository has no licence.** Yosegi contains JUCE under the AGPLv3, and whoever hands out such a program has to offer its source under terms that fit. Choosing a licence is up to the owner. AGPL-3.0 is the simplest one that fits. This is no legal advice | **Yes**, for publishing |
| 2 | HIGH | **Nothing has been tried by hand with real hardware**: pulling a sound card while recording, closing the lid, a stick that is pulled while saving, ASIO, Bluetooth | No, but see 15 |
| 3 | MEDIUM | Nothing is signed | No. It is said clearly |
| 4 | MEDIUM | A plugin inside Yosegi can take it down. The recovery copy is some seconds old at most | No. It is said, and there is a switch |
| 5 | MEDIUM | No plugin that is sold was tried | No. It is said |
| 6 | MEDIUM | The steps for signing, attesting and the draft have never run | No. They cannot publish anything |
| 7 | LOW | Sound that begins late in a video begins at once unless the setting is on. Yosegi says so | No |
| 8 | LOW | Stretched sound can come out up to 0.9 LU quieter | No |
| 9 | LOW | Paths with more than 259 letters | No |
| 10 | LOW | 49 MB for the waveform of an hour of stereo | No |
| 11 | LOW | A block now and then at 96 kHz, and short blocks with many plugins outside | No |

No fault is known that loses work, spoils a recording or writes a wrong export. That is no proof that there is none.

## 15. What only the owner can do

[MANUAL-TESTS.md](MANUAL-TESTS.md) has 17 tests with steps, what should happen, and what a failure looks like. **None of them has been done.** Before publishing, at least these:

| | Which | Why |
|---|---|---|
| 2 and 6 | Pull the sound card while recording, and close the lid | A lost recording cannot be made again |
| 9 | Pull a stick while saving | The same for a project |
| 14 | The draft's installer on another computer | That is what everybody else will do first |
| 17 | Your own video | No number says whether it sounds good |

## 16. How the release is made

1. Decide on the licence. For AGPL-3.0, put its text into `LICENSE` and push that to `main`.
2. Wait until all nine jobs of CI are green for that commit. The workflow checks it again.
3. Make the tag on that commit and push it:
   ```powershell
   git fetch origin
   git tag -a v0.1.0 origin/main -m "Yosegi v0.1.0 Beta"
   git push origin v0.1.0
   ```
4. Under **Actions, Release**, wait for the five jobs. They end with a draft under **Releases**.
5. Download `YosegiSetup.exe`, `YosegiSetup.exe.sha256` and `YosegiSetup.provenance.json` from the draft into one folder. Check them against the source of the tag, from a checkout of it:
   ```powershell
   git switch --detach v0.1.0
   powershell -ExecutionPolicy Bypass -File scripts\verify.ps1 "$HOME\Downloads\YosegiSetup.exe" -Unsigned
   ```
6. Install it on another computer (test 14), and do the tests from 15.
7. In the draft, look that **Set as a pre-release** is on, and publish it.

If something is wrong, delete the draft and the tag (`git push origin :refs/tags/v0.1.0`), repair it, and begin at 2. Once it is public, make 0.1.1 instead, because people may have the file already.

## 17. The recommendation

**SHIP WITH KNOWN LIMITATIONS**, as a beta, as soon as there is a licence.

- For it: every test passes that a computer can do by itself, the sound is right to the sample, saving survives everything that was tried, the finished installer was installed and removed on a clean computer, and what does not work is written down where people see it before they download.
- Against anything more than a beta: no hand has pulled a cable yet, no plugin that is sold was tried, and nothing is signed.
- It would become **DO NOT SHIP** if one of the tests 2, 6, 9, 14, 15 or 16 fails.
