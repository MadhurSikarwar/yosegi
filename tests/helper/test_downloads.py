"""Tests of the download buttons in the README (scripts/downloads.py), against a small GitHub that is made up here."""
import contextlib
import hashlib
import http.server
import io
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import downloads as d  # noqa: E402

REAL_SITE = d.SITE


def program(signed: bool = False) -> bytes:
    """As much of a program for Windows as says whether it is signed."""
    b = bytearray(b"MZ" + bytes(4000))
    struct.pack_into("<I", b, 0x3C, 128)
    struct.pack_into("<H", b, 128 + 24, 0x20B)
    if signed:
        struct.pack_into("<II", b, 128 + 24 + 112 + 32, 3000, 900)
    return bytes(b)


def files(exe: bytes | None = None) -> dict[str, bytes]:
    f = {"YosegiSetup.exe": exe or program(), "Yosegi-Linux.AppImage": b"\x7fELF" + bytes(3_000_000), "Yosegi-Linux.deb": b"!<arch>\n" + bytes(2_000_000)}
    # The one for Windows is written by PowerShell, with the line ends of Windows.
    return f | {f"{n}.sha256": f"{hashlib.sha256(x).hexdigest()}  {n}{chr(13) if n.endswith('exe') else ''}\n".encode() for n, x in f.items()}


class GitHub(http.server.BaseHTTPRequestHandler):
    releases: list = []
    refuse: dict = {}  # how often a file is not there yet
    with_token: list = []

    def do_GET(self):
        if self.headers.get("Authorization"):
            self.with_token.append(self.path)
        if self.path.startswith("/api/releases"):
            listed = [{"tag_name": r["tag"], "draft": r["draft"], "assets": [{"name": n, "size": r["sizes"].get(n, len(x)), "state": "uploaded"} for n, x in r["files"].items()]} for r in self.releases]
            return self.answer(json.dumps(listed).encode())
        name = self.path.rsplit("/", 1)[1]
        if self.refuse.get(name, 0) > 0:
            self.refuse[name] -= 1
            return self.answer(None)
        for r in self.releases:
            if not r["draft"]:
                if self.path == f"/site/releases/tag/{r['tag']}":
                    return self.answer(b"notes")
                if self.path.startswith(f"/site/releases/download/{r['tag']}/") and name in r["files"]:
                    return self.answer(r["files"][name])
        return self.answer(None)

    def answer(self, data):
        self.send_response(200 if data is not None else 404)
        self.send_header("Content-Length", str(len(data or b"")))
        self.end_headers()
        self.wfile.write(data or b"")

    def log_message(self, *a):
        pass


def release(version: str, what: dict | None = None, draft: bool = False, sizes: dict | None = None) -> dict:
    return {"tag": f"v{version}", "draft": draft, "files": files() if what is None else what, "sizes": sizes or {}}


class Case(unittest.TestCase):
    def setUp(self):
        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), GitHub)
        threading.Thread(target=self.server.serve_forever, args=(0.02,), daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        here = f"http://127.0.0.1:{self.server.server_port}"
        GitHub.releases, GitHub.refuse, GitHub.with_token = [], {}, []
        self.dir = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.dir, True)
        for p in (mock.patch.object(d, "SITE", f"{here}/site"), mock.patch.object(d, "API", f"{here}/api"), mock.patch.object(d, "PATIENCE", 0), mock.patch.dict("os.environ", {"GH_TOKEN": "made-up", "GITHUB_ACTIONS": ""})):
            p.start()
            self.addCleanup(p.stop)

    def run_it(self, *a) -> tuple[int, str]:
        out, code = io.StringIO(), 0
        with mock.patch.object(sys, "argv", ["downloads.py", *map(str, a)]), contextlib.redirect_stdout(out):
            try:
                d.main()
            except SystemExit as e:
                code = e.code or 0
        return code, out.getvalue()

    def public(self) -> dict:
        with contextlib.redirect_stdout(io.StringIO()):
            return d.public()


class Public(Case):
    """What is taken from GitHub."""

    def test_nothing_is_offered_before_something_is_public(self):
        for GitHub.releases in ([], [release("0.2.0", draft=True)]):
            text = d.section(self.public())
            self.assertIn("not been released yet", text)
            self.assertNotRegex(text, r"href|<img|releases/")

    def test_every_button_gives_its_file(self):
        GitHub.releases = [release("0.2.0")]
        text = d.section(self.public())
        links = re.findall(r'(?:href="|\]\()(http[^")]+)', text)
        self.assertEqual(len(links), 3 + 1 + 3)
        for link in links:
            self.assertTrue(d.ask(link, tries=1), link)
        for b in d.BUTTONS:
            self.assertRegex(text, rf'<a href="[^"]+/v0\.2\.0/{re.escape(b.file)}"><img src="{b.picture}"')
        self.assertIn("<b>Yosegi 0.2.0</b>", text)
        self.assertIn(hashlib.sha256(program()).hexdigest(), text)

    def test_no_button_for_what_is_not_there(self):
        GitHub.releases = [release("0.2.0", {n: x for n, x in files().items() if "Linux" not in n})]
        text = d.section(self.public())
        self.assertEqual(text.count("<img"), 1)
        self.assertNotIn("Yosegi-Linux", text)
        GitHub.releases = [release("0.2.0", {n: x for n, x in files().items() if "Linux" in n})]
        text = d.section(self.public())
        self.assertEqual(text.count("<img"), 2)
        self.assertNotRegex(text, "YosegiSetup|not signed|installer for Windows")

    def test_the_newest_counts_and_the_withdrawn_one_never(self):
        GitHub.releases = [release("0.1.0"), release("0.9.0"), release("0.10.0"), release("0.11.0", draft=True), {**release("9.9.9"), "tag": "nightly"}]
        self.assertEqual(self.public()["version"], "0.10.0")
        with mock.patch.object(d, "WITHDRAWN", {"0.10.0"}):
            self.assertEqual(self.public()["version"], "0.9.0")
        GitHub.releases = [release("0.1.0")]
        self.assertEqual(self.public()["version"], "0.1.0")
        with mock.patch.object(d, "WITHDRAWN", {"0.1.0"}):
            self.assertEqual(self.public(), {})

    def test_a_wrong_file_is_not_offered(self):
        for name, change, says in (("YosegiSetup.exe", lambda x: x[:-1] + b"!", "about another file"), ("Yosegi-Linux.deb.sha256", lambda x: x.replace(b"Yosegi-Linux.deb", b"another-file.deb"), "about another file")):
            f = files()
            f[name] = change(f[name])
            GitHub.releases = [release("0.2.0", f)]
            self.assertRaisesRegex(d.Wrong, says, self.public)
        GitHub.releases = [release("0.2.0", sizes={"Yosegi-Linux.deb": 5})]
        self.assertRaisesRegex(d.Wrong, "GitHub says 5", self.public)
        GitHub.releases = [release("0.2.0", {n: x for n, x in files().items() if n != "Yosegi-Linux.deb.sha256"})]
        self.assertRaisesRegex(d.Wrong, r"no Yosegi-Linux\.deb\.sha256", self.public)
        GitHub.releases = [release("0.2.0", {"LICENSE": b"x"})]
        self.assertRaisesRegex(d.Wrong, "none of the files", self.public)

    def test_it_waits_a_moment_and_not_for_ever(self):
        GitHub.releases = [release("0.2.0")]
        GitHub.refuse = {"YosegiSetup.exe": 3}
        self.assertEqual(len(self.public()["files"]), 3)
        GitHub.refuse = {"YosegiSetup.exe": 99}
        self.assertRaisesRegex(d.Wrong, "answers 404", self.public)

    def test_the_files_are_fetched_without_being_logged_in(self):
        GitHub.releases = [release("0.2.0")]
        self.public()
        self.assertEqual({p.split("?")[0] for p in GitHub.with_token}, {"/api/releases"})

    def test_it_says_whether_the_installer_is_signed(self):
        for signed in (False, True):
            GitHub.releases = [release("0.2.0", files(program(signed)))]
            text = d.section(self.public())
            for words in ("is not signed yet", "Run anyway"):
                self.assertEqual(words in text, not signed)

    def test_it_says_what_comes_separately(self):
        GitHub.releases = [release("0.2.0")]
        self.assertRegex(d.section(self.public()), r"(?s)downloaded separately.*FFmpeg \(264 MB\).*AI models")


class Readme(Case):
    """What happens to the README."""

    def setUp(self):
        super().setUp()
        self.root = self.dir / "root"
        for f in ("README.md", "CMakeLists.txt", "scripts/package.ps1", "scripts/package-linux.sh", *(b.picture for b in d.BUTTONS)):
            (self.root / f).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / f, self.root / f)
        self.readme = self.root / "README.md"
        before, _, after = d.split(self.readme.read_text(encoding="utf-8"))
        self.readme.write_text(before + d.section({}) + after, encoding="utf-8", newline="\n")
        for c in (["init", "-q"], ["add", "."]):
            subprocess.run(["git", "-C", str(self.root), *c], check=True, capture_output=True)
        p = mock.patch.object(d, "ROOT", self.root)
        p.start()
        self.addCleanup(p.stop)

    def test_from_nothing_to_a_release_and_back(self):
        old = self.readme.read_bytes()
        GitHub.releases = [release("0.2.0")]
        self.assertEqual(self.run_it("compare")[0], 1)
        self.assertEqual(self.readme.read_bytes(), old)
        self.assertEqual(self.run_it("update")[0], 0)
        self.assertEqual(self.run_it("compare")[0], 0)
        self.assertEqual(d.check(self.root)["version"], "0.2.0")
        new = self.readme.read_bytes()
        self.assertNotIn(b"\r", new)
        self.assertEqual(d.split(old.decode())[0::2], d.split(new.decode())[0::2])  # the rest is as it was
        self.assertEqual(self.run_it("update")[0], 0)
        self.assertEqual(self.readme.read_bytes(), new)
        GitHub.releases = []
        self.assertEqual(self.run_it("update")[0], 0)
        self.assertEqual(self.readme.read_bytes(), old)

    def test_the_readme_stays_when_something_is_wrong(self):
        old = self.readme.read_bytes()
        GitHub.releases = [release("0.2.0")]
        GitHub.refuse = {"Yosegi-Linux.deb": 99}
        code, said = self.run_it("update")
        self.assertEqual(code, 1)
        self.assertIn("404", said)
        self.assertEqual(self.readme.read_bytes(), old)

    def test_changes_by_hand_are_noticed(self):
        text = self.readme.read_text(encoding="utf-8")
        for a, b, says in (("appear here", "appear there", "not what"), ("downloads:begin {}", 'downloads:begin {"version": "0.1.0"}', "not what|not be offered"), (d.END, "", "two marks"), ("begin {}", "begin {", "cannot be read")):
            self.readme.write_text(text.replace(a, b), encoding="utf-8")
            with mock.patch.object(d, "WITHDRAWN", {"0.1.0"}):
                self.assertRaisesRegex(d.Wrong, says, d.check, self.root)
        self.readme.write_text(text, encoding="utf-8")
        d.check(self.root)

    def test_nothing_else_links_to_files(self):
        text = self.readme.read_text(encoding="utf-8")
        with mock.patch.object(d, "SITE", REAL_SITE):
            for link in ("/releases/download/v0.2.0/YosegiSetup.exe", "/releases/latest/download/YosegiSetup.exe", "/archive/refs/heads/main.zip", "/zipball/main"):
                self.readme.write_text(f"{text}\n[here]({REAL_SITE}{link})\n", encoding="utf-8")
                self.assertRaisesRegex(d.Wrong, "Only the buttons", d.check, self.root)
            self.readme.write_text(f"{text}\n[here]({REAL_SITE}/releases)\n", encoding="utf-8")
            d.check(self.root)

    def test_a_name_that_no_script_makes(self):
        p = self.root / "scripts/package-linux.sh"
        p.write_text(p.read_text(encoding="utf-8").replace("Yosegi-Linux.deb", "yosegi_amd64.deb"), encoding="utf-8")
        self.assertRaisesRegex(d.Wrong, r"Nothing makes a file called Yosegi-Linux\.deb", d.check, self.root)

    def test_the_files_of_a_draft(self):
        out = self.dir / "out"
        out.mkdir()
        for n, x in files().items():
            (out / n).write_bytes(x)
        old, preview, listed = self.readme.read_bytes(), self.dir / "preview.md", self.dir / "listed.json"
        assets = [{"name": n, "size": len(x)} for n, x in files().items()]
        listed.write_text(json.dumps({"assets": assets}))
        code, said = self.run_it("files", out, "--preview", preview, "--uploaded", listed)
        self.assertEqual(code, 0, said)
        self.assertEqual(preview.read_text(encoding="utf-8").count("<img src=\"docs/images/download-"), 3)
        self.assertEqual(self.readme.read_bytes(), old)
        listed.write_text(json.dumps({"assets": [{**a, "name": a["name"].replace("Yosegi-Linux", "Yosegi.Linux")} for a in assets]}))
        self.assertEqual(self.run_it("files", out, "--uploaded", listed)[0], 1)
        (out / "Yosegi-Linux.deb").rename(out / "Yosegi.deb")
        code, said = self.run_it("files", out)
        self.assertEqual(code, 1)
        self.assertIn("no Yosegi-Linux.deb", said)


BASH = shutil.which("bash") if os.name == "posix" else next((str(p) for p in [Path("C:/Program Files/Git/bin/bash.exe")] if p.exists()), None)  # the other one on Windows is that of WSL


@unittest.skipUnless(BASH, "needs a bash")
class Main(Case):
    """scripts/show-downloads.sh, which changes main by itself, with a repository that is made up as well."""

    def setUp(self):
        super().setUp()
        first, self.main, self.clone = self.dir / "first", self.dir / "main.git", self.dir / "clone"
        for f in ("README.md", "CMakeLists.txt", ".gitattributes", ".gitignore", "scripts/package.ps1", "scripts/package-linux.sh", "scripts/show-downloads.sh", *(b.picture for b in d.BUTTONS)):
            (first / f).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / f, first / f)
        code = (ROOT / "scripts/downloads.py").read_text(encoding="utf-8")
        there = code.replace('f"https://github.com/{REPO}", f"https://api.github.com/repos/{REPO}"', f'"{d.SITE}", "{d.API}"').replace("PATIENCE = 20", "PATIENCE = 0")
        self.assertNotEqual(code, there)
        (first / "scripts/downloads.py").write_text(there, encoding="utf-8", newline="\n")
        before, _, after = d.split((first / "README.md").read_text(encoding="utf-8"))
        (first / "README.md").write_text(before + d.section({}) + after, encoding="utf-8", newline="\n")
        self.git(first, "init", "-q", "-b", "main")
        self.git(first, "add", ".")
        self.git(first, "-c", "user.name=First", "-c", "user.email=first@example.com", "commit", "-q", "-m", "First")
        self.git(self.dir, "clone", "-q", "--bare", str(first), str(self.main))
        self.git(self.dir, "clone", "-q", str(self.main), str(self.clone))
        shim = self.dir / "bin" / "python3"
        shim.parent.mkdir()
        shim.write_text(f'#!/bin/sh\nexec "{Path(sys.executable).as_posix()}" "$@"\n', newline="\n")
        shim.chmod(0o755)

    def git(self, where: Path, *a) -> str:
        r = subprocess.run(["git", "-C", str(where), *a], capture_output=True, text=True, encoding="utf-8")
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout.strip()

    def show(self, **more) -> tuple[int, str]:
        env = {**os.environ, "CI": "true", "OWNER": "Somebody", "OWNER_ID": "12345", "PATH": str(self.dir / "bin") + os.pathsep + os.environ["PATH"], **more}
        r = subprocess.run([BASH, "scripts/show-downloads.sh"], cwd=self.clone, env=env, capture_output=True, text=True, encoding="utf-8", timeout=100)
        return r.returncode, r.stdout + r.stderr

    def test_a_release_becomes_one_commit_of_the_owner(self):
        GitHub.releases = [release("0.2.0")]
        code, said = self.show()
        self.assertEqual(code, 0, said)
        self.assertNotIn("made-up", said)
        self.assertEqual(self.git(self.main, "log", "-1", "--format=%an|%ae|%cn|%ce|%B", "main"), "Somebody|12345+Somebody@users.noreply.github.com|Somebody|12345+Somebody@users.noreply.github.com|Show the downloads that everybody can get")
        self.assertEqual(self.git(self.main, "diff", "--name-only", "main~1", "main"), "README.md")
        self.assertIn("/v0.2.0/YosegiSetup.exe", self.git(self.main, "show", "main:README.md"))
        self.assertNotIn("extraheader", (self.clone / ".git/config").read_text())
        self.assertEqual(self.show()[0], 0)
        self.assertEqual(self.git(self.main, "rev-list", "--count", "main"), "2")  # nothing new, no commit
        GitHub.releases = []
        self.assertEqual(self.show()[0], 0)
        self.assertEqual(self.git(self.main, "diff", "main~2", "main"), "")

    def test_it_tries_again_when_main_has_moved(self):
        hook = self.main / "hooks/update"
        hook.write_text("#!/bin/sh\n[ -e tried ] || { touch tried; exit 1; }\n", newline="\n")
        hook.chmod(0o755)
        GitHub.releases = [release("0.2.0")]
        code, said = self.show()
        self.assertEqual(code, 0, said)
        self.assertIn("once more", said)
        self.assertEqual(self.git(self.main, "rev-list", "--count", "main"), "2")

    def test_main_stays_when_something_is_wrong(self):
        GitHub.releases = [release("0.2.0", {**files(), "Yosegi-Linux.deb": b"another one"})]
        self.assertEqual(self.show()[0], 1)
        self.assertEqual(self.show(CI="")[0], 1)
        self.assertEqual(self.git(self.main, "rev-list", "--count", "main"), "1")


class Pictures(unittest.TestCase):
    def test_they_need_nothing_from_elsewhere(self):
        for b in d.BUTTONS:
            text = (ROOT / b.picture).read_text(encoding="utf-8")
            root = ET.fromstring(text)
            self.assertEqual(root.get("aria-label"), b.alt)
            self.assertEqual({e.tag.split("}")[1] for e in root.iter()} - {"svg", "rect", "path", "circle"}, set())  # no script, no picture inside, no text that another typeface would change
            self.assertNotRegex(text.replace('xmlns="http://www.w3.org/2000/svg"', ""), "http|url\\(|href")

    def test_the_real_readme(self):
        d.check()


if __name__ == "__main__":
    unittest.main()
