# Yosegi

A native Windows app for recording, editing, mixing and mastering audio. It is named after *yosegi*, the Japanese craft of fitting small pieces of different woods into one pattern.

It handles songs, vocals, drums, podcasts and instrument covers alike, and everything runs on your own computer.

## What it does

- **Import** MP3, WAV, FLAC, AAC, M4A, OGG, Opus, AIFF, WMA and MIDI files, and the sound of MP4, MOV, MKV, AVI and WebM videos. Recordings that were moved can be found again.
- **Edit** on a multitrack timeline. Drag across a waveform to select sound, then cut, copy, fade, reverse or change its volume, or give it effects of its own. Cuts do not click, and waveforms stay sharp down to single samples.
- **Shape** clips by dragging: trim, fade, stretch, slide the sound inside, or draw its volume. Clips can be locked, or grouped so that several microphones are cut together.
- **Cut up** a recording by taking out its silence or splitting it at every stroke, with a preview on the clip. Jump from stroke to stroke with Alt and the arrow keys.
- **Record** with input meters, a count-in and punch-in. Looping keeps every pass as a take, and a clip can be split to use the best take of each part.
- **Play** eight built-in instruments, any recording through the sampler, or your own VST3 instruments, from a MIDI keyboard or the letter keys. Notes are edited in a piano roll.
- **Keep time** with tempo changes, beat detection that can follow a live performance, and echoes locked to the beat.
- **Separate** a song into vocals, drums, bass, guitar, piano and the rest with the Demucs neural network, on an NVIDIA graphics card or the processor.
- **See** sound in a spectrogram. Draw a box or paint with a brush to lower, raise or remove a single sound, or repair the spot so that a squeak or a cough drops to the level of the music around it.
- **Mix** with 22 effects and your own VST3 plugins, buses, sends, sidechains and linked track groups, all kept in time with each other. The EQ has dynamic and mid/side bands. There are rooms computed from their size and materials, and tube guitar amps.
- **Repair** clicks, clipped peaks, hum, noise and pitch.
- **Automate** any setting, by drawing a curve or by moving a control while the song plays.
- **Inspect** a file before you use it (**File, Inspect a file**, or from the converter and the media list). It shows loudness, peaks and format, finds cut off peaks, clicks, silence, a wave that is off centre and channels that are silent or cancel each other, and plays each place. Repairs can be compared with the original and are saved as a new file.
- **Master** with loudness, true-peak, spectrum and stereo metering, next to a reference song played at the same loudness.
- **Export** WAV, FLAC, MP3, AAC, Opus or MIDI, or a video with a still picture, at a loudness you choose, with tags and artwork. The peaks of the finished file are measured. With a strict ceiling, a file that goes above it is not written at all.
- **Convert** files and whole folders without opening a project (**File, Convert files**). Each file can be paused, cancelled and tried again, and shows its measured loudness, true peak, bitrate and length. Tags and artwork come along unless you change or remove them, sound that is already in the right format is copied instead of compressed again, and a size limit works out the bitrate. Surround sound stays surround, except in MP3 files or when you set a loudness. AAC and Opus know fewer arrangements, so a 2.1 file becomes 5.1 with silent extra channels. More than eight channels, as in 7.1.4, fit only into WAV files. M4A files hold only common tags, and WAV files only a few and no artwork.

Projects are saved as `.yosegi` files. Your recordings are never changed, a recovery copy is written every few seconds while you work, and the version before your last save is kept beside the project as `.yosegi.bak`. A project from somebody else runs no plugin that was not found on your computer, and looks at no network folder unless you allow it.

## Install

`scripts\package.ps1` builds `YosegiSetup.exe`, a single file that installs Yosegi for the current user on Windows 10 or 11. It needs no administrator rights, and Yosegi can be removed again in the Windows settings. The file is not signed, so Windows asks before it runs one from the internet. `docs/RELEASE.md` says what a release takes, and how signing works once there is a certificate.

Yosegi uses FFmpeg to read and write audio files, and Demucs for separation. **File, Set up extras** installs both, and says when a newer version than yours can be installed. FFmpeg, the Python packages and the models are used only if they are the files that Yosegi was tested with, to the last bit. An FFmpeg that is there already is used as it is if it can do the same. While it reads a file of yours, it cannot reach any other, nor the network. **File, Stored sounds** shows how much room the copies of recordings, stems and edited clips take, checks all of them, and removes what can be made again. `YOSEGI_HOME` moves the folder for the cache and for Demucs, and `YOSEGI_PYTHON` names a Python of your own to run it in.

## Build and run

You need Windows 10 or 11, [FFmpeg](https://ffmpeg.org), which the first command below installs if it is missing, and the Visual Studio 2022 C++ build tools. JUCE is downloaded during the first build.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup.ps1
```

```powershell
scripts\build.cmd Yosegi
```

```powershell
powershell -ExecutionPolicy Bypass -File scripts\package.ps1
```

The last step makes the installer. `scripts\install.ps1` copies the app to `Apps\Yosegi` in your user folder instead, and `install.ps1 -Remove` undoes it.

## Tests

```powershell
scripts\build.cmd yosegi_tests yosegi_window_tests
```

`yosegi_tests` checks the engine: effects against their theory and FFmpeg's meters, timing to the sample, tuning, repairs, every import and export format, and separation. `yosegi_tests fidelity` measures what happens to sound on every way through the program, also with recordings of your own ([docs/FIDELITY.md](docs/FIDELITY.md)). `yosegi_tests 1/4` runs the first of four parts, so that they can run side by side, and `yosegi_tests speed` then runs those that measure time and need the computer to themselves. `yosegi_window_tests` drives the real interface with a simulated sound card, and leaves pictures in `window-output`. Every group of tests starts from the same fresh project and keeps its files in a temporary folder, so `yosegi_window_tests recording,takes` runs just those, and several can run side by side.

## Where things are

| Folder | Contents |
|---|---|
| `src/core` | Engine, effects, audio files, analysis, export. No interface code. |
| `src/app` | The window: timeline, mixer, spectrogram, effects, dialogs |
| `src/setup` | The installer |
| `helper` | The Python script that runs Demucs, and the script that installs FFmpeg and Demucs |
| `tests` | Engine tests, window tests and a small test plugin |
| `docs` | How it works inside, what was hardened, and what Yosegi is made of (`sbom.cdx.json`) |

## Licences

Yosegi uses [JUCE](https://juce.com) under the AGPLv3, so anyone who shares a built copy must also offer its source under compatible terms. Demucs is MIT-licensed, FFmpeg is a separate program, and the IBM Plex typeface is under the SIL Open Font License.
