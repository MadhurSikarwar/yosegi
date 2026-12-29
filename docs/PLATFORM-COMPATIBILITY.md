# Which systems Yosegi runs on

As of 29 December 2026, for the state of `main`. **Tried** means that a computer has done it and looked at the result. Everything that needs a hand, a real sound card or an instrument is still open on every system, see [MANUAL-TESTS.md](MANUAL-TESTS.md).

| | Windows 10 and 11 | Linux | Mac with an Apple processor | Mac with Intel |
|---|---|---|---|---|
| Building | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED |
| Engine and its tests | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED |
| Playing and recording | IMPLEMENTED AND VERIFIED with an imitated card. Real ones: IMPLEMENTED BUT UNVERIFIED | the same | the same | the same |
| VST3 plugins | IMPLEMENTED AND VERIFIED with plugins made for the tests and with Vital | IMPLEMENTED AND VERIFIED with those made for the tests | the same | the same. Each in a process of its own: PARTIALLY SUPPORTED, short blocks come too late |
| Files in and out | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED |
| Separating songs, on the processor | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED | UNSUPPORTED. PyTorch does not exist there any more |
| Separating songs, on a graphics card | NVIDIA: networks tried on a GTX 1660 Ti with random weights. The whole way: BLOCKED BY HARDWARE at GitHub | NVIDIA: IMPLEMENTED BUT UNVERIFIED | UNSUPPORTED on purpose. It was tried, and [gave worse stems without a word](SEPARATION-BENCHMARKS.md#on-a-mac), so the processor does it | UNSUPPORTED |
| Installing, starting, removing | IMPLEMENTED AND VERIFIED, also over older versions | IMPLEMENTED AND VERIFIED on Ubuntu 24.04 and 26.04, Debian 12 and 13, Mint 22, and Fedora with the AppImage | IMPLEMENTED AND VERIFIED, by opening the disk image and starting it | IMPLEMENTED AND VERIFIED, the same way |
| Projects from other systems | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED | IMPLEMENTED AND VERIFIED |
| Sound in time | No block late in any of 12 sizes, also with every core busy | No block late in any of 12 sizes. [With every core busy](PERFORMANCE.md) some can be | [Nearly none](PERFORMANCE.md), on a shared computer | PARTIALLY SUPPORTED. [Many at 96 kHz with short blocks](PERFORMANCE.md) in one run, on a shared computer that stands still by itself |
| Signed | DEFERRED WITH JUSTIFICATION: needs a certificate that only the owner can get | not usual there | the same as Windows. A Mac warns before the first start | the same |
| **May it be released?** | **Yes, as a beta, after the six tests by hand** | **Yes, as a beta, after one person has recorded with it** | **As an experiment, and said so** | **As an experiment, and said so** |

## What is the same everywhere

- **The sound.** One mix with nearly every effect, stretching, another pitch and a painted edit is made on each system and compared with the one of Windows, sample by sample (`tests/reference.cpp`). Linux and a Mac with Intel give the same to the last bit. A Mac with an Apple processor rounds differently: 42 % of the samples are the same to the last bit, the loudest difference is at -102 dB, and all of it together lies 113 dB below the mix. The loudness is the same, -16.83 LUFS. Nobody can hear that.
- **The loudness**, for every pair of 44.1, 48 and 96 kHz of project and sound card, for songs and for a microphone that is heard.
- **Projects.** A project says where its files lie seen from itself, in a way that all systems read. **File, Copy recordings next to the project** puts recordings, stems, sounds of rooms and samplers and the cover beside it. Copy both to the other computer. Large and small letters and the two ways to write an accent do not matter. A plugin that is not there is left out of the sound and named, and its settings stay in the project.

What does not travel: plugins themselves. A VST3 plugin has to be installed on the other computer, in its version for that system. It is found again by its number, wherever it lies.

## Linux

- **Packages.** The `.deb` for Ubuntu, Debian and Mint brings its own FFmpeg and asks apt for the rest. The AppImage is for all others. It needs an executable flag, as every AppImage.
- **Sound** goes through ALSA or JACK. PipeWire and PulseAudio offer both, which was not tried with real cards: IMPLEMENTED BUT UNVERIFIED.
- **Wayland.** The window is one of X11. On a desktop with Wayland it runs through XWayland, which all of them bring along. Tried only with a display that is imitated.
- **FFmpeg is locked in** with Landlock and seccomp, from Linux 5.13 on.

## macOS

- One package for both kinds of processor. It is built for macOS 11 and newer, and was tried on macOS 15 and 26.
- It is not signed by Apple, so the first start needs **System Settings, Privacy & Security, Open Anyway**. No protection has to be switched off.
- macOS asks once whether Yosegi may use the microphone.
- **Nobody has used it on a Mac that they own.** GitHub's Macs have no sound card, no trackpad and no Retina display.

## Microphones

Whatever the system lists as an input can be used: the one in a laptop, a USB microphone, a sound card, and programs that make a microphone. **File, Audio settings** chooses it. For playing along, wear headphones, arm only the new track, and record: the take is moved by what the card says about its delay.

**A phone as a microphone** needs a program of somebody else, one half on the phone and one on the computer, that adds a microphone to the system. On a Mac with an iPhone that is built in (Continuity Camera). Yosegi then lists it like any other. Such a way adds delay that the system does not know of, so check it once: record a clap that is also heard from the speaker, and move the take with **Align**. Better still, record on the phone itself and import the file. None of these programs was tried.
