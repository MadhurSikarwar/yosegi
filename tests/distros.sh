#!/bin/bash
# Tries the finished Linux packages in the container of a distribution that has nothing on it: installs the .deb where there is apt, and starts the AppImage everywhere. Only in CI, as root in a container that is thrown away.
# Usage: distros.sh FOLDER_WITH_THE_PACKAGES
[ "$CI" ] || { echo "This installs Yosegi for real. It only runs in CI."; exit 1; }
in="$(cd "$1" && pwd)"; work="$(mktemp -d)"; bad=0; export YOSEGI_HOME="$work/home" HOME="$work/home" DEBIAN_FRONTEND=noninteractive; mkdir -p "$HOME"; . /etc/os-release; echo "     $PRETTY_NAME, $(ldd --version | head -1)"
check() { what="$1"; shift; if "$@" > "$work/said" 2>&1; then echo "ok   $what"; else bad=$((bad + 1)); echo "FAIL $what  [$(tail -3 "$work/said" | tr '\n' ' ' | cut -c1-400)]"; fi; }
runs() { "$@" > "$work/log" 2>&1 & p=$!; for i in $(seq 24); do sleep 0.5; kill -0 $p 2> /dev/null || { echo "it ended after $i halves of a second"; tail -4 "$work/log"; return 1; }; done; kill $p; sleep 1; for q in /proc/[0-9]*; do case "$(readlink "$q/exe")" in */Yosegi) kill -9 "${q#/proc/}";; esac; done 2> /dev/null; sleep 1; [ "$(ls "$YOSEGI_HOME")" ]; } # the next one would only wake the one that still runs
tools() { "$1/ffmpeg" -v error -f lavfi -i sine=d=1 -c:a libmp3lame -y "$work/a.mp3" && "$1/ffprobe" -v error -show_entries stream=codec_name -of csv=p=0 "$work/a.mp3" | grep -q mp3; }
if command -v apt-get > /dev/null; then
    apt-get update -q > /dev/null; check "the .deb installs, with everything that it needs" apt-get install -y "$in/Yosegi-Linux.deb"; check "nothing is missing" bash -c "! ldd /usr/lib/yosegi/Yosegi | grep 'not found'"; apt-get install -y xvfb > /dev/null 2>&1
    check "it starts and goes on running" runs xvfb-run -a yosegi; check "FFmpeg works" tools /usr/lib/yosegi; check "it can be removed" apt-get remove -y yosegi; check "it is gone" test ! -e /usr/lib/yosegi/Yosegi
else
    dnf install -y -q xorg-x11-server-Xvfb findutils > /dev/null 2>&1
fi
# The AppImage brings less along than the .deb asks for: what every desktop has is taken from the system. A bare container has no desktop, so that comes first.
if command -v dnf > /dev/null; then dnf install -y -q freetype fontconfig alsa-lib libX11 libXext libXinerama libXrandr libXcursor libXrender google-noto-sans-fonts > /dev/null 2>&1; fi
rm -rf "$YOSEGI_HOME"; mkdir -p "$YOSEGI_HOME"; cp "$in/Yosegi-Linux.AppImage" "$work/"; chmod +x "$work/Yosegi-Linux.AppImage"; (cd "$work" && ./Yosegi-Linux.AppImage --appimage-extract > /dev/null); check "nothing is missing for the AppImage" bash -c "! ldd \$(find '$work/squashfs-root' -name Yosegi -type f | head -1) | grep 'not found'"
check "the AppImage starts and goes on running" runs xvfb-run -a "$work/Yosegi-Linux.AppImage" --appimage-extract-and-run
# Two models, one from each server, with the Python that Yosegi sets up. Every system keeps the list of whom it trusts in another place.
if command -v apt-get > /dev/null; then apt-get install -y curl ca-certificates > /dev/null 2>&1; fi
helper="$(dirname "$(find "$work/squashfs-root" -name separate.py | head -1)")"; model() { "$YOSEGI_HOME/python/bin/python3" -I -u "$helper/separate.py" --get "$1" && ls "$YOSEGI_HOME/models" | grep -q "$2"; }
check "separating songs can be set up" sh "$helper/setup.sh" separation --cpu; check "a model comes from GitHub" model scnet scnet_checkpoint; check "and one from Hugging Face" model htdemucs_6s 5c90dfd2
[ $bad = 0 ] && echo "DONE" || { echo "$bad PROBLEMS"; exit 1; }
