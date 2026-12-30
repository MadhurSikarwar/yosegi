"""Writes the download buttons at the top of README.md, and makes sure that each of them gives people the right file.

Usage: python scripts/downloads.py WHAT
  check                             the README says what this script writes, and nothing else links to a file of a release. Needs no network
  files FOLDER [--preview FILE]     a release that is not published yet: every button has its file in the folder, with a checksum that fits. Writes what the README will look like
        [--uploaded LIST]           also compares with what GitHub says that it has taken (gh release view --json assets)
  update                            looks for the newest release that everybody can see, downloads its files like anybody would, compares them, and writes the README
  compare                           the same without writing. Fails if the README says something else

A button is there only for a file that everybody can download. Without such a release there are none, and the README says so.
What the buttons say stands in the README itself, in a comment that GitHub does not show. .github/workflows/downloads.yml runs this when a release is published, withdrawn or deleted.
"""
import argparse
import hashlib
import json
import os
import re
import ssl
import struct
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REPO = "MadhurSikarwar/yosegi"
SITE, API = f"https://github.com/{REPO}", f"https://api.github.com/repos/{REPO}"
BEGIN, END = "<!-- downloads:begin ", "<!-- downloads:end -->"
WITHDRAWN = {"0.1.0"}  # its installer takes libraries from the folder that it lies in, see docs/SECURITY-ARCHITECTURE.md
PATIENCE = 20  # seconds between two tries. A file can take a moment to be there for everybody


@dataclass(frozen=True)
class Button:
    file: str  # the name that scripts/package.ps1 and scripts/package-linux.sh give it
    picture: str
    alt: str
    runs_on: str
    steps: str  # what its instructions are headed with, and then the instructions. {sha256} and {url} are filled in


BUTTONS = (
    Button("YosegiSetup.exe", "docs/images/download-windows.svg", "Download for Windows (.exe)", "Windows 10 and 11", """How to install on Windows

1. Click **Download for Windows**. If the browser says that the file is not often downloaded, choose **Keep**.
2. Make sure that it is the right file. Open PowerShell and run this:

   ```powershell
   Get-FileHash ~\\Downloads\\YosegiSetup.exe
   ```

   It has to answer with `{sha256}`, in large or small letters. If it does not, delete the file.
3. Open the file.{warning}
4. Choose **Install**, and wait for **Yosegi is ready**. It needs no administrator rights."""),
    Button("Yosegi-Linux.AppImage", "docs/images/download-linux.svg", "Download for Linux (.AppImage)", "Every other Linux, such as Fedora", """How to install on Linux with the AppImage

1. Click **Download for Linux**. There is nothing to install: the file is the program.
2. Right-click it, choose **Properties**, and allow it to run as a program.
3. Double-click it. If nothing happens, open a terminal and run this:

   ```bash
   cd ~/Downloads && chmod +x Yosegi-Linux.AppImage && ./Yosegi-Linux.AppImage --appimage-extract-and-run
   ```

To remove Yosegi, delete the file."""),
    Button("Yosegi-Linux.deb", "docs/images/download-debian.svg", "Download for Debian, Ubuntu and Mint (.deb)", "Debian, Ubuntu and Linux Mint", """How to install on Debian, Ubuntu and Linux Mint

1. Click **Download for Debian / Ubuntu / Mint**.
2. Double-click the file and choose **Install**. If nothing happens, open a terminal and run this:

   ```bash
   sudo apt install ~/Downloads/Yosegi-Linux.deb
   ```

3. Yosegi is in the menu with your other programs.

It was tried on Ubuntu 24.04 and 26.04, Debian 12 and 13, and Linux Mint 22. To remove Yosegi, run `sudo apt remove yosegi`."""),
)


class Wrong(Exception):
    """What is not as it has to be, in words for whoever reads the log."""


def link(version: str, file: str) -> str:
    return f"{SITE}/releases/download/v{version}/{file}"


def size(n: int) -> str:
    return f"{n / 1e6:.0f} MB" if n >= 100e6 else f"{n / 1e6:.1f} MB"


def section(state: dict) -> str:
    """The part of the README between the two marks. The same state always gives the same text."""
    out = [f"{BEGIN}{json.dumps(state, sort_keys=True)} -->", "<!-- Written by scripts/downloads.py. Whatever is changed here by hand gets lost. -->", "", '<h2 align="center">Download</h2>', ""]
    have = [b for b in BUTTONS if b.file in state.get("files", {})]
    if not have:
        out += ['<p align="center"><b>Yosegi has not been released yet.</b><br>The download buttons for Windows and Linux appear here as soon as everybody can use them.</p>', "", END]
        return "\n".join(out)
    v, files = state["version"], state["files"]
    beta = " Beta" if v.startswith("0.") else ""
    out += ['<p align="center">', *(f'<a href="{link(v, b.file)}"><img src="{b.picture}" width="250" alt="{b.alt}"></a>' for b in have), "</p>", ""]
    out += [f'<p align="center"><b>Yosegi {v}{beta}</b>, for 64 bit computers with an Intel or AMD processor (x86_64). <a href="{SITE}/releases/tag/v{v}">Release notes</a></p>', ""]
    out += ['<div align="center">', "", "| For | File | Size | Checksum |", "|---|---|---|---|"]
    out += [f"| {b.runs_on} | `{b.file}` | {size(files[b.file]['size'])} | [SHA-256]({link(v, b.file)}.sha256) |" for b in have]
    out += ["", "</div>", ""]
    windows = have[0].file == "YosegiSetup.exe"
    unsigned = windows and not state["signed"]
    if unsigned:
        out += ["> [!IMPORTANT]", '> **The installer for Windows is not signed yet**, so Windows says "Windows protected your PC" and names an unknown publisher. Check the file as described below before you open it. Leave Windows Defender on: nothing here needs it to be switched off.', ""]
    ffmpeg = ["The installer for Windows fetches FFmpeg (264 MB), which Yosegi needs to open and save files."] if windows else []
    if len(have) > windows:
        ffmpeg += ["The files for Linux have FFmpeg inside."]
    out += [f"**What is downloaded separately.** {' '.join(ffmpeg)} Taking songs apart into voice, drums, bass and the rest is optional: its AI models (42 to 913 MB each) and the tools for them (400 MB, or about 3 GB with an NVIDIA card) come only if you ask for them.", ""]
    for b in have:
        title, text = b.steps.split("\n\n", 1)
        warning = " When Windows says that it protected your PC, choose **More info**, then **Run anyway**." if unsigned else ""
        out += [f"<details>\n<summary><b>{title}</b></summary>", "", text.replace("{sha256}", files[b.file]["sha256"]).replace("{warning}", warning), "", "</details>", ""]
    return "\n".join([*out, END])


def split(text: str) -> tuple[str, str, str]:
    if text.count(BEGIN) != 1 or text.count(END) != 1 or text.index(BEGIN) > text.index(END):
        raise Wrong("README.md has to have the two marks of the downloads once each, in the right order")
    a, b = text.index(BEGIN), text.index(END) + len(END)
    return text[:a], text[a:b], text[b:]


def state_of(part: str) -> dict:
    try:
        return json.loads(part[len(BEGIN) : part.index(" -->")])
    except ValueError as e:
        raise Wrong(f"The comment above the downloads cannot be read: {e}") from e


def is_signed(program: bytes) -> bool:
    """Whether a program for Windows carries a signature. Whether that is a good one is for scripts/verify.ps1 to say."""
    head = struct.unpack_from("<I", program, 0x3C)[0]
    wide = struct.unpack_from("<H", program, head + 24)[0] == 0x20B
    return struct.unpack_from("<I", program, head + 24 + (112 if wide else 96) + 36)[0] > 0


def look_at(folder: Path, version: str) -> dict:
    """The state of a release whose files lie in a folder. Files without a button do not matter here."""
    state: dict = {"version": version, "signed": False, "files": {}}
    for b in BUTTONS:
        f, beside = folder / b.file, folder / f"{b.file}.sha256"
        if not f.exists():
            continue
        data = f.read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        if not beside.exists():
            raise Wrong(f"{b.file} has no {beside.name}")
        if beside.read_text(encoding="ascii").split() != [digest, b.file]:
            raise Wrong(f"{beside.name} is about another file")
        if b.file.endswith(".exe"):
            if data[:2] != b"MZ":
                raise Wrong(f"{b.file} is no program for Windows")
            state["signed"] = is_signed(data)
        state["files"][b.file] = {"size": len(data), "sha256": digest}
    return state


def ask(url: str, *, api: bool = False, tries: int = 6) -> bytes:
    """Gets something like anybody would, without being logged in. Only the list of releases may be asked for with a token, because GitHub answers few questions otherwise."""
    r = urllib.request.Request(url, headers={"User-Agent": "yosegi-downloads"})
    if api and os.environ.get("GH_TOKEN"):
        r.add_unredirected_header("Authorization", f"Bearer {os.environ['GH_TOKEN']}")
    for i in range(tries):
        try:
            with urllib.request.urlopen(r, timeout=120) as a:
                return a.read()
        except (urllib.error.URLError, OSError) as e:
            said = f"{url} answers {getattr(e, 'code', None) or e}"
            if isinstance(getattr(e, "reason", None), ssl.SSLCertVerificationError):
                raise Wrong(said) from e  # waiting does not help
        if i + 1 < tries:
            time.sleep(PATIENCE)
    raise Wrong(f"{said}, also after {tries} tries")


def public() -> dict:
    """The state of the newest release that everybody can see. Nothing if there is none."""
    found = {}
    for r in json.loads(ask(f"{API}/releases?per_page=100", api=True)):
        m = re.fullmatch(r"v(\d+)\.(\d+)\.(\d+)", r["tag_name"])
        if m and not r["draft"] and r["tag_name"][1:] not in WITHDRAWN:
            found[tuple(map(int, m.groups()))] = r
    if not found:
        return {}
    newest = found[max(found)]
    version = newest["tag_name"][1:]
    listed = {a["name"]: a["size"] for a in newest["assets"] if a["state"] == "uploaded"}
    with tempfile.TemporaryDirectory() as t:
        for b in BUTTONS:
            if b.file not in listed:
                print(f"--   {version} has no {b.file}, so there is no button for it")
                continue
            for name in (b.file, f"{b.file}.sha256"):
                if name not in listed:
                    raise Wrong(f"{version} has {b.file}, but no {name}")
                data = ask(link(version, name))
                if len(data) != listed[name]:
                    raise Wrong(f"{name} has {len(data)} bytes, and GitHub says {listed[name]}")
                (Path(t) / name).write_bytes(data)
            print(f"ok   {link(version, b.file)}")
        state = look_at(Path(t), version)
    if not state["files"]:
        raise Wrong(f"{version} is public and has none of the files that the buttons are for")
    ask(f"{SITE}/releases/tag/v{version}")
    return state


def check(root: Path = ROOT) -> dict:
    """What can be said about the README without a network."""
    before, part, after = split((root / "README.md").read_text(encoding="utf-8"))
    state = state_of(part)
    if part != section(state):
        raise Wrong("The downloads in README.md are not what scripts/downloads.py writes")
    if state.get("version") in WITHDRAWN:
        raise Wrong(f"{state['version']} must not be offered any more")
    for b in BUTTONS:
        if not (root / b.picture).is_file():
            raise Wrong(f"{b.picture} is missing")
    # The names are those that the packages really get.
    made = "".join((root / "scripts" / s).read_text(encoding="utf-8") for s in ("package.ps1", "package-linux.sh"))
    for b in BUTTONS:
        if b.file not in made:
            raise Wrong(f"Nothing makes a file called {b.file}")
    # A link anywhere else would stay behind when the release changes, and the source is nothing that a musician can start.
    own = re.escape(SITE.split("://")[1])
    other = re.compile(own + r"/releases/(?:latest/)?download/|" + own + r"/(?:archive|zipball|tarball)/")
    pages = {root / n for n in subprocess.run(["git", "-C", str(root), "ls-files", "*.md", ".github/ISSUE_TEMPLATE"], capture_output=True, text=True, check=True).stdout.split("\n") if n}
    for p in sorted(pages):
        text = before + after if p == root / "README.md" else p.read_text(encoding="utf-8")
        if m := other.search(text):
            raise Wrong(f"{p.relative_to(root).as_posix()} links to {m[0]}. Only the buttons may do that")
    return state


def main() -> None:
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("what", choices=["check", "files", "update", "compare"])
    a.add_argument("folder", nargs="?", type=Path)
    a.add_argument("--preview", type=Path)
    a.add_argument("--uploaded", type=Path)
    o = a.parse_args()
    readme = ROOT / "README.md"
    try:
        if o.what == "check":
            state = check()
            print(f"ok   the README offers {state['version'] + ': ' + ', '.join(state['files']) if state else 'nothing, because nothing is public'}")
            return
        before, part, after = split(readme.read_text(encoding="utf-8"))
        if o.what == "files":
            if not o.folder:
                a.error("files needs a folder")
            version = re.search(r"^project\(Yosegi VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"), re.M)[1]
            state = look_at(o.folder, version)
            if missing := [b.file for b in BUTTONS if b.file not in state["files"]]:
                raise Wrong(f"The release has no {', '.join(missing)}")
            if o.uploaded:
                there = {x["name"]: x["size"] for x in json.loads(o.uploaded.read_text(encoding="utf-8"))["assets"]}
                for f in state["files"]:
                    for name in (f, f"{f}.sha256"):
                        if there.get(name) != (o.folder / name).stat().st_size:
                            raise Wrong(f"GitHub has {name} with {there.get(name, 'no')} bytes, and here it has {(o.folder / name).stat().st_size}")
            if o.preview:
                o.preview.write_text(before + section(state) + after, encoding="utf-8", newline="\n")
            for f, x in state["files"].items():
                print(f"ok   {link(version, f)}, {size(x['size'])}")
            return
        state = public()
        now = f"{state['version']} with {', '.join(state['files'])}" if state else "nothing"
        if section(state) == part:
            print(f"ok   everybody can download what the README offers: {now}")
        elif o.what == "compare":
            raise Wrong(f"The README offers {state_of(part).get('version', 'nothing')}, and everybody can download {now}. Run the workflow Downloads by hand")
        else:
            readme.write_text(before + section(state) + after, encoding="utf-8", newline="\n")
            print(f"ok   the README now offers {now}")
    except Wrong as e:
        print(f"FAIL {e}")
        if os.environ.get("GITHUB_ACTIONS"):
            print(f"::error title=downloads::{e}")
        sys.exit(1)


if __name__ == "__main__":
    main()
