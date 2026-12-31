"""Splits a song into stems with a neural network. Yosegi starts this as a background program; there is no server and no network
use besides the first download of a model, which comes from huggingface.co or github.com.

Usage: separate.py INPUT.f32 CHANNELS RATE MODEL DEVICE PASSES OUT_FOLDER
       separate.py --get MODEL     only downloads it
Prints progress as lines of @{json}. Audio is interleaved float32.

A song is never in memory as a whole. It is read, separated and written in pieces, and what lies in between is kept on the
disk, in the folder for the results. So an hour of music takes about as much memory as a minute.
YOSEGI_CHUNK_FRAMES sets how many frames are read and written at once.
"""
import gc
import hashlib
import importlib.util
import io
import json
import os
import shutil
import ssl
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from fractions import Fraction
from pathlib import Path
from typing import NamedTuple

import numpy as np

CHUNK = min(1 << 24, max(1 << 12, int(os.environ.get("YOSEGI_CHUNK_FRAMES") or 1 << 18)))
RATE = 44100
STEMS = ["drums", "bass", "other", "vocals"]


class File(NamedTuple):
    """One file of a model. It is used only if it is this one to the last bit."""

    name: str
    url: str
    size: int
    sha256: str


class Model(NamedTuple):
    """What a model is. src/core/Separate.cpp has the same list with the words for people, and the tests compare both."""

    network: str  # who knows how to run it: a name in PROVIDERS
    stems: list
    files: list
    build: dict = {}  # what the network is made with. Demucs says that in its files
    segment: int = 0  # how many samples it sees at once, as it was trained
    memory: int = 0  # what it needs on a graphics card for that, in MB, as measured


def demucs(repo: str, revision: str, *files) -> list:
    return [File(f"{n}.safetensors", f"https://huggingface.co/adefossez/{repo}/resolve/{revision}/{n}.safetensors", size, digest) for n, size, digest in files]


def released(name: str, tag: str, size: int, digest: str) -> list:
    return [File(name, f"https://github.com/ZFTurbo/Music-Source-Separation-Training/releases/download/{tag}/{name}", size, digest)]


MODELS = {
    "htdemucs": Model("demucs", STEMS, demucs("HTDemucs", "cbc8a9b1a87023b7fd74e7b3412e6321c0eab003", ("955717e8", 84025440, "d9fa14133cfcc034a6758923bb3a8ca9f8dfd0b582134643bbf83f72c17576dd")), memory=800),
    "htdemucs_ft": Model("demucs", STEMS, demucs(
        "HTDemucs-ft", "d74ac89c3a1e874fc78f152555cf4d8533f06cd4",
        ("f7e0c4bc", 84025440, "2c85ab3c62dd6edd8e0b965e38b16fd1cdde357cc25de6b6bc9ce7c83f60925f"),
        ("d12395a8", 84025440, "5b01a97567ae9a3178a6236fb520251045c03eb8834bc8c24a4eec11d6c8fb56"),
        ("92cfc3b6", 84025440, "a241863551f30d01c42bd7b97da40839922ead3acb0f1fcab25682f55b4eeb59"),
        ("04573f0d", 84025440, "68854b0d7c2b3274723b5761f6fd9f5aec5f1bcd3f0de7c1669546fdb7871b7c")), memory=800),
    "htdemucs_6s": Model("demucs", STEMS + ["guitar", "piano"], demucs("HTDemucs-6s", "3c5ee475be622df764938de97e4281a7b07ffa58", ("5c90dfd2", 54885744, "d2a1745f0744721f6b8ca5bf469b67c651ea5ed1b52998cab033b2158609d411")), memory=850),
    "scnet": Model("scnet", STEMS, released("scnet_checkpoint_musdb18.ckpt", "v.1.0.6", 42434986, "1bc0d1abb20bfdf966dcd07637bafd03e4bc13653d09ef18bc9b3e342eafe2aa"), {
        "dims": [4, 32, 64, 128], "bands": [(0.175, 1, 3), (0.392, 4, 4), (0.433, 16, 16)], "depths": [3, 2, 1], "stems": 4, "layers": 6}, 485100, 1200),
    "scnet_xl": Model("scnet", STEMS, released("model_scnet_ep_36_sdr_10.0891.ckpt", "v1.0.15", 214063778, "ac25975f0f5704f3d1a3c3c251505b7a0f417a22eafe82773440ee4f7e14b74f"), {
        "dims": [4, 64, 128, 256], "bands": [(0.230, 1, 3), (0.370, 4, 4), (0.400, 4, 4)], "depths": [3, 3, 3], "stems": 4, "layers": 8}, 485100, 4700),
    "bs_roformer": Model("roformer", STEMS, released("model_bs_roformer_ep_17_sdr_9.6568.ckpt", "v1.0.12", 527385512, "3e9daecd70aaed5b5a0d1f861cc4d77eaa45afb3fc6301b1cf32c1be0f5868fb"), {
        "dim": 384, "depth": 8, "bands": [2] * 24 + [4] * 12 + [12] * 8 + [24] * 8 + [48] * 8 + [128, 129], "stems": 4, "factor": 2}, 485100, 2500),
    # It was made for the voice alone. What is left when the voice is taken away is everything else.
    "mel_roformer": Model("roformer", ["vocals", "other"], [File(
        "MelBandRoformer.ckpt", "https://huggingface.co/KimberleyJSN/melbandroformer/resolve/ac9b0614ab3cd7f77219e18ba494dfd93956c348/MelBandRoformer.ckpt",
        913106900, "87201f4d31afb5bc79993230fc49446918425574db48c01c405e44f365c7559e")], {
        "dim": 384, "depth": 6, "bands": 60, "stems": 1, "mask_depth": 3}, 352800, 2400),
}


def say(**kw) -> None:
    print("@" + json.dumps(kw), flush=True)


class Full(Exception):
    """The graphics card cannot go on. What is done so far is not lost."""


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while block := f.read(1 << 20):
            h.update(block)
    return h.hexdigest()


def model_folder() -> Path:
    """In the folder that the app keeps everything in."""
    d = Path(os.environ.get("YOSEGI_HOME") or Path.home() / ".yosegi") / "models"
    d.mkdir(parents=True, exist_ok=True)
    return d


class Closed(urllib.request.HTTPRedirectHandler):
    """What was asked for in private is not fetched in the open, whoever says that it lies there now."""

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if req.full_url.startswith("https:") and not newurl.startswith("https:"):
            raise urllib.error.URLError("the server sent it on to an address without protection")
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def trust() -> ssl.SSLContext | None:
    """Lets the system decide whether a server is the one that it says it is, as a browser does.

    Python alone reads the store of Windows like a list. It then takes a certificate that has ended, although the server sends one that is good, and
    does not see those that Windows only fetches when somebody needs them. On Linux it looks in one place, and not every system has them there.
    pip comes with every Python that Yosegi sets up. It has what asks the system, and uses it for its own downloads. Without it, Python decides.
    It also has the list that Mozilla keeps for Firefox. As with pip, a server that this list vouches for is good as well, because some companies
    do not let Windows fetch what it is missing.
    """
    try:
        from pip._vendor import certifi, truststore

        context = truststore.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        context.load_verify_locations(certifi.where())
        return context
    except (ImportError, AttributeError, OSError):
        return None


def distrusted(url: str, e: ssl.SSLCertVerificationError) -> str:
    """Says in plain words that the connection is there, and that it is not trusted. What Windows says about it can be long, and in any language."""
    why, code = str(getattr(e, "verify_message", "") or "").strip(), getattr(e, "verify_code", 0) or 0
    if not why or len(why) > 60 or not why.isascii():
        why = f"error {code & 0xFFFFFFFF:X}"
    return (f"This computer does not trust the connection to {urllib.parse.urlsplit(url).hostname} ({why}). Are its date and time right? "
            "If so, a virus scanner or this network may stand in between")


def fetch(url: str, to: Path, digest: str, tell=lambda done, size: None) -> None:
    """Downloads a file, going on where an earlier try was broken off. It gets its name only if it is the right one."""
    part = to.with_suffix(".part")
    opener = urllib.request.build_opener(Closed, urllib.request.HTTPSHandler(context=trust()))
    for attempt in range(5):
        have = part.stat().st_size if part.exists() else 0
        try:
            q = urllib.request.Request(url, headers={"User-Agent": "model-download", "Range": f"bytes={have}-"})
            with opener.open(q, timeout=60) as r, open(part, "ab" if r.status == 206 else "wb") as f:
                at = have if r.status == 206 else 0
                size = at + int(r.headers.get("Content-Length") or 0)
                if size > 1 << 30:
                    raise SystemExit("The model is larger than it can be")
                while block := r.read(1 << 18):
                    f.write(block)
                    at += len(block)
                    tell(at, size)
                if at < size:  # a connection that breaks looks like an end
                    raise ConnectionError("the connection broke off")
        except (OSError, TimeoutError) as e:
            if isinstance(getattr(e, "reason", e), ssl.SSLCertVerificationError):  # it stays like that, however often it is tried
                raise SystemExit(distrusted(url, getattr(e, "reason", e))) from None
            if getattr(e, "code", 0) == 416 or attempt == 4:  # there is nothing left to get, or no answer
                if getattr(e, "code", 0) != 416:
                    raise SystemExit(f"The model could not be downloaded ({getattr(e, 'reason', e)}). Check the connection, then try again") from None
            else:
                time.sleep(1 + attempt)
                continue
        if sha256(part) == digest:
            os.replace(part, to)
            return
        part.unlink()  # somebody changed it on the way, or two halves of different files
    raise SystemExit("What was downloaded is not the model that was expected")


KINDS = {"F64": "<f8", "F32": "<f4", "F16": "<f2", "I64": "<i8", "I32": "<i4", "BOOL": "?"}


def once(pairs) -> dict:
    """What stands twice in JSON is read as the last one by some programs and as the first by others."""
    d = dict(pairs)
    if len(d) != len(pairs):
        raise ValueError("a name is there twice")
    return d


def read_tensors(data) -> tuple[dict, dict]:
    """Reads a safetensors file that is in memory: the length of a header, the header as JSON, and numbers. Nothing in it can run.

    It is as strict as the format: the parts lie one after the other, without gaps and without sharing a byte, and fill the
    file. So nothing is larger than the file itself, whatever the header says. The numbers stay where they are and are not copied.
    """
    data = memoryview(data)
    n = int.from_bytes(data[:8], "little")
    if len(data) < 10 or not 2 <= n <= min(1 << 22, len(data) - 8):
        raise ValueError("no header")
    try:
        header = json.loads(bytes(data[8:8 + n]).decode("utf-8"), object_pairs_hook=once)
    except RecursionError:
        raise ValueError("the header is no header") from None
    if not isinstance(header, dict):
        raise ValueError("the header is no header")
    about = header.pop("__metadata__", {})
    if not isinstance(about, dict) or not all(isinstance(v, str) for v in about.values()):
        raise ValueError("what it says about itself is no text")

    def whole(v) -> bool:
        return type(v) is int and 0 <= v < 1 << 62  # True is a number to Python as well

    parts = []
    for name, t in header.items():
        if not isinstance(t, dict) or set(t) != {"dtype", "shape", "data_offsets"} or not isinstance(t["dtype"], str) or t["dtype"] not in KINDS:
            raise ValueError("a part of another kind")
        shape, at = t["shape"], t["data_offsets"]
        if not isinstance(shape, list) or len(shape) > 8 or not isinstance(at, list) or len(at) != 2 or not all(map(whole, shape + at)):
            raise ValueError("a part without a proper size")
        kind, count = np.dtype(KINDS[t["dtype"]]), 1
        for d in shape:  # these numbers have no largest one, so nothing overflows
            count *= d
        if at[1] - at[0] != count * kind.itemsize:
            raise ValueError("a part of another size")
        parts.append((at[0], at[1], name, kind, count, shape))
    end, out, body = 0, {}, data[8 + n:]
    for a, b, name, kind, count, shape in sorted(parts, key=lambda p: p[:3]):
        if a != end or b > len(body):
            raise ValueError("a part of it lies outside, or where another one is")
        end = b
        if kind.kind == "b" and count and np.frombuffer(body[a:b], np.uint8).max() > 1:
            raise ValueError("neither yes nor no")
        out[name] = np.frombuffer(body[a:b], dtype=kind, count=count).reshape(shape)
    if end != len(body):
        raise ValueError("there is more in it than it says")
    return out, about


def read_checked(path: Path, digest: str) -> bytearray:
    """What is checked is what is used, and not what lies there a moment later."""
    size = path.stat().st_size
    if size > 1 << 30:
        raise ValueError("The model is larger than it can be")
    data = bytearray(size)
    with open(path, "rb") as f:
        if f.readinto(data) != size or hashlib.sha256(data).hexdigest() != digest:
            raise ValueError("The model has been changed")
    return data


def read_model(path: Path, digest: str) -> tuple[dict, dict]:
    return read_tensors(read_checked(path, digest))


def arguments(v):
    """What a model is made with. Fractions have no place in JSON, so they are written as two numbers."""
    if isinstance(v, dict):
        return Fraction(v["numerator"], v["denominator"]) if v.get("_type") == "fraction" else {k: arguments(x) for k, x in v.items()}
    return [arguments(x) for x in v] if isinstance(v, list) else v


def beside(name: str):
    """Another file of the helper. It is named by its place, because Python was told to look nowhere by itself."""
    spec = importlib.util.spec_from_file_location(f"yosegi_{name}", Path(__file__).resolve().with_name(f"{name}.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def get(model: str) -> list:
    """The files of a model, downloaded if they are not there yet."""
    files, paths = MODELS[model].files, []
    for k, f in enumerate(files):
        to = model_folder() / f.name
        if not to.exists() or sha256(to) != f.sha256:
            to.unlink(missing_ok=True)
            what = "Downloading the model" + (f", part {k + 1} of {len(files)}" if len(files) > 1 else "")
            if shutil.disk_usage(to.parent).free < f.size + (1 << 28):
                raise SystemExit(f"There is not enough room on the disk for the model. It takes {f.size >> 20} MB")
            fetch(f.url, to, f.sha256, lambda a, b, what=what: say(progress=0.02, message=f"{what} ({a >> 20} of {b >> 20} MB)"))
        paths.append(to)
    return paths


class Network:
    """A model that is ready to run. What all of them have in common, and everything that knows about PyTorch.

    A provider says in `make` how a network comes out of its files. The rest may stay as it is:

    names       the stems, in the order in which they come out
    segment     how many samples it sees at once
    step        how far apart two such pieces begin
    levels      whether it expects the song at one loudness, as Demucs does
    shorter     whether it can also work on shorter pieces, when a graphics card has too little memory
    """

    levels, shorter = False, True

    def __init__(self, model: str):
        import torch

        self.torch = torch
        self.model, self.about = model, MODELS[model]
        self.names = list(self.about.stems)
        self.files = get(model)
        self.load()
        self.step = self.segment // 2
        self.fingerprint = hashlib.sha256("".join(f.sha256 for f in self.about.files).encode()).hexdigest()

    def load(self) -> None:
        self.parts = [self.make(p, f).float().eval() for p, f in zip(self.files, self.about.files)]
        self.segment = self.about.segment
        self.weights = np.ones((1, len(self.names)))

    def make(self, path: Path, file: File):
        raise NotImplementedError

    def card(self) -> str:
        """The graphics card that there is, as PyTorch calls it, or nothing.

        The graphics part of a Mac ("mps") does not count. When it fails, PyTorch goes on with whatever is in the memory, and nobody
        is told: on macOS 26 the stems were clearly worse than those of the processor, and one network took the program down.
        docs/SEPARATION-BENCHMARKS.md has the numbers.
        """
        return "cuda" if self.torch.cuda.is_available() else ""

    def usable(self) -> bool:
        return bool(self.card())

    def guard(self, device: str, work):
        try:
            return work()
        except RuntimeError as e:  # running out of memory is one of these
            if device == "cpu" or not any(k in str(e).lower() for k in ("cuda", "cudnn", "mps", "out of memory")):
                raise
            raise Full(str(e).splitlines()[0]) from None

    def start(self, i: int, device: str) -> None:
        def work():
            if device != "cpu" and self.card() == "cuda":
                # Windows lends a card that is full the memory of the computer, which is many times slower than working in shorter pieces. So the card may only use what it has.
                free, all_ = self.torch.cuda.mem_get_info()
                self.torch.cuda.set_per_process_memory_fraction(min(1.0, max(0.05, (free + self.torch.cuda.memory_reserved()) / all_ * 0.97)))
            self.parts[i].to(self.card() if device != "cpu" else device).eval()

        self.guard(device, work)

    def run(self, i: int, x):
        """One network on one piece: (1, 2, samples) in, (stems, 2, samples) out."""
        return self.parts[i](x)[0]

    def apply(self, i: int, x, device: str):
        def work():
            with self.torch.inference_mode():
                return self.run(i, self.torch.from_numpy(x)[None].to(self.card() if device != "cpu" else device)).float().cpu().numpy()

        return self.guard(device, work)

    def rest(self, i: int) -> None:
        """Gives back the memory of the graphics card."""
        try:
            self.parts[i].to("cpu")
        except RuntimeError:  # a card that has failed does not give anything back
            self.load()
        self.clean()

    def clean(self) -> None:
        gc.collect()
        if self.card():
            try:
                getattr(self.torch, self.card()).empty_cache()
            except RuntimeError:
                pass


class Demucs(Network):
    levels, shorter = True, False  # the transformer expects exactly its training length

    def load(self) -> None:
        super().load()
        # Where there are several, each was trained for one stem.
        self.weights = np.eye(len(self.names)) if len(self.parts) > 1 else np.ones((1, len(self.names)))
        self.segment = int(round(float(self.parts[0].segment) * RATE))

    def __init__(self, model: str):
        super().__init__(model)
        self.step = self.segment * 3 // 4

    def make(self, path: Path, file: File):
        from demucs.htdemucs import HTDemucs

        try:
            tensors, about = read_model(path, file.sha256)
        except ValueError as e:
            raise SystemExit(f"The model cannot be used ({e}). Try again to download it once more") from None
        if about.get("klass") != "demucs.htdemucs.HTDemucs":
            raise SystemExit("This is another kind of model")
        m = HTDemucs(*arguments(json.loads(about["args"])), **arguments(json.loads(about["kwargs"])))
        m.load_state_dict({k: self.torch.from_numpy(v) for k, v in tensors.items()})
        if list(m.sources) != self.names or m.samplerate != RATE:
            raise SystemExit("This model makes other stems")
        return m


class Published(Network):
    """The networks in networks.py, with weights as PyTorch stores them."""

    def make(self, path: Path, file: File):
        m = beside("networks").NETWORKS[self.about.network](**self.about.build)
        try:
            # Such a file can hold programs. This way of reading takes nothing but numbers out of it, and it is the file that was looked at when its checksum was written down.
            data = self.torch.load(io.BytesIO(read_checked(path, file.sha256)), map_location="cpu", weights_only=True)
            m.load_state_dict(data.get("state", data))
        except (ValueError, KeyError, AttributeError, RuntimeError) as e:
            raise SystemExit(f"The model cannot be used ({str(e).splitlines()[0][:200]}). Try again to download it once more") from None
        return m

    def run(self, i: int, x):
        y = self.parts[i](x)[0]
        return y if len(y) == len(self.names) else self.torch.cat([y, x - y.sum(0, keepdim=True)])


PROVIDERS = {"demucs": Demucs, "scnet": Published, "roformer": Published}


def in_pieces(net, i: int, x, device: str, cut: int):
    """One piece for the network, or shorter ones that overlap by half when the card has no room for all of it."""
    n = x.shape[1]
    if cut == 1:
        return net.apply(i, x, device)
    size = -(-n // cut)
    win = window(size)
    out, sum_ = np.zeros((len(net.names), 2, n), np.float32), np.zeros(n, np.float32)
    for s in range(-(size // 2), n, max(1, size // 2)):
        a, b = max(0, s), min(n, s + size)
        if b <= a:
            continue
        part = np.zeros((2, size), np.float32)
        part[:, a - s:b - s] = x[:, a:b]
        out[..., a:b] += net.apply(i, part, device)[..., a - s:b - s] * win[a - s:b - s]
        sum_[a:b] += win[a - s:b - s]
    return out / sum_


class Disk:
    """Frames of stereo sound in a file, used like an array without being in memory."""

    def __init__(self, path: Path, frames: int):
        self.path, self.frames = path, frames
        self.data = np.memmap(path, dtype="<f4", mode="w+", shape=(max(1, frames), 2))

    def close(self) -> None:
        if self.data is not None:
            self.data._mmap.close()
            self.data = None
            self.path.unlink(missing_ok=True)


def resample(read, frames: int, a: int, b: int, write, out_frames: int, tick=lambda done: None) -> None:
    """Changes the rate from a to b piece by piece and writes exactly out_frames frames."""
    at = 0

    def put(y) -> None:
        nonlocal at
        y = y[: out_frames - at]
        if len(y):
            write(at, y)
            at += len(y)

    stream = None
    if a != b:
        import soxr

        stream = soxr.ResampleStream(a, b, 2, dtype="float32", quality="VHQ")
    for s in range(0, frames, CHUNK):
        e = min(frames, s + CHUNK)
        x = np.ascontiguousarray(read(s, e), dtype=np.float32)
        put(stream.resample_chunk(x, last=e == frames) if stream else x)
        tick(e / frames)
    while at < out_frames:
        put(np.zeros((min(CHUNK, out_frames - at), 2), np.float32))


def separate(x: Disk, net, device: str, shifts: int, out: dict, say=say) -> str:
    """Adds the stems into out, before they are divided by weight(). Returns the device it ended on."""
    n, seg = x.frames, net.segment
    cut = 1  # into how many pieces each piece is cut because the card is small
    total, square = 0.0, 0.0
    for s in range(0, n, CHUNK):
        total += float(x.data[s:s + CHUNK].mean(1, dtype=np.float64).sum())
    mean = total / n
    for s in range(0, n, CHUNK):
        square += float(((x.data[s:s + CHUNK].mean(1, dtype=np.float64) - mean) ** 2).sum())
    std = (square / n) ** 0.5 + 1e-8
    if not net.levels:
        mean, std = 0.0, 1.0
    win, plans = window(seg), plan(n, seg, shifts, net.step)
    steps, step = len(plans) * len(net.parts), 0
    for i in range(len(net.parts)):
        keep = [k for k in range(len(net.names)) if net.weights[i, k] > 0]

        def give_up(why: str) -> None:
            nonlocal device
            say(message="The graphics card is full, continuing on the processor", device="cpu", reason=why)
            device = "cpu"
            net.rest(i)
            net.start(i, device)

        try:
            net.start(i, device)
        except Full as e:
            give_up(str(e))
        for s in plans:
            a, b = max(0, s), min(n, s + seg)
            step += 1
            if b <= a:
                continue
            buf = np.zeros((2, seg), np.float32)
            buf[:, a - s:b - s] = ((x.data[a:b] - mean) / std).T
            y, tries = None, 0
            while y is None:
                try:
                    y = in_pieces(net, i, buf, device, cut if device != "cpu" else 1)
                    if not np.isfinite(y).all():  # some cards cannot calculate everything
                        if device == "cpu":
                            raise SystemExit("The model produced values that are no numbers")
                        raise Full("invalid values")
                except Full as e:
                    # Another program may have held the memory for a moment, so one more try comes first.
                    tries += 1
                    y = None
                    net.clean()
                    if tries < 2 and str(e) != "invalid values":
                        continue
                    if net.shorter and cut < 8 and device != "cpu" and str(e) != "invalid values":
                        cut, tries = cut * 2, 0
                        say(message="The graphics card is small, working in shorter pieces", pieces=cut)
                    else:
                        give_up(str(e))
            w = win[a - s:b - s, None]
            for k in keep:
                out[net.names[k]].data[a:b] += (y[k][:, a - s:b - s].T * std + mean) * w * net.weights[i, k]
            say(progress=0.08 + 0.82 * step / steps, message=f"Separating on {'CPU' if device == 'cpu' else 'GPU'}")
        net.rest(i)
    return device


def window(seg: int):
    up = np.arange(1, seg // 2 + 1, dtype=np.float32)
    return np.maximum(np.concatenate([up, up[::-1], np.zeros(seg - 2 * len(up), np.float32)]) / len(up), 1e-3)


def plan(n: int, seg: int, shifts: int, step: int):
    """Where each piece begins. Further passes begin at other places, which evens out what depends on the place."""
    rng = np.random.default_rng(0)
    offsets = [0] if shifts <= 1 else [0] + [int(v) for v in rng.integers(1, RATE // 2, shifts - 1)]
    return [s for o in offsets for s in range(-o, n, step)]


def weight(a: int, b: int, plans, win):
    """How much was added up between two frames."""
    w = np.zeros(b - a, np.float32)
    for s in plans:
        lo, hi = max(a, s), min(b, s + len(win))
        if hi > lo:
            w[lo - a:hi - a] += win[lo - s:hi - s]
    return w


def step_back() -> None:
    """Whatever else the computer does goes first, above all the sound that Yosegi plays meanwhile."""
    try:
        if os.name == "nt":
            import ctypes

            kernel = ctypes.WinDLL("kernel32")
            kernel.GetCurrentProcess.restype = ctypes.c_void_p
            kernel.SetPriorityClass(ctypes.c_void_p(kernel.GetCurrentProcess()), 0x4000)  # below normal
        else:
            os.nice(10)
    except (OSError, AttributeError):
        pass  # it works all the same


def main(path, ch, sr, model, device, shifts, out, net=None) -> None:
    ch, sr, shifts, out = int(ch), int(sr), int(shifts), Path(out)
    if model not in MODELS or ch not in (1, 2) or not 1000 <= sr <= 1000000 or not 1 <= shifts <= 20:
        raise SystemExit("These settings make no sense")
    size = os.path.getsize(path)
    frames = size // (4 * ch)
    if frames < 1 or size % (4 * ch):
        raise SystemExit("The recording is damaged")
    names, n = MODELS[model].stems, max(1, round(frames * RATE / sr))
    need = 8 * (n * (len(names) + 1) + frames * len(names))
    if shutil.disk_usage(out).free < need + (1 << 28):
        raise SystemExit(f"There is not enough room on the disk. Separating this recording takes {need / (1 << 30):.1f} GB")
    say(progress=0.01, message="Loading model")
    net = net or PROVIDERS[MODELS[model].network](model)
    if device == "auto":
        device = "cuda" if net.usable() else "cpu"
    if device == "cuda" and not net.usable():
        raise SystemExit("A graphics card was asked for, but there is none that can be used")
    say(device=device, weights=net.fingerprint)
    work = []
    try:
        src = np.memmap(path, dtype="<f4", mode="r", shape=(frames, ch))

        def read(s, e):
            v = np.nan_to_num(src[s:e], nan=0.0, posinf=0.0, neginf=0.0)
            return np.repeat(v, 2, axis=1) if ch == 1 else v

        def disk(name: str) -> Disk:
            work.append(Disk(out / name, n))
            return work[-1]

        x = disk("input.tmp")

        def store(at, y):
            x.data[at:at + len(y)] = y

        resample(read, frames, sr, RATE, store, n, lambda d: say(progress=0.03 + 0.05 * d, message="Preparing"))
        src._mmap.close()
        stems = {k: disk(f"{k}.tmp") for k in names}
        end = separate(x, net, device, shifts, stems)
        x.close()
        win, plans = window(net.segment), sorted(plan(n, net.segment, shifts, net.step))
        for i, k in enumerate(names):
            m = stems[k]
            done = out / f"{k}.part"
            with open(done, "wb") as f:

                def mixed(s, e):
                    near = [p for p in plans if p < e and p + len(win) > s]
                    return m.data[s:e] / weight(s, e, near, win)[:, None]

                resample(mixed, n, RATE, sr, lambda at, y: f.write(y.astype("<f4").tobytes()), frames,
                         lambda d: say(progress=0.9 + 0.09 * (i + d) / len(names), message="Writing stems"))
                f.flush()
                os.fsync(f.fileno())
            m.close()
            if done.stat().st_size != frames * 8:
                raise SystemExit("A stem could not be written")
        for k in names:
            (out / f"{k}.part").replace(out / f"{k}.f32")
        say(progress=1, message="Writing stems", device=end)
    finally:
        for d in work:
            d.close()


if __name__ == "__main__":
    step_back()
    if sys.argv[1:2] == ["--get"] and len(sys.argv) == 3 and sys.argv[2] in MODELS:
        get(sys.argv[2])
        say(progress=1, message="The model is here")
    else:
        main(*sys.argv[1:])
