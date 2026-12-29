"""Looks for what must never be in the repository: keys, tokens, passwords, certificates with their keys, and folders of somebody's computer.

Usage: python scripts/find_secrets.py [--history]
Without an option it reads the files that git knows. With --history it reads every version of every file that was ever committed.
It says where something is and of which kind, and never what it is. Ends with 1 if there is anything.
"""
import re
import subprocess
import sys

KINDS = {
    "private key": rb"-----BEGIN (?:RSA |EC |DSA |OPENSSH |ENCRYPTED |PGP )?PRIVATE KEY(?: BLOCK)?-----\s+[A-Za-z0-9+/=]{20}",
    "GitHub token": rb"\b(?:gh[pousr]_[A-Za-z0-9]{36}|github_pat_\w{40,})",
    "key of Amazon": rb"\b(?:AKIA|ASIA)[0-9A-Z]{16}\b",
    "key of Google": rb"\bAIza[0-9A-Za-z_-]{35}\b",
    "key of a language model": rb"\bsk-(?:ant-|proj-)?[A-Za-z0-9_-]{32,}",
    "Hugging Face token": rb"\bhf_[A-Za-z0-9]{34}\b",
    "Slack token": rb"\bxox[abprs]-[A-Za-z0-9-]{20,}",
    "web token": rb"\beyJ[A-Za-z0-9_-]{20,}\.eyJ[A-Za-z0-9_-]{20,}\.[A-Za-z0-9_-]{20,}",
    "password in an address": rb"\b[a-z][a-z0-9+.-]*://[^\s/:@\"'<>$]+:[^\s/@\"'<>${}]{6,}@",
    "password in the text": rb"(?i)\b(?:password|passwd|secret|api_?key|access_?token)\b\s*[=:]\s*[\"'][^\"'\s${}]{10,}[\"']",
}
# Files that would be one as a whole.
NAMES = re.compile(r"(?i)(?:^|/)(?:\.env(?:\.(?!example).*)?|id_(?:rsa|ed25519|ecdsa)|credentials\.json|.*\.(?:pfx|p12|key|keystore|jks|kdbx))$")
# The folder of a person. The names that are written there on purpose, as examples, are left out.
HOME = re.compile(rb"(?i)(?:[a-z]:\\{1,2}users\\{1,2}|/home/|/Users/|/mnt/c/users/)(?!runner|name\b|you\b|user\b|me\b|somebody|public\b|default\b|linuxbrew|anna\b|asha\b|x\b)([a-z][\w.-]{2,})[\\/]")


def git(*a: str, data: bytes | None = None) -> bytes:
    return subprocess.run(["git", *a], input=data, capture_output=True, check=True).stdout


def main() -> None:
    history = "--history" in sys.argv
    if history:
        lines = [x.split(" ", 1) for x in git("rev-list", "--all", "--objects").decode("utf-8", "replace").splitlines()]
        files = {x[0]: x[1] for x in lines if len(x) == 2}
        kinds = git("cat-file", "--batch-check=%(objectname) %(objecttype)", data="\n".join(files).encode()).decode().split("\n")
        files = {x.split()[0]: files[x.split()[0]] for x in kinds if x.endswith(" blob")}
    else:
        files = {x.split("\t")[0].split()[1]: x.split("\t")[1] for x in git("ls-files", "-s", "-z").decode("utf-8", "replace").split("\0") if x}
    raw, at, bad = git("cat-file", "--batch", data="\n".join(files).encode()), 0, 0
    while at < len(raw):
        end = raw.index(b"\n", at)
        name, _, size = raw[at:end].decode().split()
        body, at = raw[end + 1 : end + 1 + int(size)], end + int(size) + 2
        path = files[name]
        found = [kind for kind, what in KINDS.items() if re.search(what, body)] if path != "scripts/find_secrets.py" else []
        if NAMES.search(path):
            found.append("a file that is a secret as a whole")
        if path != "scripts/find_secrets.py" and HOME.search(body):
            found.append("the folder of a person")
        for kind in found:
            bad += 1
            where = next((i for i, l in enumerate(body.split(b"\n"), 1) if (kind in KINDS and re.search(KINDS[kind], l)) or (kind == "the folder of a person" and HOME.search(l))), 0)
            print(f"{path}:{where}: {kind}" + (f" (in the version {name[:10]})" if history else ""))
    print(f"{len(files)} files, {bad} that should not be there")
    raise SystemExit(1 if bad else 0)


if __name__ == "__main__":
    main()
