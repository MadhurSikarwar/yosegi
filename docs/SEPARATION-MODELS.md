# The models that separate songs

What each of them is, where it comes from, and how Yosegi runs it. [SEPARATION-BENCHMARKS.md](SEPARATION-BENCHMARKS.md) has the measurements, and [THIRD-PARTY.md](THIRD-PARTY.md) the licences with their sources.

| Model | File | Network | Stems | Licence of the model | Download | Memory of a graphics card |
|---|---|---|---|---|---|---|
| Demucs 4 | `955717e8` | HT-Demucs, 42 M parameters | vocals, drums, bass, other | Not settled by its makers | 84 MB | 0.8 GB |
| Demucs 4 fine-tuned | `f7e0c4bc`, `d12395a8`, `92cfc3b6`, `04573f0d` | Four HT-Demucs, one for each stem | the same | Not settled | 336 MB | 0.8 GB |
| Demucs 4 six-stem | `5c90dfd2` | HT-Demucs | the same, guitar and piano | Not settled | 55 MB | 0.85 GB |
| SCNet | `scnet_checkpoint_musdb18.ckpt` | SCNet, 10.6 M | vocals, drums, bass, other | MIT | 42 MB | 1.2 GB |
| SCNet XL | `model_scnet_ep_36_sdr_10.0891.ckpt` | SCNet, 53.5 M ("XL IHF") | the same | MIT | 214 MB | 4.7 GB |
| BS-RoFormer | `model_bs_roformer_ep_17_sdr_9.6568.ckpt` | BS-RoFormer, 131.7 M | the same | MIT | 527 MB | 2.5 GB |
| Mel-Band RoFormer | `MelBandRoformer.ckpt` | Mel-Band RoFormer, 228.2 M | vocals. "Other" is what is left without them | MIT | 913 MB | 2.4 GB |

**None is part of Yosegi.** Each is downloaded from its maker's page when somebody chooses it, in the installer, or in **File, Separation models**. There one can also be removed. The address has a fixed version, and a file is used only if its SHA-256 is the one that is written in `helper/separate.py`.

## What the dialog and the installer offer

The installer lists the same five, and nothing is chosen there until somebody wants to separate songs. Then it is Fast, or High quality with an NVIDIA card of 6 GB or more, never one whose licence is not settled. After `/models` it takes these names, with commas between them: `htdemucs` (Demucs 4), `htdemucs_ft` (fine-tuned), `htdemucs_6s` (six-stem), `scnet`, `scnet_xl`, `bs_roformer`, `mel_roformer`.

| Choice | Model | Why |
|---|---|---|
| Fast | SCNet | As quick as Demucs 4 on a processor and as good on average, with cleaner voices, half the download, and a licence that is clear |
| High quality | SCNet XL | The best drums and accompaniment, and nearly the best voice |
| Voice | Mel-Band RoFormer | The best voice, and the least of everything else in it |
| Hand drums | Demucs 4 fine-tuned | It puts strokes like those of a tabla into Drums. The other networks put them into Other |
| Six stems | Demucs 4 six-stem | The only one with guitar and piano whose maker is known |
| Another model | any | |

**No model was made for a tabla, and none can take one apart from other percussion.** Yosegi does not say otherwise anywhere. What is known comes from imitated strokes, see the measurements.

## How it runs

Yosegi starts `helper/separate.py` in the Python that the setup has installed. It never runs in Yosegi itself, and nowhere near the thread that plays. When it crashes, runs out of memory or is stopped, Yosegi goes on, and nothing half finished stays behind.

- **One interface.** A provider says how a network is made from its files. `Network` in `helper/separate.py` does the rest: downloading, checking, memory, falling back. `Demucs` and `Published` are the two that there are. A new model of a known kind is one entry in `MODELS`, and one line in `src/core/Separate.cpp` with the words for people. A test compares both lists.
- **Nothing more to install.** `helper/networks.py` has the three networks besides Demucs, written for using them only and with nothing but PyTorch. With the real weights they were compared with the published code: SCNet and SCNet XL give the same to the last bit, BS-RoFormer differs by less than 0.0000001, and Mel-Band RoFormer by less than that.
- **Files that could hold a program.** The three new networks come as files of PyTorch, which can carry code. They are read in the way that takes only numbers, and only after the checksum was right. A test tries one with a program in it.
- **A song is never in memory as a whole.** It is worked on in pieces of 8 to 11 seconds that overlap, each with the full length that the network was trained with.

### When the graphics card is small

1. The network gets no more memory than the card has free. Windows would lend it the memory of the computer, which is many times slower.
2. If that is not enough, it is tried once more, because another program may have used the card for a moment.
3. Then the pieces become half as long, up to three times. Demucs cannot do that, because it only knows one length.
4. Then the processor goes on from the same place. The same happens when a card gives values that are no numbers.

**It always calculates with full precision.** On a GeForce GTX 1660 Ti half precision was tried: SCNet gave nothing but values that are no numbers, and the other two took 3 to 4 times **longer**, not less.

### What it runs on

| | |
|---|---|
| NVIDIA card, Windows | IMPLEMENTED AND VERIFIED for the networks on a GTX 1660 Ti, with random weights for the new ones. The whole way with downloaded models was not tried there |
| NVIDIA card, Linux | IMPLEMENTED BUT UNVERIFIED. The setup has the packages for it, and no such computer was there to try |
| Processor, Windows and Linux | IMPLEMENTED AND VERIFIED |
| Other cards (AMD, Intel) | UNSUPPORTED. They would need another PyTorch, and nobody could try it |

## Stems in a project

They have the length, the beginning and the rate of the recording, to the sample, and lie where it lies. The recording stays as it is, and its track is muted, so nothing is twice as loud. Undo takes all of it back in one step. What was made is kept under a name that has the content of the recording, the model with all its files, the number of passes, the rate and the program that made it, so nothing old is taken for something new.

**File, Copy recordings next to the project** takes the stems along as WAV files with every bit. Another computer then needs neither the model nor PyTorch.

## An instrument of India

A model that knows a tabla, a dholak, a harmonium, a sitar, a sarangi, a tanpura, a bansuri or a mridangam does not exist with a licence that would fit. The closest is DeFormer by Meta, from December 2026, with a sitar among twelve stems, for non-commercial use only.

To make one would take:

1. **Recordings of single instruments**, played by many people on many instruments, with a written permission for this use. Three of the models here learned from 100 songs with four stems each, about six hours. For one more instrument, 20 to 50 hours of it alone would be a beginning, and as much of what it is mixed with.
2. **Mixtures** made from them, in tune and in time with each other, because a tabla is tuned to the tonic of the song. Bols, tempo and room have to vary.
3. **A test set** of real concerts with a microphone at each instrument, from people and rooms that are not in the first set.
4. **Training**: beginning with SCNet or BS-RoFormer as they are (MIT), with one more stem. Some days to weeks on one or more cards with 24 GB or more.

The interface needs no change for that: a model says itself which stems it has.
