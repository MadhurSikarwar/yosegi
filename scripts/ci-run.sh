#!/bin/bash
# Runs a program in CI on Linux and macOS, keeps all it says in a file, and if it fails repeats the lines that say why as notes on the run, where everybody can read them. As ci-run.ps1 on Windows.
# Usage: ci-run.sh name.log program arguments
log="$1"; shift; "$@" > "$log" 2>&1; code=$?
grep -E '^(FAIL|SLOW) |threw|passed, |FAILED|error:|SUMMARY|DONE' "$log" | head -60 | cut -c1-400; [ $code = 0 ] && exit 0
grep -E 'FAIL|threw|error( [A-Z]+[0-9]+)?:|ERROR: |CMake Error|SUMMARY|undefined (symbol|reference)|Undefined symbols|referenced from|No such file' "$log" | grep -v 'Wno-error' | awk '!seen[$0]++' | head -9 | cut -c1-600 | sed "s/%/%25/g; s|^|::error title=$log::|"
echo "::error title=$log::exit code $code. $(tail -1 "$log" | cut -c1-300 | sed 's/%/%25/g')"; exit $code
