#!/bin/bash
# Runs a program in CI on Linux and macOS, keeps all it says in a file, and if it fails repeats the lines that say why as notes on the run, where everybody can read them. As ci-run.ps1 on Windows.
# Usage: ci-run.sh name.log program arguments
# GitHub shows ten notes of a step, so there are few: one with the names of all tests that failed, and one with the first reasons.
# With CI_SECONDS it is ended after that long. GitHub throws the notes of a whole run away when the time of a job is over, so what may hang needs a shorter limit of its own.
log="$1"; shift; [ "$CI_SECONDS" ] && set -- perl -e 'alarm shift; exec @ARGV or die "$ARGV[0]: $!"' "$CI_SECONDS" "$@"
"$@" > "$log" 2>&1; code=$?
grep -E '^(FAIL|SLOW) |threw|passed, |FAILED|error:|SUMMARY|DONE' "$log" | head -60 | cut -c1-400; [ $code = 0 ] && exit 0
note() { [ "$2" ] && printf '::error title=%s::%s\n' "$1" "$(printf '%s' "$2" | tr '\n' '~' | sed 's/%/%25/g; s/~/%0A/g' | cut -c1-3800)"; }
note "$log" "exit code $code. $(tail -1 "$log" | cut -c1-300)
$(grep -E '^FAIL ' "$log" | sed 's/  (.*//' | cut -c1-170 | head -24)"
why="$(grep -E 'FAILED|threw|^FAIL .*\[|error( [A-Z]+[0-9]+)?:|ERROR: |CMake Error|SUMMARY|undefined (symbol|reference)|Undefined symbols|referenced from|No such file|Assertion|Segmentation|terminate called' "$log" | grep -v 'Wno-error' | awk '{ k = substr($0, 1, 60) } !seen[k]++' | cut -c1-330 | head -14)"; note "$log, why" "$why"
[ "$why" ] || note "$log, the end of it" "$(grep -v '^ *$' "$log" | tail -12 | cut -c1-300)"
# A program that crashed says nothing itself. What it did last is in the log, and where it was in what the system kept of it, if it was asked to.
if [ $code -gt 128 ]; then
    note "$log, the last it said" "$(tail -6 "$log" | cut -c1-300)"
    for c in core.*; do [ -f "$c" ] && [ "$CI_PROGRAM" ] && command -v gdb > /dev/null || continue; gdb -q -batch -ex 'bt 26' "$CI_PROGRAM" "$c" > "$log.where.log" 2>&1; note "$log, where" "$(grep '^#' "$log.where.log" | cut -c1-145)"; break; done
fi
exit $code
