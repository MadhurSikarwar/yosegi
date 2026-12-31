# The first version of Yosegi

**Yosegi 0.1.0 is the first version**, for Windows and Linux, both 64 bit. Its files are made from the commit that the tag [`v0.1.0`](https://github.com/MadhurSikarwar/yosegi/releases/tag/v0.1.0) names. The owner decided that it has this number and is not called a beta, and that it is published once everything that computers can try has passed. **The tests by hand have not been done.** They are still worth doing.

**There were other files with this number.** They were made from `6a5593b` and could be downloaded for some hours on 31 December 2026. The first person who installed them could not download two of the models: Windows still kept a certificate that had ended, and Yosegi took it for the one that counts. The computers at GitHub are always new and have no such certificate, so no test had seen it. The owner withdrew the release and kept the number. What was repaired is in the [changelog](../CHANGELOG.md), and `tests/certificates.ps1` and `tests/released.ps1` now try computers that have old certificates or lack new ones.

| | Windows | Linux |
|---|---|---|
| The program and its tests | Ready | Ready |
| Installing, starting, updating, removing | Ready, on clean computers at GitHub | Ready, on six systems at GitHub |
| Protections in the finished programs | VERIFIED in the files | VERIFIED in the files |
| Memory and handles that are lost | None known | None known |
| A signature that says who made it | BLOCKED BY CREDENTIALS. Windows warns before the first start | BLOCKED BY CREDENTIALS. Usual there |
| Provenance attested by GitHub, checksums | Ready, with the tag | Ready, with the tag |
| Tried by a person, with a real sound card | **Not yet.** [Six tests](MANUAL-TESTS.md) | **Not yet.** [The part about Linux](MANUAL-TESTS.md#on-linux) |
| **Released** | Before these six tests, as the owner decided | Before anybody had recorded with it |

**What is open is in the owner's hands:** the tests by hand, a certificate for Windows, and a key for the packages for Linux. If a test by hand finds a fault, the next number is the better way to repair it. Two files with the same number can only be told apart by their checksums.

What was checked for `6a5593b`, from which the first files were made:

| | Result |
|---|---|
| [CI for Windows](https://github.com/MadhurSikarwar/yosegi/actions/runs/52846991620), nine jobs | Green at the first attempt. In the window 1022 checks passed and 0 failed |
| [Linux](https://github.com/MadhurSikarwar/yosegi/actions/runs/52846991364), ten jobs | Green at the first attempt, with the packages on six systems |
| [The rehearsal of the release](https://github.com/MadhurSikarwar/yosegi/actions/runs/52847050288) | Green |
| [The release itself](https://github.com/MadhurSikarwar/yosegi/actions/runs/52864114473), for the tag | Green, with the attestations and the draft |
| The round before, for `8428c23` | Green as well. What was refined after it is in the [list of commits](https://github.com/MadhurSikarwar/yosegi/compare/8428c23...6a5593b) |

A draft from 28 December 2026 had the same number. It was made from `3f088d8`, was only for Windows and never public, and its installer loaded libraries that lay beside it ([what was found](SECURITY-ARCHITECTURE.md#what-was-found-in-this-pass)). It was deleted before the tag was set again.

The parts: [systems](PLATFORM-COMPATIBILITY.md), [security](SECURITY-ARCHITECTURE.md), [memory](MEMORY-SAFETY.md), [privacy](PRIVACY.md), [parts of others](DEPENDENCIES.md), [speed and size](PERFORMANCE.md), [models](SEPARATION-MODELS.md).

---

# The first preparation, for the record

This part is about the draft from 28 December 2026, for Windows, which was not published and is deleted. It was called a beta then. What it says about the state of things is from that day. Only [how to publish](#how-to-publish) is about today.

The record of the preparation of the first public release: what is done, what was checked, what is missing, and how to publish. It takes over from the last technical check, whose measurements are in the second half of this page.

**SHIP WITH KNOWN LIMITATIONS**, as soon as the six tests by hand have passed. [Why](#the-recommendation).

## Where everything stands

| Requirement | State | |
|---|---|---|
| Version, name, tag | COMPLETE | 0.1.0, `v0.1.0` |
| Assessment of all licences | COMPLETE | [THIRD-PARTY.md](THIRD-PARTY.md). AGPL-3.0 fits. It is no legal advice |
| A licence for Yosegi | COMPLETE | AGPL-3.0-only, Copyright (C) 2026 Madhur Sikarwar. Decided by the owner on 28 December 2026. In [LICENSE](../LICENSE), the program, the installer, the list of parts and all pages |
| Licence texts, notices, list of parts | VERIFIED | In the installer and in the release. CI compares them with the source of JUCE |
| Installer | VERIFIED | On clean computers on GitHub. [Below](#the-installer) |
| Works right after installing, with no second step | VERIFIED | The installer brings FFmpeg. The owner asked for that on 28 December 2026 |
| Separating songs, if wanted | VERIFIED on the processor | A box in the installer, off by default. **Not tried with an NVIDIA card**, because GitHub has none. Test 14 asks for it |
| Unsigned release, said clearly | COMPLETE | [Below](#signing) |
| Signing | DEFERRED TO AFTER THE FIRST VERSION | Needs a certificate, which only the owner can get |
| The whole way from a phone video to finished files | VERIFIED | [All 24 steps](#the-whole-way) |
| README, changelog, contributing, security, forms for issues | COMPLETE | |
| Release notes | COMPLETE | [releases/0.1.0.md](releases/0.1.0.md) |
| Release workflow | VERIFIED but for signing | All five jobs have run for a tag, with both attestations and the draft. Signing needs a certificate |
| CI for the final commit | VERIFIED for the commit on `main` | [Below](#ci) |
| **Six tests by hand** | **REQUIRES MANUAL TESTING** | [MANUAL-TESTS.md](MANUAL-TESTS.md). None has been done |
| The tag | Set again after the release was withdrawn | `v0.1.0` stood on `3f088d8`, from before the installer brought FFmpeg along, and then on `6a5593b`, from which the withdrawn files were made |
| **Publishing the draft** | **REQUIRES OWNER DECISION** | [The steps](#how-to-publish) |
| Everything in [BACKLOG.md](BACKLOG.md) | DEFERRED TO AFTER THE FIRST VERSION | |

Nothing is BLOCKED by a fault of the program.

## What the owner has to decide

**When to publish.** The licence (AGPL-3.0-only), the name in the copyright notice (Madhur Sikarwar) and the tag were decided on 28 December 2026. What is left is the click on **Publish release**, after the six tests by hand.

Less urgent:

- **The models for separating songs.** Their author says that their licence is not clear. Yosegi does not hand them out and says so in the dialog and in the release notes. Leaving separation out would be the more careful way.
- **Steinberg's logo.** Its guidelines want the "VST Compatible" logo wherever the name is used. The text that they ask for is there, the logo is not.
- **Private reports of security problems.** [SECURITY.md](../SECURITY.md) sends people to GitHub's form for that. It has to be switched on once: **Settings, Security, Private vulnerability reporting**.

## What changed during the preparation

| | What | Commits |
|---|---|---|
| In the program | **File, About Yosegi**: version, warranty, source, licences, and whose names VST and ASIO are. The licences and Steinberg ask for that, and nobody could see which version runs. One sentence in the dialog for separating, about the licence of the models | `9d17413` |
| In the program | "Audio missing" is only written on clips that have room for it. With thousands of clips of a missing recording each redraw took 0.2 to 0.5 s, and the test of that failed now and then, which would have stopped a release | `5ab0db0` |
| Corrected | The page about licences said that the models of Demucs are under the MIT licence. Their author says that it is not clear | `ceabb9c` |
| List of parts | All parts with version and licence, 44 by now. Before, it named only JUCE and the typeface of what is inside | `ceabb9c` |
| Release workflow | Refuses a tag without a `LICENSE`. That it is not signed stands at the top of the text. The licence texts are files of the release | `2cbe0f7` |
| Check of the finished installer | A first start without FFmpeg, settings and sound card. No file may name a folder of the computer that built it | `2cbe0f7` |
| Pages | README with pictures of the real program, changelog, contributing, security, forms, the six tests, release notes | `5eafdaa`, `5e48e0b`, `25742ae` |
| Installer | It fetches FFmpeg by itself, shows how far it is, goes on where a connection broke off, and offers to try again. Without a connection Yosegi is installed all the same | `859326b`, `f60a452`, `56487af` |
| Installer | A box for separating songs. Python comes as the archive of its makers instead of through winget, and the runtime of Visual C++, which a new Windows does not have, comes along | `0acce4f` |
| Setup of the extras | It gave up after ten minutes on a slow line, found no way out behind the proxy of a company, waited forever without curl, and did not work when Yosegi was started from PowerShell 7 | The same |
| In the program | About a dozen buttons told a screen reader their first text, also after it had changed | `12b4566` |
| Licence | AGPL-3.0-only: `LICENSE` unchanged from gnu.org, the notice under **File, About Yosegi**, the copyright in both programs, `Licence of Yosegi.txt` in the installer, README, release notes, contributing, list of parts. A release without it is refused, also in the rehearsal | The commit with this page |
| Tests | Seven checks that depended on the moment, see [CI](#ci) | `af543c6`, `cf65123`, `648fb6c`, `ff6d546`, `8d8b2eb`, `09dbe3e`, `10afb4d` |

No effect, no way of saving, no import and no export was touched. The source of the last technical check was `b6fbe95`. `git diff --stat b6fbe95 -- src` shows what has changed in the program since.

## Licensing

[THIRD-PARTY.md](THIRD-PARTY.md) has all of it. In short:

- **JUCE 9.0.7 is under the AGPLv3**, and so has to be the program that contains it. The GPLv3 of the ASIO SDK may be joined with it, by section 13 of both. All other parts fit.
- **FFmpeg, Demucs and PyTorch are not handed out.** They come from their makers straight to the computer of whoever installs Yosegi: FFmpeg with the installer, which says so before it begins, and the rest for those who tick separating songs. Each runs as a program of its own.
- **The source** of exactly the published version is the tag. JUCE is named by its commit.
- All commits are by one author, so nobody else has to agree.
- **Yosegi itself is under AGPL-3.0-only.** Whoever passes it on has to offer the source under the same licence. That covers the program, and not what people make with it.

This rests on reading the licences, and no lawyer has looked at it.

## The installer

The finished file is tried by every rehearsal, on a computer that has never seen it. What the table says about its window comes from [rehearsal 21](https://github.com/MadhurSikarwar/yosegi/actions/runs/52252218420) for commit `1c2243d`. It is tried again for the commit with this page.

| | How it was checked | |
|---|---|---|
| Installs without administrator rights, into a folder with a space in its name | On a clean Windows Server 2022 of GitHub | Passed |
| Name, version, icon, shortcuts, entry under **Apps** | The same, and read in the source | Passed |
| Needs nothing from the computer that built it | No file names a folder of a user or of a build. The runtime of Visual C++ is inside. It started on a computer without FFmpeg, sound card and settings | Passed |
| Contains only what belongs there | Ten files: the program, the remover, five files of the helper, two with licences and the README. Compared one by one | Passed |
| No secrets | Searched here in all nine files and in the whole history of the repository, for keys, tokens and personal folders | None found |
| The way of nearly everybody: **Install**, FFmpeg comes, **Open Yosegi**, and nothing is left to set up | The buttons of the real window are pressed. The download is skipped once and taken up again | Passed |
| Without a way to GitHub | It says that FFmpeg is missing, and Yosegi is there. Without FFmpeg, Yosegi offers it on its first start, and does not ask again once it is installed | Passed |
| Where curl finds no way out, as behind a proxy | .NET takes over | Passed |
| Separating songs, ticked in the installer | Python, PyTorch and Demucs are installed with nothing but Windows on the PATH, 15 seconds of sound are separated, and together the stems are the song | Passed on the processor |
| Needs no runtime of Visual C++ from the computer | Every file that PyTorch loads is listed. The runtime comes from Yosegi's folder and is signed by Microsoft | Passed |
| Over an earlier version, broken off at 30 random moments, and back | A real earlier version | Passed |
| Projects, recordings and settings after an upgrade and after removing | The same | Untouched |
| Damaged on its way | One changed byte, and a file that is too short | Refused |
| **On a computer of real life** | Tests 14, 15 and 16 | **Not done** |

It was never started on the computer of the owner.

### The installer to test

It is made by every rehearsal and kept for 90 days. Open [the workflow Release](https://github.com/MadhurSikarwar/yosegi/actions/workflows/release.yml), choose the newest green run, and download `release` under **Artifacts** at its end. GitHub wants you to be signed in for that. In the ZIP:

| File | |
|---|---|
| `YosegiSetup.exe` | The installer |
| `YosegiSetup.exe.sha256` | Its checksum |
| `YosegiSetup.provenance.json` | The commit, the compiler, the run, and every file in it with its checksum. Look here whether it is the commit that you want |
| `LICENSE`, `sbom.cdx.json`, `THIRD-PARTY.md`, `LICENCES.txt` | The licence of Yosegi, its parts and their licences |

All of them come from one build of one commit. **Best test the one from the draft of the release**, because that is what people will get. The rehearsal of the same commit gives the same installer, to the last bit.

## Signing

**Nothing is signed**, because there is no certificate. What makes sure that nobody takes it for signed:

- The text of the release begins with it. The workflow decides that by what it has done, and not by a setting that somebody could forget.
- `verify.ps1` fails for a file without a signature unless it is told `-Unsigned`. The provenance says `"signed": false`, and the check on the clean computer compares that.
- README and release notes say what Windows will show, how to compare the checksum, and that a checksum does not show who made the file. Nobody is told to switch off Windows Defender.

What signing takes is ready in the workflow and described in [RELEASE.md](RELEASE.md).

## The whole way

The test `journey` drives the real window with a sound card that is imitated, a video as phones make them (changing rate of pictures, sound that begins 0.38 s late), a backing track and a VST3 plugin. All 64 checks pass here and on GitHub.

| Your steps | What the test does |
|---|---|
| 1 to 4 | A new project, the video, its sound, with its timing kept |
| 5, 6 | The backing track, aligned by itself: 0.6 ms from the truth |
| 7 to 9 | Trimmed, moved, levels, panning, fades |
| 10 to 13 | Spectrogram, a whistle taken out with a box, EQ, compressor, a VST3 plugin, separated stems (with a stand-in for Demucs) |
| 14 | Played, and heard |
| 15 to 17 | Saved, Yosegi closed, opened, everything as it was |
| 18, 19 | Cover, title, artist with letters that are not English, album |
| 20 to 23 | WAV with 24 bits, MP3, AAC, MP4 |
| 24 | Codec, length, bits, tags and cover of each file. 14 strokes in the master, none more than 0.1 ms off |

The video and the music are made by the test. No recording of the owner was used.

## CI

| Run | Commit | Result |
|---|---|---|
| [CI 44](https://github.com/MadhurSikarwar/yosegi/actions/runs/52086949384) and [CI 45](https://github.com/MadhurSikarwar/yosegi/actions/runs/52097216632) | `b6fbe95`, the `main` from before this preparation | All nine jobs green |
| The window tests in CI 44 | | 860 passed, 0 failed, 67 of 67 groups complete |
| The same with AddressSanitizer | | 851 passed, 0 failed, 67 of 67 groups complete, no fault of memory. 9 limits of time are named as `SLOW`, because everything takes about ten times as long there |
| [Rehearsal 4](https://github.com/MadhurSikarwar/yosegi/actions/runs/52086949466) | `b6fbe95` | Green |
| [Rehearsal 5](https://github.com/MadhurSikarwar/yosegi/actions/runs/52124702752) | `25742ae`, all pages and the notice in the program | Green, with the new check of the first start |
| [CI 47](https://github.com/MadhurSikarwar/yosegi/actions/runs/52126268252) | `3f9274a` | **One of 862 window checks failed**, see below. The job with AddressSanitizer was replaced by the next run before it had ended |
| [Rehearsal 6](https://github.com/MadhurSikarwar/yosegi/actions/runs/52126268327) | `3f9274a` | Green |
| [CI 48](https://github.com/MadhurSikarwar/yosegi/actions/runs/52132449611) | `37d874b` | Eight jobs green, among them all 862 window checks. **With AddressSanitizer one of 856 failed**, see below. No fault of memory |
| [Rehearsal 7](https://github.com/MadhurSikarwar/yosegi/actions/runs/52132449540) | `37d874b` | Green |
| [CI 49](https://github.com/MadhurSikarwar/yosegi/actions/runs/52145062688) | `68633e9` | **One of 863 window checks failed**, a limit of time, see below. The job with AddressSanitizer was replaced by the next run before it had ended |
| [Rehearsal 8](https://github.com/MadhurSikarwar/yosegi/actions/runs/52145062869) | `68633e9` | Green |
| [CI 51](https://github.com/MadhurSikarwar/yosegi/actions/runs/52150199519) | `4e0c725` | Eight jobs green, among them all 863 window checks. **With AddressSanitizer one test of the engine failed**, see below. No fault of memory |
| [Rehearsal 10](https://github.com/MadhurSikarwar/yosegi/actions/runs/52150199552) | `4e0c725` | Green |
| [CI 52](https://github.com/MadhurSikarwar/yosegi/actions/runs/52157057324) | `148bead`, everything but the licence | **All nine jobs green.** 863 window checks passed and 0 failed. With AddressSanitizer 855 passed and 0 failed, with 8 limits of time named as `SLOW` and no fault of memory. 67 of 67 groups complete in both |
| [Rehearsal 11](https://github.com/MadhurSikarwar/yosegi/actions/runs/52157057342) | `148bead` | Green |
| [CI 55](https://github.com/MadhurSikarwar/yosegi/actions/runs/52172479994) | `7641191`, with the licence | **All nine jobs green.** With AddressSanitizer 853 passed and 0 failed, with 10 limits of time named as `SLOW` and no fault of memory. 67 of 67 groups complete |
| [Rehearsal 13](https://github.com/MadhurSikarwar/yosegi/actions/runs/52172480009) | `7641191` | Green |
| [Release 14](https://github.com/MadhurSikarwar/yosegi/actions/runs/52184416981), the first one for a tag | `7641191` | **Stopped before the draft.** Nothing was published. GitHub attested where the installer comes from, but not what is in it, because the list of parts had no number of its own (`serialNumber`). It has one now, and every rehearsal looks for it (`5cd76d1`) |
| [CI 57](https://github.com/MadhurSikarwar/yosegi/actions/runs/52185436879) | `6641b95` | Eight jobs green. **One of 863 window checks failed**: after three of 24 plugins had failed on purpose, 33 of 7200 answers came late, and fewer than 5 were allowed. The program was the same as in CI 55. The check goes by the sound now (`10afb4d`) |
| [Rehearsal 15](https://github.com/MadhurSikarwar/yosegi/actions/runs/52185436934) | `6641b95` | Green |
| [CI 58](https://github.com/MadhurSikarwar/yosegi/actions/runs/52227770182), [rehearsal 16](https://github.com/MadhurSikarwar/yosegi/actions/runs/52227770117) | `3f088d8` | **All nine jobs green**, and the rehearsal |
| [Release 17](https://github.com/MadhurSikarwar/yosegi/actions/runs/52240161783) | `3f088d8`, the tag | Green, with both attestations. The draft was made, and not published |
| [Rehearsal 18](https://github.com/MadhurSikarwar/yosegi/actions/runs/52246358529) | `f60a452`, the installer that brings FFmpeg | **Failed**, and rightly: the buttons of the installer told Windows their old names |
| [Rehearsal 20](https://github.com/MadhurSikarwar/yosegi/actions/runs/52249191404) | `0acce4f`, with separating songs | **Failed** for the same reason. Separation was installed and worked |
| [Rehearsal 21](https://github.com/MadhurSikarwar/yosegi/actions/runs/52252218420) | `1c2243d` | All buttons work. **One check failed**: it took a file of Windows Defender for something that separation needs. The check allows that one now |

What failed in CI 47 was a limit of time: while the size of the blocks changes, eight plugins in processes of their own gave 25 of about 9800 answers too late, and fewer than 20 are allowed. That code has not changed. One moment of two milliseconds in which the computer stands still makes 24 late answers with blocks of 32 samples, so that is the likely reason, but it could not be shown for that run. Here it was 0 or 1 late in nearly all of 26 runs, and 13 once. A fault of Yosegi would come each time. So the test now goes through all sizes three times, the middle result counts, the limit is the same, and it says in how many blocks something was late (`af543c6`).

What failed in CI 48 was the check that Yosegi warns of a nearly full drive. Yosegi was right, and the test was not. The warning comes once, until there is room again, and Yosegi looks by itself every minute. That fell into the moment in which the same test plays a full drive for something else, so the warning had been given already. This was shown by looking on purpose in that moment, which gives the same failure word for word. The test does that each time now, begins with a drive that has room, and also checks that the warning comes again after there was room in between (`cf65123`).

After that all window groups ran here with AddressSanitizer before anything was sent to GitHub again. That brought up one more of this kind: the test of the whole way measured the spectrogram before the new one was there. It is analysed a moment after a change, and counted as finished until then. Delaying that moment by half a second gave the same failure each time. It counts as busy now (`648fb6c`). For people nothing changes, because only tests ask for that.

What failed in CI 49: stretching ten minutes of sound in the window took 60.0 s, and 60 were allowed, on any computer. This one of GitHub was slower than usual (building took 13 minutes and not 10). Here it takes 33 s. The same computer now stretches one minute first, and ten may take eight times as long as that, which is 70 s here (`8d8b2eb`). Stretching itself has not changed, and its speed is still measured by itself in another test.

The second run of all groups with AddressSanitizer here showed 12 handles and 4 threads more at the end of the long test. They were not lost: Windows takes on threads for a while and lets them go again, which happened in the run before. So the round with the least of the last three counts now, and a leak of two handles for each round, made on purpose, is still found (`ff6d546`).

What failed in CI 51 looked like a matter of security: a program that Yosegi starts seemed to have a handle that it was not given. It did not. The test looked for the number of the handle, and something of the other program may have the same number. That was so in 5 of 60 runs here, and in none of them did a signal through it arrive. The test signals now, and checks as well that it does arrive when the handle is given (`09dbe3e`). 96 runs without a failure.

**Up to CI 57 all of these were faults of tests, and none of the program.** The names of the buttons were a fault of the program, which only the test of the real window could find. No test was taken out. Four are measured in another way than before: whether all plugins are back (by the sound, and not by late answers), blocks that change their size (the middle of three runs), what is held at the end (the least of the last rounds), and stretching ten minutes, whose limit is now wider on slow computers.

**One thing could not be explained.** While that moment was delayed on purpose, the test of the brush failed once: Yosegi said "The region does not cover any audio" for a region that should have covered the clip. It did not come again in about 220 more runs, 180 of them with a line that would have shown why, and it was never seen without the delay. Nothing is lost when it happens, because Yosegi says so and the painted region can be drawn again. A wait that gives up in a test now says which clip and which region there were.

**A page cannot hold the result of the commit that it is part of.** `main` only moves on to a commit for which all nine jobs and the rehearsal are green. So what counts for the commit to tag is the newest run [in this list](https://github.com/MadhurSikarwar/yosegi/actions/workflows/ci.yml?query=branch%3Amain). If it is not green, do not make the tag. The workflow would refuse it.

## How to publish

Each step is up to the owner. 0.1.0 went this way, but for the steps 7 and 8. For the next version put its number in the place of 0.1.0. If there is a draft for that number already, it has to go first together with its tag, as described at the end of this part. Otherwise the workflow stops before it makes a new one.

1. **Look which commit it is.**
   ```powershell
   git fetch origin
   ```
   ```powershell
   git log -1 --format="%H %s" origin/main
   ```
2. **CI.** All nine jobs have to be green for this very commit: [the runs of `main`](https://github.com/MadhurSikarwar/yosegi/actions/workflows/ci.yml?query=branch%3Amain). The workflow checks it again.
3. **Make the tag.**
   ```powershell
   git tag -a v0.1.0 origin/main -m "Yosegi v0.1.0"
   ```
4. **Push it.** This starts the workflow. It publishes nothing.
   ```powershell
   git push origin v0.1.0
   ```
5. **Watch** [the workflow Release](https://github.com/MadhurSikarwar/yosegi/actions/workflows/release.yml). What its jobs do stands in [RELEASE.md](RELEASE.md#every-release).
6. **Look at the draft** under [Releases](https://github.com/MadhurSikarwar/yosegi/releases). Nobody else sees it. The title is "Yosegi v0.1.0", the text begins with "This installer is not signed", and there are files for Windows and for Linux.
7. **Download** `YosegiSetup.exe`, `YosegiSetup.exe.sha256` and `YosegiSetup.provenance.json` into one folder, and check them from a checkout of the tag:
   ```powershell
   git switch --detach v0.1.0
   ```
   ```powershell
   powershell -ExecutionPolicy Bypass -File scripts\verify.ps1 "$HOME\Downloads\YosegiSetup.exe" -Unsigned
   ```
   The last line has to be "all of it is right".
8. **The six tests by hand** with this installer: [MANUAL-TESTS.md](MANUAL-TESTS.md). If one fails, do not publish.
9. In the draft, choose **Edit** and look that **Pre-release** is not chosen. For the first release GitHub asked nothing else and marked it as the latest by itself. If there is a box **Set as the latest release**, it has to be ticked.
10. **Publish release.**

After that: wait for the workflow [Downloads](https://github.com/MadhurSikarwar/yosegi/actions/workflows/downloads.yml), some minutes. It puts the download buttons into the README, [once everybody can use them](RELEASE.md#the-buttons-in-the-readme). Then put the date into the changelog.

**If something is wrong before step 10:** delete the draft, then the tag with `git push origin :refs/tags/v0.1.0`, repair it, and begin again. After step 10 the next number is the better way, because people may have the file.

## Known limitations

They stand in the [release notes](releases/0.1.0.md#known-limitations), where people read them before they download. How bad they are:

| How bad | What |
|---|---|
| HIGH | Nothing has been tried by hand with real hardware. That is what the six tests are for |
| MEDIUM | Not signed. A plugin inside Yosegi can take it down. No plugin that is sold was tried. Separating songs with an NVIDIA card was not tried with this installer |
| LOW | Late sound of videos begins at once unless the setting is on. Stretched sound up to 0.9 LU quieter. Paths over 259 letters. 49 MB for the waveform of an hour. Short blocks with many plugins outside |

No fault is known that loses work, spoils a recording or writes a wrong export. That is no proof that there is none.

## The recommendation

**SHIP WITH KNOWN LIMITATIONS**, when the six tests by hand have passed.

- **For it:** every test that a computer can do by itself passes. The finished installer works on computers that never saw it. The sound is right to the sample. Saving survives everything that was tried. What does not work is written where people see it.
- **Why not simply SHIP:** no hand has pulled a cable, no plugin that is sold was tried, and nothing is signed.
- **It becomes DO NOT SHIP** if one of the six tests fails.

---

# The measurements behind it

From the last technical check, on 27 December 2026. **Here** means the development computer: Ryzen 5 4600H with 12 threads, 16 GB, Windows 11, on mains. **On GitHub** means Windows Server 2022 with 4 threads, and Ubuntu for the search for races.

## Faults that it found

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

## The hidden failures under AddressSanitizer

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

## What happens to sound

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

## Sound without gaps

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

## Saving and getting back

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

## Plugins

| Plugin | Where | What was tried | |
|---|---|---|---|
| Vital, the only one that is installed here | Inside and outside | Playing notes, its window, its settings (318,000 letters) after saving and opening, the level against inside | Works |
| Five demonstration plugins of JUCE | Inside and outside | The same, in the pass before, and not again | Worked |
| Test plugins that crash, hang, write where they must not, give out no numbers, fill the memory or lie | Outside | Playing, exporting, opening | Contained. Yosegi goes on, and says it |
| Test plugins that crash inside | Inside | | Caught where possible, **not always** |
| **Anything with a login, a dongle or a large library** | | | **Not tried** |

A process for each plugin stays **off by default**. It costs time, see above, and too few plugins have been tried with it. It protects against faults, and not against a plugin that means harm. More is in [PLUGINS.md](PLUGINS.md).
