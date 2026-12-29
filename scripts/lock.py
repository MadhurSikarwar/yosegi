"""Writes the lists of Python packages that separation needs, each with its version and the SHA-256 of its files, and a list
of everything that Yosegi is made of and uses (docs/sbom.cdx.json, CycloneDX).

Usage: python scripts/lock.py [--check]
Reads only the listings of pypi.org and download.pytorch.org. To move to other versions, change PACKAGES, run this, install
with helper/setup.ps1, and separate a song. With --check nothing is written. The versions are compared
with the known problems on osv.dev and nvd.nist.gov, and it ends with 1 if there are any.
"""
import http.client
import json
import re
import ssl
import subprocess
import sys
import time
import urllib.request
import uuid
from pathlib import Path

# The Python that separation runs in, as its makers put it on nuget.org, with the SHA-512 that nuget.org states.
PYTHON, PYTHON_BYTES = "3.13.17", 14826465
PYTHON_SHA = "0e667928bb4f19573c6cd88f65133b2e07b243a5c716f335b56aa66bb9ec6f82328256d22c3a29e23a0276ac5c6a6d786211feab524890ad1e56629196c6b29c"
PYTHONS = ("cp313",)
# For Linux and macOS, from github.com/astral-sh/python-build-standalone: a folder with the same Python, and the SHA-256 that GitHub states.
PYTHON_ELSEWHERE, PYTHON_RELEASE = "3.13.18", "20261215"
PYTHON_FILES = {
    "x86_64-unknown-linux-gnu": (31647691, "ff74eb4cbfedf13968cb04545b4626bbcd1c05bf976f7dbaa625cb5143ef44b7"),
    "aarch64-unknown-linux-gnu": (27388148, "6ba18019c976442543df14609e3c8d32943a85dff417900cea3fc9290a61748d"),
    "aarch64-apple-darwin": (22986874, "d48c41b0e03bb060c3a87e18b00e4b1947671fb0286fa6c9066e1637f40c82c8"),
}
# What PyTorch brings along for NVIDIA cards on Windows, and takes from packages of their own on Linux. The versions are those that torch and cuda-toolkit 12.6.3 name.
CUDA = {
    "cuda-bindings": "12.9.9", "cuda-pathfinder": "1.10.2", "nvidia-cublas-cu12": "12.6.4.1", "nvidia-cuda-cupti-cu12": "12.6.80", "nvidia-cuda-nvrtc-cu12": "12.6.85", "nvidia-cuda-runtime-cu12": "12.6.77",
    "nvidia-cudnn-cu12": "9.10.2.21", "nvidia-cufft-cu12": "11.3.0.4", "nvidia-cufile-cu12": "1.11.1.6", "nvidia-curand-cu12": "10.3.7.77", "nvidia-cusolver-cu12": "11.7.1.2", "nvidia-cusparse-cu12": "12.5.4.2",
    "nvidia-cusparselt-cu12": "0.7.1", "nvidia-nccl-cu12": "2.29.3", "nvidia-nvjitlink-cu12": "12.6.85", "nvidia-nvshmem-cu12": "3.4.5", "nvidia-nvtx-cu12": "12.6.77", "triton": "3.8.0",
}
# The lists of PyTorch: for whom, from which index, and how the version is called there.
KINDS = {"cpu": ("cpu", "+cpu", ("win_amd64", "x86_64", "aarch64")), "cu126": ("cu126", "+cu126", ("win_amd64",)), "cu126-linux": ("cu126", "+cu126", ("x86_64",)), "mac": ("cpu", "", ("arm64",))}
ONLY_WINDOWS = {"msvc-runtime"}
TORCH = {"torch": "2.14.1"}
INDEX = {"cpu": "https://download.pytorch.org/whl/cpu", "cu126": "https://download.pytorch.org/whl/cu126"}
# Demucs itself asks for more, to read and write files, to show progress and to download models. The helper does that on its own, so they are left out.
PACKAGES = {
    "demucs": "4.1.0", "einops": "0.8.2", "julius": "0.2.8", "numpy": "2.4.2", "soxr": "1.2.0",
    "filelock": "4.7.0", "fsspec": "2026.9.0", "jinja2": "3.1.6", "markupsafe": "3.0.4", "mpmath": "1.3.0", "networkx": "3.6.1", "setuptools": "84.2.1",
    "sympy": "1.14.0", "typing-extensions": "4.16.0",
    "msvc-runtime": "14.51.36231",  # msvcp140.dll, which PyTorch needs and a new Windows does not have
}
# As PyPI states them for these versions. Whoever moves a version looks at its licence again.
LICENCES = {
    "demucs": "MIT", "einops": "MIT", "julius": "MIT", "numpy": "BSD-3-Clause AND 0BSD AND MIT AND Zlib AND CC0-1.0", "soxr": "LGPL-2.1-or-later", "filelock": "MIT", "fsspec": "BSD-3-Clause", "jinja2": "BSD-3-Clause",
    "markupsafe": "BSD-3-Clause", "mpmath": "BSD-3-Clause", "networkx": "BSD-3-Clause", "setuptools": "MIT", "sympy": "BSD-3-Clause", "typing-extensions": "PSF-2.0", "msvc-runtime": "Terms of Microsoft for the Visual C++ runtime",
    **{n: "Terms of NVIDIA" for n in CUDA if n.startswith("nvidia-")}, "cuda-bindings": "Apache-2.0", "cuda-pathfinder": "Apache-2.0", "triton": "MIT",
    "torch": "Apache-2.0 AND Apache-2.0 WITH LLVM-exception AND BSD-2-Clause AND BSD-3-Clause AND BSL-1.0 AND MIT",
}
# What JUCE brings along and what ends up in Yosegi.exe, with the names, versions and licences of JUCE's own list (JUCE.spdx.json). Of two licences, the one that Yosegi uses.
WITH_JUCE = [
    ("ASIO SDK", "2.3", "GPL-3.0-only"), ("VST3 SDK", "3.8.0", "MIT"), ("pslextensions", "", "Public domain"), ("FLAC", "1.5.0", "BSD-3-Clause"), ("libogg", "1.3.6", "BSD-3-Clause"), ("libvorbis", "1.3.7", "BSD-3-Clause"),
    ("Opus", "1.6.1", "BSD-3-Clause"), ("opusfile", "0.12-59-g6dfd29e", "BSD-3-Clause"), ("libopusenc", "0.3", "BSD-3-Clause"), ("zlib", "1.3.2", "Zlib"), ("libpng", "1.6.58", "libpng-2.0"), ("jpeglib", "10.0", "IJG"),
    ("libwebp", "1.6.0", "BSD-3-Clause"), ("LunaSVG", "3.5.0", "MIT"), ("PlutoVG", "1.3.2", "MIT"), ("HarfBuzz", "15.0.0", "MIT-Modern-Variant"), ("SheenBidi", "2.9.0", "Apache-2.0"),
    ("Chromium cubic_bezier", "3e1a26c44c024d97dc9a4c09bbc6a2365398ca2c", "BSD-3-Clause"),
]
EXPLAINED = {"CVE-2026-3087"}  # advisories that do not matter here. Each has its reason in docs/HARDENING.md
# FFmpeg's filters are only reached through the chains that Yosegi writes itself, never through a file. A problem in any other filter does not matter here.
FFMPEG, FFMPEG_SHA, FFMPEG_BYTES = "9.1", "f9a83be8f97b8989a223a15e4af234accd0842bacf7c126af5a3aae759785e48", 264268459
FILTERS = {"af_aresample", "af_aformat", "af_pan", "af_volume", "af_astats", "f_ebur128", "vf_scale", "vf_pad", "vf_aspect", "vf_format"}
HELPER = Path(__file__).resolve().parents[1] / "helper"


def get(url: str, data: bytes | None = None) -> str:
    q = urllib.request.Request(url, data=data, headers={"User-Agent": "lock-script", "Content-Type": "application/json"})
    for attempt in range(6):
        try:
            with urllib.request.urlopen(q, timeout=60) as r:
                return r.read().decode()
        except (OSError, http.client.HTTPException) as e:  # the second one is an answer that breaks off in the middle
            if data is None and isinstance(getattr(e, "reason", None), ssl.SSLCertVerificationError):
                # An old certificate in the store of Windows confuses Python. curl asks Windows itself, which knows better.
                r = subprocess.run(["curl", "-sSf", "--proto", "=https", "-m", "60", url], capture_output=True)
                if r.returncode == 0:
                    return r.stdout.decode()
            if getattr(e, "code", 500) < 500 or attempt == 5:
                raise
            time.sleep(1 + attempt)
    raise AssertionError


def fits(name: str, wanted: tuple[str, ...] = ("win_amd64", "x86_64", "aarch64", "arm64")) -> bool:
    """A wheel for a Python that the setup uses, on 64-bit Windows, on Linux, or on a Mac with an Apple processor."""
    if not name.endswith(".whl"):
        return False
    python, abi, platform = name[:-4].split("-")[-3:]
    if platform != "any":
        kind = "win_amd64" if platform == "win_amd64" else next((m for m in ("x86_64", "aarch64") if platform.startswith("manylinux") and platform.endswith(m)), "arm64" if re.fullmatch(r"macosx_\d+_\d+_(arm64|universal2)", platform) else "")
        if kind not in wanted:
            return False
    if "abi3" in abi or python.startswith("py"):
        return not python.startswith("py2-")
    return any(p in python.split(".") for p in PYTHONS) and not abi.endswith("t")


def from_pypi(name: str, version: str, wanted: tuple[str, ...] = ("win_amd64", "x86_64", "aarch64", "arm64")) -> list[str]:
    """Wheels only. A package that comes as source would run its own program while it is installed."""
    good = [f for f in json.loads(get(f"https://pypi.org/pypi/{name}/{version}/json"))["urls"] if fits(f["filename"], wanted) and not f.get("yanked")]
    if not good:
        raise SystemExit(f"No wheel of {name} {version} fits")
    return sorted(f["digests"]["sha256"] for f in good)


def from_pytorch(kind: str, name: str, version: str) -> list[str]:
    index, local, wanted = KINDS[kind]
    page = get(f"{INDEX[index]}/{name}/")
    found = {}
    for link, digest in re.findall(r'href="([^"#]+)#sha256=([0-9a-f]{64})"', page):
        f = link.rsplit("/", 1)[-1].replace("%2B", "+")
        if f.startswith(f"{name}-{version}{local}-") and fits(f, wanted):
            found[f] = digest
    if len(found) != len(PYTHONS) * len(wanted):
        raise SystemExit(f"{name} {version}{local} for {kind}: {sorted(found)}")
    return sorted(found.values())


def entry(name: str, version: str, digests: list[str]) -> str:
    where = ' ; sys_platform == "win32"' if name in ONLY_WINDOWS else ""
    return f"{name}=={version}{where}" + "".join(f" \\\n    --hash=sha256:{d}" for d in digests) + "\n"


def under(licence: str) -> list[dict]:
    """How CycloneDX wants it: a name of the SPDX list, several of them, or words."""
    return [{"expression": licence}] if " AND " in licence or " WITH " in licence else [{"license": {"name" if " " in licence else "id": licence}}]


def sbom(digests: dict[str, list[str]]) -> dict:
    """The parts of the program, and what it installs or starts."""
    root = HELPER.parent
    cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
    juce, commit = re.search(r"JUCE_VERSION ([\d.]+)", cmake)[1], re.search(r"GIT_TAG ([0-9a-f]{40})", cmake)[1]
    version = re.search(r"project\(Yosegi VERSION ([\d.]+)", cmake)[1]
    weights = dict(re.findall(r'"([\w.-]+)"(?:, "[^"]+")?,\s+\d+, "([0-9a-f]{64})"', (HELPER / "separate.py").read_text(encoding="utf-8")))
    parts = [
        {"type": "library", "name": "JUCE", "version": juce, "purl": f"pkg:github/juce-framework/JUCE@{commit}", "scope": "required", "licenses": under("AGPL-3.0-only"), "description": "Compiled in"},
        *({"type": "library", "name": n, **({"version": v} if v else {}), "scope": "required", "licenses": under(k), "description": "Compiled in, comes with JUCE"} for n, v, k in WITH_JUCE),
        {"type": "file", "name": "IBM Plex Sans Condensed", "scope": "required", "licenses": under("OFL-1.1"), "description": "Compiled in"},
        {"type": "application", "name": "FFmpeg", "version": FFMPEG, "scope": "optional", "licenses": under("GPL-3.0-or-later"), "description": "A program of its own, in the build of gyan.dev. The setup installs exactly this one. Another one that is there already is used if it can do the same", "hashes": [{"alg": "SHA-256", "content": FFMPEG_SHA}]},
    ]
    parts.append({"type": "application", "name": "Python", "version": PYTHON, "purl": f"pkg:nuget/python@{PYTHON}", "scope": "optional", "licenses": under("PSF-2.0"), "description": "A program of its own, which only separation uses", "hashes": [{"alg": "SHA-512", "content": PYTHON_SHA}]})
    for n, (_, digest) in PYTHON_FILES.items():
        parts.append({"type": "application", "name": f"Python for {n}", "version": PYTHON_ELSEWHERE, "purl": f"pkg:github/astral-sh/python-build-standalone@{PYTHON_RELEASE}", "scope": "optional", "licenses": under("PSF-2.0"), "description": "A program of its own, which only separation uses", "hashes": [{"alg": "SHA-256", "content": digest}]})
    for n, v in {**PACKAGES, **TORCH, **CUDA}.items():
        parts.append({"type": "library", "name": n, "version": v, "purl": f"pkg:pypi/{n}@{v}", "scope": "optional", "licenses": under(LICENCES[n]), "properties": [{"name": "yosegi:sha256", "value": d} for d in digests[n]]})
    for n, d in sorted(weights.items()):
        parts.append({"type": "machine-learning-model", "name": n if "." in n else f"demucs {n}", "scope": "optional", "licenses": under("MIT" if "." in n else "Not settled by its makers, see docs/THIRD-PARTY.md"), "hashes": [{"alg": "SHA-256", "content": d}]})
    about = {"component": {"type": "application", "name": "Yosegi", "version": version, "licenses": under("AGPL-3.0-only"), "copyright": "Copyright (C) 2026 Madhur Sikarwar"}}
    # GitHub attests only a list with a number of its own. The same list always gets the same one.
    number_ = uuid.uuid5(uuid.NAMESPACE_URL, "https://github.com/MadhurSikarwar/yosegi " + json.dumps([about, parts], sort_keys=True))
    return {"bomFormat": "CycloneDX", "specVersion": "1.6", "serialNumber": f"urn:uuid:{number_}", "version": 1, "metadata": about, "components": parts}


def number(v: str) -> list[int]:
    return [int(x) for x in re.findall(r"\d+", v)][:4]


def at_nvd(vendor: str, product: str, version: str) -> list[tuple[str, str]]:
    """What the National Vulnerability Database says about exactly this version. It has no better question than the name, so the ranges are compared here."""
    me, found, start = number(version), {}, 0
    while True:
        d = json.loads(get(f"https://services.nvd.nist.gov/rest/json/cves/2.0?virtualMatchString=cpe:2.3:a:{vendor}:{product}&resultsPerPage=2000&startIndex={start}"))
        for c in (v["cve"] for v in d["vulnerabilities"]):
            for m in (m for cfg in c.get("configurations", []) for n in cfg["nodes"] for m in n["cpeMatch"]):
                p = m["criteria"].split(":")
                low, above, below, high = (m.get(k) for k in ("versionStartIncluding", "versionStartExcluding", "versionEndExcluding", "versionEndIncluding"))
                if not m["vulnerable"] or p[4] != product or c.get("vulnStatus") == "Rejected":
                    continue
                if p[5] not in ("*", "-"):
                    hit = number(p[5]) == me
                elif not (low or above or below or high) or re.match(r"20\d\d-", below or high or ""):
                    continue  # without a version, or up to a day: these are old, or about a state between two versions
                else:
                    hit = not (low and me < number(low) or above and me <= number(above) or below and me >= number(below) or high and me > number(high))
                if hit:
                    found[c["id"]] = c["descriptions"][0]["value"].replace("\n", " ")
        start += len(d["vulnerabilities"])
        if start >= d["totalResults"]:
            return sorted(found.items())


def programs() -> int:
    """Known problems of what is not a Python package."""
    cmake = (HELPER.parent / "CMakeLists.txt").read_text(encoding="utf-8")
    juce = re.search(r"JUCE_VERSION ([\d.]+)", cmake)[1]
    if f"$version = '{FFMPEG}'; $sha = '{FFMPEG_SHA}'; $bytes = {FFMPEG_BYTES}\n" not in (HELPER / "setup.ps1").read_text(encoding="utf-8"):
        raise SystemExit("helper/setup.ps1 installs another FFmpeg than the one in scripts/lock.py")
    if f"$pyVersion = '{PYTHON}'; $pySha = '{PYTHON_SHA}'; $pyBytes = {PYTHON_BYTES}\n" not in (HELPER / "setup.ps1").read_text(encoding="utf-8"):
        raise SystemExit("helper/setup.ps1 installs another Python than the one in scripts/lock.py")
    script = (HELPER / "setup.sh").read_text(encoding="utf-8")
    if f"version={PYTHON_ELSEWHERE}; release={PYTHON_RELEASE};" not in script or any(f"name={n}; bytes={size}; sha={digest};" not in script for n, (size, digest) in PYTHON_FILES.items()):
        raise SystemExit("helper/setup.sh installs another Python than the one in scripts/lock.py")
    bad = 0
    for vendor, product, version in (("ffmpeg", "ffmpeg", FFMPEG), ("juce", "juce", juce), ("python", "python", PYTHON), ("python", "python", PYTHON_ELSEWHERE)):
        try:
            all_ = at_nvd(vendor, product, version)
        except (OSError, ValueError, KeyError) as e:
            print(f"::warning::The National Vulnerability Database gave no answer about {product}, so it was not compared: {e}")
            continue
        other = [i for i, t in all_ if (f := re.search(r"libavfilter/(\w+)\.c", t)) and f[1] not in FILTERS and (re.match(r"(af|vf|avf|vaf|f|src|asrc|vsrc|avsrc)_", f[1]) or f[1] == "textutils")]
        rest = [(i, t) for i, t in all_ if i not in other and i not in EXPLAINED]
        print(f"{product} {version}: {len(all_)} known problems, {len(other)} of them in filters that Yosegi does not use")
        for i, t in rest:
            bad += 1
            print(f"{product} {version}: {i} {t[:200]}")
    return bad


def main() -> None:
    if "--check" in sys.argv:
        bad = 0
        for name, version in {**PACKAGES, **TORCH, **CUDA}.items():
            r = json.loads(get("https://api.osv.dev/v1/query", json.dumps({"version": version, "package": {"name": name, "ecosystem": "PyPI"}}).encode()))
            for v in r.get("vulns", []):
                if v["id"] in EXPLAINED:
                    continue
                bad += 1
                fixed = sorted({e["fixed"] for a in v.get("affected", []) for g in a.get("ranges", []) for e in g.get("events", []) if "fixed" in e})
                print(f"{name} {version}: {v['id']} {', '.join(v.get('aliases', []))} {v.get('summary', '')} (fixed in {', '.join(fixed) or 'none'})")
        bad += programs()
        print(f"{bad} known problems that docs/HARDENING.md does not explain")
        raise SystemExit(1 if bad else 0)
    head = "# Made by scripts/lock.py. Every file is checked against its SHA-256 before it is installed.\n"
    digests = {n: from_pypi(n, v) for n, v in PACKAGES.items()}
    pypi = {n: entry(n, v, digests[n]) for n, v in PACKAGES.items()}
    (HELPER / "requirements.txt").write_text(head + "".join(pypi.values()), newline="\n")
    for kind in KINDS:
        text = ""
        for n, v in TORCH.items():
            found = from_pytorch(kind, n, v)
            digests[n] = digests.get(n, []) + found
            text += entry(n, v + KINDS[kind][1], found)
        if kind == "cu126-linux":
            for n, v in CUDA.items():
                digests[n] = from_pypi(n, v, ("x86_64",))
                text += entry(n, v, digests[n])
        (HELPER / f"requirements-{kind}.txt").write_text(head + text, newline="\n")
    (HELPER.parent / "docs" / "sbom.cdx.json").write_text(json.dumps(sbom(digests), indent=1) + "\n", newline="\n")
    print("Written")


if __name__ == "__main__":
    main()
