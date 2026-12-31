"""Fetches a file from a server whose certificate was made for this. tests/certificates.ps1 makes it, puts into Windows what belongs there, and starts this.

Usage: trust.py FOLDER_OF_THE_HELPER CHAIN.pem KEY.pem
Says what Python alone makes of that server, what Yosegi makes of it when it fetches a model, how many seconds that took, and what the setup says that fetches FFmpeg.
"""
import hashlib
import http.server
import ssl
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import separate as sep  # noqa: E402

BODY = bytes(range(256)) * 400


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Length", str(len(BODY)))
        self.end_headers()
        self.wfile.write(BODY)

    def log_message(self, *a):
        pass


class Server(http.server.ThreadingHTTPServer):
    def handle_error(self, request, client_address):
        pass  # whoever does not trust it hangs up


server, context = Server(("127.0.0.1", 0), Handler), ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
context.load_cert_chain(sys.argv[2], sys.argv[3])
server.socket = context.wrap_socket(server.socket, server_side=True, do_handshake_on_connect=False)
threading.Thread(target=server.serve_forever, daemon=True).start()
url = f"https://localhost:{server.server_port}/m"
try:
    with urllib.request.urlopen(url, timeout=20) as r:
        print("alone:", "ok" if r.read() == BODY else "something else")
except urllib.error.URLError as e:
    print("alone:", getattr(e.reason, "verify_message", e.reason))
begun = time.monotonic()
with tempfile.TemporaryDirectory() as d:
    try:
        sep.fetch(url, Path(d) / "m.ckpt", hashlib.sha256(BODY).hexdigest())
        print("yosegi:", "ok" if (Path(d) / "m.ckpt").read_bytes() == BODY else "something else")
    except SystemExit as e:
        print("yosegi:", e)
print(f"seconds: {time.monotonic() - begun:.1f}")

sys.path.insert(0, str(Path(__file__).parent))
import test_setup  # noqa: E402

with tempfile.TemporaryDirectory() as d:
    code, said, _ = test_setup.run(f"Get-Right 'FFmpeg' '{url}' '{Path(d) / 'x.zip'}' {len(BODY)} '{hashlib.sha256(BODY).hexdigest()}'\n'ok'\n")
    print("setup:", said[-1] if said else code)
