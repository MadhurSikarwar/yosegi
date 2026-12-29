"""Looks at finished programs, and says whether the protections are really in them and whether they give away more than they need to.

Usage: python scripts/hardened.py PROGRAM...
Reads the programs of Windows (PE) and of Linux (ELF) on any system, with nothing but Python. Ends with 1 if something is missing.
A switch for the compiler says nothing about what came out: a library without it, or a linker that ignores it, is enough to lose it.
"""
import re
import struct
import sys
from pathlib import Path

bad = 0


def say(what: str, ok: bool, info: object = "") -> None:
    global bad
    bad += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {what}" + (f"  [{info}]" if info != "" else ""))


def note(what: str) -> None:
    print(f"--   {what}")


def leaks(data: bytes) -> None:
    """Folders of the computer that built it, and what would be a secret."""
    text = [data, data[::2], data[1::2]]  # also with two bytes for each letter
    folders = {m.decode("latin-1") for t in text for m in re.findall(rb"(?:[A-Za-z]:\\(?:Users|a|actions|build)\\|/home/(?!linuxbrew)|/Users/|/root/|/tmp/yosegi)[\w .\\/-]{4,80}", t)}
    say("it names no folder of the computer that built it", not folders, ", ".join(sorted(folders)[:3]))
    secrets = [rb"-----BEGIN [A-Z ]*PRIVATE KEY-----[\r\n]+[A-Za-z0-9+/]{20}", rb"\bgh[pousr]_[A-Za-z0-9]{36}", rb"\bgithub_pat_\w{40}", rb"\bAKIA[0-9A-Z]{16}\b", rb"\bsk-[A-Za-z0-9_-]{32}", rb"\bhf_[A-Za-z0-9]{34}\b"]
    found = [p.decode()[:24] for p in secrets for t in text if re.search(p, t)]
    say("nothing in it looks like a key", not found, ", ".join(found))  # which kind it is, and never the key itself


def windows(d: bytes, name: str) -> None:
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    machine, count, _, _, _, size, _ = struct.unpack_from("<HHIIIHH", d, pe + 4)
    opt = pe + 24
    say("it is for 64 bit", machine == 0x8664 and struct.unpack_from("<H", d, opt)[0] == 0x20B, hex(machine))
    base = struct.unpack_from("<Q", d, opt + 24)[0]
    flags = struct.unpack_from("<H", d, opt + 70)[0]
    sections = [struct.unpack_from("<8sIIII", d, opt + size + 40 * i) + struct.unpack_from("<I", d, opt + size + 40 * i + 36) for i in range(count)]

    def at(rva: int) -> int:
        return next(rva - v + raw for _, vs, v, rs, raw, _ in sections if v <= rva < v + max(vs, rs))

    def directory(i: int) -> tuple[int, int]:
        return struct.unpack_from("<II", d, opt + 112 + 8 * i)

    say("it lies at another place in memory each time, out of the whole 64 bits", flags & 0x60 == 0x60, hex(flags))
    say("what is data cannot run", bool(flags & 0x100))
    say("no part of it can be written and run", not any(c & 0xA0000000 == 0xA0000000 for *_, c in sections))
    rva, _ = directory(10)
    c = at(rva)
    length = struct.unpack_from("<I", d, c)[0]
    cookie = struct.unpack_from("<Q", d, c + 88)[0]
    say("the stack is watched", length > 96 and cookie > base)
    calls, kinds = struct.unpack_from("<QI", d, c + 136) if length > 148 else (0, 0)
    say("a call through a pointer only goes to a function (Control Flow Guard)", bool(flags & 0x4000) and calls > 0 and bool(kinds & 0x400), f"{calls} functions")
    depends = struct.unpack_from("<H", d, c + 78)[0]
    say("libraries of Windows come from Windows, whatever lies beside it", depends == 0x800, hex(depends))
    rva, size = directory(6)
    cet = False
    for i in range(size // 28 if rva else 0):
        kind, bytes_, _, raw = struct.unpack_from("<IIII", d, at(rva) + 28 * i + 12)
        if kind == 2 and d[raw : raw + 4] == b"RSDS":
            pdb = d[raw + 24 : raw + bytes_].split(b"\0")[0].decode("utf-8", "replace")
            say("the name of its file for debugging has no folder", not re.search(r"[\\/:]", pdb), pdb)
        if kind == 20:
            cet = bool(struct.unpack_from("<I", d, raw)[0] & 1)
    if "setup" in name.lower() or "remove" in name.lower():
        say("it keeps a second stack where the processor can (CET)", cet)
    elif not cet:
        note("no second stack (CET), because plugins of others run in this program")


def linux(d: bytes) -> None:
    kind, machine = struct.unpack_from("<HH", d, 16)
    phoff, shoff = struct.unpack_from("<QQ", d, 32)
    phsize, phnum, shsize, shnum, names = struct.unpack_from("<HHHHH", d, 54)
    parts = [struct.unpack_from("<IIQQQQQQ", d, phoff + phsize * i) for i in range(phnum)]  # type, flags, offset, vaddr, paddr, filesz, memsz, align
    sections = [struct.unpack_from("<IIQQQQIIQQ", d, shoff + shsize * i) for i in range(shnum)]
    text = sections[names][4] if shnum else 0
    called = [d[text + s[0] :].split(b"\0", 1)[0].decode() if s[0] < 1 << 20 else "" for s in sections]
    say("it is for 64 bit", d[4] == 2 and machine in (62, 183), machine)
    dynamic = {}
    for p in parts:
        if p[0] == 2:
            for i in range(p[5] // 16):
                tag, value = struct.unpack_from("<QQ", d, p[2] + 16 * i)
                if tag == 0:
                    break
                dynamic.setdefault(tag, value)
    pie = bool(dynamic.get(0x6FFFFFFB, 0) & 0x08000000)
    say("it lies at another place in memory each time", kind == 3 and pie, f"type {kind}")
    stack = [p for p in parts if p[0] == 0x6474E551]
    say("what is data cannot run", bool(stack) and not stack[0][1] & 1)
    say("no part of it can be written and run", not any(p[0] == 1 and p[1] & 3 == 3 for p in parts))
    now = bool(dynamic.get(0x6FFFFFFB, 0) & 1 or dynamic.get(30, 0) & 8 or 24 in dynamic)
    say("its tables of functions cannot be written once it runs", any(p[0] == 0x6474E552 for p in parts) and now)
    say("its code is not changed while it loads", 22 not in dynamic)
    say("it looks for libraries only where the system does", 15 not in dynamic and 29 not in dynamic)
    strings = b""
    if 5 in dynamic:
        load = next(p for p in parts if p[0] == 1 and p[3] <= dynamic[5] < p[3] + p[5])
        strings = d[dynamic[5] - load[3] + load[2] :][: dynamic.get(10, 0)]
    if any(p[0] == 3 for p in parts):
        checked = sorted({s.decode() for s in strings.split(b"\0") if s.endswith(b"_chk")})
        say("the stack is watched", b"__stack_chk_fail" in strings)
        say("copies know how long the place is that they go to", len(checked) > 1, f"{len(checked)} such functions")
    else:
        note("it brings its own C library, so whether its stack is watched cannot be seen from outside")
    say("nothing for debugging is left in it", not any(n.startswith(".debug") or n == ".symtab" for n in called))


def main() -> None:
    for name in sys.argv[1:]:
        d = Path(name).read_bytes()
        print(f"== {Path(name).name}, {len(d)} bytes")
        if d[:2] == b"MZ":
            windows(d, Path(name).name)
        elif d[:4] == b"\x7fELF":
            linux(d)
        else:
            say("it is a program", False)
        leaks(d)
    print(f"{bad} PROBLEMS" if bad else "all of it is right")
    raise SystemExit(1 if bad or len(sys.argv) < 2 else 0)


if __name__ == "__main__":
    main()
