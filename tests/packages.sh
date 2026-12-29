#!/bin/bash
# Tries the finished packages on a computer that has never seen Yosegi: installs, starts, looks at what is inside, and removes. Only in CI, because it installs for real.
# Usage: packages.sh FOLDER_WITH_THE_PACKAGES
[ "$CI" ] || { echo "This installs Yosegi for real. It only runs in CI."; exit 1; }
root="$(cd "$(dirname "$0")/.." && pwd)"; in="$(cd "$1" && pwd)"; work="$(mktemp -d)"; bad=0; export YOSEGI_HOME="$work/home"; mkdir -p "$YOSEGI_HOME"
check() { what="$1"; shift; if "$@" > "$work/said" 2>&1; then echo "ok   $what"; else bad=$((bad + 1)); echo "FAIL $what  [$(tail -2 "$work/said" | tr '\n' ' ' | cut -c1-300)]"; fi; }
# Starts it, waits, and sees whether it still runs and has made itself at home.
runs() { echo "" > "$work/log"; "$@" > "$work/log" 2>&1 & p=$!; for i in $(seq 40); do sleep 0.5; kill -0 $p 2>/dev/null || { echo "it ended after $i halves of a second"; tail -3 "$work/log"; return 1; }; done; kill $p; sleep 1; kill -9 $p 2>/dev/null; pkill -9 -x Yosegi; [ -d "$YOSEGI_HOME" ] && [ "$(ls "$YOSEGI_HOME")" ]; }
# What it costs to have it open without doing anything: the time until it has made itself at home, its memory, and how much of one processor it takes.
costs()
{
    rm -rf "$YOSEGI_HOME"; mkdir -p "$YOSEGI_HOME"; t=$(perl -MTime::HiRes=time -e 'printf "%d", time * 1000'); "$@" > /dev/null 2>&1 & for i in $(seq 400); do [ "$(ls "$YOSEGI_HOME")" ] && break; sleep 0.02; done; u=$(perl -MTime::HiRes=time -e 'printf "%d", time * 1000'); sleep 8; id=$(pgrep -x Yosegi | head -1); [ "$id" ] || return 1
    used() { ps -o time= -p "$id" | awk -F: '{ n = 0; for (i = 1; i <= NF; i++) n = n * 60 + $i; print n }'; }; if [ -r "/proc/$id/stat" ]; then used() { awk -v h="$(getconf CLK_TCK)" '{ print ($14 + $15) / h }' "/proc/$id/stat"; }; fi
    a=$(used); sleep 10; b=$(used); m=$(ps -o rss= -p "$id"); echo "it is there after $((u - t)) ms, takes $((m / 1024)) MB, and $(awk -v a="$a" -v b="$b" 'BEGIN { printf "%.1f", (b - a) * 10 }') % of one processor when nothing happens" | tee "$work/costs"; pkill -x Yosegi; sleep 1; pkill -9 -x Yosegi; return 0
}
tools() { "$1/ffmpeg" -v error -f lavfi -i sine=d=1 -af aresample=44100:resampler=soxr -c:a libmp3lame -y "$work/a.mp3" && "$1/ffprobe" -v error -show_entries stream=codec_name -of csv=p=0 "$work/a.mp3" | grep -q mp3; }
sums() { (cd "$in" && if command -v sha256sum > /dev/null; then sha256sum -c "$1.sha256"; else shasum -a 256 -c "$1.sha256"; fi); }
no_paths() { ! grep -aoE '/(home|Users)/runner[a-z]*/[A-Za-z0-9_./-]{4,60}' "$1" | grep -v juce-src | sort -u | head -3 | grep .; }
if [ "$(uname)" = Darwin ]; then
    check "the checksum fits" sums Yosegi-macOS.dmg; check "it opens" hdiutil attach -quiet -nobrowse -readonly -mountpoint "$work/disk" "$in/Yosegi-macOS.dmg"; check "it has the app and the folder to drag it to" test -d "$work/disk/Yosegi.app" -a -L "$work/disk/Applications"
    check "it can be copied" cp -R "$work/disk/Yosegi.app" "$work/"; hdiutil detach -quiet "$work/disk"; m="$work/Yosegi.app/Contents"; check "its signature is whole" codesign --verify --deep --strict "$work/Yosegi.app"; check "it is for both kinds of Mac" lipo "$m/MacOS/Yosegi" -verify_arch arm64 x86_64; check "so is FFmpeg" lipo "$m/MacOS/ffmpeg" -verify_arch arm64 x86_64
    check "it says why it wants the microphone" /usr/libexec/PlistBuddy -c "Print :NSMicrophoneUsageDescription" "$m/Info.plist"; check "it knows its projects" grep -q yosegi "$m/Info.plist"; check "FFmpeg works" tools "$m/MacOS"; check "it starts and goes on running" runs "$m/MacOS/Yosegi"; res="$m/Resources"; program="$m/MacOS/Yosegi"; check "what it costs" costs "$m/MacOS/Yosegi"; cat "$work/costs"
else
    check "the checksum of the .deb fits" sums Yosegi-Linux.deb; check "it installs, with everything that it needs" sudo apt-get install -y "$in/Yosegi-Linux.deb"; check "it is in the menu" desktop-file-validate /usr/share/applications/yosegi.desktop; check "it is on the PATH" command -v yosegi
    check "FFmpeg works" tools /usr/lib/yosegi; check "it starts and goes on running" runs xvfb-run -a yosegi; res=/usr/lib/yosegi; program=/usr/lib/yosegi/Yosegi; check "nothing is missing" bash -c "! ldd $program | grep 'not found'"
    check "what it costs" costs xvfb-run -a yosegi; cat "$work/costs"; check "the checksum of the AppImage fits" sums Yosegi-Linux.AppImage; chmod +x "$in/Yosegi-Linux.AppImage"; # as everybody has to do who downloads it
    rm -rf "$YOSEGI_HOME"; mkdir -p "$YOSEGI_HOME"; check "the AppImage starts and goes on running" runs xvfb-run -a "$in/Yosegi-Linux.AppImage" --appimage-extract-and-run
fi
# Separating songs, set up for real and tried with strokes, a drone and a voice that are made up here.
separates()
{
    sh "$res/helper/setup.sh" separation --cpu || return 1; py="$YOSEGI_HOME/python/bin/python3"; mkdir -p "$work/out"; "$py" -I "$root/scripts/compare_stems.py" make "$work/in.f32" 12 && for model in htdemucs scnet; do "$py" -I -u "$res/helper/separate.py" "$work/in.f32" 2 48000 $model cpu 1 "$work/out" > "$work/separate.txt" 2>&1 || { tail -3 "$work/separate.txt"; return 1; }
    "$py" -I -c "import sys, numpy as np
x = np.fromfile(sys.argv[1] + '/in.f32', '<f4'); s = [np.fromfile(sys.argv[1] + '/out/' + n + '.f32', '<f4') for n in ('vocals', 'drums', 'bass', 'other')]
left = 10 * np.log10(np.square(x - sum(s)).mean() / np.square(x).mean()); print('the stems differ from the song by %.1f dB' % left); sys.exit(0 if left < -15 else 1)" "$work" || return 1; done # one network from the package of Demucs, and one of Yosegi's own
}
if [ "$(uname -sm)" != "Darwin x86_64" ]; then check "separating songs can be set up, and works" separates; else check "it says that separating needs an Apple processor" bash -c "sh '$res/helper/setup.sh' separation --cpu | grep -q 'Apple processor'"; fi
for f in "Licence of Yosegi.txt" "Licences.txt" "Licence of FFmpeg.txt" helper/setup.sh helper/separate.py helper/networks.py helper/requirements.txt; do check "$f is there" test -s "$res/$f"; done; check "the licence is there, word for word" cmp "$res/Licence of Yosegi.txt" "$root/LICENSE"; check "it names no folder of the computer that built it" no_paths "$program"
if [ "$(uname)" != Darwin ]; then check "it can be removed" sudo apt-get remove -y yosegi; check "and what is yours stays" test -d "$YOSEGI_HOME"; check "the program is gone" test ! -e /usr/lib/yosegi/Yosegi; fi
[ $bad = 0 ] && echo "all of it is good" || { echo "$bad PROBLEMS"; exit 1; }
