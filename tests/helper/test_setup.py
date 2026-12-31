"""Tests of the parts of helper/setup.ps1 that have to work on every connection. Nothing comes from the internet: a server in here breaks off, is silent or hands out something else.

Run with: python -m unittest discover -s tests/helper
"""
import hashlib
import http.server
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[2] / "helper" / "setup.ps1"
# Takes the functions out of the script as they are, without running the rest of it.
# The modules are set as the script sets them, because these tests may be started from PowerShell 7 as well.
HEAD = f"""$env:PSModulePath = "$PSHOME\\Modules"; $ErrorActionPreference = 'Continue'; $Plan = $false
$tree = [Management.Automation.Language.Parser]::ParseFile('{SCRIPT}', [ref]$null, [ref]$null)
foreach ($f in $tree.FindAll({{ $args[0] -is [Management.Automation.Language.FunctionDefinitionAst] }}, $false)) {{ . ([scriptblock]::Create($f.Extent.Text)) }}
"""


def run(text: str) -> tuple[int, list[str], float]:
    with tempfile.TemporaryDirectory() as d:
        f = Path(d) / "part.ps1"
        f.write_text(HEAD + text, encoding="utf-8-sig")
        t = time.monotonic()
        r = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(f)], capture_output=True, timeout=400)
        return r.returncode, [line for line in r.stdout.decode("utf-8", "replace").splitlines() if line.strip()], time.monotonic() - t


class Shaky(http.server.BaseHTTPRequestHandler):
    """Hands out `body`, but only `most` bytes of it for each question."""

    body, most, asked = b"", 0, []

    def do_GET(self):
        m = re.fullmatch(r"bytes=(\d+)-", self.headers.get("Range", ""))
        at = int(m[1]) if m else 0
        type(self).asked.append(at)
        self.send_response(206 if m else 200)
        self.send_header("Content-Length", str(len(self.body) - at))
        if m:
            self.send_header("Content-Range", f"bytes {at}-{len(self.body) - 1}/{len(self.body)}")
        self.end_headers()
        self.wfile.write(self.body[at : at + self.most])
        self.wfile.flush()
        self.close_connection = True

    def log_message(self, *_):
        pass


@unittest.skipUnless(sys.platform == "win32", "for Windows")
class Fetching(unittest.TestCase):
    def fetch(self, body: bytes, most: int, bytes_: int, before: bytes = b"", port: int | None = None, curl: str = ""):
        kind = type("Now", (Shaky,), {"body": body, "most": most, "asked": []})
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), kind)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            with tempfile.TemporaryDirectory() as d:
                to = Path(d) / "a folder with spaces" / "file.zip"
                to.parent.mkdir()
                if before:
                    to.write_bytes(before)
                code, said, took = run(f"Get-File 'FFmpeg' 'http://127.0.0.1:{port or server.server_port}/x' '{to}' {bytes_} '=http' 1 {curl}\n")
                return code, said, took, to.read_bytes() if to.exists() else b"", kind.asked
        finally:
            server.shutdown()
            server.server_close()

    def goes_on(self, asked, first: int, most: int):
        """It never begins anew. A computer may swallow a connection to itself (seen on one that has a VPN), and then the same place is asked for again, or one in between."""
        self.assertEqual((asked[0], asked), (first, sorted(asked)))
        self.assertTrue(all(b - a <= most for a, b in zip(asked, asked[1:])), asked)

    def test_a_connection_that_breaks_off_goes_on_from_there(self):
        body = bytes(range(256)) * 40000  # 10 MB
        code, said, _, got, asked = self.fetch(body, 3_000_000, len(body))
        self.assertEqual(hashlib.sha256(got).digest(), hashlib.sha256(body).digest(), said)
        self.goes_on(asked, 0, 3_000_000)
        self.assertGreaterEqual(len(asked), 4)
        self.assertIn("The connection was lost. Going on from there...", said)
        steps = [int(m[1]) for line in said if (m := re.fullmatch(r"Downloading FFmpeg, (\d+) of 10 MB", line))]
        self.assertTrue(steps and steps == sorted(steps), said)

    def test_what_an_earlier_try_has_left_is_used(self):
        body = b"yosegi " * 300000
        *_, got, asked = self.fetch(body, len(body), len(body), body[:1_000_000])
        self.assertTrue(got == body)
        self.goes_on(asked, 1_000_000, len(body))

    def test_what_is_there_already_is_not_asked_for(self):
        self.assertEqual(self.fetch(b"abc", 3, 3, b"abc")[4], [])

    def test_too_much_is_thrown_away(self):
        *_, got, asked = self.fetch(b"abcdef", 6, 6, b"something longer")
        self.assertEqual((got, asked), (b"abcdef", [0]))

    def test_without_a_connection_it_ends_soon(self):
        code, said, took, got, _ = self.fetch(b"abc", 3, 3, port=9)
        self.assertEqual((code, got), (0, b""))
        self.assertEqual(sum("no connection" in line for line in said), 3, said)
        self.assertLess(took, 40)

    def test_where_curl_is_missing_net_does_the_same(self):
        body = bytes(range(256)) * 40000
        _, said, _, got, asked = self.fetch(body, 3_000_000, len(body), curl="'C:\\not there\\curl.exe'")
        self.assertTrue(got == body, said)
        self.goes_on(asked, 0, 3_000_000)
        self.assertIn("Downloading FFmpeg, 10 of 10 MB", said)

    def test_where_curl_brings_nothing_net_takes_over(self):
        """whoami stands in for a curl that finds no way out: it runs, and brings nothing."""
        body = b"yosegi " * 300000
        _, said, _, got, asked = self.fetch(body, len(body), len(body), body[:1_000_000], curl="'C:\\Windows\\System32\\whoami.exe'")
        self.assertTrue(got == body, said)
        self.goes_on(asked, 1_000_000, len(body))

    def test_net_gives_up_as_well(self):
        _, said, took, got, _ = self.fetch(b"abc", 3, 3, port=9, curl="'C:\\not there\\curl.exe'")
        self.assertEqual((got, sum("no connection" in line for line in said)), (b"", 1), said)
        self.assertLess(took, 40)


    def right(self, body: bytes, digest: str, before: bytes = b""):
        kind = type("Now", (Shaky,), {"body": body, "most": len(body), "asked": []})
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), kind)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            with tempfile.TemporaryDirectory() as d:
                to = Path(d) / "python.zip"
                if before:
                    to.write_bytes(before)
                # The real one takes nothing but https. Only for this test, the function that it calls gets http.
                text = f"$get = ${{function:Get-File}}; function Get-File($a, $b, $c, $n) {{ & $get $a $b $c $n '=http' 1 }}\nGet-Right 'Python' 'http://127.0.0.1:{server.server_port}/x' '{to}' {len(body)} '{digest}'\n'and on'\n"
                code, said, _ = run(text)
                return code, [line for line in said if "onnection" not in line], to.exists(), len(kind.asked)
        finally:
            server.shutdown()
            server.server_close()

    def test_only_the_very_file_counts(self):
        body = b"yosegi " * 1000
        for digest in (hashlib.sha256(body).hexdigest(), hashlib.sha512(body).hexdigest()):
            self.assertEqual(self.right(body, digest), (0, ["and on"], True, 1))

    def test_what_is_whole_but_wrong_is_fetched_once_more(self):
        body = b"yosegi " * 1000
        self.assertEqual(self.right(body, hashlib.sha512(body).hexdigest(), b"other  " * 1000), (0, ["and on"], True, 1))

    def test_another_file_is_thrown_away(self):
        code, said, there, asked = self.right(b"yosegi " * 1000, hashlib.sha512(b"something else").hexdigest())
        self.assertEqual((code, said, there, asked), (1, ["What was downloaded is not the Python that was expected, so it was thrown away."], False, 2))


@unittest.skipUnless(sys.platform == "win32", "for Windows")
class Steps(unittest.TestCase):
    def step(self, program: str, *more: str, every: int = 1):
        with tempfile.TemporaryDirectory(prefix="with spaces ") as d:
            f = Path(d) / "a program.py"
            f.write_text(program, encoding="utf-8")
            args = ", ".join("'" + a.replace("'", "''") + "'" for a in (str(f), *more))
            return run(f"Invoke-Step 'Downloading PyTorch' '{sys.executable}' @({args}) {every}\n'and on'\n")

    def test_a_silent_program_is_not_silent_here(self):
        code, said, _ = self.step("import time; time.sleep(4); print('finished with it')")
        self.assertEqual(code, 0, said)
        self.assertGreaterEqual(sum(line == "Downloading PyTorch, less than a minute so far..." for line in said), 2, said)
        self.assertEqual(said[-2:], ["finished with it", "and on"])

    def test_what_it_says_is_passed_on_in_order_and_at_once(self):
        code, said, _ = self.step("import sys, time\nfor i in range(3): print('line number', i, flush=True); time.sleep(.5)\nprint('and an error', file=sys.stderr)", every=60)
        self.assertEqual([line for line in said if line.startswith("line")], ["line number 0", "line number 1", "line number 2"])
        self.assertIn("and an error", said)

    def test_pip_in_plain_words(self):
        """What pip says with --progress-bar raw. Small files are not worth a line, and of many reports at once only the last is."""
        code, said, _ = self.step("""
import time
def say(*t): print(*t, sep="\\n", flush=True); time.sleep(.8)
say("Looking in indexes: https://somewhere", "Collecting torch==2.14.1+cpu")
say("  Downloading https://somewhere/torch-2.14.1.whl (400.0 MB)", "Progress 0 of 400000000", "Progress 1000000 of 400000000", "Progress 5999999 of 400000000")
say("Progress 400000000 of 400000000", "Progress 1000 of 90000")
say("Installing collected packages: torch"); time.sleep(2.5)
say("Successfully installed torch-2.14.1+cpu")""")
        self.assertEqual(code, 0, said)
        self.assertEqual(said[:3], ["Downloading PyTorch...", "Downloading PyTorch, 5 of 400 MB", "Downloading PyTorch, 400 of 400 MB"], said)
        self.assertIn("Unpacking PyTorch...", said)
        self.assertIn("Unpacking PyTorch, less than a minute so far...", said)
        self.assertFalse([line for line in said if "somewhere" in line or "Progress" in line or "installed" in line], said)

    def test_one_that_fails_stops_everything(self):
        code, said, _ = self.step("import sys; print('no room left'); sys.exit(3)")
        self.assertEqual((code, said[-1]), (1, "Failed: Downloading PyTorch"), said)
        self.assertIn("no room left", said)

    def test_one_that_is_not_there_stops_everything(self):
        code, said, took = run("Invoke-Step 'Preparing Python' 'C:\\not there\\python.exe' @('-V') 1\n'and on'\n")
        self.assertEqual((code, said[-1]), (1, "Failed: Preparing Python"), said)
        self.assertLess(took, 30)

    def test_names_arrive_as_they_are(self):
        odd = ["C:\\Users\\First Last\\a b\\", 'say "hello"', "plain", "a\\b", ""]
        _, said, _ = self.step("import sys, json; print('given', json.dumps(sys.argv[1:]))", *odd)
        self.assertEqual(json.loads(next(line for line in said if line.startswith("given"))[6:]), odd)


@unittest.skipUnless(sys.platform == "win32", "for Windows")
class Turns(unittest.TestCase):
    """The installer and Yosegi may both want to install FFmpeg at the same moment."""

    def second(self, first: str):
        name = f"yosegi-test-{time.time_ns()}"
        with tempfile.TemporaryDirectory() as d:
            f = Path(d) / "first.ps1"
            f.write_text(HEAD + f"Wait-Turn '{name}' 'not me' 300 | Out-Null\n'it is mine'\n{first}\n", encoding="utf-8-sig")
            p = subprocess.Popen(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(f)], stdout=subprocess.PIPE)
            try:
                self.assertEqual(p.stdout.readline().strip(), b"it is mine")
                return run(f"$had = Wait-Turn '{name}' 'Waiting for that...' 300\n\"had to wait: $had\"\n")
            finally:
                p.wait(30)
                p.stdout.close()

    def test_the_second_waits_for_the_first(self):
        _, said, _ = self.second("Start-Sleep 5; exit 0")
        self.assertGreaterEqual(said.count("Waiting for that..."), 2, said)
        self.assertEqual(said[-1], "had to wait: True")

    def test_one_that_was_ended_holds_nobody_up(self):
        _, said, took = self.second("Start-Sleep 5; [Diagnostics.Process]::GetCurrentProcess().Kill()")
        self.assertEqual(said[-1], "had to wait: True", said)
        self.assertLess(took, 30)

    def test_alone_there_is_nothing_to_wait_for(self):
        self.assertEqual(run(f"\"had to wait: $(Wait-Turn 'yosegi-test-{time.time_ns()}' 'Waiting' 300)\"\n")[1], ["had to wait: False"])


@unittest.skipUnless(sys.platform == "win32", "for Windows")
class Started(unittest.TestCase):
    def test_from_a_newer_powershell(self):
        """That one hands its modules down, and Windows' own PowerShell finds them first and cannot load them."""
        with tempfile.TemporaryDirectory() as d:
            for name, what in (("Management", "'Join-Path','Test-Path'"), ("Utility", "'Get-FileHash','New-Object','Select-Object'")):
                folder = Path(d) / f"Microsoft.PowerShell.{name}"
                folder.mkdir()
                (folder / f"{folder.name}.psd1").write_text(f"@{{ ModuleVersion='7.0.0.0'; PowerShellVersion='7.0'; CmdletsToExport={what}; NestedModules='x.dll' }}")
            r = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(SCRIPT), "-Part", "ffmpeg", "-Own", "-Plan"], capture_output=True, timeout=60, env={**os.environ, "PSModulePath": d, "YOSEGI_HOME": str(Path(d) / "home")})
            said = r.stdout.decode("utf-8", "replace")
            self.assertEqual((r.returncode, r.stderr), (0, b""), said)
            self.assertIn("would download: https://github.com/GyanD/codexffmpeg/", said)


@unittest.skipUnless(sys.platform == "linux", "for Linux")
class Elsewhere(unittest.TestCase):
    """The same for helper/setup.sh."""

    SHELL = SCRIPT.with_name("setup.sh")

    def fetch(self, body: bytes, digest: str, most: int = 3_000_000, port: int | None = None, path: str = os.environ.get("PATH", "")):
        kind = type("Now", (Shaky,), {"body": body, "most": most, "asked": []})
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), kind)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        text = self.SHELL.read_text(encoding="utf-8")
        # The functions as they are, only that a server in here is allowed to speak http.
        parts = text[text.index("say() {") : text.index('if [ "$part" = ffmpeg ]')] + text[text.index("# A part of a file.") : text.index("# Runs pip and puts")]
        try:
            with tempfile.TemporaryDirectory() as d:
                to = Path(d) / "a file"
                r = subprocess.run(["sh", "-c", parts.replace("=https", "=http,https") + f"\nget_file Python http://127.0.0.1:{port or server.server_port}/x '{to}' {len(body)} {digest}\necho and on\n"], capture_output=True, timeout=300, env={**os.environ, "YOSEGI_PAUSE": "0", "PATH": path})
                return r.returncode, r.stdout.decode().splitlines(), to.read_bytes() if to.exists() else None, kind.asked
        finally:
            server.shutdown()
            server.server_close()

    def test_a_connection_that_breaks_off_goes_on_from_there(self):
        body = bytes(range(256)) * 40000
        code, said, got, asked = self.fetch(body, hashlib.sha256(body).hexdigest())
        self.assertEqual((code, said[-1], got == body, asked), (0, "and on", True, [0, 3_000_000, 6_000_000, 9_000_000]), said)

    def test_another_file_is_thrown_away(self):
        code, said, got, _ = self.fetch(b"yosegi " * 1000, "0" * 64)
        self.assertEqual((code, got), (1, None), said)
        self.assertIn("thrown away", said[-1])

    def test_without_a_connection_it_says_so(self):
        code, said, got, _ = self.fetch(b"abc", "0" * 64, port=9)
        self.assertEqual((code, got), (1, None), said)
        self.assertIn("Check the connection to the internet", said[-1])

    def test_a_server_that_is_not_trusted(self):
        """The connection is there, so nobody is sent to look at it. A stand-in for curl says what the real one does with a wrong date."""
        with tempfile.TemporaryDirectory() as d:
            curl = Path(d) / "curl"
            curl.write_text("#!/bin/sh\nexit 60\n")
            curl.chmod(0o755)
            code, said, got, _ = self.fetch(b"abc", "0" * 64, path=f"{d}:{os.environ['PATH']}")
        self.assertEqual((code, got), (1, None), said)
        self.assertRegex(said[-1], r"^This computer does not trust the connection to 127\.0\.0\.1:\d+\. Are its date and time right\?")

    def test_no_function_takes_a_name_that_the_rest_needs(self):
        """A shell has one place for all names. So a step that keeps something for itself could change what comes after it."""
        text = self.SHELL.read_text(encoding="utf-8")
        cut = text.index("check='import torch")
        names = [set(re.findall(r"(?:^|[\s;{&(])([a-z_]+)=", part)) for part in (text[text.index("say() {") : cut], text[cut:])]
        self.assertEqual(names[0] & names[1], set())

    def test_it_says_what_it_would_do(self):
        with tempfile.TemporaryDirectory() as d:
            r = subprocess.run(["sh", str(self.SHELL), "separation", "--plan", "--cpu"], capture_output=True, timeout=60, env={**os.environ, "YOSEGI_HOME": d})
            said = r.stdout.decode()
            self.assertEqual(r.returncode, 0, said + r.stderr.decode())
            self.assertIn("would download: https://github.com/astral-sh/python-build-standalone/", said)
            self.assertEqual(os.listdir(d), [])


if __name__ == "__main__":
    unittest.main()
