"""Measures the models that separate songs, through the same helper that Yosegi starts.

Usage: python scripts/bench/separation.py run MODEL DEVICE SONGS RESULT.json [HOW_MANY]
       python scripts/bench/separation.py table RESULT.json ...

DEVICE is auto, cpu or cuda, as Yosegi gives it, or mps for the graphics part of a Mac, which Yosegi does not use.

SONGS is a folder with one folder for each song, in which drums.f32, bass.f32, other.f32 and vocals.f32 are what was recorded:
44.1 kHz, stereo, 32-bit floats. The song that is separated is their sum, so the right answer is known to the last sample.
After the songs come synthetic strokes of a tabla over three of them without drums and with drums. They say where a model
puts a tabla. They are no recording, and no proof of how it treats a real one.

What the numbers are, all in dB and higher is better, unless it says something else:
  SDR        10 log10 (energy of the stem / energy of the error) over the whole clip and both channels, as in the Music
             Demixing Challenge. No filters are allowed for, unlike in museval, so these are not the numbers of papers.
  SI-SDR     the same after the best single gain
  leak       the energy of all other stems in this one: SIR with a projection onto the true stems, at no delay and per channel
  attack     SDR in the 30 ms from each onset of the stem
  level      how much louder the stem is than it was. 0 is right
Each is the median over the clips in which the stem is louder than -50 dBFS.
"""
import importlib.util
import json
import os
import sys
import tempfile
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
RATE = 44100


def helper():
    spec = importlib.util.spec_from_file_location("separate", ROOT / "helper" / "separate.py")
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    m.say = lambda **kw: None
    m.separate.__defaults__ = (m.say,)
    return m


def db(a: float, b: float) -> float:
    return 10 * float(np.log10(max(a, 1e-20) / max(b, 1e-20)))


def energy(x) -> float:
    return float(np.sum(x.astype(np.float64) ** 2))


def onsets(x) -> np.ndarray:
    """Where the sound becomes much louder within 5 ms: a mask of 30 ms from there."""
    hop = 220
    e = np.sqrt((x[: len(x) // hop * hop].mean(1).reshape(-1, hop) ** 2).mean(1)) + 1e-5
    before = np.array([e[max(0, i - 4):i].mean() if i else e[0] for i in range(len(e))])
    mask = np.zeros(len(x), bool)
    for i in np.nonzero((e > 2.5 * before) & (e > 0.1 * e.max()))[0]:
        mask[i * hop:i * hop + RATE * 30 // 1000] = True
    return mask


def judge(y, truth: dict, name: str) -> dict:
    s = truth[name].astype(np.float64)
    y = y.astype(np.float64)
    r = {"SDR": db(energy(s), energy(y - s))}
    g = float((y * s).sum() / max(1e-20, (s * s).sum()))
    r["SI-SDR"] = db(energy(g * s), energy(y - g * s))
    wrong = 0.0
    for c in range(2):
        a = np.stack([truth[k][:, c].astype(np.float64) for k in truth], 1)
        w = np.linalg.lstsq(a.T @ a + 1e-9 * np.eye(a.shape[1]), a.T @ y[:, c], rcond=None)[0]
        w[list(truth).index(name)] = 0
        wrong += energy(a @ w)
    r["leak"] = db(energy(g * s), wrong)
    m = onsets(s)
    if m.any():
        r["attack"] = db(energy(s[m]), energy((y - s)[m]))
    r["level"] = db(energy(y), energy(s))
    return r


def tabla(n: int, seed: int) -> np.ndarray:
    """Dayan and bayan as in scripts/compare_stems.py, with quiet strokes in between and a fast passage at the end."""
    rng = np.random.default_rng(seed)
    out = np.zeros((n, 2))

    def put(at, x, pan, gain):
        e = min(n, at + len(x))
        out[at:e, 0] += x[: e - at] * gain * np.cos(pan * np.pi / 2)
        out[at:e, 1] += x[: e - at] * gain * np.sin(pan * np.pi / 2)

    at, k = 0, 0
    while at < n:
        fast = at > 0.6 * n
        d = np.arange(int(0.5 * RATE)) / RATE
        f = 294 * (1 + 0.002 * rng.standard_normal())
        quiet = 0.18 if k % 4 == 1 else 1.0
        ring = sum(a * np.exp(-d * s) * np.sin(2 * np.pi * f * h * d + p) for h, a, s, p in ((1, 0.5, 9, 0), (2.01, 0.9, 12, 1), (3.0, 0.5, 16, 2), (4.02, 0.3, 22, 0), (5.05, 0.2, 30, 1)))
        put(at, 0.35 * ring + 0.8 * rng.standard_normal(len(d)) * np.exp(-d * 1400), 0.62, 0.45 * quiet)
        if k % 2 == 0:
            d2 = np.arange(int(0.9 * RATE)) / RATE
            put(at, np.sin(2 * np.pi * np.cumsum(60 + 50 * np.clip(d2 / 0.25, 0, 1) * (k % 4 == 0)) / RATE) * np.exp(-d2 * 4.5) * np.minimum(1, d2 * 300), 0.38, 0.6)
        at += RATE // (10 if fast else 5)
        k += 1
    return (out * 0.4 / np.abs(out).max()).astype(np.float32)


def run(model: str, device: str, songs: Path, to: Path, most: int) -> None:
    sep = helper()
    net = sep.PROVIDERS[sep.MODELS[model].network](model)
    if device == "mps":
        net.card, device = lambda: "mps", "cuda"  # the helper says cuda to every card
    names = net.names
    clips, strokes, seconds, spent, ended = {}, {}, 0.0, 0.0, set()

    def separate(mix, times=False):
        nonlocal seconds, spent
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            mix.astype("<f4").tofile(d / "in.f32")
            (d / "out").mkdir()
            sep.say = lambda **kw: ended.add(kw["device"]) if "device" in kw else None
            t = time.perf_counter()
            sep.main(str(d / "in.f32"), 2, RATE, model, device, 1, str(d / "out"), net=net)
            if times:
                spent += time.perf_counter() - t
                seconds += len(mix) / RATE
            y = {k: np.fromfile(d / "out" / f"{k}.f32", "<f4").reshape(-1, 2) for k in names}
        for extra in ("guitar", "piano"):  # what the recordings have no stem for belongs to other
            if extra in y:
                y["other"] = y["other"] + y.pop(extra)
        return y

    folders = sorted(p for p in songs.iterdir() if p.is_dir())[:most]
    read = lambda f: {k: np.fromfile(f / f"{k}.f32", "<f4").reshape(-1, 2) for k in ("drums", "bass", "other", "vocals")}  # noqa: E731
    for f in folders:
        truth = read(f)
        mix = sum(truth.values())
        y = separate(mix)
        if set(y) == {"vocals", "other"}:
            truth = {"vocals": truth["vocals"], "other": truth["drums"] + truth["bass"] + truth["other"]}
        clips[f.name] = {k: judge(y[k], truth, k) for k in y if energy(truth[k]) / truth[k].size > 1e-5}
        clips[f.name]["sum"] = db(energy(mix), energy(sum(y.values()) - mix))
        print(f.name, {k: round(v["SDR"], 1) for k, v in clips[f.name].items() if k != "sum"}, flush=True)
    for i, f in enumerate(folders[:3]):
        truth = read(f)
        for with_drums in (False, True):
            t = tabla(len(truth["bass"]), i)
            rest = {k: v for k, v in truth.items() if with_drums or k != "drums"}
            y = separate(t + sum(rest.values()))
            all_ = {"tabla": t, **rest}
            share = {}
            for k, v in y.items():
                a = np.stack([x.astype(np.float64).ravel() for x in all_.values()], 1)
                share[k] = float(np.linalg.lstsq(a, v.astype(np.float64).ravel(), rcond=None)[0][0])
            best = max(share, key=share.get)
            strokes[f"{f.name}, {'with' if with_drums else 'without'} drums"] = {"share": share, "best": best, **{k: v for k, v in judge(y[best], all_, "tabla").items()}}
    # A short clip is mostly beginning and end, so the time is taken with a minute of music.
    long_ = np.concatenate([sum(read(f).values()) for f in folders[:9]])
    separate(np.tile(long_, (-(-60 * RATE // len(long_)), 1))[: 60 * RATE], True)
    r = {"model": model, "files": [x.name for x in sep.MODELS[model].files], "asked": device, "device": sorted(net.card() if x == "cuda" else x for x in ended), "torch": net.torch.__version__, "threads": net.torch.get_num_threads(), "seconds": seconds, "spent": spent, "clips": clips, "tabla": strokes}
    try:
        import resource

        r["ram"] = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / (1024 if sys.platform != "darwin" else 1 << 20)
    except ImportError:
        import psutil

        r["ram"] = psutil.Process(os.getpid()).memory_info().peak_wset / (1 << 20)
    if net.torch.cuda.is_available():
        r["gpu"], r["gpu memory"] = net.torch.cuda.get_device_name(0), net.torch.cuda.max_memory_reserved() / (1 << 20)
    to.write_text(json.dumps(r, indent=1))
    print(table([r]))


def table(all_: list) -> str:
    out = ["| Model | " + " | ".join(f"{s} SDR" for s in ("vocals", "drums", "bass", "other")) + " | drums attack | vocals leak | Times the length | RAM, MB | Card, MB | Run on |", "|" + "---|" * 11]
    for r in all_:
        def middle(stem: str, what: str) -> str:
            v = [c[stem][what] for c in r["clips"].values() if stem in c and what in c[stem]]
            return f"{np.median(v):.2f}" if v else "-"

        out.append(f"| {r['model']} | " + " | ".join(middle(s, "SDR") for s in ("vocals", "drums", "bass", "other")) + f" | {middle('drums', 'attack')} | {middle('vocals', 'leak')} | {r['spent'] / r['seconds']:.2f} | {r['ram']:.0f} | {r.get('gpu memory', 0):.0f} | {', '.join(r['device'])} |")
    out += ["", "| Model | Tabla over | It goes to | Share of it there | SDR | attack |", "|---|---|---|---|---|---|"]
    for r in all_:
        for kind in ("without drums", "with drums"):
            v = [x for k, x in r["tabla"].items() if k.endswith(", " + kind)]
            if v:
                out.append(f"| {r['model']} | three songs {kind} | {', '.join(sorted({x['best'] for x in v}))} | {np.median([x['share'][x['best']] for x in v]):.2f} | {np.median([x['SDR'] for x in v]):.1f} | {np.median([x.get('attack', float('nan')) for x in v]):.1f} |")
    return "\n".join(out)


if __name__ == "__main__":
    if sys.argv[1] == "table":
        print(table([json.loads(Path(p).read_text()) for p in sys.argv[2:]]))
    else:
        run(sys.argv[2], sys.argv[3], Path(sys.argv[4]), Path(sys.argv[5]), int(sys.argv[6]) if len(sys.argv) > 6 else 1000)
