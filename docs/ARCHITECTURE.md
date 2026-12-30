# How Yosegi works

Yosegi is one native C++20 program built with JUCE 9. There is no browser and no web server in it, and it goes online only for the extras that somebody asks for. Two other programs are started when needed: FFmpeg, to read and write files, and a Python script that runs one of seven networks to separate songs.

## Layers

`src/core` knows nothing about windows and is tested on its own. `src/app` is the interface.

- **Model** (`Model.h`): the project as plain values. Positions are whole frames at the project's sample rate. Tracks are shared and never changed once published, so undo keeps old projects at almost no cost.
- **Engine** (`Engine.h`): turns a project into a plan, the order in which strips run, and hands it to the audio thread through one atomic pointer.
- **Render** (`Render.h`): the same engine without a sound card, for export and analysis. What you hear is what you export.
- **Session** (`Session.h`): the open project, undo, jobs, and every action the interface offers.

**Everything that Yosegi asks of the system itself goes through `core/System.h`**: programs and their protected space, what two processes talk through, exact clocks, and saving in one step. `System.cpp` keeps those promises on Windows and `SystemPosix.cpp` on Linux. No other file of the engine includes the headers of a system. In the app, `Power.cpp` hears about sleep and `Main.cpp` colours the title bar. The tests ask through `tests/Machine.h` in the same way.

What differs: Linux locks FFmpeg away with Landlock and seccomp. (A few lines for macOS are left from before it was [discontinued](PLATFORM-COMPATIBILITY.md#macos-discontinued).) Outside of Windows nobody can be kept from writing into a file that is open, so Yosegi compares the content before it replaces one. A lock with a name is a file there, and sounds of the cache that somebody plays are guarded by a lock on them.

## Parts and processes

```
┌─────────────────────────────── Yosegi ────────────────────────────────┐
│  window ─── Session ─── Jobs ─── Cache ───────────────┐               │
│                │                                      │ whole files   │
│                │ plan, Scene, Bounds, keys            v               │
│  sound card ── Audio::render ─── Player ─── Engine ─── mapped sounds  │
└───┬────────────────┬─────────────────────┬─────────────────┬──────────┘
    │ open files,    │ files and a pipe    │ question and    │ shared memory
    │ a pipe         │                     │ answer as files │ and events
 FFmpeg, ffprobe  Python, a network    a hidden Yosegi    a hidden Yosegi
 in a cage        in a group           that tries         that plays one
                                       plugins            effect
```

The last one is new and has its own page, [PLUGINS.md](PLUGINS.md), which also says whether it is switched on. All of them end with Yosegi, and none is started that the system does not promise to end. On Linux a small shell listens for that (`Guard` in `SystemPosix.cpp`): it notices when Yosegi is gone and ends what is left.

## Signal path

```
clips or notes -> input gain -> effects -> fader and pan -> bus or master -> effects -> fader -> meters -> output
                               \-> sends, before or after the fader /
```

- Every effect reports its delay. Each input of a strip is delayed to match the slowest, including sidechains, so parallel paths stay aligned to the sample.
- Bypassing an effect fades to a copy with the same delay, so nothing clicks or shifts. "Original" does this for all effects at once.
- Audio is read from cached 32-bit float files mapped into memory. A second thread touches the coming seconds so the audio thread does not wait for the disk.

- **Effects on a clip** run before its fades and volume line. The clip is read ahead by the delay of its own effects, and all others on the track by the delay of the slowest, so they stay in time. They hear half a second of what comes before the clip, so a compressor has settled when it starts.
- **Automation** (`Automation.h`) is read once per block, at the time of the audio that is passing through at that point. Effects glide to new values, so their curves are read slightly ahead to make up for it.
- **Instruments** are effects that make sound from notes. The engine keeps track of which notes a clip has started, so a jump, an edit or a stop never leaves one hanging, and starting in the middle of a long note sounds it.
- **The moment that a sound belongs to** (`SongPast` in `SongTime.h`). What comes out of a chain of effects went in earlier. The engine remembers which moment of the song went in when, for the last 64 jumps. So curves, clips and plugins behind a delay still belong to the end of a loop while that comes out, although the start of it already goes in.
- **Tempo** (`Tempo.h`) turns the first tempo and its later changes into bars and beats. MIDI clips are moved to the same beats when the tempo changes.

## How the sound thread gets what it needs

The sound thread takes no lock of Yosegi's, asks for no memory and gives none back, opens nothing, and starts nothing. What others want it to know comes in one of these ways:

| What | Way | Code |
|---|---|---|
| The order in which strips run, with all their effects | One atomic pointer. What it lets go of is freed by the thread that gives | `Engine::setProject` |
| The player, previews, the reference, tempo, a running recording | `Handover<Scene>`: a complete description that is never changed. The newest one is taken at the start of a block | `Realtime.h`, `Audio::adopt` |
| Loop and end of playback | `Published<Bounds>`: numbers with a counter, read again if they changed meanwhile, a limited number of times | `Player` |
| Notes from keyboards | `KeyQueue`: a ring with room for 1024, for any number of keyboards. When it is full, all notes are let go | `Realtime.h` |
| Recorded sound, on its way to the disk | A ring per track. The disk thread comes by itself every 8 ms, so nobody has to be woken | `DiskWriter` |
| Meters and single values | Atomic numbers and rings that may be read while they are written | `Tap`, `LoudnessMeter` |

JUCE's `AudioDeviceManager` holds a lock of its own around every block. Other threads only take it while a device is opened or closed, and `Audio::settle` takes it when no card is asking. This is the one lock that remains, and it cannot be avoided without replacing that part of JUCE.

## Effects worth knowing about

- **Click remover and clipping repair** (`Repair.cpp`) model the sound as a filter fed by noise and fill damaged samples with the values that need the least noise. Only nearby samples interact, so the equations stay small.
- **Pitch correction** (`Pitch.cpp`) measures the period of the voice and rebuilds it from single periods set closer together or further apart. The shape of each period, and so the character of the voice, stays.
- **Rooms** (`Room.cpp`) are computed: echoes from mirrored walls first, then noise that fades at the rate the materials allow. The result is applied by convolution, with the work spread over the blocks before it is needed.
- **Guitar amps** (`Amp.cpp`) run their tubes at four times the sample rate and use the circuit of a real tone control.

## Audio files

Each imported file is decoded once to the project's rate and cached by its content. Speed, pitch, reversal and spectral edits are rendered to further cached files, so playback never does heavy work. The cache lives in `.yosegi` in the folder of the user and is rebuilt from the originals if it is deleted. A file in it is found by a name made from everything that decides how it sounds, and that a project mentions it is never enough: `decoded` looks for a recording by its content, `stemFits` for stems by their list, and `renderRecipe` for an edited clip by the recording and the edit. Stems and edited clips together keep to 20 GB, or to `cacheGB` in `prefs.json`; the ones used longest ago go when the program starts. Temporary files lie in a folder of the running program with a lock that Windows lets go of when it ends, so another one can tell what was left behind.

- **Time stretching** splits the sound into sustained and percussive layers. Attacks are copied unchanged to their new time, and the sustained layer runs through a phase-locked vocoder between them. A tone goes to both layers, which do not add up any more after that. `Leveller` makes up for it, for clips that say so (`evenLevel`); [FIDELITY.md](FIDELITY.md) tells the whole story.
- **Spectral editing** adds only the difference inside the chosen region, so audio outside its time range stays bit-identical. Windows are added up in a ring and written as soon as no later one reaches them (`Overlap`), so an edit of an hour needs no more memory than one of a second. A painted edit keeps the path of the brush, and weighs every frequency by its distance from it. A repair listens to about a tenth of a second before and after the spot, separately for each frequency, and only ever makes things quieter.
- **Export** converts from floating point once: sample rate, then dither, then the encoder. A loudness target is reached by measuring, limiting and measuring again. A mono export is folded to one channel before that, because one channel measures 3 LU less than the same sound on two. The figures shown at the end are read back from the finished file. A change of the sample rate and lossy encoders bring peaks back that the limiter took away, so with a loudness target `underCeiling` makes the file again with the limiter set lower, up to three times, and says so. Exports and conversions are written under another name, read back, and moved to their place by `putInPlace`, which replaces a file only if you agreed to that before it started.
- **Converting** (`Convert.cpp`) works on files alone. Each one is decoded at its own rate into a temporary file, so the rate changes at most once and the cache does not fill up. Sound is copied when codec, rate, depth and channels already fit and no loudness is set. Compressed sound may take up to 15 % more than the chosen bitrate for that, since a second round of compression would cost more than it saves. Lossless sound that fits its new format is not dithered, so it stays the same to the last bit. More than two channels go straight from FFmpeg to the encoder, because everything else here works on stereo. AAC and Opus know only some arrangements, so each channel is put in its place in the smallest one that has room for all (`placed` in `Encode.cpp`), and the rest stay silent: 2.1 becomes 5.1. Nothing is mixed, and what has no place is refused: only WAV holds more than eight channels. MP3 and a loudness target make stereo of everything, and the file then says so. FFmpeg's own fold would leave out the low and the height speakers, so `foldOf` in `Media.cpp` puts each speaker on its own side, or on both. It adds up in floating point, and a fold that goes beyond full scale is turned down as a whole, by an amount that the file tells. For a size limit the bitrate is worked out from length, tags and cover, and lowered until the finished file really fits.
- **Inspecting** (`Inspect.cpp`) keeps measuring apart from judging, so a new peak ceiling needs no second look at the file. Peaks count as cut off when three samples or more share one level and the wave meets it with a corner, since the round top of a low note can be just as flat. The level itself is the one most of them share, because a click can stand above it. Clicks are what the click remover would take out, and are looked for afterwards because that takes longer.
- **Repairing** is a conversion with a treatment in the middle (`ConvertSettings::treat`), so tags, artwork and the care about existing files come from there. The two levels a wave off centre was cut off at are made one before its peaks are rebuilt. Rebuilt peaks are higher than full scale, and centring can raise a peak as well, so no repair leaves a file louder than it was or than the ceiling. The repaired sound is the one that was inspected, and a file whose content has changed since is refused. The figures under Repaired are measured from the repaired sound.
- **Tags** are read by `probe` under one spelling. What describes the old file rather than the music, such as its encoder, is left behind, and so are ReplayGain values when the loudness changes. Copies and encodes write tags and artwork through the same function, `pack`.
- **The queue** (`Batch.h`) belongs to the session, so it goes on while its dialog is closed. Three files run at a time. A paused one makes room for another, and waits for a place when it is to go on. A new file is written under a temporary name and gets its own at the end, in a way that fails if that name has been taken in the meantime. Which files may be replaced, and with which settings, is settled when the question appears (`Existing::look`). One that turns up later is asked about again. The name of a source in the list is never used. That is checked again when a file is started and when it is finished, since a file can join the list at any time.
- **Joins** (`cutLips` in `Edit.cpp`): where two clips meet, one takes over from the other within a millisecond, with gains that add up to one. A join is therefore never louder than what it joins.
- **Finding silence and strokes** reads a recording piece by piece, so an hour takes megabytes rather than gigabytes. A stroke is a moment when all pitches together get at least 2 dB louder, which hiss does not do. Its exact beginning is where the next three milliseconds outweigh the last three by the most.
- **Locked clips** are put back by `Session::edit` after every change that moved, cut or removed them, so no command has to know about them. **Groups** are clips that share a name. A cut gives the right halves a new name made from the old one and the place of the cut, so clips cut together stay together.

### The timing of a file

A file says for each piece of its sound when it is due. Usually that is not looked at: all sound follows at once, from the first sample on. With **Preserve source timing when importing** (`SourceTiming` in `Media.h`) FFmpeg works out for each piece where it goes, and what is missing becomes silence.

- The file begins with whatever comes first in it. Sound that is due 0.7 s later begins after 0.7 s of silence, to the sample.
- A gap counts from 20 ms on. After it, everything is where the clock of the file has it, so nothing adds up.
- **Nothing is cut or stretched.** A phone's clock and its microphone differ a little. Making up for that would be heard, so all samples stay as they are.
- The delay that MP3, AAC and Opus begin with is known to FFmpeg and is no offset. A file with nothing but sound gives the same bits with and without the setting.
- A pause of more than ten minutes, or more than an hour in all, is taken for damaged timing and left out.

A recording says in the project whether it was read like that (`sourceTiming`), and both ways have files of their own in the cache (`..._timed_48000.f32`), with recipes of their own. So nothing that was imported before is ever read in another way.

### Finished files

FFmpeg's word that it is done is not enough. Before a file takes its place, `confirm` in `Encode.cpp` compares its headers with what was asked for: type, codec, rate, channels, length, the size of the picture and the cover. That takes no time. Whether all of its sound can be read shows when it is measured, which every export does anyway (`readBack`). If something is wrong, nothing is written, what was there stays, and the message says what it was.

A length may be off by 5 ms for WAV and FLAC and by 150 ms for the others, which work in packets, begin with a delay and fill up the last one.

## Saving

Everything that replaces the open project goes through `Session::safely`, which asks about unsaved work first. The version before the last save stays beside the project as `.yosegi.bak`. A recovery copy that fails is reported and tried again every five seconds, and one that nobody has looked at is never replaced or deleted by opening, saving or leaving a project.

`writeSafely` in `Saving.cpp` writes every project, list and setting. These are its steps, and what lies on the disk if the program ends right after each of them:

| | Step | The project then is |
|---|---|---|
| 0 | Take `~name.lock`, which keeps other Yosegis out. See to what an earlier save has left behind, see below | the old one |
| 1 | Write all of it to `name.XXXXXXXX.part`, flush it to the disk, read it back, compare | the old one |
| 2 | Hold the old file, so that nobody can write into it, and compare it with what it was when it was opened. If it is another by now: ask | the old one |
| 3 | Copy it to `name.bak.XXXXXXXX.part`, and compare the copy | the old one |
| 4 | Look whether the name still leads to the file that is held. If not: back to 2 | the old one |
| 5 | Rename the held file to `name.XXXXXXXX.before`, without letting go of it | aside. Opening the project gives it its name back |
| 6 | Rename the new file, but only if the name is free. If somebody was quicker: back to 2, and what lies aside is kept under "(version before)" | the new one |
| 7 | Give the copy its name `name.bak`, and delete the one that lies aside, which is the same. Without a copy the one that lies aside gets that name itself | the new one |

Files that only Yosegi writes, such as lists in the cache, skip 5: Windows replaces them in one step. A project does not, because Windows cannot replace *a certain file and no other*. In the microseconds between looking and replacing, a file that another program puts there would be lost unseen. With two steps the name is free for less than a millisecond, and whoever takes it first wins.

**What an earlier save has left behind.** A save that was broken off can leave a version aside, as `name.XXXXXXXX.before`. No such version is deleted before the same content is known to have a name:

- **The project is not there.** The newest whole version gets the name back (`putBack`), when the project is opened and before it is saved. Whole means that it can be read, is not empty or full of zeros, and is JSON to its end if it begins like that. One that cannot be read at the moment is not passed over for an older one.
- **It cannot get the name back**, because somebody holds it or the rights are gone. Then nothing is saved, nothing is deleted, and Yosegi says where the version lies.
- **The project is there.** A version aside that is not the same as the project or the backup is kept as "name (version before)", and that is said. How old it is does not matter: a file keeps its time when it is renamed, so every project that was not saved within the last hour would look old.
- **The backup cannot be made.** The version before gets the same kind of name.
- Copies that were being written (`.part`) never had a name. They go when they are older than an hour.

The list of recent projects keeps one that lies aside. Only opening it brings it back.

**What cannot be promised.** A flush reaches the disk, but a disk may still lie about it, and only a real loss of power would show that. It has not been tried. FAT32 and exFAT keep no journal, so there a loss of power can harm the folder itself. They have no file rights either. On a network drive all of this is as good as the server: the steps are the same, and were tried with the server of Windows only. While another program has the file open for writing, Yosegi cannot save over it, tries again for a while, and then says so.

### Projects from another computer

A project names each file by its full path, and beside that by the way to it from the project, always with `/`. `core/Places.cpp` writes that way when a project is saved, and follows it when one is opened: first the full path, then the way, then the name beside the project and in its media folder. Large and small letters do not matter, and a file whose name is written with other accents is known by its content. What is not found keeps the path that it had.

## What a project may do

A project may come from anywhere, so nothing in it is taken on trust (`ModelJson.cpp`).

- **Ids** are plain names and there once. Others are exchanged, and whatever refers to them follows. The recovery copy lies in its folder whatever the id says (`recoveryFile`).
- **Numbers** are held to what can be worked with, lists to a length that fits in memory, and values of the wrong kind count as missing. Positions stay below `maxFrames`, so sums of them never overflow. Links that feed a track back to itself are dropped.
- **Plugins** are programs. A project says which one it wants, and `Plugins::find` looks for it among those that a scan of this computer found. The path in the project is not used. One that is not found is left out, with its place in the chain and its settings kept, and starts as soon as it is found. A second, hidden Yosegi looks for plugins and starts each of them first, with the settings it is to get, and only what survives that is started here. While it plays, a fault switches it off. With a switch that is off by default, each plugin plays in a process of its own instead (`Remote.cpp`, `PluginHost.cpp`, `core/Crossing.h`), which is started again when it fails. `docs/PLUGINS.md` has the details.
- **Sounds** are read only from the cache of this installation (`ownCache`), and only within their real size (`pcmBytes`).
- **Places on the network** are used when the project lies there itself, or after somebody chose a file there or allowed it (`mayOpen`). Asking another computer for a file already tells it who is asking.


## Programs it starts

FFmpeg, Python and the setup run through `Process` in `System.cpp`, which reads their output as it comes, so progress and a cancel show at once. They start by their full path and without a shell, and inherit nothing but what they are handed. Each forms a group with whatever it starts (a Windows job object). Pausing suspends all of it, stopping ends all of it, and it ends with Yosegi. A program that gets no further for ten minutes is given up (`YOSEGI_TOOL_PATIENCE` in seconds). A list of other files that calls itself a recording is refused (`onlyFile`). Every step of a job takes a `Job`, and `Job::check` is where a paused job waits and a cancelled one ends.

**FFmpeg and ffprobe work in a cage** (`Cage` in `System.cpp`, `runMedia` in `Media.cpp`), because they read files that strangers made. Windows calls it an AppContainer. On Linux it is made of Landlock, which decides about files, and seccomp, which decides about calls (`SystemPosix.cpp`).

- Yosegi opens the files and hands them over as the numbers 3, 4 and so on. FFmpeg gets `-fd 3 -i fd:` instead of a name. It cannot open any other file, or even list a folder.
- It reaches no network, starts no other program, learns no settings of the user, cannot write to the registry, and has at most 4 GB of memory.
- MP4 files get their index at the beginning, for which FFmpeg opens its own result once more. It takes the standard input for that, so that is the same file.
- **Nothing runs without the cage unless somebody has said so.** `tryCage` tries it with a sound of our own, right after the start, and three times when that goes wrong. It tells two things apart:
  - **This FFmpeg cannot do it**: it needs other files beside it, or a small program of the same name starts it. Then it is not used. A message says so, "Set up extras" installs one that can, and "Allow it" in the message or in the File menu lets Yosegi use this one as it is: held together, watched, and ended with Yosegi, but with the rights of the user. That stays until it is taken back (`mediaIsolation` in `prefs.json`, `strict` or `compatible`).
  - **It could not be tried just now**: the disk is full, or Windows does not make the cage. Then the work stops with that reason, and the next one tries again. It is never taken for a reason to go on without.
- There is no limit for the processor, since a conversion should be quick. What takes too long is ended by the watch over its progress.

Python with its networks is not in the cage. It reads only sound that Yosegi decoded and models that are checked to the last bit, and it needs the driver of the graphics card.

**Separation** (`Separate.cpp`, `helper/separate.py`) runs once at a time on the whole computer. The script reads and writes in pieces and keeps what lies between on the disk. When the graphics card runs full, the processor goes on from the same place. Its models are safetensors files, which hold only numbers. The script downloads them from a fixed revision and compares the SHA-256 of the very bytes that it then reads. Its reader follows the whole format and copies nothing, and CI compares it with the library of the format on 20,000 damaged files. Nothing is unpickled. The stems get the name of their folder in one step, together with a list of what they were made from.

## The cache

`Cache.cpp` keeps what can be made again: decoded recordings, edited clips and stems. Each sound has a list beside it, `name.json`, with its SHA-256, its shape and a fingerprint of the recipe it was made from. The recipe starts with the SHA-256 of the recording and names every setting and the version of the method. A sound is used only if all of that is right, and is made again otherwise. One program at a time makes a sound, and what is open cannot be deleted. The 20 GB are a goal: what the open project, its history and the clipboard use stays, and so does what was used in the last twelve hours. Decoded recordings do not count, because their originals may lie on a disk that is not connected. A checksum is not read again during one run while Windows says that nothing was changed: size, both times and the number of the file count (`FileState`). A program that sets the usual time back is noticed by the other one, which only FAT drives do not have.

"Stored sounds" in the File menu shows what there is, reads all of it again (`checkCache`), and removes copies whose recordings are in their place (`dropDecoded`). A damaged copy is made again if its recording is still the same. If not, it stays, because what is left of it is all there is.

The lists find accidents: bad places on a disk, programs that end halfway, tools that change files. They do not stop somebody who can write into the folder, because that person can write a fitting list as well, or change Yosegi itself. Nothing in the cache can run, so the most that they win is another sound.

Long work asks for the room it needs before it starts (`needRoom`), and every minute Yosegi looks whether less than 2 GB are free where it writes.

## What is trusted

| From where | What it could try | What stands in the way |
|---|---|---|
| A recording or video of somebody | Take FFmpeg over | The cage |
| A project | Lead Yosegi to other files or computers, take up all memory, run a plugin | The checks in `ModelJson.cpp`, `mayOpen`, plugins only from a scan |
| A plugin | Everything that the user can do | Only that somebody let Yosegi find it, and a trial in another process |
| A model from the network | Be another one, or a damaged one | A fixed revision, HTTPS, SHA-256, a strict reader |
| Packages and FFmpeg that the setup installs | Be other ones | Fixed versions with SHA-256, only finished packages |
| Another program of the same user | Change a project, the cache or Yosegi | It is noticed, not stopped. Windows makes no border there |

## Peaks

The meters that run along follow ITU-R BS.1770 with four points per sample. Finished sound, and the limiter that exports use, are measured with `FinePeak` as well, which looks at eight points through a longer filter, and the higher of the two counts. A finished file may lie 0.05 dB above its ceiling. `underCeiling` makes it again until that is so, and in strict mode writes nothing if it does not succeed.

## Finding mistakes

| Option for CMake | What it does |
|---|---|
| `YOSEGI_ASAN` | Stops at the first access outside of memory |
| `YOSEGI_UBSAN` | Stops at undefined operations. Needs clang-cl |
| `YOSEGI_FUZZ` | Builds `yosegi_fuzz`, which reads damaged projects, plugin settings, caches and MIDI files |
| `YOSEGI_ANALYSE` | The compiler's own analysis of Yosegi's files |
| `YOSEGI_STRICT` | Warnings are errors |

**In a build that watches every access to memory** everything takes ten times as long, and memory that was given back is kept. Limits of time and memory say nothing about Yosegi there. In the tests they are marked with `limit` (`Watched.h`): such a build names them as `SLOW` and does not count them, and every other build counts them like any check. What something does never stands in such a mark. `scripts/ci-window.ps1` lets nothing else pass: each failure is named, every group has to come to its end, and the last line and the exit code have to say the same.

**What the thread of the sound card asks for** is counted by a fourth kind of the same build, `calm`: memory, locks, waiting, files and threads, told apart by whether a function of Yosegi is among the callers. It fails when Yosegi asks for a single one, and tries first whether it notices one at all. The window test `contention` counts memory on Windows.

Races are looked for on Linux, because ThreadSanitizer does not exist for Windows: `tests/race/build.sh` builds the engine, the player, all of `Audio.cpp` and the jobs, and lets them play, record and change at random moments. It cannot see what needs Windows: the window, the cache, `System.cpp` and plugins. Those are tried with AddressSanitizer and with several threads and processes at once, which finds less. A run without a report does not prove that there is no race. The workflow in `.github/workflows/ci.yml` runs all of this with every push, installs, upgrades from the version before, breaks off and removes Yosegi, fills a small disk, saves on drives with FAT32 and exFAT, and compares every package and FFmpeg with what is known about them (`scripts/lock.py --check`).

`yosegi_window_tests endurance` does what people do over and over: it plays, seeks, undoes, swaps effects, ends four plugins at once, exports, saves and switches projects. It fails when memory, handles, windows, threads or programs grow with the rounds, when an export differs from the first, or when blocks are late. `YOSEGI_ENDURANCE_ROUNDS` asks for more than twelve rounds. `yosegi_tests stress` handles an hour of sound from import to export and prints time, memory and disk. `yosegi_tests fidelity` measures every way that sound takes ([FIDELITY.md](FIDELITY.md)). `yosegi_tests bench` is for comparing two versions, in sound and in time. `YOSEGI_REAL_CARD=1 yosegi_window_tests cards` tries the real sound cards. [HARDENING.md](HARDENING.md), [2](HARDENING-2.md), [3](HARDENING-3.md) and [4](HARDENING-4.md) tell what was found and what remains.

## Recording

A take starts at the timeline frame that was leaving the engine, minus the sound card's output and input delay. The window tests check this with a simulated card that plays into its own microphone. If the disk cannot keep up, the missing stretch becomes silence of the same length, so the rest stays in time, and the app says so. A loop is recorded as one long file, and its passes become takes that point into it. Notes from a keyboard are placed where the player heard the song, one output delay earlier than they arrive.

## When the sound card goes away

`Audio::watchCard` looks twenty times a second whether the card still asks for sound. So it does not matter why it stopped: a cable, a driver, a computer that was asleep.

- After two seconds without a question it is said, the song stops, and a recording ends there and becomes a clip. From then on Yosegi opens the card again, every two seconds at first and every ten later. When it answers, that is said, and nothing plays by itself.
- When Windows says that the card is gone, JUCE opens the usual one at once. Yosegi stops the song, so that it does not go on out of the speakers of a laptop, and switches off listening to the inputs, because a microphone could hear those speakers. When the first card is there again, one click takes it back with the settings that it had.
- A recording goes on over a change of the block size. It ends when the card is another one or runs at another rate, because the rest of the file would play too fast or too slow. What was recorded until then keeps its place: the delays of the card are remembered from its beginning.
- The length of a recording is written into the file every two seconds. If the program ends in the middle, the file can still be read up to there. `recording.json` beside the preferences names the file until it is in a project, so the next start says where it is and offers to add it.
- If there is no card when Yosegi starts, the first one that is plugged in is taken.
- A plugin inside Yosegi that hangs stops the thread of the sound card as well. The card has asked then, and is not to blame. Closing it would wait for that plugin for ever, so nothing is done to it.
- `PowerWatch` hears from the system when the computer goes to sleep. Before that a recording is ended, the song is stopped, and a recovery copy is written. After waking up the card is opened anew.

All of this is tried with a card that exists only in the tests (`unplugged`). Nobody has pulled a real cable or closed a real lid for it.

## Work that ends later

Long work runs as a job and hands its result to the thread of the window. By then another project may be open, or the clip may be another one. So each result asks two things before it is used: whether its project is still the open one (`Session::stillOpen`), and whether the clip is still as it was. If not, nothing is changed, and where somebody waits for it, that is said. Dialogs hand out pointers that know when the dialog is gone.

Waveforms of the open project are kept however many there are, because they would be asked for again at once. Those of other sounds, such as clips that have been edited since, go when there are more than 400 or they take more than 256 MB. An hour of stereo takes 49 MB.

## Settings of effects that change

- **Filters** keep their last two samples besides their memory. The memory of the form that is used has the coefficients in it, so with new ones it is worked out again from those samples. While they stay the same, that changes nothing.
- **Settings that go straight into a filter, a feedback or a ceiling** are moved in small steps by `Glide`, in about 12 ms. Volumes and mixes always were (`Smooth`).
- **A reverb of another size, and another room,** take over where the sound of the one before has faded out.

## Threads

Threads never share a `juce::File`, not even a const one: asking Windows about it rebuilds the text inside. Each job captures copies.

| Thread | Work |
|---|---|
| Message | Interface, and all changes to the project |
| Audio | `Audio::render`, called by the sound card |
| Read-ahead | Keeps upcoming audio in memory |
| Jobs | Import, rendering, analysis and export. Files to convert have a lane of their own, so paused ones hold up nothing else. Separation has its own lane, one at a time, and so does alignment, which holds whole recordings in memory |
