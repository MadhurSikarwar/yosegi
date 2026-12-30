#!/bin/bash
# Brings the download buttons on main in line with what is public, as one commit of the owner. Only for .github/workflows/downloads.yml, which starts it when a release is published or withdrawn.
# Needs GH_TOKEN, and OWNER with OWNER_ID, whose release it is. The address is the one that GitHub gives everybody who does not want to show their own.
set -euo pipefail
fail() { echo "::error title=downloads::$1"; exit 1; }
[ "${CI:-}" ] || { echo "This pushes to main. It only runs in CI."; exit 1; }
for try in 1 2 3; do
    git fetch -q origin main; git checkout -q --detach origin/main
    python3 -B scripts/downloads.py update
    changed=$(git status --porcelain)
    [ "$changed" ] || { echo "::notice title=downloads::The README is right as it is"; exit 0; }
    [ "$changed" = " M README.md" ] || fail "Something else has changed: $changed"
    python3 -B scripts/downloads.py check
    git -c user.name="$OWNER" -c user.email="$OWNER_ID+$OWNER@users.noreply.github.com" commit -q -m "Show the downloads that everybody can get" README.md
    # The word for getting in is given to this one command only, and stands in no file.
    if git -c http.https://github.com/.extraheader="AUTHORIZATION: basic $(printf 'x-access-token:%s' "$GH_TOKEN" | base64 -w0)" push -q origin HEAD:refs/heads/main; then
        echo "::notice title=downloads::The README on main shows what is public now"; exit 0
    fi
    echo "main has moved in the meantime, once more"; sleep 5
done
fail "main could not be changed"
