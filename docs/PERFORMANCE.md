# How quick Yosegi is, and what it takes

Measured, and not promised. **Here** is the development computer: Ryzen 5 4600H with 12 threads, 16 GB, GTX 1660 Ti, Windows 11, on mains. **GitHub** means its shared computers with 3 or 4 threads. Those stand still now and then, the Macs above all, so their longest times say more about them than about Yosegi.

The rows about Macs are history: [macOS is discontinued](PLATFORM-COMPATIBILITY.md#macos-discontinued), and they are not measured any more.

## The engine

Eight tracks with an EQ, a compressor and a reverb each, a bus, and a multiband compressor and a limiter on the master: 28 effects, asked for at the pace of a sound card. The test is `yosegi_tests "bench: blocks"`. Milliseconds; "late" is a block that took longer than it lasts.

| | 44.1 kHz, 128 | 48 kHz, 128 | 48 kHz, 256 | 48 kHz, 512 | 96 kHz, 256 | Late in all 12 sizes |
|---|---|---|---|---|---|---|
| A block lasts | 2.90 | 2.67 | 5.33 | 10.67 | 2.67 | |
| Windows, here: middle / 99 % / longest | 0.25 / 0.76 / 0.87 | 0.39 / 0.77 / 0.83 | 0.72 / 1.32 / 1.39 | 1.05 / 1.94 / 2.26 | 0.52 / 1.37 / 1.72 | 0 |
| The same before Control Flow Guard | 0.35 / 0.75 / 0.82 | 0.32 / 0.75 / 0.91 | 0.66 / 1.36 / 1.42 | 1.11 / 2.17 / 2.34 | 0.58 / 1.33 / 1.56 | 0 |
| Linux, GitHub | 0.14 / 0.18 / 0.20 | 0.14 / 0.15 / 0.19 | 0.28 / 0.31 / 0.32 | 0.53 / 0.56 / 0.58 | 0.27 / 0.31 / 0.37 | 0 |
| Apple Mac, GitHub | 0.29 / 0.60 / 1.61 | 0.18 / 0.47 / 3.06 | 0.30 / 1.01 / 1.69 | 0.55 / 2.00 / 7.29 | 0.36 / 1.67 / 3.25 | 14 of 16,529 |
| Intel Mac, GitHub | 0.20 / 0.32 / 0.37 | 0.22 / 0.34 / 0.41 | 0.39 / 0.57 / 0.60 | 0.73 / 1.12 / 1.14 | 0.39 / 0.99 / 6.81 | 15 of 16,529 |

The table shows one run, and the Macs differ from run to run. In a later one 8 blocks came late on the Apple Mac. On the one with Intel it was 233, all of them at 96 kHz with 64 or 128 frames, with single waits of up to 19 ms. There the test failed, and its limit was left as it is.

It takes 9 to 20 % of one core here at 44.1 and 48 kHz, 19 to 30 % at 96 kHz, and no block is late even when every core is kept busy by something else.

**On Linux the thread that plays had no rank until 30 December 2026.** JUCE sets one on Windows and none on Linux, so whatever else was busy could make sound late: on GitHub, with every core kept busy, 7 of 8 sizes missed their limit in [one run](https://github.com/MadhurSikarwar/yosegi/actions/runs/52580229709). Now Yosegi puts that thread first. The system may allow it to a user by itself (`rtprio` in `/etc/security/limits.d`). If not, Yosegi asks RealtimeKit, as PipeWire and Firefox do, which desktops have and which needs no setting. A plugin that hangs does not bring the program down by that: after a tenth of a second without a pause the thread goes back to where the others are. With every core kept busy, 8092 blocks of 8 sizes, each time without and with the rank on the same computer at GitHub:

| | Late without | Longest without | Late with it | Longest with it |
|---|---|---|---|---|
| [One run](https://github.com/MadhurSikarwar/yosegi/actions/runs/52617702132) | 22 | 223 % of the time that the block lasts | **0** | 40 % |
| [Another](https://github.com/MadhurSikarwar/yosegi/actions/runs/52612583177) | 0 | 66 % | **0** | 17 % |

Both ways of getting it were tried there, and also that a thread that hangs is set back.

The thread that plays takes no memory, waits for no lock, opens no file and starts nothing. A test watches that. Separating songs, exporting, waveforms and spectrograms run elsewhere, and separating lets everything else go first.

## Plugins in processes of their own

**This is off unless somebody switches it on.** Usually plugins run in Yosegi, and nothing of this section applies. [PLUGINS.md](PLUGINS.md) has the numbers for Windows.

Handing a block to another process and getting it back takes this long, in millionths of a second:

| | Middle | 99 % | Eight in a row with blocks of 32 frames (667) |
|---|---|---|---|
| Apple Mac, GitHub | 13 to 22 | 105 to 178 | 129 |
| Intel Mac, GitHub | 55 to 76 | 99 to 1000 | 461 to 506 |

- **The Intel Mac at GitHub stands still by itself.** A thread for sound that did nothing but look at the clock for two seconds was held up 569 times, 11 times for more than half a millisecond, and once for 1.6 ms.
- **So eight plugins in a row cannot answer in time there with the shortest blocks**, whatever wakes them. With 128 frames and more there is room. "Do not wait for them" avoids it altogether, for one block of delay.
- Three other ways of waking were tried. One could not be used between these processes. The newest one of macOS took 10 instead of 17 on the Apple Mac and 50 instead of 65 on the other, was not steadier, and only exists since macOS 14.4. Watching all the time took 1, and one whole core for each plugin. The present way stays.
- **No Mac that somebody owns was measured.** They are not shared, so they should do better.

## The program

| | Size |
|---|---|
| Yosegi.exe | 10.6 MB. The protections of 30 December 2026 took 0.13 of it |
| The installer for Windows | 12.6 MB. It brings no model along |
| The two packages for Linux, with FFmpeg | 56 MB together |
| The package for the Mac, for both kinds, with FFmpeg | 62 MB |
| FFmpeg on Windows, downloaded by the installer | 264 MB to download |
| Python and PyTorch for separating songs, only when wanted | 400 MB to download without an NVIDIA card, 3 GB with one. It takes 3 or 9 GB of room |
| A model | 42 to 913 MB, see [SEPARATION-MODELS.md](SEPARATION-MODELS.md) |
| Stems of a song of 4 minutes in the cache | 92 MB each |

| When nothing happens | Until it is there | Memory | Of one core |
|---|---|---|---|
| Linux, GitHub | 0.05 s | 31 MB | 3.5 % |
| Apple Mac, GitHub | 0.22 s | 101 MB | 3.9 % |

"Until it is there" is the time until it has read its settings, and not until the window is drawn.

## Work

Ten minutes of music are imported in 0.9 s here, and opened again in 0.1 s. A mix of 20 seconds is exported as WAV in 0.8 s, FLAC 0.8, Opus 0.8, AAC 1.6, MP3 2.7. With a ceiling for the peaks MP3 takes 10 s, because the finished file is measured and made again.
