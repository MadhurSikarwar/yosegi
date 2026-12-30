# VST3 plugins: what a faulty one can do to Yosegi, and what it cannot

A plugin is somebody else's program that runs inside a host. Yosegi can run it in one of two places:

- **Inside**, in Yosegi's own process. This is how it was from the beginning, and it is what happens when nothing is changed.
- **Outside**, in a process that this plugin has for itself. "Run each in a process of its own" switches it on, in the menu for adding an effect, under "VST3 plugins". It holds for plugins that start from then on, effects as well as instruments.

**One plugin can be told apart from the others.** The menu of its effect has "Where it runs": like the others, always inside, or always in a process of its own. That is kept for this computer, by the file of the plugin, and is in no project. Some plugins need the process of their host, or share one with others of the same maker. And one that is not trusted can get a process for itself while the others stay inside.

The card of a plugin says how it is doing: "Not loaded", "Is being started again", "Does not answer", "Has crashed and is off", or "Failed too often, so it is off", with a button to start it again. A bypassed one is marked "(off)" like every other effect. What happened is said once more in words when it happens.

Both sound the same to the last bit. "Before it becomes the usual way", at the end, says what is missing.

## What it is, and what it is not

**It keeps faults apart.** A plugin outside that crashes, hangs, writes where it should not or fills the memory does so in its own process. Yosegi goes on playing, says so, and starts it again.

**It does not keep rights apart, and is no sandbox.** Inside or outside, a plugin may do whatever the user may do: read files, write them, use the network. A malicious one is held back by neither way. That is why Yosegi only runs plugins that somebody let it find on this computer, and never a file that a project points at. Taking rights away (a low integrity level, an AppContainer) breaks the licence checks and sample folders of many plugins. It is not built and not promised.

| | Inside | Outside |
| --- | --- | --- |
| Crashes | Caught where possible. Yosegi goes on with whatever is left behind, and advises to save and start again | Only its own process ends. It is started again within about a tenth of a second and goes on with its last settings |
| Overflows its stack, or ends the process on purpose | Takes Yosegi with it | The same as a crash |
| Writes into memory that is not its own | Yosegi can fail later, somewhere else | It can only reach its own process, and the shared memory, where nothing is believed |
| Is closed or taken away after that, or while it hangs | None of its code runs any more. Its window is only put out of sight, and what it used stays in memory until Yosegi ends | Only its own process is concerned |
| Hangs while it plays | No more sound until it comes back | Heard dry after half a block, given up and started again after two seconds |
| Its window hangs | Yosegi hangs | Its sound goes on. After five seconds it is said |
| Takes too long | The sound card stutters | The same as hanging: nobody waits longer than half a block for it |
| Gives out values that are no sound | Silenced, and said | The same |
| Fills the memory | Yosegi has none left | It gets no more than half of what the computer has |
| Fails in an export | It is left out | The export stops with its name, and no file is made |

## Before a plugin runs at all

| Moment | What happens |
| --- | --- |
| Searching for plugins | A second, hidden Yosegi looks at each file, up to four at once, with 60 seconds for each. One that crashes or does not answer is left out and named. |
| First start with given settings | The hidden Yosegi starts the plugin, gives it the settings, plays a second of noise and a note, resets it and asks for its settings. Only what survives that is used. |
| Opening a project | All its plugins are tried out like that before the project appears. Settings that came out of a running plugin on this computer need no trial. |

The hidden Yosegi is `Yosegi.exe --look-at-plugin QUESTION.xml`. It runs in a job object, so everything it starts ends with it.

## Outside: how it is made

```
Yosegi.exe                                        Yosegi.exe --plugin-host
  thread of the sound card ── Ferry ───┐            sound thread ── plugin.processBlock
                                       ├─ shared memory: a ring of 16 blocks, the delay, the controls, a pulse
                                       ├─ two events: "asked" and "done"
  message thread ── Remote ── Link ────┘─ two pipes ── message thread ── start, settings, window
```

| File | What is in it |
| --- | --- |
| `src/core/Crossing.h` | The shared memory with both its ends, and `Ferry`, which does everything that the thread of the sound card does. It knows nothing of Windows, so ThreadSanitizer can watch it |
| `src/core/Wire.h` | The messages, and everything that reads them |
| `src/core/Patience.h` | How long may be waited |
| `src/app/Remote.cpp` | The process of a plugin seen from Yosegi: starting, settings, failing, starting again |
| `src/app/PluginHost.cpp` | The other process |

To the engine a plugin outside is an effect like any other. It learned three things for this: that the delay of an effect can change, to tell beforehand which plugins it will ask for, and not to start those that a render does not hear.

### Sound, notes and curves

- The memory has no name. The other process gets it as an inherited handle. It begins with a version, its size, the sample rate and the longest block, and the other side ends at once when one of them is not what it expects.
- Each place in the ring holds up to 128 frames in and out, 1024 notes, and 256 changes of controls. What does not fit goes with the next block. Longer blocks of the sound card are cut into several.
- Yosegi fills a place and raises `asked`; the other side works and raises `done`. Both threads belong to the class that Windows keeps for sound. Nothing on that way takes memory, locks, or waits without a limit.
- **Nothing from the other side is believed.** Yosegi finds its way with its own counters. Of the shared memory it reads `done`, which has to lie between what was answered and what was asked, the sound, which is looked at after it has been copied, and a few numbers with limits. The start, the settings and the rate never come from there.

### The song

A plugin can ask where the song is, inside and outside alike (`SongTime.h`). It is told

- the frame and the time in seconds, on the timeline,
- the tempo, the time signature, the beat, and the beat that the bar began with,
- whether the song plays, whether it is recorded, and the two ends of the loop while there is one.

**It is the moment that the sound of this block belongs to**, and not when it is asked for or heard. The delays of all effects before the plugin are taken off, on clips, tracks, buses and the master. When a loop begins anew, a plugin behind others is still told the end of the loop for as long as it still gets the end of the loop. Outside, the position travels with each block, so it is right however late the block is worked on. The tests let the sound say of itself which frame it is, and compare.

Bars and beats are those of the grid. A tempo change in the middle of a bar begins a new one, so the count goes on with the next whole beat there. Without a tempo it is 120, from the beginning, as for Yosegi's own echoes. VST3 has no place for the number of the bar, so plugins of that kind cannot be told it.

In an export a plugin is told as well that nobody listens (VST3 calls it offline). One that reads its sounds from the disk waits for them then, instead of leaving them out.

### Waiting, or one block later

Usually the thread of the sound card waits for each plugin, and nothing is added to its delay. Plugins in a row then cost one trip each, one after the other.

"Do not wait for them (adds delay)", in the same menu, gives each plugin one block of the sound card more. What was handed over in one block is fetched in the next. Nobody waits, and all plugins work at the same time on different cores. Each adds a block of delay, in whole pieces of 128 frames, which the engine makes up for everywhere. In a row these delays add up, and whoever listens to a microphone through Yosegi hears them. With blocks longer than 1024 frames there is time enough anyway, so nothing is added.

### Time limits

| | Playing | Exporting |
| --- | --- | --- |
| A block is late after | half a block of the sound card, and less when others have used up that time already | 10 seconds |
| What is heard then | the dry sound with the same delay, without a click | nothing: the work stops with the name of the plugin |
| It is given up after | 50 late blocks in a row that last two seconds, or when its process ends | its process ends |

**All waiting in one block of the sound card ends at one moment** (`Patience`): 85 % of the block after it was asked for, less what those that are well usually need. That moment is settled when the block begins, and being woken for nothing, a late timer or a block that is late already do not move it. One plugin gets half of a block at most. When the time is over nobody waits, not even for the tenth of a millisecond that is otherwise watched.

One that is late is not asked again until it has answered, so it costs that time once. It is given up only if it had time to answer: where others have used it up, that says nothing about this one.

A timer of Windows ends the waiting. Where it cannot be made or set, the thread watches until the moment has come. If one is set and does not ring, which nobody has seen, the clock of Windows ends the waiting, whose ticks can be 16 ms apart.

### When it fails

1. The thread of the sound card waits on the process as well as on the answer, so it learns of the end at once. While nothing plays, the window looks twenty times a second.
2. The dry sound takes over with the same delay. The step to it fades out within some milliseconds, so there is no click, and nothing shifts against the other tracks.
3. Another process starts with the last settings, three times in ten minutes at most. The settings are fetched whenever somebody has changed something, once a second at most, and before each save. When a plugin did not last ten seconds with them, or they are younger than five, it gets those that it had worked with before.
4. The controls that have curves are put where they were. When the plugin answers, its sound comes back, as soon as nothing from before is left in it.
5. After the third time it stays off. The button in its effect says "Start again" then.

### Delay

The other side says how much delay the plugin has, with each block. When it grows, the engine makes a new plan within a twentieth of a second. When it becomes shorter, the sound of the plugin is held back by the difference until the song stops, so nothing jumps. An export in which a delay grows starts from the beginning with the longer one. As with every new plan, the delay lines of other tracks begin empty when their length changes, which is heard as a short gap.

### Windows

The window opens in the process of the plugin, always in front, as it does inside. **It is not owned by Yosegi's window**, although the first plan said so: Windows then ties the input of both threads together, and a plugin that hangs would hang Yosegi. A pulse in the shared memory shows whether its thread still moves. Controls that are moved in the window are written to the shared memory, so Yosegi knows them, fetches the settings and counts the project as changed.

### Messages

Through two pipes without names, each with a mark, a kind, a number and a length: `start`, `started`, `problem`, `settings`, `open`, `close`, `end`. Each kind has its own longest length, 65 MB for `start`, 64 MB for `settings` and none at all for `close`. An answer carries the number of its question, so a late one is not taken for a new one. After a message that breaks the rules nothing more is read, and the process is ended.

### What the process gets

Copies of five handles, each with no more rights than it needs, and no others: the shared memory, one event that it can only wait for, one that it can only set, and its two ends of the pipes. What it prints goes nowhere. It runs in a job object with everything that it starts, 64 programs at most, because some plugins draw their window with a browser. All of them end with the plugin, and with Yosegi, however that ends. A process that is no longer needed is asked to put its things away and has two seconds for it.

## What it costs

`yosegi_window_tests apart-speed` measures it, on the development computer (Ryzen 5 4600H, 12 threads, Windows 11, on mains). One block of the sound card with all plugins in it, 2000 blocks each, with the three ways in turns of 25 blocks, so that whatever else the computer does meets all of them alike. Milliseconds:

| Plugins | Frames, and how long they last | Way | p50 | p95 | p99 | p99.9 | Longest | Late |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 128, 2.67 ms | inside | 0.040 | 0.076 | 0.106 | 0.164 | 0.217 | 0 |
|  |  | outside | 0.073 | 0.146 | 0.252 | 0.325 | 0.539 | 0 |
|  |  | one block later | 0.036 | 0.073 | 0.108 | 0.223 | 0.261 | 0 |
| 10 in a row | 64, 1.33 ms | inside | 0.082 | 0.160 | 0.197 | 0.282 | 0.418 | 0 |
|  |  | outside | 0.306 | 0.511 | 0.601 | 0.715 | 0.729 | 0 |
|  |  | one block later | 0.104 | 0.177 | 0.209 | 0.317 | 0.344 | 0 |
| 10 in a row | 128, 2.67 ms | inside | 0.094 | 0.158 | 0.196 | 0.251 | 0.330 | 0 |
|  |  | outside | 0.337 | 0.530 | 0.688 | 0.873 | 1.094 | 0 |
|  |  | one block later | 0.120 | 0.189 | 0.240 | 0.307 | 0.386 | 0 |
| 10 in a row | 256, 5.33 ms | inside | 0.127 | 0.227 | 0.269 | 0.348 | 0.379 | 0 |
|  |  | outside | 0.571 | 0.983 | 1.160 | 1.336 | 1.405 | 0 |
|  |  | one block later | 0.191 | 0.346 | 0.418 | 0.545 | 0.612 | 0 |
| 10 in a row | 512, 10.67 ms | inside | 0.212 | 0.415 | 0.519 | 0.594 | 0.674 | 0 |
|  |  | outside | 1.039 | 1.598 | 1.804 | 1.992 | 2.214 | 0 |
|  |  | one block later | 0.332 | 0.613 | 0.741 | 0.847 | 0.912 | 0 |
| 16 tracks with 1 | 128, 2.67 ms | inside | 0.152 | 0.254 | 0.294 | 0.374 | 0.482 | 0 |
|  |  | outside | 0.562 | 0.874 | 1.051 | 1.214 | 1.270 | 0 |
|  |  | one block later | 0.189 | 0.313 | 0.372 | 0.445 | 0.481 | 0 |
| 8 tracks with 3 | 64, 1.33 ms | inside | 0.107 | 0.192 | 0.245 | 0.310 | 0.349 | 0 |
|  |  | outside | 0.445 | 0.720 | 0.917 | 1.245 | 1.284 | 0 |
|  |  | one block later | 0.160 | 0.264 | 0.322 | 0.410 | 0.452 | 0 |
| 8 tracks with 3 | 128, 2.67 ms | inside | 0.157 | 0.271 | 0.337 | 0.402 | 0.552 | 0 |
|  |  | outside | 0.664 | 0.980 | 1.160 | 1.397 | 1.472 | 0 |
|  |  | one block later | 0.210 | 0.355 | 0.452 | 0.534 | 0.621 | 0 |

What follows from it:

- **One block later costs the sound card about as much as inside**, also with twenty-four plugins and the shortest blocks: 0.01 to 0.13 ms more for each block in the middle. In four runs with sixteen measurements each, a plugin was late once. The aim of the first plan was ten plugins in less than a quarter of a block for 99.9 % of all blocks. This run meets it at every length. Of all sixteen measurements thirteen did; the other three were made while a program was being built, or had a pause in them.
- **Waiting is good enough for some plugins and longer blocks, and not for many with short ones.** Ten in a row with 128 frames took 0.55 to 0.87 ms in the four runs, and a quarter of the block is 0.67. Twenty-four with 64 frames took 1.2 to 2.0 ms of the 1.33 that there are, and up to sixteen blocks were late. Whoever uses that many with blocks that short should not let Yosegi wait.
- **It takes more of the processor.** Ten plugins that do almost nothing, with blocks of 128 frames, take 3 % of one core inside, 26 % outside, and 19 % one block later. Nearly all of that goes into waking: 40 to 55 µs for each plugin and block, against 7 to 19 when the blocks follow without a pause. With shorter blocks it is more. A process that only waits takes 0.7 % of a core, because JUCE looks sixty times a second for controls that have changed.
- Each process takes 5 MB of its own, besides what the plugin needs. Ten start together in 0.2 to 0.4 seconds, against 0.1 inside.
- In one of the other runs a single block took 34.7 ms. No plugin was late in it, and nothing here waits that long, so the whole thread stood still.

Against the time that waiting takes, this was tried, also in turns: watching the counter for 0.1 ms before going to sleep, which is what is built; waking the next plugin while the one before works, which Windows then puts on the core that the other one needs; keeping all processes on one core, near the thread that plays or away from it; and keeping them out of the saving of power. None of the others was better. Of about 30 µs for each plugin, 14 pass until its process is awake, and 10 are its work on a core that has just been asleep.

## Tests

| | |
| --- | --- |
| `yosegi_tests apart` | The ring and the messages: order, limits, noise and damaged numbers in every place, no click, a changing delay, both ends at the same time |
| `yosegi_tests latency` | The engine with effects whose delay changes |
| `tests/race` | Both ends under ThreadSanitizer |
| `yosegi_fuzz`, inputs that begin with W | The messages |
| `yosegi_window_tests plugins,faulty` | Inside |
| `apart-plugins`, `apart-faulty`, `apart-export`, `apart-instruments` | The same outside, through Yosegi's window |
| `apart-sound` | The same to the last bit: curves, switching, clips, blocks of every size, notes, keyboard, four sample rates, both ways of handing over |
| `apart-failing` | Ended while it plays, standing still, never answering, crashing each time, too slow, values that are no sound, three of twenty-four failing at once, a clean end |
| `yosegi_tests transport` | The position that every effect is told, behind delays, in loops, after jumps, standing still and in exports; bars and beats; an effect that follows the beat to the sample |
| `apart-song` | The same through real VST3 plugins, inside, outside and one block later, at three rates: what they are told, one that opens and shuts with the beat, an echo as long as a beat, and an instrument that plays its notes in turn |
| `apart-deadlines` | Timers that fail, twenty-four that hang at once, a block that is late already, others that use the time up, blocks whose size changes |
| `apart-matrix`, only when it is named | Six sizes of block at five rates, with and without plugins that hang, and with every core busy |
| `apart-window` | The window, controls, settings that it does not survive, a window that hangs |
| `apart-work` | A changing delay while playing and exporting, exports with every kind of failure, programs that break the rules |
| `apart-places` | One plugin somewhere else than the others, for the next start as well, and what its card says |
| `endurance` | Four processes ended at the same moment, round after round, and all of them back each time |
| `apart-others` | Plugins of other makers, those that are installed and those in the folder that YOSEGI_MORE_PLUGINS names |

## Before it becomes the usual way

- **More plugins of other makers.** Tried so far: Vital, and five demonstrations that come with JUCE. Not tried: plugins with a licence dialog, with a dongle, with a sample library, or with a window made by a browser.
- **A slow computer, and one on battery.** Everything was measured on one.
- **A sound card with very short blocks.** The tests give the time themselves; no ASIO card was used.
- Inside stays until all that is known. The choice for one plugin will be needed for longer.

**So it is still off, on purpose.** Everything that can be tried with plugins made for that, with Vital and with JUCE's demonstrations works. What decides is how the plugins behave that people have bought, and nobody has tried a single one of those.
