# What protects whom from what

Yosegi opens recordings, videos and projects that may come from anybody, runs plugins of others, and downloads a few things. This page lists every place where something comes in from outside, what stands in the way there, and what does not. [SECURITY.md](../SECURITY.md) says how to report a problem, and [PRIVACY.md](PRIVACY.md) what happens to your recordings.

**No program is completely secure, and this one does not claim it.** The words in capitals have the same meaning everywhere: FIXED AND VERIFIED, IMPLEMENTED BUT UNVERIFIED, CONFIRMED AND UNRESOLVED, ACCEPTED LIMITATION, BLOCKED BY HARDWARE, BLOCKED BY CREDENTIALS, REQUIRES OWNER DECISION.

## Where something comes in

| What | Reads what others made | Runs what others made | Network | Files | What stands in the way |
|---|---|---|---|---|---|
| Yosegi itself | Projects, MIDI, pictures, presets, its cache | Plugins, if you add them | None | As you | Every number, name and list of a project is checked while it is read, with an upper limit for each. No project can name a program to run or a folder of the network. A fuzzer runs on this for each change |
| FFmpeg, ffprobe | **All recordings and videos, their tags and covers** | | **Cut off** | **Only those that are handed to it, already open** | The cage, below |
| Python, for separating | The decoded song, the model | | Only for the model that was chosen | As you | It never sees a file of a stranger, only samples that Yosegi has decoded. Models below |
| VST3 plugins | Whatever they like | **They are programs of others** | As they like | As you | A trial before the first use, and a process of their own if you want. **No sandbox**, below |
| The installer | Itself | | FFmpeg, Python | Its folder | Checks its own content before anything is written. Needs no administrator |
| The setup of extras | Packages | Python, PyTorch | A fixed list of files | `.yosegi` | Every file by its SHA-256, from a list that is part of Yosegi |

Nothing in Yosegi needs or asks for administrator rights. On Linux only installing the `.deb` does, as for every package.

## The cage around FFmpeg

A recording is the likeliest way for somebody to reach you, and reading all those formats is where mistakes were found again and again, in every program that does it. So FFmpeg may do nothing but read what it is given and write what it is told:

| | Windows | Linux |
|---|---|---|
| How | AppContainer without any capability | Landlock and seccomp, from Linux 5.13 on |
| Other files | Cannot be opened | Cannot be opened |
| Network | None | None. No sockets of any kind |
| Other programs | Cannot be started, in two ways | Cannot be started |
| Memory | 4 GB | 4 GB |
| Time | Ended after 10 minutes without progress | The same |
| Stopping | All it could have started ends with it | The same |
| What else | No code from the network, from folders with low rights, or from add-ins of Windows | Cannot look into or signal other programs, and cannot get more rights |

**When the cage does not work, FFmpeg is not used.** Yosegi says why. It can be allowed by hand, and it is said each time after that. The tests in `tests/cage.cpp` put a program into the cage that tries all of the above.

## Plugins

Two things that are easily taken for one:

- **Faults** are contained when a plugin runs in a process of its own: it can crash, hang or fill the memory, and the song goes on. [PLUGINS.md](PLUGINS.md) has all of it. That is off unless you switch it on.
- **Bad intent is not.** A plugin may do whatever you may do, in either place. Taking its rights away breaks the licence checks and sample folders of many plugins, so Yosegi does not do it and does not say so: ACCEPTED LIMITATION.

What does hold: a plugin only runs when you had Yosegi find it on this computer. A project from somebody else names plugins, but never a file to load. One that is missing is named, its settings are kept, and an export says that it was made without it. An export stops with the name of a plugin that fails, and leaves no file.

## Models

| | |
|---|---|
| Which | A list in `helper/separate.py`: address, size, SHA-256 and stems of each file. A test compares it with what Yosegi shows |
| Reading | Demucs as safetensors, which cannot hold a program, with a strict reader of our own. The others are files of PyTorch, read only in the way that takes numbers and nothing else (`weights_only`), after the checksum was right. A test tries one with a program in it |
| What is checked is what is used | The file is read once. The same bytes are checked and used, so nobody can exchange it in between |
| Never too large | 1 GB for a file, and dimensions are compared with the network before anything is loaded |
| Downloads | Go on where they broke off, and get their name only when they are right. Not followed from a protected address to an open one |
| When something goes wrong | The process ends, Yosegi goes on, and no half stem stays. A full graphics card is tried again, then with shorter pieces, then the processor goes on |

## The programs themselves

Checked in the finished files by `scripts/hardened.py`, in CI and again for each release. A switch in a build file says nothing about what came out.

| | Windows | Linux: Yosegi and its FFmpeg |
|---|---|---|
| Another place in memory each time | Yes, 64 bit | Yes (PIE) |
| Data cannot run | Yes | Yes |
| Nothing can be written and run | Yes | Yes |
| The stack is watched | Yes | Yes, and it cannot be jumped over |
| Calls through a pointer only reach functions | **New:** Control Flow Guard | Marked for processors that can (`-fcf-protection`) |
| Tables cannot be changed once it runs | Always so on Windows | **New:** full RELRO, bound at the start |
| Copies know the size of their goal | | **New:** `_FORTIFY_SOURCE=2` |
| A second stack in new processors (CET) | Installer: **new**, marked for it. Yosegi: no, see below | As above |
| Libraries from the right place | **New:** those of Windows only from Windows | No own search paths |
| No names of folders, no files for debugging, no keys | Yes | **New** as a check |

Left out on purpose:

- **CET for Yosegi.exe.** Plugins of others run in it, and some protect themselves in ways that may not get along with it. A crash would cost work. BLOCKED BY HARDWARE: it takes a processor with CET, which this computer does not have, and plugins that people buy.
- **Whole-program optimisation (LTO).** The engine takes 7 to 16 % of one core as it is, and it makes builds slower and harder to compare.
- **Packing, hiding or fighting off debuggers.** Yosegi is free software. Whoever wants to know how it works can read the source.

**Files for reading a crash** (`.pdb`, `.debug`) are made for each release and kept for 90 days with the run on GitHub. They are not in any package.

## Where a release comes from

Four things that are often taken for one:

| | What it says | State |
|---|---|---|
| Checksum | The file arrived as it was sent. **Not who made it**: whoever can change the file can change the number beside it | For every file |
| Provenance | GitHub signs which commit and which run made it. `gh attestation verify` checks that | For every file, from the workflow |
| Signature | Who the publisher is | Ready for Windows (Authenticode) and Linux (GPG), and tried with keys that are thrown away. BLOCKED BY CREDENTIALS: the owner has to get a certificate and make a key |
| The same build | Anybody can build the same program from the source and compare | For the Windows programs, to the last bit. CI builds twice |

The download buttons in the README are written by the one workflow that changes `main` by itself. GitHub lets that job write to the repository, and its script stops if anything but the README has changed. Before a file is named there, and every day after that, it is fetched like anybody would and compared with its checksum (`scripts/downloads.py`). The checksum lies at the same place as the file, so this finds damage and mistakes, and not somebody who can change both.

The job that builds cannot sign or publish. The one that signs builds nothing, and runs only for a tag on `main` whose commit has passed all tests, in an environment where the owner can ask to be asked. Pull requests get no secrets. Every action of others is fixed to a commit.

## What was found in this pass

| Severity | Part | What and why | Repair and test | |
|---|---|---|---|---|
| High | Installer | Windows looks for libraries beside a program first, and the installer runs in the folder for downloads. A file `dwmapi.dll` there was loaded. Shown with a small program linked the same way: it did not start with a false file beside it, and does now | `/DEPENDENTLOADFLAG`, and `src/setup/First.cpp` before anything else. `scripts/hardened.py` | FIXED AND VERIFIED |
| Medium | Yosegi, Windows | A plugin that asks for a library by name could get it from the current folder, which is the folder of a project that was opened by a double click | `os::forgetCurrentFolder`, `processes: libraries are not taken from the current folder` | FIXED AND VERIFIED |
| Medium | Yosegi, Linux | `.yosegi`, with copies of all recordings, was made with the usual rights. Where home folders can be read by others, so could these | 0700, also for one that is there already. `processes: nobody else can look into Yosegi's folder` | FIXED AND VERIFIED |
| Medium | Yosegi, Linux | The thread that plays had no rank, so sound could break up when the computer was busy. JUCE sets none there. Not a matter of security, but found on the way | `os::letPlay`, through the system or RealtimeKit. `processes: a thread for sound goes first`. [Measured](PERFORMANCE.md) | FIXED AND VERIFIED |
| Medium | Yosegi | It ended at once when the search for plugins was cancelled at a certain moment, and with it went what had been changed since the last automatic save. No way in for anybody, but a loss | [What was wrong](MEMORY-SAFETY.md#what-was-found-and-repaired). `faulty: also when one of its helpers notices first` | FIXED AND VERIFIED |
| Medium | Yosegi | It could stand still for good when the window of a plugin was closed after that plugin had crashed. Again no way in, but a loss | [What was wrong](MEMORY-SAFETY.md#what-was-found-and-repaired). `faulty: the window of one that is lost can be closed` | FIXED AND VERIFIED |
| Low | Installer | When the one of a newer version was ended at a bad moment, or could not write a file, and the earlier version was installed again, files of the newer one stayed for good. Projects and settings were never concerned | It writes down what it is about to add before it adds it. `tests/upgrade.ps1` breaks it off at both moments | FIXED AND VERIFIED |
| Low | Yosegi, Linux | A program that could not be watched was ended at once, but had begun to run. That takes a system without `pidfd` | Found out before anything starts. `processes: nothing is started that cannot be ended` | FIXED AND VERIFIED |
| Low | All programs | No Control Flow Guard, no full RELRO, no fortified copies | The table above | FIXED AND VERIFIED |
| Low | Models | A download could be sent on to an address without protection. The checksum would have noticed another file | `test_it_is_not_sent_on_to_an_open_address` | FIXED AND VERIFIED |
| Low | Repository | Nothing looked for keys and passwords that were committed by mistake | `scripts/find_secrets.py`, in CI. All 1741 versions of all files that were ever committed: none | FIXED AND VERIFIED |

## What remains

- **Plugins have all rights of the user**, see above. ACCEPTED LIMITATION.
- **Python for separating is in no cage.** It reads only samples and checked models, but it could reach files and the network. Graphics drivers make a cage hard. ACCEPTED LIMITATION.
- **On Linux before 5.13** there is no Landlock, and FFmpeg is only used when somebody allows it.
- **Nothing is signed** until the owner has a certificate and a key. REQUIRES OWNER DECISION.
- **Nothing is encrypted.** [ENCRYPTION-PLAN.md](ENCRYPTION-PLAN.md) has the plan. REQUIRES OWNER DECISION.
- **Nobody from outside has looked at any of this.** All of it was checked by the same hands that wrote it, with tools.
