# What happens to sound on its way through Yosegi

`yosegi_tests fidelity` sends sound through every way that Yosegi has and compares what comes out with what went in. This page says what is measured, what is allowed, and why. The numbers were measured on 2026-12-26.

## The material

- **Made here**, so that everybody gets the same: dayan-like strokes with a sharp attack and five partials (40 in 8 seconds), a bayan whose bass glides up, a tanpura with 28 partials on each string and a slightly wider right side, all three together, and a sweep from 20 Hz to 21 kHz.
- **Your own**: `YOSEGI_FIXTURES` names files or folders, separated by semicolons. Twenty seconds from the middle of each are used. They are only read, and nothing of them is kept. The table below includes eight recordings of the owner of this project: five raw or finished tabla videos, a mastered mix, a lehra and a backing track. They are not in the repository.

## The ruler

| Measure | How |
|---|---|
| Shift | Both sounds are moved against each other until their slopes differ least |
| Noise and SNR | What is left after subtracting one from the other. SNR counts only up to the frequency that is named |
| Bands | The loudness of each third of an octave from 30 Hz up. The one that differs most counts |
| Strokes | Each one is moved for itself until it fits best, to a part of a sample. Its peak is compared too |
| Balance and width | Left against right, and sides against middle |
| Loudness and true peak | The meter of BS.1770 that the program shows, and `FinePeak` |

## Results

The worst case of the synthetic material and the eight recordings:

| Way | Allowed | Measured |
|---|---|---|
| A mix without effects | the same bits | the same bits |
| Playing against exporting, with six effects, for blocks of 64, 480, 2048 and any size | −110 dBFS | the same bits |
| WAV, 32 bits | the same bits | the same bits |
| WAV and FLAC, 24 bits | noise of −140 dBFS | −144.5 dBFS |
| WAV, 16 bits | noise of −96 dBFS | −96.3 dBFS. That is what dither of this kind has to leave |
| 44.1 kHz and back | SNR 80 dB up to 19 kHz, strokes 0.01 ms | more than 100 dB, and 86.7 dB for the sweep. Strokes 0.000 ms, bands 0.001 dB |
| 96 kHz and back | SNR 90 dB up to 19 kHz, strokes 0.01 ms | more than 150 dB, strokes 0.000 ms |
| MP3 with 320, AAC and Opus with 256 kbit/s | shift 0, strokes 0.1 ms, loudness 0.1 LU, bands 0.5 dB | shift 0, strokes 0.010 ms, loudness 0.058 LU, bands 0.11 dB |
| A painted edit of −40 dB | nothing changes outside its time, 0.3 dB an octave away, no step at its ends above −50 dBFS | no sample changed, 0.00 dB, steps below −110 dBFS |
| A strict ceiling of −1 dBTP at −12 LUFS | −0.95 dBTP | −0.98 dBTP |
| Strokes after stretching to 0.8 and 1.25 times and shifting by +2 and −3 semitones | on average 1.5 ms, for the synthetic dayan | 0.42 ms. On the recordings 0.4 to 2.0 ms. A drone has no strokes to speak of |
| Loudness after the same | +0.5 to −1.5 LU, for a drone −2.5 | +0.30 to −1.35 LU, for the drone −2.28 |

What the numbers do not say: **whether something sounds good.** Noise below −140 dBFS cannot be heard, and that settles those rows. For lossy formats and for stretching it settles nothing. There the table only says that nothing comes early or late, gets louder, or moves to the side.

## Why the limits are what they are

- **Peaks above full scale.** Decoded AAC and MP3 files often go above 0 dBFS. A format with whole numbers has to cut that off. Yosegi counts these samples and says so with the result. The recordings are turned down before they are compared, because this is no question of fidelity.
- **The sweep at 44.1 kHz** passes the edge of the filter while it is being measured, so some of what is cut off counts as an error below the edge. The filter lets everything pass up to 20.1 kHz.
- **The peak of a stroke** may change by up to 1.5 dB when the rate changes, because an attack that reaches above 20 kHz loses that part. Its time does not change.
- **Opus** takes away everything below about 3 Hz. That moves deep tones by some samples without moving anything else, so time is measured with the slope of the sound, where the highs count.
- **Bands far below the loudest one** are left to the encoder: 30 dB for lossy formats, 60 dB for everything else.

## Two meters for the true peak

FFmpeg's meter looks at four points per sample and rounds to 0.1 dB. `FinePeak` looks at eight through a filter of 128 taps. On all material they differ by less than 1 dB, and FFmpeg never shows more than 0.15 dB above ours. The strict ceiling uses the higher of our two meters, with a tolerance of 0.05 dB. Another program may therefore show up to about 0.1 dB more than the ceiling, most of it from rounding.

## Stretched sound, and the level that it lost

**What was believed.** Up to the third pass this page said that the loss came from overlapping pieces whose phases do not agree. **That was wrong.** Making up for just that brought back 0.1 LU of 2.

**What it is.** Before a sound is stretched, it is split into a sustained part and one with the attacks. A tone goes to both, for example four fifths to one and one fifth to the other. The sustained part gets new phases on its way, the other one does not, and so the two do not add up to the whole tone any more. Dense partials are split nearly in half and lose the most: a tanpura 2.2 LU, a voice 0.6 to 1.3. Around attacks time runs as in the recording, so nothing is lost there.

**What is done.** With "Keep the level when stretching" (`Leveller.h`) the sum of both parts is compared with the recording at the same moment, in half octaves over 0.4 seconds, and the sustained part is raised until the sum is as strong as it was, by 4.8 dB at most. Both channels get the same gain. The attacks are not touched. No sample gets louder than the loudest one of the recording was.

**Which clips have it.** Each clip says for itself whether it does (`evenLevel` in the project). Clips that are stretched for the first time get it. Those in projects from before sound as they did, to the last bit, until somebody switches it on. What is played is what is exported, because both take the same prepared sound.

Measured with `yosegi_tests "fidelity: stretching"` at 0.5, 0.8, 1.25 and 2 times the speed and shifted by +2 and -3 semitones, against the recording:

| | Loudness before | Loudness now | True peak before | Now |
|---|---|---|---|---|
| Tanpura-like drone | -2.28 to -1.73 LU | -0.32 to +0.14 LU | -3.91 to -1.74 dB | -2.58 to -0.60 dB |
| Dayan, bayan and drone together | -1.06 to -0.55 LU | -0.33 to +0.30 LU | -1.57 to -0.30 dB | -1.27 to -0.30 dB |
| The same at -50 dB | -0.99 to -0.45 LU | -0.33 to +0.28 LU | -1.57 to -0.30 dB | -1.27 to -0.30 dB |
| Voice with vibrato | -1.31 to -0.61 LU | -0.75 to -0.31 LU | +1.86 to +3.00 dB | +1.86 to +3.00 dB |
| Drum kit | -1.02 to +0.42 LU | -0.28 to +1.03 LU | -1.42 to +0.00 dB | -1.42 to +0.32 dB |
| Dayan alone | -1.14 to +1.21 LU | -0.88 to +1.51 LU | -0.64 to +0.25 dB | -0.58 to +0.25 dB |
| Bayan alone | -0.96 to +0.30 LU | -0.58 to +0.81 LU | -0.23 to +1.53 dB | -0.23 to +1.53 dB |

- Strokes that follow each other twice as fast are louder all together, and slower ones quieter, because each of them stays as it is. That is no fault, and explains the ends of the rows for dayan and drum kit.
- The highs of the first milliseconds of a stroke, where its attack is, change by less than 0.4 dB through the correction, and in most cases by less than 0.1. Balance stays within 0.08 dB, where it was 0.14 before, and the length is the same to the sample.
- **It does not hold for everything.** A bayan whose tone glides comes out up to 0.6 LU louder than without the correction, and a voice at twice the speed keeps 0.75 LU of its loss, because its peaks are at the ceiling already.
- **These are sounds that were made for the test.** The recordings of the owner have not been measured with it yet.

## Settings that change while something plays

A low tone goes through every effect while each of its settings jumps from one end to the other (`yosegi_tests "signals: settings"`). A click is sound far above the tone that was not there before. More than a fiftieth of a full step counts as one. Before the fourth pass 45 of 216 jumps did that, 19 of them in the EQ. Now none does.

Four settings are left out, because a sudden change is what they are for: the threshold of the gate and the attack of the compressor act at the speed that is set, the time of the delay is wound like a tape, and lists choose another kind of something.

**Settings that stay give the same bits as before.** 382 combinations of effects and settings went through the version before and this one, and 373 are the same to the last bit. The other nine are EQ bands that follow the sound, whose filters change all the time. Their level differs by 0.02 dB at most. What they add to a pure tone of 200 Hz above 1200 Hz went from -86 to -103 dB for a bell, from -90 to -98 for a low shelf, and from -66 to -106 for a high shelf.

The same tests also send silence, impulses, sweeps, noise and far too loud tones through every effect at the ends and in the middle of every setting. Nothing comes out of silence, whatever rings on comes to an end, no value stops being a number, and the size of the blocks makes no difference.
