"""Tests of helper/separate.py without PyTorch: a stand-in for the network says exactly what has to come out.

Run with: python -m unittest discover -s tests/helper
"""
import gc
import hashlib
import http.server
import json
import os
import re
import socket
import ssl
import sys
import tempfile
import threading
import tracemalloc
import types
import unittest
import urllib.error
import urllib.request
from fractions import Fraction
from pathlib import Path
from unittest import mock

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "helper"))
import separate as sep  # noqa: E402


class Net:
    """Each stem is a fixed share of the input. Its mean is taken out before and added to each stem after, as Demucs is used to."""

    segment = 44100
    step = 44100 * 3 // 4
    levels, shorter = True, False
    fingerprint = "fake"

    def __init__(self, names=sep.STEMS, parts=1, fail=lambda n, device: None):
        self.names, self.parts, self.fail = list(names), [None] * parts, fail
        self.weights = np.ones((parts, len(names))) / parts
        self.share = np.arange(1, len(names) + 1) / sum(range(1, len(names) + 1))
        self.calls, self.devices, self.log = 0, [], []

    def usable(self):
        return True

    def start(self, i, device):
        self.log.append(("start", i, device))

    def rest(self, i):
        self.log.append(("rest", i))

    def clean(self):
        self.log.append(("clean",))

    def apply(self, i, x, device):
        self.calls += 1
        self.devices.append(device)
        assert x.dtype == np.float32 and x.shape[0] == 2 and (x.shape[1] == self.segment or self.shorter)
        self.sizes = getattr(self, "sizes", []) + [x.shape[1]]
        bad = self.fail(self.calls, device)
        if bad == "nan":
            return np.full((len(self.names), 2, x.shape[1]), np.nan, np.float32)
        if bad:
            raise bad
        return self.share[:, None, None].astype(np.float32) * x[None]


class Separating(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.out = Path(self.dir.name) / "out"
        self.out.mkdir()
        self.said = []
        p = mock.patch.object(sep, "say", lambda **kw: self.said.append(kw))
        p.start()
        self.addCleanup(p.stop)

    def song(self, frames, sr, ch=2):
        t = np.arange(frames) / sr
        x = np.stack([0.4 * np.sin(2 * np.pi * 440 * t), 0.3 * np.sin(2 * np.pi * 1000 * t + 1)][:ch], 1).astype("<f4")
        p = Path(self.dir.name) / "in.f32"
        x.tofile(p)
        return p, x

    def run_it(self, frames=100000, sr=48000, ch=2, net=None, shifts=1, device="auto", model="htdemucs", x=None):
        p, y = self.song(frames, sr, ch)
        if x is not None:
            x.astype("<f4").tofile(p)
        net = net or Net()
        # The function that separates has its own default, which was bound before the test began.
        with mock.patch.object(sep.separate, "__defaults__", (sep.say,)):
            sep.main(str(p), ch, sr, model, device, shifts, str(self.out), net=net)
        return y, {k: np.fromfile(self.out / f"{k}.f32", "<f4").reshape(-1, 2) for k in net.names}, net

    def add_up(self, y, x, worst, edge=600):
        """All stems together are the song, and its mean once more for every stem but one."""
        self.same(sum(y.values()), x + (len(y) - 1) * x.mean(), worst, edge)

    def same(self, a, b, worst, edge=600):
        self.assertEqual(a.shape, b.shape)
        self.assertLess(np.abs(a[edge:-edge] - b[edge:-edge]).max(), worst)

    def test_stems_add_up_to_the_song_without_seams(self):
        for sr, frames in ((44100, 200000), (48000, 200001), (96000, 150000), (22050, 50000), (44100, 44100 * 3 // 4)):
            with self.subTest(sr=sr, frames=frames):
                x, y, net = self.run_it(frames, sr)
                self.add_up(y, x, 2e-4 if sr != 44100 else 1e-5, 3000)
                for k, share in zip(net.names, net.share):
                    self.same(y[k], (x - x.mean()) * share + x.mean(), 2e-4 if sr != 44100 else 1e-5, 3000)
                self.assertEqual(sorted(p.name for p in self.out.iterdir()), sorted(f"{k}.f32" for k in net.names))

    def test_nothing_is_kept_from_one_song_to_the_next(self):
        """Many songs in one process, also ones that end with an error. What Python holds afterwards must not grow with them, nor what it needs at most with their length."""
        def songs(n, frames=60000):
            for i in range(n):
                self.run_it(frames, net=Net())
                with self.assertRaises(BaseException):
                    self.run_it(frames, net=Net(fail=lambda k, device: ValueError("something else")))
                self.said.clear()
            gc.collect()

        songs(4)
        tracemalloc.start()
        self.addCleanup(tracemalloc.stop)
        songs(4)
        before, threads = tracemalloc.get_traced_memory()[0], threading.active_count()
        songs(12)
        self.assertLess(tracemalloc.get_traced_memory()[0] - before, 12 * 2000)
        self.assertEqual(threading.active_count(), threads)
        # A song that is eight times as long needs hardly more. It lies on the disk, and only its pieces come into memory.
        tops = []
        for frames in (400000, 3200000):
            p, _ = self.song(frames, 44100)
            _ = None
            tracemalloc.reset_peak()
            with mock.patch.object(sep.separate, "__defaults__", (sep.say,)):
                sep.main(str(p), 2, 44100, "htdemucs", "auto", 1, str(self.out), net=Net())
            tops.append(tracemalloc.get_traced_memory()[1])
        self.assertLess(tops[1], tops[0] * 1.5 + 8e6, tops)

    def test_the_size_of_the_pieces_does_not_matter(self):
        results = []
        for chunk in (4096, 65536, 1 << 20):
            with mock.patch.object(sep, "CHUNK", chunk):
                results.append(self.run_it(150003, 48000)[1]["vocals"])
        for r in results[1:]:
            self.assertLess(np.abs(r - results[0]).max(), 1e-6)

    def test_short_and_mono_recordings(self):
        for frames in (1, 2, 100, 5000):
            with self.subTest(frames=frames):
                x, y, _ = self.run_it(frames, 48000)
                self.assertEqual(y["bass"].shape, (frames, 2))
                self.assertTrue(np.isfinite(y["bass"]).all())
        x, y, _ = self.run_it(100000, 48000, ch=1)
        self.add_up(y, np.repeat(x, 2, 1), 2e-4)

    def test_several_passes_and_parts_change_nothing_here(self):
        x, y, net = self.run_it(150000, 44100, net=Net(parts=3), shifts=4)
        self.add_up(y, x, 1e-5)
        self.assertEqual([e[1] for e in net.log if e[0] == "start"], [0, 1, 2])
        self.assertEqual([e[1] for e in net.log if e[0] == "rest"], [0, 1, 2])

    def test_a_full_card_goes_on_with_the_processor(self):
        x, y, net = self.run_it(200000, 44100, net=Net(fail=lambda n, d: sep.Full("out of memory") if d == "cuda" and n >= 3 else None))
        self.add_up(y, x, 1e-5)
        self.assertEqual(net.devices[:4], ["cuda"] * 4)  # two that worked, one that did not, and one more try
        self.assertEqual(set(net.devices[4:]), {"cpu"})
        self.assertEqual(self.said[-1]["device"], "cpu")

    def test_a_card_that_was_full_for_a_moment_is_used_again(self):
        x, y, net = self.run_it(200000, 44100, net=Net(fail=lambda n, d: sep.Full("out of memory") if n == 2 else None))
        self.add_up(y, x, 1e-5)
        self.assertEqual(set(net.devices), {"cuda"})

    def test_a_small_card_works_in_shorter_pieces(self):
        """Only what fits: here nothing longer than a third of a piece does. No result is made on the processor."""
        net = Net(fail=lambda n, d: None)
        net.shorter = True
        whole = net.apply

        def apply(i, x, device):
            if x.shape[1] > net.segment // 3:
                raise sep.Full("out of memory")
            return whole(i, x, device)

        net.apply = apply
        x, y, _ = self.run_it(200001, 44100, net=net)
        self.add_up(y, x, 1e-5)
        self.assertEqual(set(net.devices), {"cuda"})
        self.assertEqual(set(net.sizes), {-(-net.segment // 4)})
        self.assertEqual([s["pieces"] for s in self.said if "pieces" in s], [2, 4])

    def test_a_card_that_is_too_small_for_anything_gives_way(self):
        net = Net(fail=lambda n, d: sep.Full("out of memory") if d == "cuda" else None)
        net.shorter = True
        x, y, _ = self.run_it(100000, 44100, net=net)
        self.add_up(y, x, 1e-5)
        self.assertEqual([s["pieces"] for s in self.said if "pieces" in s], [2, 4, 8])
        self.assertEqual(self.said[-1]["device"], "cpu")

    def test_the_graphics_part_of_a_mac_is_left_alone(self):
        """When it fails, PyTorch goes on with whatever is in the memory, and nobody is told. docs/SEPARATION-BENCHMARKS.md has the numbers."""
        there = lambda yes: types.SimpleNamespace(is_available=lambda: yes)  # noqa: E731
        for cuda, mps, card in ((False, True, ""), (True, False, "cuda"), (False, False, "")):
            with self.subTest(cuda=cuda, mps=mps):
                net = sep.Network.__new__(sep.Network)
                net.torch = types.SimpleNamespace(cuda=there(cuda), mps=there(mps), backends=types.SimpleNamespace(mps=there(mps)))
                self.assertEqual((net.card(), net.usable()), (card, bool(card)))

    def test_a_network_that_wants_the_song_as_it_is(self):
        """Without taking the mean out, all stems together are the song and nothing more."""
        net = Net(["vocals", "other"])
        net.levels, net.step = False, net.segment // 2
        x, y, _ = self.run_it(150000, 44100, net=net, model="mel_roformer")
        self.same(y["vocals"] + y["other"], x, 1e-5)
        self.same(y["vocals"], x / 3, 1e-5)

    def test_values_that_are_no_numbers(self):
        x, y, net = self.run_it(200000, 44100, net=Net(fail=lambda n, d: "nan" if d == "cuda" else None))
        self.add_up(y, x, 1e-5)
        with self.assertRaises(SystemExit):
            self.run_it(200000, 44100, net=Net(fail=lambda n, d: "nan"))
        self.assertEqual([p.name for p in self.out.iterdir() if p.suffix in (".tmp", ".part")], [])

    def test_a_damaged_sample_does_not_spread(self):
        _, x = self.song(100000, 44100)
        broken = x.copy()
        broken[50000] = np.nan
        broken[50001] = np.inf
        _, y, _ = self.run_it(100000, 44100, x=broken)
        s = sum(y.values())
        self.assertTrue(np.isfinite(s).all())
        self.assertLess(np.abs(s[:49000] - x[:49000])[600:].max(), 1e-3)

    def test_what_makes_no_sense_is_refused(self):
        for kw in ({"model": "../evil"}, {"sr": 1}, {"shifts": 0}, {"shifts": 1000}):
            with self.subTest(**kw), self.assertRaises(SystemExit):
                self.run_it(1000, **kw)
        p = Path(self.dir.name) / "odd.f32"
        for size in (0, 7):
            p.write_bytes(b"x" * size)
            with self.assertRaises(SystemExit):
                sep.main(str(p), 2, 48000, "htdemucs", "auto", 1, str(self.out), net=Net())
        with mock.patch.object(sep.shutil, "disk_usage", lambda p: mock.Mock(free=1000)), self.assertRaisesRegex(SystemExit, "not enough room"):
            self.run_it(1000)


def tensors(parts: dict, about: dict, change=lambda header: None) -> bytes:
    header, data = {"__metadata__": about}, b""
    for name, x in parts.items():
        header[name] = {"dtype": {"<f4": "F32", "<i8": "I64"}[x.dtype.str], "shape": list(x.shape), "data_offsets": [len(data), len(data) + x.nbytes]}
        data += x.tobytes()
    change(header)
    text = json.dumps(header).encode()
    return len(text).to_bytes(8, "little") + text + data


class Models(unittest.TestCase):
    """A model comes from the network, so it is looked at closely before it is used."""

    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.at = Path(self.dir.name) / "m.safetensors"

    def test_reads_what_is_in_a_file(self):
        x, y, z = np.arange(12, dtype="<f4").reshape(3, 4), np.array([7], dtype="<i8"), np.zeros((0, 3), "<f4")
        data = tensors({"a": x, "b": y, "none": z}, {"klass": "k"})
        self.at.write_bytes(data)
        got, about = sep.read_model(self.at, hashlib.sha256(data).hexdigest())
        np.testing.assert_array_equal(got["a"], x)
        np.testing.assert_array_equal(got["b"], y)
        self.assertEqual(got["none"].shape, (0, 3))
        self.assertEqual(about, {"klass": "k"})
        self.assertEqual(sep.arguments({"segment": {"_type": "fraction", "numerator": 39, "denominator": 5}, "l": [1, {"x": 2}]}), {"segment": Fraction(39, 5), "l": [1, {"x": 2}]})

    def test_refuses_what_cannot_be_right(self):
        x, y = np.arange(12, dtype="<f4"), np.arange(3, dtype="<f4")
        for change in (
            lambda h: h["a"].update(data_offsets=[0, 4000]),
            lambda h: h["a"].update(data_offsets=[-4, 44]),
            lambda h: h["a"].update(data_offsets=[40, 8]),
            lambda h: h["a"].update(data_offsets=[0, 48, 60]),
            lambda h: h["a"].update(data_offsets=[0.0, 48.0]),
            lambda h: h["a"].update(data_offsets="ab"),
            lambda h: h["a"].update(shape=[1 << 40]),
            lambda h: h["a"].update(shape=[1 << 32, 1 << 32]),  # 0, if somebody counted in 64 bits
            lambda h: h["a"].update(shape=[1 << 62, 1 << 62, 0], data_offsets=[0, 48]),
            lambda h: h["a"].update(shape=[-12]),
            lambda h: h["a"].update(shape=[-3, -4]),
            lambda h: h["a"].update(shape=[True, 12]),
            lambda h: h["a"].update(shape=12),
            lambda h: h["a"].update(shape=[1] * 9 + [12]),
            lambda h: h["a"].update(dtype="OBJECT"),
            lambda h: h["a"].update(dtype="BF16"),
            lambda h: h["a"].update(dtype=["F32"]),
            lambda h: h["a"].update(more=1),
            lambda h: h["a"].pop("shape"),
            lambda h: h.update(a=[1, 2]),
            lambda h: h["b"].update(data_offsets=[36, 48]),  # the last bytes of the other one
            lambda h: h["b"].update(data_offsets=[0, 12]),
            lambda h: h.pop("b"),  # bytes that nobody speaks of
            lambda h: (h.pop("a"), h["b"].update(data_offsets=[48, 60])),
            lambda h: h.update(__metadata__={"a": 1}),
            lambda h: h.update(__metadata__=[]),
            lambda h: h["a"].update(dtype="BOOL", shape=[48]),  # numbers that are neither yes nor no
        ):
            with self.assertRaises(ValueError):
                sep.read_tensors(tensors({"a": x, "b": y}, {}, change))
        def raw(text: bytes, rest=b""):
            return len(text).to_bytes(8, "little") + text + rest
        one = b'"a": {"dtype": "F32", "shape": [1], "data_offsets": [0, 4]}'
        self.assertEqual(sep.read_tensors(raw(b"{" + one + b"}   ", bytes(4)))[0]["a"].shape, (1,))
        for data in (b"", b"\x01", (1 << 60).to_bytes(8, "little") + b"{}", raw(b"no"), raw(b"[]"), raw(b"7 "), raw(b"\xff\xfe"), raw(b"{" + one + b"," + one + b"}", bytes(4)), raw(b'{"a":' + b"[" * 100000), raw(b"{" + one + b"}", bytes(3)), raw(b"{" + one + b"}", bytes(5)), raw(b"{" + one.replace(b"4]", b"1e999]") + b"}", bytes(4)), raw(b"{" + one.replace(b"4]", b"NaN]") + b"}", bytes(4)), raw(b" " * (1 << 22) + b"{}")):
            with self.assertRaises(ValueError):
                sep.read_tensors(data)

    def test_what_is_checked_is_what_is_used(self):
        data = tensors({"a": np.zeros(4, "<f4")}, {})
        self.at.write_bytes(data[:-1] + b"!")
        with self.assertRaisesRegex(ValueError, "changed"):
            sep.read_model(self.at, hashlib.sha256(data).hexdigest())

    def test_agrees_with_the_library_of_the_format(self):
        """Thousands of damaged files. What is read here, the library reads as well, and as the same numbers. Where only the library reads one, there is a reason."""
        try:
            import safetensors
            from safetensors.numpy import load
        except ImportError:
            if os.environ.get("YOSEGI_NEED_SAFETENSORS"):
                raise
            self.skipTest("safetensors is not installed. CI has it")
        r = np.random.default_rng(5)
        whole = tensors({"a": r.normal(size=(3, 4)).astype("<f4"), "b": np.arange(5, dtype="<i8"), "c": np.zeros((2, 0), "<f4")}, {"klass": "k"})
        head = 8 + int.from_bytes(whole[:8], "little")
        both = neither = stricter = 0
        for k in range(20000):
            d = bytearray(whole)
            for _ in range(int(r.integers(0, 3)) if k % 50 else 0):
                p = int(r.integers(0, head if r.random() < 0.95 else len(d)))
                kind = r.integers(0, 4)
                if kind == 0:
                    d[p] = int(r.integers(0, 256))
                elif kind == 1:
                    d[p] = ord("0123456789[]{},:\"-"[int(r.integers(0, 18))])
                elif kind == 2:
                    del d[p:p + int(r.integers(1, 9))]
                else:
                    d[p:p] = d[p:p + int(r.integers(1, 9))]
                if kind > 1 and r.random() < 0.8 and len(d) > 8:  # so that more than the first number is tried
                    d[:8] = max(0, head - 8 + len(d) - len(whole)).to_bytes(8, "little")
            try:
                mine = sep.read_tensors(d)[0]
            except ValueError:
                mine = None
            try:
                theirs = load(bytes(d))
            except (safetensors.SafetensorError, ValueError, KeyError, TypeError, OverflowError):
                theirs = None
            if mine is None:
                neither += theirs is None
                stricter += theirs is not None
                continue
            self.assertIsNotNone(theirs, bytes(d[8:head + 20]))
            both += 1
            self.assertEqual(set(mine), set(theirs))
            for n in mine:
                self.assertEqual((mine[n].dtype, mine[n].shape, mine[n].tobytes()), (theirs[n].dtype, theirs[n].shape, theirs[n].tobytes()))
        print(f"\n{both} read by both, {neither} by neither, {stricter} only by the library")
        self.assertGreater(both, 1000)
        self.assertGreater(neither, 5000)
        self.assertLess(stricter, 400)

    def test_only_one_kind_of_model_is_made(self):
        with mock.patch.dict(sys.modules, {"demucs": mock.MagicMock(), "demucs.htdemucs": mock.MagicMock()}):
            net = sep.Demucs.__new__(sep.Demucs)
            net.names, net.torch = sep.STEMS, mock.MagicMock()
            data = tensors({"a": np.zeros(1, "<f4")}, {"klass": "os.system", "args": "[]", "kwargs": "{}"})
            file = sep.File("m", "", len(data), hashlib.sha256(data).hexdigest())
            self.at.write_bytes(data)
            with self.assertRaisesRegex(SystemExit, "another kind"):
                net.make(self.at, file)
            self.at.write_bytes(data + b"!")
            with self.assertRaisesRegex(SystemExit, "has been changed"):
                net.make(self.at, file)

    def test_every_file_has_a_checksum_and_a_fixed_place(self):
        files = [f for m in sep.MODELS.values() for f in m.files]
        self.assertEqual(len({f.name for f in files}), len(files))  # they share a folder
        for f in files:
            with self.subTest(f.name):
                self.assertRegex(f.sha256, "^[0-9a-f]{64}$")
                self.assertGreater(f.size, 1 << 20)
                self.assertRegex(f.url, r"^https://(huggingface\.co/[^/]+/[^/]+/resolve/[0-9a-f]{40}/|github\.com/[^/]+/[^/]+/releases/download/v[^/]+/)[^/]+$")
                self.assertRegex(f.name, r"^[\w.-]+\.(safetensors|ckpt)$")

    def test_every_model_has_somebody_who_can_run_it(self):
        for key, m in sep.MODELS.items():
            with self.subTest(key):
                self.assertIn(m.network, sep.PROVIDERS)
                self.assertEqual(len(set(m.stems)), len(m.stems))
                self.assertTrue((m.network == "demucs") == (not m.build) == (m.segment == 0))

    def test_yosegi_has_the_same_list(self):
        """What people read about a model in the window is about the one that runs."""
        text = (Path(__file__).resolve().parents[2] / "src/core/Separate.cpp").read_text(encoding="utf-8")
        text = text[text.index("separationModels()"):text.index("separationModel (const String& key)")]
        listed = {m[1]: m[0] for m in re.finditer(r'\{ "(\w+)",.*', text)}
        self.assertEqual(list(listed), list(sep.MODELS))
        for key, m in sep.MODELS.items():
            with self.subTest(key):
                stems = re.search(r'\{ ((?:"\w+"(?:, )?)+) \}, \{', listed[key])[1]
                self.assertEqual(set(re.findall(r'"(\w+)"', stems)), set(m.stems))
                self.assertEqual([(n, int(b)) for n, b in re.findall(r'\{ "([\w.-]+\.\w+)", (\d+) \}', listed[key])], [(f.name, f.size) for f in m.files])
                self.assertEqual(int(re.search(r"/\* MB \*/ (\d+)", listed[key])[1]), m.memory)


class Networks(unittest.TestCase):
    """The networks with PyTorch itself, where it is installed: very small ones with random weights."""

    def setUp(self):
        try:
            import torch
        except ImportError:
            if os.environ.get("YOSEGI_NEED_TORCH"):
                raise
            self.skipTest("PyTorch is not installed. CI has it")
        self.torch = torch
        torch.manual_seed(3)
        self.n = sep.beside("networks")

    def small(self):
        n = self.n
        bands = [2] * 24 + [4] * 12 + [12] * 8 + [24] * 8 + [48] * 8 + [128, 129]
        sc = [(0.23, 1, 3), (0.37, 4, 4), (0.4, 16, 16)]
        return {"bs": (n.RoFormer(16, 2, bands, 4, 2, 2, 8), 4), "mel": (n.RoFormer(16, 2, 60, 1, 2, 2, 8, mask_depth=3), 1), "scnet": (n.SCNet([4, 8, 16], sc, [2, 1, 1], 4, 2), 4)}

    def test_every_length_comes_back(self):
        for name, (net, stems) in self.small().items():
            for n in (30000, 30001, 44100, 60637):
                with self.subTest(name, n=n), self.torch.inference_mode():
                    y = net.eval()(self.torch.randn(1, 2, n) * 0.1)
                    self.assertEqual(tuple(y.shape), (1, stems, 2, n))
                    self.assertTrue(bool(self.torch.isfinite(y).all()))

    def test_silence_stays_silence(self):
        for name, (net, _) in self.small().items():
            if name != "scnet":  # that one adds, and the others only take away
                with self.subTest(name), self.torch.inference_mode():
                    self.assertEqual(float(net.eval()(self.torch.zeros(1, 2, 30000)).abs().max()), 0)

    def test_the_bands_of_the_ear(self):
        """The first and last band of the published model have these sizes. They are the shapes of its weights."""
        counts = self.n.mel_bands(60, 44100, 2048).sum(1).tolist()
        self.assertEqual([4 * c * 2 for c in (counts[0], counts[1], counts[18], counts[59])], [56, 48, 72, 1040])

    def test_a_model_from_a_file(self):
        net = self.small()["mel"][0]
        with tempfile.TemporaryDirectory() as d:
            at = Path(d) / "m.ckpt"
            self.torch.save({"state": net.state_dict()}, at)
            build = {"dim": 16, "depth": 2, "bands": 60, "stems": 1, "factor": 2, "heads": 2, "dim_head": 8, "mask_depth": 3}
            file = sep.File("m.ckpt", "", 0, sep.sha256(at))
            with mock.patch.dict(sep.MODELS, {"m": sep.Model("roformer", ["vocals", "other"], [file], build, 30000)}), mock.patch.object(sep, "get", lambda m: [at]):
                one = sep.Published("m")
                x = np.random.default_rng(1).normal(0, 0.1, (2, 30000)).astype(np.float32)
                y = one.apply(0, x, "cpu")
                np.testing.assert_allclose(y.sum(0), x, atol=1e-6)  # what is left is everything else
                self.assertGreater(np.abs(y[0]).max(), 1e-4)
                at.write_bytes(at.read_bytes()[:-1] + b"!")
                with self.assertRaisesRegex(SystemExit, "has been changed"):
                    sep.Published("m")

                class Evil:
                    def __reduce__(self):
                        return os.system, ("exit 7",)

                self.torch.save({"state": Evil()}, at)
                with mock.patch.dict(sep.MODELS, {"m": sep.Model("roformer", ["vocals", "other"], [file._replace(sha256=sep.sha256(at))], build, 30000)}), self.assertRaises((SystemExit, Exception)) as e:
                    sep.Published("m")
                self.assertNotIsInstance(e.exception, AssertionError)


class Download(unittest.TestCase):
    """The parts of a download that go wrong, with a server of our own."""

    def setUp(self):
        self.data = bytes(range(256)) * 4000
        self.digest = hashlib.sha256(self.data).hexdigest()
        self.asked, self.cut, self.sent = [], 0, self.data
        test = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                a = int((self.headers.get("Range") or "bytes=0-")[6:].split("-")[0])
                test.asked.append(a)
                if a >= len(test.sent):
                    self.send_error(416)
                    return
                self.send_response(206 if a else 200)
                self.send_header("Content-Length", str(len(test.sent) - a))
                self.end_headers()
                body = test.sent[a:]
                if test.cut:  # the connection breaks
                    test.cut -= 1
                    self.wfile.write(body[: len(body) // 2])
                    self.connection.shutdown(socket.SHUT_RDWR)
                    return
                self.wfile.write(body)

            def log_message(self, *a):
                pass

        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.to = Path(self.dir.name) / "m.safetensors"
        p = mock.patch.object(sep.time, "sleep", lambda s: None)
        p.start()
        self.addCleanup(p.stop)

    def fetch(self, digest=None):
        sep.fetch(f"http://127.0.0.1:{self.server.server_port}/m", self.to, digest or self.digest)

    def test_arrives_whole(self):
        self.fetch()
        self.assertEqual(self.to.read_bytes(), self.data)
        self.assertEqual([p.name for p in self.to.parent.iterdir()], ["m.safetensors"])

    def test_goes_on_where_it_was_broken_off(self):
        self.cut = 2
        self.fetch()
        self.assertEqual(self.to.read_bytes(), self.data)
        self.assertEqual(len(self.asked), 3)
        self.assertTrue(0 == self.asked[0] < self.asked[1] < self.asked[2])

    def test_a_whole_file_that_never_got_its_name(self):
        self.to.with_suffix(".part").write_bytes(self.data)
        self.fetch()
        self.assertEqual(self.to.read_bytes(), self.data)

    def test_another_file_gets_no_name(self):
        self.sent = self.data[:-1] + b"!"
        with self.assertRaisesRegex(SystemExit, "not the model"):
            self.fetch()
        self.assertEqual(list(self.to.parent.iterdir()), [])

    def test_it_is_not_sent_on_to_an_open_address(self):
        """The checksum would notice another file, but nobody needs to see what is fetched, or to have a try at it."""
        ask = lambda come, go: sep.Closed().redirect_request(urllib.request.Request(come), None, 302, "Found", {}, go)
        self.assertEqual(ask("https://a.example/x", "https://b.example/y").full_url, "https://b.example/y")
        for go in ("http://b.example/y", "ftp://b.example/y"):
            with self.assertRaises(urllib.error.URLError):
                ask("https://a.example/x", go)

    def test_a_server_that_is_not_trusted(self):
        """Trying again does not help, and the connection is not what is wrong. tests/certificates.ps1 does this with real certificates."""
        def refused(message, code):
            e = ssl.SSLCertVerificationError(message)
            e.verify_message, e.verify_code = message, code
            return urllib.error.URLError(e)

        for error, why in ((refused("certificate has expired", 10), "certificate has expired"), (refused("Eine Zertifikatkette wurde zwar verarbeitet, endete jedoch mit einem Stammzertifikat.", -2146762487), "error 800B0109"),
                           (refused("", 0x800B0101), "error 800B0101"), (refused("प्रमाणपत्र", 0x800B0109), "error 800B0109")):
            with mock.patch.object(urllib.request.OpenerDirector, "open", side_effect=error) as asked, self.assertRaises(SystemExit) as e:
                sep.fetch("https://models.example/m", self.to, self.digest)
            said = str(e.exception)
            self.assertEqual(asked.call_count, 1)
            self.assertIn(f"does not trust the connection to models.example ({why})", said)
            self.assertNotIn("Check the connection", said)
            self.assertLess(len(said), 230)  # there is room for four lines in the window of the installer

    def test_the_system_decides_whom_to_trust(self):
        context = sep.trust()
        self.assertEqual(type(context).__module__.split(".")[-2:], ["truststore", "_api"])
        with mock.patch.dict(sys.modules, {"pip._vendor": None}):
            self.assertIsNone(sep.trust())  # a Python without pip decides by itself, and still looks at the certificate
            self.fetch()

    def test_no_answer(self):
        self.cut = 99
        with self.assertRaisesRegex(SystemExit, "could not be downloaded|not the model"):
            self.fetch()
        self.assertFalse(self.to.exists())


if __name__ == "__main__":
    unittest.main()
