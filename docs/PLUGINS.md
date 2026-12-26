# VST3 plugins: what protects Yosegi from them, and how they move out of it

A plugin is somebody else's program that runs inside a host. This page says what Yosegi does today when one is faulty, what it does not do yet, and how the rest is to be built.

## Today

| Moment | What happens | Where the plugin runs |
| --- | --- | --- |
| Searching for plugins | A second, hidden Yosegi looks at each file, up to four at once, with 60 seconds for each. One that crashes or does not answer is left out and named. | Outside |
| First start with given settings | The hidden Yosegi starts the plugin, gives it the settings, plays a second of noise and a note, resets it and asks for its settings. Only what survives that is started in Yosegi. | Outside |
| Adding one from the menu | The same trial, unless this version of the plugin has passed it before. The window waits for it, as it does for the start itself. | Outside |
| Opening a project | All its plugins are tried out like that before the project appears, with the settings from the project. Settings that came out of a running plugin on this computer need no trial. | Outside |
| Real start | Guarded: a fault ends in a message. | Inside |
| Playing, recording, exporting | Every call is guarded. A plugin that fails is never called again. The engine takes the path it uses for a switched off effect, which has the same delay, so nothing shifts. | Inside |
| A plugin that hangs | After four seconds it is said. The window goes on, the project can be saved with the settings the plugin had last, and Yosegi can be closed. There is no sound until then. | Inside |
| Settings and window | Guarded. Of a plugin that has failed, the last good settings are saved. | Inside |

The hidden Yosegi is `Yosegi.exe --look-at-plugin QUESTION.xml`. It runs in a job object, so everything it starts ends with it.

### What that does not cover

- **A plugin can still damage memory that is not its own** and go on without a fault. Yosegi then fails later, somewhere else. The recovery copy, written every five seconds after a change, is what is left.
- After a fault Yosegi goes on with whatever the plugin left behind. That is good enough to save the project, and the message says to start again.
- A stack overflow is not caught, and neither is a plugin that ends the process on purpose.
- A plugin that hangs holds the thread of the sound card.
- **None of this is a sandbox.** Inside or outside, a plugin has the rights of the user. That is why Yosegi only runs plugins that somebody let it find on this computer, and never a file that a project points at.

The tests are in the group `faulty` of `yosegi_window_tests`. The test plugin crashes while it is loaded, given settings and played, and hangs, when it is told to.

## With "Run each in a process of its own (trial)"

The switch is in the menu for adding an effect, under "VST3 plugins", and is off. It holds for effects that start from then on. Instruments stay inside until step 5.

| Moment | What is different |
| --- | --- |
| Real start | In a process of its own, `Yosegi.exe --plugin-host`, after the same trial as before. That takes about 60 ms for each plugin, and the window waits for it. |
| Playing | The same sound to the last bit. When a block comes too late, or the process ends, the dry sound is heard with the same delay and without a click. |
| A plugin that crashes | Nothing in Yosegi is touched. It is switched off and named. |
| A plugin that hangs | The sound goes on without it. After two seconds it is given up, its process is ended, and it is named. One that comes back sooner is heard again. |
| Exporting, and turning a track into audio | Each block is waited for, up to ten seconds. When the process ends, or does not start, the work stops with the name of the plugin, and no file is made. |
| Settings | Come over the control pipe. A plugin that does not answer within a second is saved with the settings that it had last. |
| Its own window | **Cannot be opened yet** (step 3). Its controls can be moved with curves. |
| After a failure | It stays off until it is removed and added again, or Yosegi starts again (step 4). |

What it costs is under "Ten in a row" below. An export of separate tracks starts every plugin of the project once for each track, as it does without the switch, and here each is a process.

## The aim: every plugin in a process of its own

### Shape

```
Yosegi.exe                                   Yosegi.exe --plugin-host
  audio thread ── Remote (a Processor) ─┐      sound thread ── plugin.processBlock
                                        ├─ shared memory: sound, notes, curves, state of each block
                                        ├─ two events: "asked" and "done"
  message thread ── control pipe ───────┘      message thread ── start, settings, window
  watch thread ── process handle, times
```

- **One process for each plugin** by default. A setting can put all of one maker into one process, for those that share a licence dialog or much memory.
- `Remote` is another `Processor`, made by `Plugins::create`. The engine does not change. That is what makes the move possible in small steps.

### Sound

- A block of shared memory per plugin, made by Yosegi without a name and handed over as an inherited handle. It holds a version, sizes, two channels in and out for up to `kBlock` frames, 1024 notes, 256 changes of parameters, a counter of what was asked and one of what is done.
- The audio thread writes the block, raises the counter, sets `asked` and waits for `done`. The host does the reverse. Both threads register with MMCSS as "Pro Audio".
- Nothing is allocated or locked on the way. Counters and sizes that come from the other side are checked against their limits, because a faulty plugin can write anywhere in its own process.

**Waiting is affordable for one.** `scripts/bench/plugin-roundtrip.cpp`, measured on 2026-12-26 on the development computer (12 threads, Windows 11), one block of 128 frames every 2.67 ms, 7499 blocks:

| | median | 99 % | 99.9 % | longest |
| --- | --- | --- | --- | --- |
| Quiet computer | 0.042 ms | 0.133 ms | 0.266 ms | 0.436 ms |
| 12 busy threads | 0.016 ms | 0.043 ms | 0.064 ms | 0.265 ms |

So a plugin costs 2 to 5 % of a block more in most cases. Where a block has to be handed over anyway, a pipeline with one block of delay (2.67 ms) is the alternative. It is not the default, because it adds delay to monitoring.

**Ten in a row** cost ten trips, one after the other, because each needs the sound of the one before. `yosegi_window_tests apart-speed` measures the whole block with ten test plugins on one track, each in its own process, on the same computer while a video played in a browser:

| 6000 blocks each | median | 99 % | 99.9 % | longest | a quarter of the block |
| --- | --- | --- | --- | --- | --- |
| Inside Yosegi, 128 frames | 0.096 ms | 0.223 ms | 0.300 ms | 0.350 ms | 0.67 ms |
| Outside, 128 frames | 0.368 ms | 0.672 ms | **0.846 ms** | 1.051 ms | 0.67 ms |
| Outside, 128 frames, 12 busy threads | 0.140 ms | 0.492 ms | 0.664 ms | 0.900 ms | 0.67 ms |
| Outside, 512 frames | 1.055 ms | 2.109 ms | 2.333 ms | 2.752 ms | 2.67 ms |

This was the least disturbed of six runs. Over all of them, some beside the build of another program, the 99.9 % time was 0.85 to 1.60 ms with 128 frames, 0.47 to 0.98 with busy threads and 1.84 to 3.07 with 512 frames. No plugin was ever given up, and in one run seven blocks were late.

The aim was a quarter of the block. **With 128 frames on a quiet computer it was missed in every run, and with busy threads it is met only just, and not always.** The reason is not the way through the memory. Of about 30 µs for each plugin, 14 pass until the other process is awake, and 10 are its work, which is slower than inside because its core has just been asleep. A processor with nothing else to do also runs slowly: the same work inside takes 2.4 times as long as on a busy one. When there is much to do, and time is short, the cost falls by itself.

What was tried against it, all of it in turns within one run, because two runs one after the other cannot be compared on a computer that is in use:

| | Median | 99.9 % |
| --- | --- | --- |
| Watching the counter for 0.1 ms before going to sleep. **This is what is built** | better | better |
| Watching for 0.03 or 0.3 ms | the same | no better |
| Waking the next plugin while the one before works, and letting it watch | better | worse. On a busy computer Windows puts it on the core that the other one needs, and a block took up to 2 ms |
| Waking the next one without watching | a little better | the same |
| All hosts on the core of the thread that plays, or together on another one | the same | worse |
| Keeping hosts near that core, away from it, or out of the saving of power | the same | no better |

So only fewer processes make it faster, not a better way to call them. That is for step 5: plugins that follow each other in **one process** need one trip. Handing a block from process to process without going through Yosegi would save almost nothing.

### Time limits

| | Playing | Exporting |
| --- | --- | --- |
| A block is late after | half the time of the device's block | 10 s |
| What is heard then | the delayed dry sound, without a click | nothing: the export stops with the name of the plugin |
| The plugin is given up after | 50 late blocks in a row that last two seconds, or when its process ends | its process ends |

An answer that comes late is recognised by its counter and dropped. Until it is there, the plugin is not asked again and nobody waits for it, so one that hangs costs half a block once. 50 blocks alone are 0.13 seconds, which a computer that is busy for a moment also needs. When the plugin is back, what it still holds from before the gap comes out first. That is as long as its delay, and is not heard.

### When it dies

1. The watch thread waits on the process handle and learns of it at once, also while nothing plays. *Until step 4 there is none: the thread that plays waits on that handle too, and the window looks twice a second.*
2. The audio thread sees a flag and plays the dry sound with the same delay. The delay that the engine knows does not change.
3. The message thread starts the process again with the last good settings, at most three times in ten minutes. After that it stays off until somebody presses "Start again".
4. The last good settings are fetched whenever the plugin says that something has changed, at most once a second, and before each save.

### Delay

The host says how many samples of delay the plugin has when it starts, and again when that changes. Yosegi then builds a new plan, as it does today, which fades from one to the other.

### Windows

The window of a plugin already is a window of its own and not a part of Yosegi's. The host process opens it. Yosegi passes its own window as the owner, so that the plugin stays in front of it. Keys that the plugin does not use go back over the control pipe.

### Control pipe

Messages with a length before them, at most 64 MB (the limit for settings today), read on a thread of their own and never on the audio thread: `start`, `started {delay, channels, parameters}`, `settings`, `changed`, `open window`, `close window`, `rate`, `end`. Every question has a time limit. A message that breaks the rules ends the process.

*Built so far are `start`, `started` with the delay and the names and values of the parameters, `problem`, `settings` and `end`. On Yosegi's side the one who asks reads the answer, because nothing comes unasked before `changed` exists.*

### Security

The process starts in a job object with a limit for memory (half of what the computer has), without the right to start others, and with only the handles it needs: the shared memory, two events that it can only wait for or only set, and its two ends of the control pipe. What it prints goes nowhere. Taking rights away from it (a low integrity level or an AppContainer) breaks the licence checks and sample folders of many plugins, so it stays an option for later and is not promised.

## Steps

Each step is of use by itself and can be taken back.

1. **Done.** Search and trial outside, guards inside, tests with a plugin that fails.
2. **Built, with one aim missed.** `Remote` and the host, for effects, behind a setting that is off. A mix with it is the same to the last bit as without it, also with curves, switching, clips with effects of their own and blocks of every size. The race test runs both ends of the shared memory and has no reports. The 99.9 % time of a block with ten plugins does **not** stay under a quarter of the block with 128 frames: it was a third on a quiet computer, and more beside other work. With 512 frames it mostly does. See "Ten in a row".
   - `src/core/Crossing.h` is the shared memory with both its ends and the way to the dry sound and back. It knows nothing of Windows. `src/app/Remote.cpp` is the rest: the processes, the messages and the waiting.
   - The engine is unchanged. `PluginFactory` has a second call, for work that nobody listens to.
   - Tests: `apart` in `yosegi_tests`, and the groups `apart` (the sound, a process that is ended while it plays, one that stands still, one that never comes back, exports, programs that break the rules), `apart-plugins` and `apart-faulty` (the groups `plugins` and `faulty` once more with the switch on), `apart-export` and, only when it is asked for, `apart-speed`.
3. Windows, and changes of settings and delay that the plugin makes by itself, over the control pipe. Curves already go with the block. Done when all tests of the group `plugins` pass both ways.
4. Death and restart, with the tests of the group `faulty` for both ways. Then on by default, with the old way as the setting.
5. Instruments, and one process for each maker or for plugins that follow each other, with one trip for all of them.
6. The old way goes, and with it the guards.

Before step 4 makes this the default, it has to be decided whether a third of a short block is good enough for ten plugins in a row, or whether step 5 comes first.

What would stop it: a plugin that needs its host's process (some with their own shared engine) runs the old way through a list of exceptions. The benchmark has to be repeated on a slow laptop on battery before step 4, because nothing here shows how that behaves.
