#!/bin/bash
# Signs the packages for Linux with the owner's key, or tries out how that goes with a key that is thrown away.
# Usage: sign-linux.sh FOLDER          the key comes in YOSEGI_GPG_KEY, as gpg --armor --export-secret-keys writes it. Without one nothing is signed, and that is said
#        sign-linux.sh FOLDER --try    makes a key for this one time, signs, checks, and leaves nothing behind
# Beside each package comes a file .asc. It says who made the package, which a checksum cannot: whoever can change the one can change the other.
set -euo pipefail
cd "$1"; export GNUPGHOME="$(mktemp -d)"; chmod 700 "$GNUPGHOME"; trap 'gpgconf --kill gpg-agent 2> /dev/null || true; rm -rf "$GNUPGHOME"' EXIT
if [ "${2:-}" = --try ]; then gpg --batch --quiet --passphrase '' --quick-generate-key 'Only a trial <nobody@example.invalid>' ed25519 sign 1d
elif [ "${YOSEGI_GPG_KEY:-}" ]; then printf '%s\n' "$YOSEGI_GPG_KEY" | gpg --batch --quiet --import
else echo "nothing is signed, because there is no key"; exit 0; fi
for f in Yosegi-Linux.deb Yosegi-Linux.AppImage; do gpg --batch --yes --quiet --armor --detach-sign -o "$f.asc" "$f"; gpg --batch --quiet --verify "$f.asc" "$f" 2> /dev/null; done
# A check that would let anything pass is none.
cp Yosegi-Linux.deb "$GNUPGHOME/changed"; printf x >> "$GNUPGHOME/changed"; if gpg --batch --quiet --verify Yosegi-Linux.deb.asc "$GNUPGHOME/changed" 2> /dev/null; then echo "error: a changed package passes"; exit 1; fi
if [ "${2:-}" = --try ]; then rm -f ./*.asc; echo "signing works. This was only a trial, and nothing of it is left"; else echo "signed by $(gpg --batch --list-secret-keys --with-colons | awk -F: '$1 == "fpr" { print $10; exit }')"; fi
