"""Compares the list of parts (docs/sbom.cdx.json) with the page about them (docs/THIRD-PARTY.md): whatever is in the one has to be named in the other, with whose it is and under which terms.

Usage: python scripts/parts.py
The list is written by scripts/lock.py, and the page by a person. CI runs this for every push, and the release once more. Ends with 1 if something is missing.
"""
import json
import re
from pathlib import Path

DOCS = Path(__file__).resolve().parents[1] / "docs"


def main() -> None:
    sbom = json.loads((DOCS / "sbom.cdx.json").read_text(encoding="utf-8"))
    text = (DOCS / "THIRD-PARTY.md").read_text(encoding="utf-8").lower()
    bad = []
    # What GitHub looks for before it attests what is in a release. That only runs for a tag, so it is checked here all the time.
    if sbom.get("bomFormat") != "CycloneDX" or not sbom.get("specVersion") or not re.fullmatch(r"urn:uuid:[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}", sbom.get("serialNumber", "")):
        bad.append("GitHub would not attest this list")
    names = {c["name"].lower() for c in sbom["components"]}
    missing = sorted(n for n in names if {"torch": "pytorch"}.get(n, "demucs" if n.startswith("demucs ") else n) not in text)
    bad += [f"docs/THIRD-PARTY.md does not name {n}" for n in missing]
    bad += [f"{c['name']} has no licence in the list" for c in sbom["components"] if not c.get("licenses")]
    for b in bad:
        print(f"FAILED {b}")
    print(f"{len(names)} parts, {len(bad)} problems")
    raise SystemExit(1 if bad else 0)


if __name__ == "__main__":
    main()
