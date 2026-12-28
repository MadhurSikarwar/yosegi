#!/bin/sh
# Sets up what separates songs, on Linux and macOS. As setup.ps1 on Windows: nothing outside of Yosegi's folder is changed, nothing needs a password, and every file is used only if it is the very one that Yosegi was tested with.
# Usage: sh setup.sh [ffmpeg|separation] [--cpu] [--plan] [--update]
#   --cpu does without the graphics card, --plan only says what would be done, and --update puts the versions that Yosegi is tested with in the place of older ones that work.
part=separation; cpu=; plan=; update=; for a in "$@"; do case "$a" in ffmpeg|separation) part=$a;; --cpu) cpu=1;; --plan) plan=1;; --update) update=1;; *) echo "I do not know $a"; exit 2;; esac; done
here="$(cd "$(dirname "$0")" && pwd)"; data="${YOSEGI_HOME:-$HOME/.yosegi}"; system="$(uname -s)"; machine="$(uname -m)"; [ "$machine" = arm64 ] && machine=aarch64
say() { printf '%s\n' "$*"; }
sum() { if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi 2> /dev/null | cut -d' ' -f1; }
size() { [ -f "$1" ] && wc -c < "$1" | tr -d ' ' || echo 0; }

if [ "$part" = ffmpeg ]; then
    # It comes with Yosegi. Only a copy that somebody has built without it gets here.
    if [ "$system" = Darwin ]; then say "This copy of Yosegi came without FFmpeg. Download Yosegi again, or install FFmpeg with Homebrew: brew install ffmpeg"; else say "This copy of Yosegi came without FFmpeg. Download Yosegi again, or install FFmpeg with the software of your system"; fi; exit 1
fi

# A part of a file. Whatever this computer has for that: curl, wget, or the Python of the system. A connection that breaks off goes on from where it was, also the next time somebody tries.
part_of() # address, file, how much is there
{
    if command -v curl > /dev/null; then curl -sSfL --proto '=https' --proto-redir '=https' --connect-timeout 20 --speed-limit 1000 --speed-time 60 -C "$3" -o "$2" "$1" 2> /dev/null
    elif command -v wget > /dev/null; then wget -q -c --https-only --timeout=60 --tries=1 -O "$2" "$1"
    elif command -v python3 > /dev/null; then python3 -c 'import sys,urllib.request as u
q = u.Request(sys.argv[1], headers={"Range": "bytes=%s-" % sys.argv[3]}); r = u.urlopen(q, timeout=60); f = open(sys.argv[2], "ab" if r.status == 206 else "wb")
while True:
    b = r.read(1 << 18)
    if not b: break
    f.write(b)' "$1" "$2" "$3" 2> /dev/null
    else say "There is neither curl nor wget nor Python on this computer. Install curl with the software of your system, then try again."; exit 1; fi
}
get_file() # what it is, address, file, bytes, SHA-256
{
    [ -f "$3" ] && [ "$(sum "$3")" = "$5" ] && return; nothing=0
    while [ "$(size "$3")" != "$4" ] && [ $nothing -lt 3 ]; do
        have=$(size "$3"); [ "$have" -gt "$4" ] && { rm -f "$3"; have=0; }; part_of "$2" "$3" "$have" & loader=$!; shown=
        while kill -0 $loader 2> /dev/null; do now=$(($(size "$3") / 1000000)); [ "$now" != "$shown" ] && [ "$now" -gt 0 ] && say "Downloading $1, $now of $(($4 / 1000000)) MB"; shown=$now; sleep 0.4 2> /dev/null || sleep 1; done; wait $loader || :
        now=$(size "$3"); [ "$now" = "$4" ] && break; if [ "$now" -gt "$have" ]; then nothing=0; else nothing=$((nothing + 1)); fi
        [ $nothing -lt 3 ] && { if [ "$now" -gt 0 ]; then say "The connection was lost. Going on from there..."; else say "There is no connection. Trying again..."; fi; sleep "${YOSEGI_PAUSE:-3}"; }
    done
    [ "$(sum "$3")" = "$5" ] && return
    if [ "$(size "$3")" = "$4" ]; then rm -f "$3"; say "What was downloaded is not the $1 that was expected, so it was thrown away. Try again."; else say "$1 could not be downloaded. Check the connection to the internet, then try again. What is there already is kept."; fi; exit 1
}
# Runs pip and puts in plain words what it says. It says something itself when that is silent for long, because whoever waits for this script gives it up after ten minutes without a word.
step() # what, program, arguments
{
    what="$1"; shift; say "$what..."; [ "$plan" ] && { say "  would run: $*"; return; }; log="$data/setup.log"; : > "$log"; "$@" > "$log" 2>&1 & job=$!; line=0; quiet=0; begun=$(date +%s); now="$what"; far=
    while :; do
        over=; kill -0 $job 2> /dev/null || over=1; total=$(wc -l < "$log" | tr -d ' ')
        if [ "$total" -gt "$line" ]; then
            fresh="$(sed -n "$((line + 1)),${total}p" "$log" | tr '\r' '\n')"; line=$total
            p="$(printf '%s\n' "$fresh" | awk '$1 == "Progress" && $3 == "of" && $4 > 5000000 { a = $2; b = $4 } END { if (b) printf "%d of %d MB", a / 1000000, b / 1000000 }')"; [ "$p" ] && [ "$p" != "$far" ] && { say "$what, $p"; quiet=0; far=$p; }
            printf '%s\n' "$fresh" | grep -q '^Installing collected packages' && { now="$(say "$what" | sed 's/^Downloading/Unpacking/')"; say "$now..."; quiet=0; }
        fi
        [ "$over" ] && break; sleep 0.5 2> /dev/null || sleep 1; quiet=$((quiet + 1)); if [ $quiet -ge 40 ]; then m=$((($(date +%s) - begun) / 60)); say "$now, $(if [ $m -lt 1 ]; then echo less than a minute; elif [ $m = 1 ]; then echo 1 minute; else echo $m minutes; fi) so far..."; quiet=0; fi
    done
    wait $job || { grep -E '^ERROR' "$log" | tail -1; say "Failed: $what. Check the connection to the internet, then try again. What is there already is kept."; exit 1; }; rm -f "$log"
}

check='import torch, soxr, numpy, demucs.htdemucs; print(torch.cuda.is_available())'
works() { [ -x "$1" ] && "$1" -I -c "$check" 2> /dev/null; }
if [ "$YOSEGI_PYTHON" ]; then
    if [ "$(works "$YOSEGI_PYTHON")" ]; then say "Separation is ready, in the Python that YOSEGI_PYTHON names"; exit 0; fi
    say "YOSEGI_PYTHON names $YOSEGI_PYTHON, which cannot run Demucs. Yosegi does not change a Python of your own. Remove the variable, then try again."; exit 1
fi
folder="$data/python"; [ -z "$update" ] && ready="$(works "$folder/bin/python3")" && [ "$ready" ] && { say "Separation is ready"; exit 0; }

# The Python that its makers point to for uses like this one: a folder, which nothing else uses. PyTorch decides which computers can do it.
version=3.13.18; release=20261215; kind=cpu; room=4
case "$system-$machine" in
    Linux-x86_64) name=x86_64-unknown-linux-gnu; bytes=31647691; sha=ff74eb4cbfedf13968cb04545b4626bbcd1c05bf976f7dbaa625cb5143ef44b7;;
    Linux-aarch64) name=aarch64-unknown-linux-gnu; bytes=27388148; sha=6ba18019c976442543df14609e3c8d32943a85dff417900cea3fc9290a61748d;;
    Darwin-aarch64) name=aarch64-apple-darwin; bytes=22986874; sha=d48c41b0e03bb060c3a87e18b00e4b1947671fb0286fa6c9066e1637f40c82c8; kind=mac;;
    Darwin-x86_64) say "Separating songs needs a Mac with an Apple processor, because PyTorch is not made for Intel any more. Everything else in Yosegi works."; exit 1;;
    *) say "Separating songs is not possible on this kind of computer ($system, $machine). Everything else in Yosegi works."; exit 1;;
esac
[ "$system-$machine" = Linux-x86_64 ] && [ -z "$cpu" ] && command -v nvidia-smi > /dev/null && nvidia-smi -L > /dev/null 2>&1 && { kind=cu126-linux; room=14; }
[ "$plan" ] || mkdir -p "$data"; free=$(df -Pk "$data" 2> /dev/null | awk 'NR == 2 { print int($4 / 1048576) }'); [ -z "$plan" ] && [ "$free" ] && [ "$free" -lt $room ] && { say "There is not enough room in $data. Separation needs about $room GB."; exit 1; }

# Two at once would write into the same files. The second one waits here until the first one is done.
if [ -z "$plan" ]; then while ! mkdir "$data/setup.lock" 2> /dev/null; do other=$(cat "$data/setup.lock/id" 2> /dev/null); if [ "$other" ] && ! kill -0 "$other" 2> /dev/null; then rm -rf "$data/setup.lock"; continue; fi; say "Separation is being set up already. Waiting for that..."; sleep 5; done; echo $$ > "$data/setup.lock/id"; trap 'rm -rf "$data/setup.lock"' EXIT; trap 'exit 1' INT TERM HUP; fi

# Everything is put together beside its place and moved there once it works. An attempt that was interrupted goes on from where it was, and never stands in for one that is ready.
new="$folder.new"; python="$new/bin/python3"; url="https://github.com/astral-sh/python-build-standalone/releases/download/$release/cpython-$version%2B$release-$name-install_only_stripped.tar.gz"
say "Downloading Python $version, $((bytes / 1000000)) MB..."
if [ "$plan" ]; then say "  would download: $url"; elif [ "$("$python" -I -c 'import pip; print(1)' 2> /dev/null)" != 1 ]; then
    rm -rf "$new"; get_file Python "$url" "$data/python-$version.tar.gz" $bytes $sha; say "Unpacking Python..."; mkdir -p "$new" && tar -xzf "$data/python-$version.tar.gz" -C "$new" --strip-components 1 || { say "Python could not be unpacked. Is the disk full?"; exit 1; }
    [ "$("$python" -I -c 'import pip; print(1)' 2> /dev/null)" = 1 ] || { say "Python does not run on this computer"; exit 1; }; rm -f "$data/python-$version.tar.gz"
fi
case $kind in cpu|mac) index=https://download.pytorch.org/whl/cpu; say "This downloads about $([ $kind = mac ] && echo 150 || echo 300) MB.";; *) index=https://download.pytorch.org/whl/cu126; say "This downloads about 4 GB.";; esac
# The lists name every package with its version and the SHA-256 of its files. pip refuses a file that is any other, looks for nothing that is not in them, and takes only packages that are ready to use, so that none runs a program of its own now. Settings for other uses of pip on this computer do not count here.
run_pip() { what_="$1"; shift; if [ "$plan" ]; then step "$what_" python3 -m pip install "$@"; else step "$what_" "$python" -I -m pip --isolated install --disable-pip-version-check --progress-bar raw --retries 10 --resume-retries 20 --no-input --require-hashes --no-deps --only-binary :all: "$@"; fi; }
run_pip "Downloading PyTorch" --index-url $index --extra-index-url https://pypi.org/simple -r "$here/requirements-$kind.txt"
run_pip "Downloading Demucs" -r "$here/requirements.txt"
[ "$plan" ] && exit 0
say "Trying it out..."; [ "$(works "$python")" ] || { say "Separation was installed, but does not run on this computer: $("$python" -I -c "$check" 2>&1 | tail -1)"; exit 1; }
old="$folder.old"; rm -rf "$old"; [ -e "$folder" ] && mv "$folder" "$old"; mv "$new" "$folder" || { [ -e "$old" ] && mv "$old" "$folder"; say "Separation could not be put in its place"; exit 1; }; rm -rf "$old"
say "Separation is ready. The first run downloads the model."
