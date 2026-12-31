<p align="center"><img src="assets/icon.png" width="104" alt="The icon of Yosegi: a hexagon of coloured wood"></p>

<h1 align="center">Yosegi</h1>

<p align="center">A native digital audio workstation for Windows and Linux, for recording, editing, mixing and mastering, independently developed.</p>

<!-- downloads:begin {"files": {"Yosegi-Linux.AppImage": {"sha256": "755cdf13e0ee75622b07092abd2c64b794b6b40445dc5927fc305f08e4643bb1", "size": 31844856}, "Yosegi-Linux.deb": {"sha256": "ce85a8323d86ddfe237ccde339c3121a4b03f9e398ab6277e8984b94b13c8701", "size": 25699908}, "YosegiSetup.exe": {"sha256": "f4e80ec66dec952a74670cc4136229b8d90f8ddbcd8dbc90b9847b9981eee252", "size": 12978512}}, "signed": false, "version": "0.1.0"} -->
<!-- Written by scripts/downloads.py. Whatever is changed here by hand gets lost. -->

<h2 align="center">Download</h2>

<p align="center">
<a href="https://github.com/MadhurSikarwar/yosegi/releases/download/v0.1.0/YosegiSetup.exe"><img src="docs/images/download-windows.svg" width="250" alt="Download for Windows (.exe)"></a>
<a href="https://github.com/MadhurSikarwar/yosegi/releases/download/v0.1.0/Yosegi-Linux.AppImage"><img src="docs/images/download-linux.svg" width="250" alt="Download for Linux (.AppImage)"></a>
<a href="https://github.com/MadhurSikarwar/yosegi/releases/download/v0.1.0/Yosegi-Linux.deb"><img src="docs/images/download-debian.svg" width="250" alt="Download for Debian, Ubuntu and Mint (.deb)"></a>
</p>

<p align="center"><b>Yosegi 0.1.0</b>, for 64 bit computers with an Intel or AMD processor (x86_64). <a href="https://github.com/MadhurSikarwar/yosegi/releases/tag/v0.1.0">Release notes</a></p>

<div align="center">

| For | File | Size | Checksum |
|---|---|---|---|
| Windows 10, 11 | `YosegiSetup.exe` | 13.0&nbsp;MB | [SHA-256](https://github.com/MadhurSikarwar/yosegi/releases/download/v0.1.0/YosegiSetup.exe.sha256) |
| Fedora, other Linux | `Yosegi-Linux.AppImage` | 31.8&nbsp;MB | [SHA-256](https://github.com/MadhurSikarwar/yosegi/releases/download/v0.1.0/Yosegi-Linux.AppImage.sha256) |
| Debian, Ubuntu, Mint | `Yosegi-Linux.deb` | 25.7&nbsp;MB | [SHA-256](https://github.com/MadhurSikarwar/yosegi/releases/download/v0.1.0/Yosegi-Linux.deb.sha256) |

</div>

> [!IMPORTANT]
> **The installer for Windows is not signed yet**, so Windows says "Windows protected your PC" and names an unknown publisher. Check the file as described below before you open it. Leave Windows Defender on: nothing here needs it to be switched off.

**What is downloaded separately.** The installer for Windows fetches FFmpeg (264 MB), which Yosegi needs to open and save files. The files for Linux have FFmpeg inside. Taking songs apart into voice, drums, bass and the rest is optional: its AI models (42 to 913 MB each) and the tools for them (400 MB, or about 3 GB with an NVIDIA card) come only if you ask for them.

<details>
<summary><b>How to install on Windows</b></summary>

1. Click **Download for Windows**. If the browser says that the file is not often downloaded, choose **Keep**.
2. Make sure that it is the right file. Open PowerShell and run this:

   ```powershell
   Get-FileHash ~\Downloads\YosegiSetup.exe
   ```

   It has to answer with `f4e80ec66dec952a74670cc4136229b8d90f8ddbcd8dbc90b9847b9981eee252`, in large or small letters. If it does not, delete the file.
3. Open the file. When Windows says that it protected your PC, choose **More info**, then **Run anyway**.
4. Choose **Install**, and wait for **Yosegi is ready**. It needs no administrator rights.

</details>

<details>
<summary><b>How to install on Linux with the AppImage</b></summary>

1. Click **Download for Linux**. There is nothing to install: the file is the program.
2. Right-click it, choose **Properties**, and allow it to run as a program.
3. Double-click it. If nothing happens, open a terminal and run this:

   ```bash
   cd ~/Downloads && chmod +x Yosegi-Linux.AppImage && ./Yosegi-Linux.AppImage --appimage-extract-and-run
   ```

To remove Yosegi, delete the file.

</details>

<details>
<summary><b>How to install on Debian, Ubuntu and Linux Mint</b></summary>

1. Click **Download for Debian / Ubuntu / Mint**.
2. Double-click the file and choose **Install**. If nothing happens, open a terminal and run this:

   ```bash
   sudo apt install ~/Downloads/Yosegi-Linux.deb
   ```

3. Yosegi is in the menu with your other programs.

It was tried on Ubuntu 24.04 and 26.04, Debian 12 and 13, and Linux Mint 22. To remove Yosegi, run `sudo apt remove yosegi`.

</details>

<!-- downloads:end -->

**New here?** The **[user guide](docs/Yosegi-User-Guide.pdf)** (PDF, 72 pages) explains every feature step by step, with pictures, recipes, all effects and their settings, all keys, and an index.

![A song with six tracks: the timeline above, effects on the right, the mixer below](docs/images/mixer.png)

Yosegi was made for people who film themselves playing an instrument to a backing track, and want a clean mix of both. It works just as well for songs, vocals, drums and podcasts. It is one C++20 program built with [JUCE](https://juce.com), with no browser engine and no server behind it. Your audio stays on your computer, and Yosegi itself goes online only to download the extras that you ask for. The name comes from *yosegi*, the Japanese craft of fitting small pieces of different woods into one pattern.

**Yosegi is new.** Computers have tested it a lot, and people hardly at all. Keep copies of recordings that you cannot make again, and read [what is not possible yet](#status-and-known-limits). It is made and tested for Windows and Linux. **There is no version for the Mac**: [work on it has ended](docs/PLATFORM-COMPATIBILITY.md#macos-discontinued), because nobody here has one to test on.

<p align="center">
<a href="https://github.com/MadhurSikarwar/yosegi/actions/workflows/ci.yml"><img src="https://github.com/MadhurSikarwar/yosegi/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
<img src="https://img.shields.io/badge/Windows-10%20%7C%2011%2C%2064%20bit-2a6f97" alt="Windows 10 and 11, 64 bit">
<a href="https://github.com/MadhurSikarwar/yosegi/actions/workflows/linux.yml"><img src="https://github.com/MadhurSikarwar/yosegi/actions/workflows/linux.yml/badge.svg?branch=main" alt="Linux"></a>
<img src="https://img.shields.io/badge/Linux-64%20bit-2a6f97" alt="Linux, 64 bit">
<a href="LICENSE"><img src="https://img.shields.io/badge/licence-AGPL--3.0--only-3f7f5f" alt="Licence: AGPL-3.0-only"></a>
</p>

**Contents**

- [What it does](#what-it-does)
- [Install](#install)
- [Your first song](#your-first-song)
- [When something goes wrong](#when-something-goes-wrong)
- [Build from source](#build-from-source)
- [Specifications](#specifications)
- [Architecture](#architecture)
- [Safety](#safety)
- [Tests](#tests)
- [Project layout](#project-layout)
- [Status and known limits](#status-and-known-limits)
- [Documentation](#documentation)
- [Licences](#licences)

## What it does

### Bring sound in

- **Import** MP3, WAV, FLAC, AAC, M4A, OGG, Opus, AIFF, WMA and MIDI files, and the sound of MP4, MOV, MKV, AVI and WebM videos. Recordings that were moved can be found again. A video whose sound begins after its picture, or has a gap, keeps its timing with **File, Preserve source timing when importing**.
- **Record** with input meters, a count-in and punch-in. Looping keeps every pass as a take, and a clip can be split to use the best take of each part.
- **Play** eight built-in instruments, any recording through the sampler, or your own VST®3 instruments, from a MIDI keyboard or the letter keys. Notes are edited in a piano roll.

### Edit

- **Cut** on a multitrack timeline. Drag across a waveform to select sound, then cut, copy, fade, reverse or change its volume, or give it effects of its own. Cuts do not click, and waveforms stay sharp down to single samples.
- **Shape** clips by dragging: trim, fade, stretch, slide the sound inside, or draw its volume. Clips can be locked, or grouped so that several microphones are cut together.
- **Slice** a recording by taking out its silence or splitting it at every stroke, with a preview on the clip.
- **Keep time** with tempo changes, beat detection that can follow a live performance, and echoes locked to the beat.
- **Paint** in the spectrogram. Draw a box or use a brush to lower, raise or remove a single sound, or repair the spot so that a squeak or a cough drops to the level of the music around it.
- **Separate** a song into vocals, drums, bass, guitar, piano and the rest with one of seven neural networks: Demucs, SCNet, BS-RoFormer or Mel-Band RoFormer. You say what you want, and Yosegi takes the one that [did it best when measured](docs/SEPARATION-BENCHMARKS.md). On an NVIDIA graphics card or the processor.
- **Repair** clicks, clipped peaks, hum, noise and pitch.

![A box around a whistle in the spectrogram, about to be lowered by 12 dB](docs/images/spectrogram.png)

### Mix and master

- **Mix** with 22 effects, 24 ready-made chains and your own VST3 plugins, through buses, sends, sidechains and linked track groups, all kept in time with each other. The EQ has dynamic and mid/side bands. There are rooms computed from their size and materials, and tube guitar amps.
- **Automate** any setting, by drawing a curve or by moving a control while the song plays.
- **Master** with loudness, true-peak, spectrum and stereo metering, next to a reference song played at the same loudness.

### Get sound out

- **Export** WAV, FLAC, MP3, AAC, Opus or MIDI, or a video with a still picture, at a loudness you choose, with tags and artwork. The peaks of the finished file are measured. With a strict ceiling, a file that goes above it is not written at all. Before a finished file replaces another, it is compared with your settings.
- **Convert** files and whole folders without opening a project (**File, Convert files**). Each file can be paused, cancelled and tried again. Sound that is already in the right format is copied instead of compressed again, and a size limit works out the bitrate.
- **Inspect** a file before you use it (**File, Inspect a file**). It shows loudness, peaks and format, and finds cut off peaks, clicks, silence, a wave that is off centre and channels that are silent or cancel each other. Repairs are saved as a new file.

![The export page, set to a video with a cover picture for YouTube](docs/images/export.png)

<details>
<summary>What happens to surround sound and tags when converting</summary>

Surround sound stays surround, except in MP3 files or when you set a loudness. AAC and Opus know fewer arrangements, so a 2.1 file becomes 5.1 with silent extra channels. More than eight channels, as in 7.1.4, fit only into WAV files. M4A files hold only common tags, and WAV files only a few and no artwork.

</details>

### Keep your work

Projects are saved as `.yosegi` files. Your recordings are never changed. A recovery copy is written every few seconds while you work, and the version before your last save is kept beside the project as `.yosegi.bak`.

### Keys to start with

| Key | What it does | Key | What it does |
|---|---|---|---|
| `Space` | Play or pause | `S` | Split at the playhead |
| `R` | Record on armed tracks | `Del` | Delete clips or selected sound |
| `L` | Loop the time selection | `Ctrl+Z`, `Ctrl+Y` | Undo and redo |
| `A` | Compare with the original | `Ctrl+I`, `Ctrl+E` | Import, export |
| `Shift+A` | Compare with the reference song | `?` | All keys and mouse moves |

## Install

The files and the steps for each system are [at the top of this page](https://github.com/MadhurSikarwar/yosegi#download). This part says more about each of them.

### The installer for Windows

You need Windows 10 or 11 with 64 bits. No administrator rights are needed. The installer looks at what is on your computer already, and shows what is here and what has to be downloaded, with its size. FFmpeg (264 MB), which Yosegi needs to open and save files, is downloaded unless there is one that Yosegi can use: complete, without faults that are known, and able to work locked away from your other files. When it says **Yosegi is ready**, everything is there.

It is not signed yet, so Windows shows "Windows protected your PC" and an unknown publisher. The checksum shows that the file is the one that was published. Only a signature could also show who published it. There is no need to switch off Windows Defender or any other protection, and nobody should ask you to.

If the connection is lost, the download goes on from where it was. Without a connection, Yosegi is installed all the same, and FFmpeg can come later: with **Try again**, or in Yosegi with **File, Set up extras**.

Do you want to separate songs into voice, drums, bass and the rest? Then tick **Also set up separating songs** before you choose Install, or do it later in Yosegi. A list opens, in which you choose the models that you want:

| Choice | For | Download |
|---|---|---|
| **Fast** | Four stems in the shortest time. Chosen for you | 42 MB |
| **High quality** | Four stems, clearly cleaner, in ten times the time. Chosen for you instead with an NVIDIA card of 6 GB or more | 214 MB |
| **Voice** | The voice alone, or everything but the voice | 913 MB |
| **Hand drums** | Percussion such as a tabla goes into Drums | 336 MB |
| **Six stems** | Also guitar and piano | 55 MB |

On top of that come 400 MB that all of them need once, or about 3 GB with an NVIDIA card. That takes 3 or 9 GB of room. The window adds it up while you choose. If a model cannot be downloaded, Yosegi is installed all the same, and fetches it when you need it first. **File, Separation models** adds and removes them later. Hand drums and Six stems use models of Demucs, whose makers [have not settled](docs/THIRD-PARTY.md#the-models-of-demucs) whether they may be used commercially. Everything else works without this.

Without a window: `YosegiSetup.exe /quiet /ffmpeg /models scnet,htdemucs_6s`. The names are those in [SEPARATION-MODELS.md](docs/SEPARATION-MODELS.md). What is here already is not downloaded again. It ends with 0 when all is there, with 1 when nothing was installed, and with 3 when Yosegi is installed and a download is missing.

What is downloaded is used only if it is, to the last bit, the file that Yosegi was tested with.

To update, run the newer installer. To remove Yosegi, use the Windows settings. Your projects, recordings and settings stay in both cases. When you remove it, a list shows what was downloaded for it and how large that is, and a tick deletes that as well. Without a window: `"Remove Yosegi.exe" /remove /quiet /downloads`.

### The files for Linux

Both files have FFmpeg inside, so there is nothing to download for opening and saving. Separating songs is set up in Yosegi, with **File, Set up extras**. It takes the same models and the same room as on Windows.

- **The `.deb`** puts Yosegi into the menu, and opens `.yosegi` files with a double click. A newer one goes over the old one. `sudo apt remove yosegi` takes it away.
- **The AppImage** is a single file that runs from where it lies. A newer one takes its place.

Yosegi plays through ALSA or JACK, which PipeWire and PulseAudio offer as well. For short delays the desktop has to let programs for sound go first (`rtkit` or the group `audio`), as most do. Without that Yosegi plays all the same, and can stutter when every core is busy.

## Your first song

You have filmed yourself playing to a backing track, and want a clean mix of both.

1. **Import.** Drag the video and the backing track into the window. The sound is taken out of the video. If its sound may begin later than its picture, switch on **File, Preserve source timing when importing** before that.
2. **Align.** Select the clip from the video, then **Align...**, and choose the backing track. Yosegi compares what both recordings have in common.
3. **Cut.** Drag the ends of a clip to trim it, `S` splits it, and the upper corners make fades.
4. **Clean.** Select a clip to see its spectrogram. Draw a box around a noise and lower or remove it. For the tone as a whole, **Add effect, Parametric EQ** in the panel on the right.
5. **Take instruments out**, if you like: right-click a file under Media, then **Separate into stems...**
6. **Mix** with the faders and the pan knobs below. **Presets** has ready-made chains of effects.
7. **Save** with `Ctrl+S`. **File, Copy recordings next to the project** puts everything into one folder, which you can move or back up.
8. **Export** with `Ctrl+E`: WAV with 24 bits to keep, MP3 or AAC to send, **Video (MP4)** with a cover picture to upload. Title, artist, album and cover are on the same page.

Plugins: **Add effect, VST3 plugins, Find VST3 plugins** looks through the usual folders: `C:\Program Files\Common Files\VST3` on Windows, and `~/.vst3`, `/usr/local/lib/vst3` and `/usr/lib/vst3` on Linux. Install only plugins that you trust.

## When something goes wrong

| What you see | What helps |
|---|---|
| Nothing can be imported or exported | FFmpeg is missing. **File, Set up extras** installs it. If it says that yours cannot be shut off from your other files, let it install its own |
| No sound | **File, Audio settings** shows the sound card. If it was unplugged, Yosegi says so and goes on when it is back |
| The sound stutters | Choose a larger buffer in **Audio settings**, 256 or 512 samples. Many plugins in processes of their own need more |
| On Linux, `Alt` and dragging moves the whole window | The desktop has taken that key, as Linux Mint and Xfce do by default. Choose another one for moving windows in its settings. `Ctrl+D` copies a clip without the mouse |
| A plugin crashes or does not answer | Its card says so. In the menu of the effect, **Where it runs** gives it a process of its own, so that it cannot take Yosegi with it |
| A plugin only works in some programs | Keep it **Always inside Yosegi** in the same menu |
| Yosegi ended in the middle of work | The next start offers the last state, which is at most some seconds old, and names a recording that was cut off |
| A project does not open, or is not what it was | The version before is beside it, with the ending `.yosegi.bak` |
| "Audio missing" on a clip | Right-click the file under Media, then **Locate this file...** |
| "lies too deep" | Windows opens files with up to 259 letters in their path. Move it nearer to the drive. On Linux there is no such limit |
| The AppImage does nothing when it is opened on Linux | Allow it to run as a program under **Properties**. If that does not help, start it in a terminal with `--appimage-extract-and-run`. It then needs no FUSE |

**Backing up.** A project is the `.yosegi` file and the recordings that it uses. **Copy recordings next to the project** brings them together. Everything in the cache can be made again from them.

### Reporting a fault

Open an [issue](https://github.com/MadhurSikarwar/yosegi/issues/new/choose). The form asks for what is needed: what you did, what you expected and what happened, the version (**File, About Yosegi**), your system and the sound card. Pictures help. Do not attach recordings that are not yours to share. For a security problem, please follow [SECURITY.md](SECURITY.md) instead.

## Build from source

You need Windows 10 or 11 and the Visual Studio 2022 C++ build tools. JUCE 9.0.7 is downloaded during the first build. A folder with a copy of your own can be named in `JUCE_DIR`.

Check the build tools, and install FFmpeg and Demucs if they are missing (add `-Plan` to only see what it would do, or `-Cpu` without an NVIDIA card):

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup.ps1
```

Build the app. It ends up in `%USERPROFILE%\build\yosegi\Yosegi_artefacts\Release`:

```powershell
scripts\build.cmd Yosegi
```

Make the installer, in `%USERPROFILE%\build\yosegi`:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\package.ps1
```

`scripts\install.ps1` copies a finished build to `Apps\Yosegi` in your user folder instead, and `install.ps1 -Remove` undoes it.

### On Linux

You need CMake, Ninja, and GCC 12 or Clang. The step "What it needs to be built" in [linux.yml](.github/workflows/linux.yml) names the libraries.

```bash
cmake -B build -G Ninja && cmake --build build --target Yosegi
scripts/ffmpeg.sh ffmpeg
scripts/package-linux.sh build ffmpeg out
```

## Specifications

What the program can do, in numbers. They come from the code, and [RELEASE-READINESS.md](docs/RELEASE-READINESS.md) says what of it was tested.

### Sound

| | |
|---|---|
| Inside | 32 bit floating point, stereo, in blocks of 128 frames. Filters and meters calculate with 64 bits |
| Rate of a project | 44.1, 48, 88.2, 96 or 192 kHz. The first recording decides, and files at another rate are converted once, when they are imported |
| Positions | Whole frames at the rate of the project, so nothing is rounded when it is moved or saved |
| Delay of effects | Measured for each effect and evened out for all paths, sidechains included, to the sample |
| Loudness | ITU-R BS.1770-4 and EBU R 128: momentary, short-term, integrated with gates, and loudness range |
| True peak | Measured between the samples. The limiter looks ahead and holds it below the ceiling |
| Getting to fewer bits | Once, at the very end, with triangular dither if you want it |
| Playing and exporting | The same engine. The same project gives the same samples |
| Windows | WASAPI (shared, exclusive and low latency), DirectSound, ASIO |
| Linux | ALSA, JACK, and through them PipeWire and PulseAudio. The thread that plays asks to go first (rtkit) |

### Files

| | Formats |
|---|---|
| **In**, sound | WAV, FLAC, MP3, AAC, M4A, OGG, Opus, AIFF, WMA, up to 64 channels, which are mixed down to stereo for a project |
| **In**, sound of videos | MP4, MOV, MKV, AVI, WebM |
| **In**, other | MIDI, `.yosegi` projects, JPEG and PNG for covers, impulse responses of rooms |
| **Out**, without loss | WAV with 16, 24 or 32 bits (floating point), FLAC with 16 or 24 bits, at 44.1 to 192 kHz |
| **Out**, compressed | MP3 up to 320 kbps, AAC (M4A) and Opus up to 512 kbps in stereo, with a constant or a variable bitrate |
| **Out**, video | MP4 with a still picture: 1920 x 1080, 3840 x 2160, 1080 x 1080 or 1080 x 1920 |
| **Out**, other | MIDI, each track on its own, stems, the untouched sound of a video |

### Effects and instruments

<details>
<summary><b>All 22 effects</b>, every setting of which can follow a curve</summary>

| Kind | Effects |
|---|---|
| Tone | Parametric EQ (bell, shelves, cuts, band-pass, band-stop, notch, each on both channels, mid, side, left or right, and dynamic if you want), Bass enhancer, Clarity |
| Level | Compressor (peak or RMS, with sidechain), Multiband compressor with three bands, Limiter with true peaks, Noise gate, De-esser, Transient shaper, Gain |
| Colour | Saturation (tape, tube, hard, oversampled four times), Guitar amp with speaker and microphone |
| Room | Reverb, Room (eight spaces computed from size and materials, or a recording of your own), Delay in time with the song, Chorus, Stereo width |
| Repair | Noise reduction with a learned profile, Hum remover, Click remover, Clipping repair |
| Pitch | Pitch correction to one of six scales |

</details>

<details>
<summary><b>Instruments</b></summary>

The Yosegi synth has eight sounds that are calculated: electric piano, organ, soft pad, plucked string, bass, lead, bells and a drum kit. The sampler plays any recording from the keyboard. VST3 instruments work as well.

</details>

### Separating songs

Seven neural networks, of which you choose. They run on the processor or on an NVIDIA card, on your own computer, and only after you have asked for them.

| Network | Stems | Download |
|---|---|---|
| SCNet, SCNet XL | Voice, drums, bass, other | 42 MB, 214 MB |
| BS-RoFormer | Voice, drums, bass, other | 527 MB |
| Mel-Band RoFormer | Voice, and everything else | 913 MB |
| Demucs 4, fine-tuned | Voice, drums, bass, other | 84 MB, 336 MB |
| Demucs 4 six-stem | The same, guitar and piano | 55 MB |

### Computer

| | Needed | Good to have |
|---|---|---|
| System | Windows 10 or 11, or a Linux with glibc 2.35 or newer (from 2022 on), 64 bit (x86_64) | |
| Room on the drive | 1 GB with FFmpeg on Windows. Then about 1.4 GB for each hour of stereo at 48 kHz that you import | An SSD |
| For separating songs | 3 GB more, or 9 GB with an NVIDIA card | An NVIDIA card with 6 GB |
| Internet | On Windows once, for FFmpeg. Never for working | |

Eight tracks with 28 effects take 9 to 20 % of one core of a Ryzen 5 4600H at 44.1 and 48 kHz. [More measurements](docs/PERFORMANCE.md).

## Architecture

This is the overview. [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) has the details.

### Layers

The program has two layers, and dependencies point only downwards. `src/core` knows nothing about windows, so the whole engine can be tested without one.

```mermaid
flowchart TB
    subgraph app["src/app: the interface"]
        Shell["Shell<br/>timeline, mixer, spectrogram, piano roll, dialogs"]
        Session["Session<br/>open project, undo, every action"]
        Jobs["Jobs<br/>long work in the background"]
        Audio["Audio<br/>sound card, recording, MIDI input"]
        Plugins["Plugins<br/>finding and running VST3"]
    end
    subgraph core["src/core: everything else"]
        Model["Model<br/>the project as plain values"]
        Engine["Engine<br/>plays a project"]
        Render["Render<br/>the same engine without a sound card"]
        Media["Media, Encode, Convert<br/>reading and writing files"]
        Tools["Edit, Spectral, Stretch, Repair, Analysis<br/>work on whole recordings"]
        System["System, Cache<br/>other programs, files, stored sounds"]
    end
    Shell --> Session
    Session --> Jobs
    Session --> Audio
    Session --> Plugins
    Session --> Model
    Audio --> Engine
    Jobs --> Render
    Jobs --> Media
    Jobs --> Tools
    Render --> Engine
    Engine --> Model
    Media --> System
    Tools --> System
```

| Part | What it is | Where |
|---|---|---|
| **Model** | The project as plain values: tracks, clips, effects, automation, markers, tempo. Positions are whole frames at the project's sample rate. A track is never changed once it is published, so undo keeps old projects at almost no cost | `Model.h`, `ModelJson.cpp` |
| **Engine** | Turns a project into a plan, the order in which strips run, and hands it to the audio thread through one atomic pointer. Works in blocks of 128 frames | `Engine.h` |
| **Render** | The same engine without a sound card, for export and analysis. What you hear is what you export | `Render.h` |
| **Session** | The open project, its undo history, its jobs, and every action that the interface offers | `Session.h` |

### Signal path

```mermaid
flowchart TB
    Clips["Clips or notes"] --> Track["Track<br/>input gain, effects, fader and pan"]
    Track --> Bus["Bus or master<br/>effects, fader, meters"]
    Track -. "sends, before or after the fader" .-> Aux["Other buses"]
    Aux --> Bus
    Bus --> Out["Sound card or file"]
```

- **Everything stays aligned.** Each effect reports its delay, and every input of a strip, sidechains included, is delayed to match the slowest. Parallel paths line up to the sample.
- **Bypassing does not click.** It fades to a copy of the sound with the same delay.
- **Heavy work happens beforehand.** Changes of speed and pitch, reversal and spectral edits are rendered to files in the cache, which are then mapped into memory for playing.

### One block of sound

This happens some hundred times in a second while a song plays. The sound card gives the time: at 48 kHz and 256 samples it is 5.3 thousandths of a second.

```mermaid
sequenceDiagram
    participant W as Window
    participant S as Session
    participant E as Engine
    participant A as Audio thread
    participant R as Read-ahead
    W->>S: a fader is moved
    S->>S: a new project, the old one stays for undo
    S->>E: a new plan, through one atomic pointer
    R->>R: keeps the coming seconds in memory
    loop every block of the sound card
        A->>E: takes the newest plan
        A->>A: tracks, then buses, then the master, 128 frames at a time
        A->>A: delays even out what the effects take
        A-->>W: levels and spectrum, through atomic values
    end
```

Whatever takes long never happens on that thread. Stretching, separating, waveforms, spectrograms and exports run in the background, and their results arrive as finished files.

### Threads

| Thread | Its work |
|---|---|
| Message | The interface, and all changes to the project |
| Audio | Called by the sound card for each block |
| Read-ahead | Keeps the coming seconds of audio in memory |
| Disk writer | Takes recorded sound from a ring for each track and writes it down |
| Jobs | Import, rendering, analysis, export. Converting files, separation and alignment have lanes of their own |

The audio thread takes no lock of Yosegi's, allocates no memory, and opens no file. Others reach it only through atomic pointers, complete descriptions that are never changed, and rings (`Realtime.h`). One lock remains around each block, and it belongs to JUCE's device manager.

### Other programs

Four kinds of work can run outside of the main program, so that a crash or a hostile file there does not take Yosegi with it. The system ends all of them together with Yosegi, also when Yosegi itself crashes.

```mermaid
flowchart LR
    Y["Yosegi"]
    Y -->|"open files and a pipe"| F["FFmpeg, ffprobe<br/>locked away from everything else"]
    Y -->|"files and a pipe"| D["Python with a neural network<br/>separates songs"]
    Y -->|"question and answer as files"| T["Hidden Yosegi<br/>tries plugins out first"]
    Y -->|"shared memory, events, pipes"| P["Hidden Yosegi for each plugin<br/>optional, off by default"]
```

| | On Windows | On Linux |
|---|---|---|
| FFmpeg is locked away with | An AppContainer without any rights | Landlock and seccomp |
| All programs end with Yosegi through | A job object | A small process that watches, and ends them when Yosegi is gone |
| Yosegi and a plugin talk through | Shared memory and events | Shared memory and `eventfd` |
| The thread that plays goes first through | The class "Pro Audio" (MMCSS) | A rank of its own, from the system or RealtimeKit |

All of this lies behind one header, `core/System.h`. `System.cpp` keeps its promises on Windows, and `SystemPosix.cpp` on Linux.

- **FFmpeg** is needed to import and export audio. It gets its files already open. It cannot open others, reach the network or start programs, and has at most 4 GB of memory. An FFmpeg build that cannot work like that is not used, unless you allow it.
- **The networks that separate songs** work in pieces, and go on with the processor from the same place when the graphics card runs full.
- **VST3 plugins** are tried out in a hidden process before they are used. They then run inside Yosegi, or, if you switch it on, each in a process of its own. A plugin that crashes there is heard dry and started again while the song goes on. To switch it on, open the menu for adding an effect, then **VST3 plugins, Run each in a process of its own**.

### From a file to a file

1. **Import.** FFmpeg decodes a file once to the project's sample rate, as 32-bit float. The result is stored under the SHA-256 of its content.
2. **Edit.** Nothing touches that sound. Edits are values in the project, or further stored files that can be made again.
3. **Play or render.** The engine reads the stored files through memory mapping.
4. **Export.** The sound is converted from floating point once: sample rate, then dither, then the encoder. A loudness target is reached by measuring, limiting and measuring again. The finished file is read back, and only then moved to its place.

### Saving

A project is written to a new file, flushed to the disk, read back and compared before it takes the name of the old one. Yosegi notices when another program or another Yosegi has changed the file in the meantime, and asks. [What lies on the disk after each step](docs/ARCHITECTURE.md#saving) is written down for all of them.

### The project file

A `.yosegi` file is text in the JSON format. It holds no sound, only where the recordings lie and what is done with them. So it is small, and can be read and compared with any editor.

```mermaid
flowchart LR
    P["Project<br/>name, rate, tempo and its changes, loop, export settings"]
    P --> Me["Media<br/>path, SHA-256, format, stems and what they were made from"]
    P --> T["Tracks and buses<br/>level, pan, group, input, output, sends"]
    P --> Ma["Master"]
    P --> Mk["Markers"]
    T --> C["Clips<br/>place, length, fades, volume line, speed, pitch, takes, notes"]
    T --> E["Effects<br/>settings, plugin state, sidechain"]
    T --> L["Curves<br/>volume, pan and any setting"]
    C -. "a recording in" .-> Me
    C --> Ce["Effects of the clip"]
```

Nothing in it is taken on trust. Every number is held to what Yosegi can work with, a circle of buses is opened, and a file with more than 2000 tracks, 500,000 clips on one track or 500 effects in one place is refused. A project made by a newer version of the format is refused as well, with a sentence that says so. Projects of older versions open.

### Where it keeps things

Everything lies in `.yosegi` in your own folder (`%USERPROFILE%\.yosegi` on Windows, `~/.yosegi` on Linux): preferences, the plugin list, recovery copies, the installed extras and the cache. The cache can be deleted, because it is made again from your recordings as long as those are still there. **File, Stored sounds** shows how much room it takes, checks it, and removes what can be made again.

| Variable | What it does |
|---|---|
| `YOSEGI_HOME` | Uses another folder instead of `.yosegi` |
| `YOSEGI_PYTHON` | Runs separation in a Python of your own |
| `YOSEGI_TOOL_PATIENCE` | Seconds without progress after which another program is given up, 600 by default |

## Safety

A project or a recording may come from anybody, so neither is trusted.

| From where | What stands in the way |
|---|---|
| A recording or video | FFmpeg reads it, locked away from your files and the network: in an AppContainer on Windows, with Landlock and seccomp on Linux |
| A project | Every id, number and list is checked while it is read. It cannot name a plugin file to run, and it cannot make Yosegi look at a network folder unless it lies there itself or you allow it |
| Downloads | Fixed versions, compared with their SHA-256. Models are files that hold only numbers |
| A plugin | It runs only if you let Yosegi find it on this computer, and after a trial |

**A plugin is not in a sandbox.** Inside Yosegi or in its own process, it can do whatever you can do. The process of its own protects against faults and not against bad intent.

[docs/SECURITY-ARCHITECTURE.md](docs/SECURITY-ARCHITECTURE.md) has the whole picture, with what is not protected. [docs/PRIVACY.md](docs/PRIVACY.md) says when Yosegi goes online, and what it keeps on your computer. Nothing is encrypted by Yosegi.

## Tests

```powershell
scripts\build.cmd yosegi_tests yosegi_window_tests
```

They end up in `yosegi_tests_artefacts\Release` and `yosegi_window_tests_artefacts\Release` under `%USERPROFILE%\build\yosegi`.

| Command | What it does |
|---|---|
| `yosegi_tests` | The engine: effects against their theory and FFmpeg's meters, timing to the sample, tuning, repairs, every format, separation, saving |
| `yosegi_tests 1/4` | The first of four parts, so that they can run side by side. `yosegi_tests speed` then runs the ones that need the computer to themselves |
| `yosegi_tests fidelity` | Measures what happens to sound on every way through the program, also with recordings of your own |
| `yosegi_tests stress` | An hour of sound from import to export, with time, memory and disk |
| `yosegi_window_tests` | Drives the real interface with a simulated sound card, and leaves pictures in `window-output` |
| `yosegi_window_tests recording,takes` | Only the groups that are named |
| `yosegi_window_tests cycles` | Each kind of work many times over, and counts what stays behind: memory, handles, threads, programs |
| `yosegi_window_tests endurance` | What people do for hours, round after round, with limits for memory, handles, threads and late blocks |

The tests download nothing. Where Demucs is installed, the real one is tried only with models that are there already, or when `YOSEGI_TEST_DOWNLOADS` is 1.

[GitHub checks what is pushed to `main`](https://github.com/MadhurSikarwar/yosegi/actions) for Windows in nine jobs: all tests, two builds that have to be the same to the last bit, installing and upgrading, AddressSanitizer, UBSan, a fuzzer, ThreadSanitizer, the scripts for the extras, and the compiler's own analysis. [For Linux](.github/workflows/linux.yml) it runs all tests, looks for memory that is lost, and installs the packages on six systems. [Every week](.github/workflows/long.yml) come tests that take hours.

[docs/FIDELITY.md](docs/FIDELITY.md) has the measurements. Among them: a mix without effects leaves the samples as they are, and playing gives the same bits as exporting.

### From a commit to a download

Nobody uploads a file by hand. What people download was built, tried and compared by GitHub, from a commit that has passed everything.

```mermaid
flowchart TB
    C["A commit"] --> W["Windows, nine jobs<br/>tests, sanitizers, fuzzer, races,<br/>two equal builds, upgrades"]
    C --> L["Linux, ten jobs<br/>tests, lost memory, packages,<br/>six systems"]
    W --> M["main"]
    L --> M
    M --> T["A tag, such as v0.1.0"]
    T --> B["Build once more, pack,<br/>write checksums, attest"]
    B --> I["Install, use and remove it<br/>on a computer that never saw it"]
    I --> D["A draft, for the owner only"]
    D -->|"published"| R["Release"]
    R --> F["Every file is downloaded<br/>and compared, then the buttons<br/>on this page appear"]
```

Without green tests for exactly that commit, the workflow makes no release. Every week the long tests run as well, and the packages that separation needs are compared with the lists of known faults. [RELEASE.md](docs/RELEASE.md) has each step.

## Project layout

| Folder | Contents |
|---|---|
| `src/core` | Engine, effects, audio files, analysis, export. No interface code |
| `src/app` | The window: timeline, mixer, spectrogram, effects, dialogs. Also the sound card and plugins |
| `src/setup` | The installer |
| `helper` | The script that separates songs, the networks that it has itself, the script that installs the extras, and the lists of packages with their checksums |
| `scripts` | Building, packaging, signing, installing, and keeping the package lists |
| `tests` | Engine tests, window tests, the search for races, the fuzzer, and two small test plugins |
| `docs` | How it works inside, what was hardened, and what Yosegi is made of (`sbom.cdx.json`) |
| `assets` | Typeface and icon |

<details>
<summary>Where to look in the code</summary>

| For | Files |
|---|---|
| Playing and mixing | `core/Engine`, `core/Player`, `core/Fx`, `core/Automation`, `core/Tempo` |
| Effects with a file of their own | `core/Amp`, `core/Room`, `core/Pitch`, `core/Repair`, `core/Filters` |
| Instruments and notes | `core/Synth`, `core/Midi`, `app/PianoRoll` |
| Changing recordings | `core/Edit`, `core/Stretch`, `core/Spectral` |
| Files in and out | `core/Media`, `core/Encode`, `core/Convert`, `core/Pcm` |
| Measuring | `core/Loudness`, `core/Analysis`, `core/Inspect` |
| Separation | `core/Separate`, `helper/separate.py` |
| Other programs, files and locks | `core/System`, `core/Cache` |
| Plugins | `app/Plugins`, `app/Remote`, `app/PluginHost`, `core/Crossing.h`, `core/Wire.h` |
| Sound card and recording | `app/Audio`, `core/Realtime.h` |
| Actions, opening and saving | `app/Session`, `app/SessionFiles` |
| Drawing | `app/Shell`, `app/Timeline`, `app/Mixer`, `app/Inspector`, `app/SpectroView`, `app/Look` |

</details>

## Status and known limits

The version is 0.1.0, the first one. An installer with that number could be downloaded for some hours on 31 December 2026, and was withdrawn. [The changelog](CHANGELOG.md) says what was repaired since.

- **Plugins of other makers have hardly been tried.** Those that need a login, a dongle or a large library have not been tried at all. That is why a process of its own for each plugin is off until you switch it on, for all of them or for a single one.
- **Nothing is signed yet**, so Windows warns about the installer.
- **Pulling out a sound card, closing the lid and switching off the power** have only been imitated. [What to try](docs/MANUAL-TESTS.md) takes an afternoon.
- **Paths** with more than 259 letters cannot be opened.
- **Stretched sound** still comes out up to 0.9 LU quieter in the tests. It was 2.3 before. That holds for clips that you stretch from now on: those in older projects sound as they did, until you switch on "Keep the level when stretching".
- **The timing of videos** is kept only when you ask for it. Until then, sound that begins after its picture begins at once, and gaps are closed. Yosegi says so when it notices.
- **Very short buffers** are not for every computer. 64 samples and more at 44.1 or 48 kHz were in time in all measurements here with plugins inside Yosegi. With 24 plugins that each have a process of their own, 64 samples were not: 30 of 2000 blocks came too late. Neither were 32 and 64 samples at 192 kHz.

[docs/RELEASE-READINESS.md](docs/RELEASE-READINESS.md) says what was tested and how, and [docs/BACKLOG.md](docs/BACKLOG.md) what comes later.

## Documentation

| Page | What it answers |
|---|---|
| [User guide (PDF)](docs/Yosegi-User-Guide.pdf) | How do I use it? Every feature, step by step. `scripts/guide.py` makes it from [the text and pictures](docs/guide) and from the source |
| [ARCHITECTURE.md](docs/ARCHITECTURE.md) | How does it work inside, and why like that? |
| [PRIVACY.md](docs/PRIVACY.md) | What happens to my recordings, and when does Yosegi go online? |
| [SECURITY-ARCHITECTURE.md](docs/SECURITY-ARCHITECTURE.md) | What protects whom from what, and what does not? |
| [MEMORY-SAFETY.md](docs/MEMORY-SAFETY.md) | How is it kept from losing memory, and what was found? |
| [PLATFORM-COMPATIBILITY.md](docs/PLATFORM-COMPATIBILITY.md) | Which systems does it run on, and how well? |
| [PERFORMANCE.md](docs/PERFORMANCE.md) | How quick is it, and what does it take? |
| [SEPARATION-MODELS.md](docs/SEPARATION-MODELS.md), [benchmarks](docs/SEPARATION-BENCHMARKS.md) | Which networks separate songs, and how well? |
| [PLUGINS.md](docs/PLUGINS.md) | What can a faulty plugin do, and what does its own process cost? |
| [FIDELITY.md](docs/FIDELITY.md) | What happens to sound on its way through? |
| [RELEASE-READINESS.md](docs/RELEASE-READINESS.md) | What was tested before the first version, and what was not? |
| [CHANGELOG.md](CHANGELOG.md) | What is new in each version? |
| [CONTRIBUTING.md](CONTRIBUTING.md) | How do I report something, build it and propose a change? |
| [MANUAL-TESTS.md](docs/MANUAL-TESTS.md) | What can only a person with the hardware try? |
| [RELEASE.md](docs/RELEASE.md) | What does a release take, and how does signing work? |
| [THIRD-PARTY.md](docs/THIRD-PARTY.md) | What is Yosegi made of, under which licences, and what follows from them? |
| [DEPENDENCIES.md](docs/DEPENDENCIES.md) | How do those parts get here, and who looks after them? |
| [ENCRYPTION-PLAN.md](docs/ENCRYPTION-PLAN.md) | Why is nothing encrypted, and how could it be? |
| [HARDENING.md](docs/HARDENING.md), [2](docs/HARDENING-2.md), [3](docs/HARDENING-3.md), [4](docs/HARDENING-4.md) | What was found in four reviews, and what remains? |

## Licences

**Copyright (C) 2026 Madhur Sikarwar.** Yosegi is free software under the [GNU Affero General Public License, version 3](LICENSE) (AGPL-3.0-only). You may use it, study it, change it and pass it on under the terms of that licence. Whoever passes on Yosegi, changed or not, has to offer its source under the same licence. It comes without any warranty, as far as the law allows.

The licence covers the program, and not the recordings, projects and exports that you make with it.

Yosegi uses [JUCE](https://juce.com) under the AGPLv3 and Steinberg's ASIO SDK under the GPLv3. FFmpeg and Demucs are separate programs under licences of their own. They are not part of Yosegi. The installer fetches FFmpeg from its maker, and Demucs only if you tick that. [docs/THIRD-PARTY.md](docs/THIRD-PARTY.md) lists every part and what follows from its licence, and [docs/LICENCES.txt](docs/LICENCES.txt) has the texts. The installer puts them beside the program.

VST is a registered trademark of Steinberg Media Technologies GmbH. ASIO is a registered trademark of Steinberg Media Technologies GmbH.
