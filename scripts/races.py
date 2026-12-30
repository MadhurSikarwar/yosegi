"""Sums up what ThreadSanitizer has written into files tsan.*: races.py FOLDER. Reports of the same two places are counted once. Ends with 1 if there are any."""
import collections, pathlib, re, sys
seen = collections.OrderedDict()
for f in sorted(pathlib.Path(sys.argv[1]).glob("tsan.*")):
    for block in f.read_text("utf-8", "replace").split("=================="):
        if "WARNING: ThreadSanitizer" not in block: continue
        kind = re.search(r"ThreadSanitizer: ([^(]+)", block).group(1).strip(); stacks = []; now = None
        for line in block.splitlines():
            m = re.match(r"\s+#\d+ (.*?) (\S+?)(:\d+)?(:\d+)? \(", line)
            if m and now is not None: now.append((re.sub(r"\(.*", "", m.group(1))[:90], re.sub(r".*(modules/juce_|yosegi/|juce/)", r"\1", m.group(2)) + (m.group(3) or "")))
            elif re.match(r"  \S", line): now = []; stacks.append((line.strip()[:110], now))
        own = lambda s: next((f"{a} {b}" for a, b in s if "yosegi/" in b or b.startswith(("src/", "tests/"))), "")
        first = [s for h, s in stacks if re.match(r"(Read|Write|Atomic|Previous|.*(read|write) of size)", h, re.I)][:2]
        key = (kind, tuple(sorted((s[0][1] if s else "?") + "|" + own(s) for s in first)))
        n, text = seen.get(key, (0, None)); seen[key] = (n + 1, text or "\n".join([kind] + [h + "\n" + "\n".join(f"  {a}  {b}" for a, b in s[:9]) for h, s in stacks[:4]]))
print(f"{len(seen)} different places")
for key, (n, text) in seen.items(): print("==", n, "times\n" + text)
sys.exit(1 if seen else 0)
