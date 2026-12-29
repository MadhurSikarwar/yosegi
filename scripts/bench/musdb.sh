#!/bin/bash
# Fetches the short clips of MUSDB18 (150 songs with 7 seconds each, 147 MB) and takes the 50 songs apart that no model has been trained with.
# The recordings are for research and teaching only, and not for sale. They are used to measure the models and are not kept or passed on. Needs FFmpeg.
# Usage: musdb.sh FOLDER
set -e; to="$1"; mkdir -p "$to"; tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
curl -sSL --retry 4 -o "$tmp/a.zip" https://github.com/sigsep/sigsep-mus-db/releases/download/v0.4.0/MUSDB18-7-STEMS.zip; unzip -q "$tmp/a.zip" 'test/*' -d "$tmp"
i=0; for f in "$tmp"/test/*.mp4; do i=$((i+1)); d="$to/$(printf %02d $i)"; mkdir -p "$d"; n=0; for s in drums bass other vocals; do n=$((n+1)); ffmpeg -v error -nostdin -y -i "$f" -map 0:$n -ac 2 -ar 44100 -f f32le "$d/$s.f32"; done; done; echo "$i songs"
