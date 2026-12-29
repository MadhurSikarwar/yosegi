# What the models can do, as measured

Measured on 29 December 2026 with `scripts/bench/separation.py`, through the same helper that Yosegi starts. The workflow **Models** repeats it. Nothing starts that by itself, because it downloads two gigabytes and takes over an hour.

## In short

- **SCNet XL** has the best drums and accompaniment and nearly the best voice. It is what "High quality" uses.
- **Mel-Band RoFormer** has the best voice, with the least of everything else in it.
- **SCNet** is as quick as Demucs 4 and as good on average.
- **Demucs fine-tuned** has the best bass. Its voice is no better than that of plain Demucs in this test, although it takes four times as long.
- **BS-RoFormer** is good, but SCNet XL was better in every stem, and is smaller and quicker.
- **No model is the best at everything.** Which one is right depends on what you want to keep.

## Songs whose stems are known

Middle value of 50 songs, in dB. More is better. Bold is the best of a column.

| Model | Voice | Drums | Bass | Other | Attack of the drums | Others in the voice |
|---|---|---|---|---|---|---|
| Demucs 4 | 8.72 | 9.62 | 8.96 | 5.20 | 10.89 | 17.87 |
| Demucs 4 fine-tuned | 8.56 | 9.93 | **9.06** | 5.28 | 11.12 | 18.83 |
| Demucs 4 six-stem | 8.73 | 9.44 | 8.02 | 4.88 | 10.69 | 18.12 |
| SCNet | 9.80 | 9.50 | 8.02 | 6.09 | 11.37 | 19.00 |
| SCNet XL | 11.39 | **10.83** | 8.67 | **7.23** | **12.51** | 23.75 |
| BS-RoFormer | 10.91 | 10.55 | 7.08 | 6.15 | 12.28 | 23.61 |
| Mel-Band RoFormer | **11.57** | | | 16.44, all but the voice | | **27.29** |

**What was separated:** the 50 songs of the test part of MUSDB18, in the short version with 7 seconds of each. Demucs, SCNet and BS-RoFormer have not learned from them. What Mel-Band RoFormer learned from is not published, so its numbers may flatter it. The song is the exact sum of its four stems. The recordings are for research and teaching. They are fetched for the measurement and not kept.

**What the numbers are**

| | |
|---|---|
| Voice, Drums, Bass, Other | SDR: 10 log10 of the energy of the true stem over the energy of the error, over the whole clip and both channels. For the six stems, guitar and piano are counted with Other |
| Attack of the drums | The same, only in the 30 ms after each onset |
| Others in the voice | How much louder the voice is than what comes from the other true stems, found by projection |

**What they are not:** the numbers of papers. Those are made with whole songs and with museval, which forgives a filter. Seven seconds are short, and are compressed as AAC. They compare these seven models with each other, in one test that is the same for all, and nothing else. A difference of a few tenths says little.

## Strokes like those of a tabla

There is no free recording of a tabla together with other instruments where each has a track of its own. So these are **imitated strokes**: clicks, nearly harmonic tones, a bass that glides, quiet strokes in between, and a fast passage. They lie over three songs. **That says where a model puts such a sound. It does not prove how it treats a real tabla.**

| Model | They go to | Share that arrives there | SDR without a drum kit in the song | with one |
|---|---|---|---|---|
| Demucs 4 | Drums | 0.77 | 6.9 | 2.0 |
| **Demucs 4 fine-tuned** | **Drums** | **0.81** | **7.6** | 2.2 |
| Demucs 4 six-stem | Drums | 0.79 | 7.5 | 2.2 |
| SCNet | Other | 0.98 | 4.0 | 4.6 |
| SCNet XL | Other | 0.86 | 5.0 | 5.1 |
| BS-RoFormer | Drums | 0.74 | 6.4 | 1.2 |
| Mel-Band RoFormer | Other, with everything but the voice | 1.00 | -1.2 | -3.4 |

- **Without a drum kit** Demucs fine-tuned brings the strokes into Drums best, so "Hand drums" uses it. A fifth of their level is missing there and is in other stems.
- **With a drum kit** the strokes are in one stem with the kit, and no model takes them apart. That is what the low numbers mean.
- **Nobody should call the stem Drums a tabla.** Yosegi does not.

Not measured, because there are no recordings with known stems: a tabla with a voice, a guitar, a harmonium, a dholak or an electronic bass, and the bending of the bayan in a real recording. Whoever has a recording of each instrument alone can measure it: put the stems into folders and give them to the script.

## Time and memory

Times as long as the song. Less is better, and below 1 is quicker than listening to it. One pass.

| Model | Processor, 4 cores (GitHub) | GeForce GTX 1660 Ti | Memory on the processor | Memory of the card |
|---|---|---|---|---|
| Demucs 4 | 0.41 | 0.05 | 1.3 GB | 0.8 GB |
| Demucs 4 fine-tuned | 1.68 | 0.19 | 1.8 GB | 0.8 GB |
| Demucs 4 six-stem | 0.49 | 0.04 | 1.3 GB | 0.85 GB |
| SCNet | 0.36 | 0.06 | 1.1 GB | 1.2 GB |
| SCNet XL | 3.94 | 0.53 | 1.9 GB | 4.7 GB |
| BS-RoFormer | 5.90 | 0.47 | 2.1 GB | 2.4 GB |
| Mel-Band RoFormer | 5.50 | 0.38 | 2.9 GB | 2.3 GB |

**The numbers for the graphics card are worked out:** one piece was timed on it with PyTorch 2.6, for the four new networks with random weights, which take as long as the real ones. Loading, reading and writing come on top. The whole way with the downloaded models has not been tried on a card.

**Half precision** was tried on that card and is not used: SCNet gave nothing but values that are no numbers, BS-RoFormer took 9.99 seconds instead of 2.60 for a piece, and Mel-Band RoFormer 5.44 instead of 1.65.

### On a Mac

**This is history. [macOS is discontinued](PLATFORM-COMPATIBILITY.md#macos-discontinued)**, and nothing here is measured any more.

Measured on Macs with an Apple processor at GitHub, macOS 26, with 4 of the 50 songs. **So the numbers for the quality must not be compared with those above, only with each other.** These are virtual computers with 3 cores, and a real Mac should be quicker.

| Model | Run on | Voice | Drums | Bass | Other | Times the length | Memory |
|---|---|---|---|---|---|---|---|
| Demucs 4 | Processor | 10.35 | 6.44 | 11.04 | 3.41 | 0.89 | 1.9 GB |
| Demucs 4 | Graphics part | 10.31 | 6.04 | **9.69** | 3.33 | 0.20 | 1.0 GB |
| SCNet | Processor | 11.32 | 6.38 | 6.79 | 5.16 | 1.39 | 2.8 GB |
| SCNet | Graphics part | **8.39** | 6.42 | 5.89 | 5.18 | 3.69 | 0.6 GB |
| SCNet XL | Graphics part | **the program was ended by the system** | | | | | |
| Mel-Band RoFormer | Processor | 13.93 | - | - | 16.87 | 5.21 | 2.9 GB |
| BS-RoFormer | Processor | 13.06 | 7.59 | 5.72 | 3.60 | 4.26 | 3.3 GB |

**So Yosegi does not use the graphics part of a Mac.** The same songs came out up to 2.9 dB worse on it, and nothing said that something was wrong. In the run with SCNet XL the system reported that work for the graphics part had ended with an error, and PyTorch went on all the same. That this is also what spoiled the other two is likely, and not proven. On macOS 15 Demucs gave the same on both, to the second digit. Whether a real Mac has the fault is not known, because there was none to try. Until somebody has shown that it calculates rightly, the processor does it: slower with Demucs, quicker with SCNet, and right.

On the processor macOS 15 gave the same quality for SCNet and BS-RoFormer. BS-RoFormer took 10.8 times the length there instead of 4.3, because these computers are not equally quick.

## Doing it again

On GitHub: **Actions, Models, Run workflow**. Here, with the Python that the setup installed:

```
bash scripts/bench/musdb.sh songs
python scripts/bench/separation.py run scnet_xl auto songs scnet_xl.json
python scripts/bench/separation.py table *.json
```
