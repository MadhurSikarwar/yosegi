# Projects that only their owner can open: a plan

**Yosegi does not encrypt anything today.** This page says why that was not simply added, how it would be done, and what was tried for it. Nothing of it is in the program.

## Why it is a plan and not a feature

A project file is a small text. The sound is what is private, and it lies in many places, in the open, on purpose:

| Where | What | Why it is readable |
|---|---|---|
| `Yosegi Recordings` in the folder for music | What was recorded, as WAV | It is written while somebody plays, and has to be usable whatever happens to Yosegi |
| `.yosegi/cache/pcm` | Every imported recording, decoded | It is mapped into memory and played from there, without a copy |
| `.yosegi/cache/clips`, `stems` | Edited clips and separated stems | The same |
| `.yosegi/cache/bounces` | Sound on its way into an export | FFmpeg reads it. Deleted at the end |
| `.yosegi/autosave` | The project, not saved yet | It has to be there after a crash |
| Beside the project | The project, `.bak`, and copied recordings | |

A button "encrypt this project" that closes only the project file would protect the least private part and say something else. **Doing all of it changes how sound is stored, played, recorded and recovered.** That is a new format in the places where a mistake costs a recording. It should not come together with anything else, and not shortly before a release.

**What helps today** is encrypting the drive: BitLocker or device encryption on Windows, LUKS on Linux. That covers all of the places above, and also the swap file and deleted files, which no program can.

## First step: a sealed copy

The useful part that endangers nothing: **File, Make a sealed copy**. It takes a saved project with its recordings, as **Copy recordings next to the project** gathers them today, and writes one file `.yosegi-sealed`. Opening it asks for the password and unpacks into a folder that somebody chooses.

- It is for sending, for a cloud folder, for a drive that travels. The project itself stays as it is, and the dialog says so in one sentence.
- Nothing that exists is changed, replaced or deleted. No project is ever sealed by itself, and old projects stay readable as always.
- It is written like every other file: beside its place, read back and compared, then renamed. A wrong password or a damaged file ends before anything is unpacked.
- All of it happens in a job, never near the thread that plays.

## The format

```
mark, version, how the key was made (method, memory, turns), salt            in the open, but under the seal
the key of this file, sealed with a key from the password
the same key, sealed with a recovery key                                       only if somebody wants one
pieces of 64 KB, each sealed by itself                                         first a list of the files, then their contents
```

| | Choice | Why |
|---|---|---|
| Sealing | XChaCha20-Poly1305 | Its random nonces are long enough that none ever comes twice. AES-256-GCM would do as well |
| From the password to a key | Argon2id, 256 MB, 3 turns, stored in the file | Makes guessing expensive, also on graphics cards |
| Random numbers | `BCryptGenRandom`, `getrandom` | From the system |
| The library | Monocypher or libsodium | Both are maintained and were audited. **Nothing is invented here.** Windows itself has no Argon2id on all versions that Yosegi runs on, and Linux has no library that is there for sure |

- **Each file has a random key of its own.** The password only opens that key. So it can be changed without writing the sound again, and the same recording looks different every time.
- **Each piece has its number, the length of the whole and the version under its seal.** Then none can be changed, moved, left out, added or taken from another file.
- **There is no key in the program, and no way in for anybody.** Whoever forgets the password and has no recovery key has lost the copy. The dialog says that before, in these words, and only goes on when it was confirmed.
- **The recovery key** is made when somebody asks for it: 24 words to print, the same on Windows and Linux. The stores of the system (DPAPI, Secret Service) would only be a convenience on the same computer, never the only place.
- A higher version is refused with a message. A lower one stays readable.

## What was tried

A program of 60 lines, with what Windows brings along (AES-256-GCM, and PBKDF2 instead of Argon2id), on a Ryzen 5 4600H on 30 December 2026. It is not part of Yosegi.

| | |
|---|---|
| 200 MB, about 9 minutes of stereo as Yosegi keeps it | Sealed in 0.42 s, opened in 0.41 s, the same to the last bit |
| Room | 16 bytes more for each 64 KB |
| One piece from anywhere in the file | 36 microseconds. So sealed sound could even be played, 3 seconds ahead, if the second step is ever wanted |
| Another password, a changed bit in the sound, in the salt and in the number of turns | Refused |
| The last piece cut off, a shorter length that fits, two pieces exchanged, a piece of another file with the same password | Refused |

## Second step, only if people ask for it: a sealed workspace

The cache, recovery copies and recordings sealed as well, with a password at the start. It needs reading ahead that opens pieces instead of mapping files, recording into sealed pieces of which the last may be missing after a crash, and handing sound to FFmpeg and Python through pipes instead of files. Then every test of recovery has to be made again for it. The measurement above says that speed is no obstacle.

## Before anything is built

1. **The owner decides** whether the first step is wanted, and whether one more library may come in (about 30 KB for Monocypher).
2. The tests come first: the eight cases above, a full disk, an end in the middle at every step, a file from the other system, a file of 4 GB, names with other letters, a list that points outside of the folder, and the fuzzer on the part in front of the seal.
3. Somebody else than the author reads it.
