# What Yosegi is made of, and how it gets here

The complete list, with every version, licence and checksum, is [sbom.cdx.json](sbom.cdx.json) (CycloneDX). `scripts/lock.py` writes it, so nobody keeps it by hand. [THIRD-PARTY.md](THIRD-PARTY.md) says who made what, under which terms, and what may be passed on. This page says how it is kept in order.

## Three kinds

| | What | Fixed by | Passed on by Yosegi |
|---|---|---|---|
| **Compiled in** | JUCE 9.0.7 with the parts that it brings (VST3, ASIO, FLAC, Vorbis, Opus, zlib, libpng and others), the typeface | The commit of JUCE in `CMakeLists.txt`. A tag could be moved, a commit cannot | Yes, in the program |
| **Beside the program** | FFmpeg 9.1. On Linux with LAME, Opus, x264 and soxr, built by `scripts/ffmpeg.sh` from the unchanged sources | SHA-256 of each source, and of the finished archive on Windows | Linux: yes, **with its sources**, `ffmpeg-sources.tar`. Windows: no, the installer fetches it from its maker |
| **Only if wanted** | Python 3.13, PyTorch 2.14.1, Demucs, NumPy, soxr and what they need, and the models | SHA-256 of every file (SHA-512 for Python on Windows) in `helper/requirements*.txt`, `helper/setup.*` and `helper/separate.py` | No. They come from their makers |

Yosegi needs no other library to be installed, but for what every Linux desktop has. It asks for two more only when they are there: `libjack` for JACK, and `libdbus` to have the sound go first.

## What installing them does, and what it refuses

Tested in `tests/helper/test_setup.py`, and for real on clean computers in CI (`tests/separation.ps1`, `tests/packages.sh`):

- **The right file or none.** `pip` runs with `--require-hashes --only-binary :all: --no-deps`. It takes only what is in the lists, and nothing that would run a program of its own while it is installed.
- **Over https, with certificates checked**, also after being sent on to another address.
- **A connection that breaks off** goes on from where it was, also the next day.
- **What works stays.** Everything is put together beside its place, tried out, and only then exchanged. If that fails, the old one goes back.
- **Two at once** wait for each other. A lock that a crashed one left behind is noticed.
- **Archives** are unpacked only after their checksum was right, into a folder that was just made for it.
- **A disk that is too full** is said before, and not after two gigabytes.

## When a fault becomes known in one of them

Every Monday, and for every push, CI compares all versions with osv.dev and the National Vulnerability Database (`scripts/lock.py --check`) and fails when there is something new. Then somebody looks whether it matters here, moves the version, runs all tests and makes a release. Yosegi changes nothing by itself on anybody's computer, but says when the FFmpeg or PyTorch that it uses has faults that are known.

One entry is explained and left: CVE-2026-3087 of Python, in a function that is never called ([HARDENING.md](HARDENING.md)).

## Tools that build it

| | |
|---|---|
| Windows | Visual Studio 2022 Build Tools, on `windows-2022` of GitHub. Which version it was stands in `YosegiSetup.provenance.json` |
| Linux | GCC 12 on Ubuntu 22.04, so that the packages run on everything newer |
| Actions on GitHub | Each fixed to a commit, not to a tag. They may only read, but for the two steps that attest and make the draft |

## If the licence were ever to change

Yosegi is under the AGPL-3.0-only, and nothing here plans otherwise. For a version under other terms the owner would need: a commercial licence for JUCE, Steinberg's agreement for ASIO (the VST3 SDK is under MIT by now), another way with x264 and with an FFmpeg under the GPL, and an answer about the models of Demucs, whose licence their maker calls unclear. The four newer models are MIT. None of these licences was bought or agreed to, and this is no legal advice.
