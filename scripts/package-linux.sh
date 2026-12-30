#!/bin/bash
# Makes the two packages for Linux from programs that are built already: Yosegi-Linux.deb for Ubuntu, Debian, Mint and their relatives, and Yosegi-Linux.AppImage, one file that runs on all others.
# Usage: package-linux.sh BUILD_FOLDER FFMPEG_FOLDER OUTPUT_FOLDER
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"; built="$1"; ff="$2"; mkdir -p "$3"; out="$(cd "$3" && pwd)"; version=$(sed -n 's/^project(Yosegi VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt"); stage="$(mktemp -d)"; trap 'rm -rf "$stage"' EXIT; machine=$(uname -m)
program="$(find "$built" -type f -name Yosegi -perm -u+x | head -1)"; [ "$program" ] || { echo "error: there is no Yosegi in $built"; exit 1; }; export SOURCE_DATE_EPOCH=1577836800

# What a crash can be read with goes beside the packages and never into them. The number that the linker gives the program says which file belongs to which.
if readelf -SW "$program" | grep -q "\.debug_info"; then mkdir -p "$out/../symbols"; objcopy --only-keep-debug "$program" "$out/../symbols/Yosegi.debug"; readelf -n "$program" | sed -n "s/.*Build ID: /build id /p" > "$out/../symbols/Yosegi.debug.txt"; fi

fill() # folder: everything that belongs to the program
{
    mkdir -p "$1/helper"; install -m 755 "$program" "$1/Yosegi"; strip "$1/Yosegi"; install -m 755 "$ff/ffmpeg" "$ff/ffprobe" "$1/"; install -m 644 "$root/LICENSE" "$1/Licence of Yosegi.txt"; install -m 644 "$root/docs/LICENCES.txt" "$1/Licences.txt"; install -m 644 "$ff/Licence of FFmpeg.txt" "$1/"; sed '/^<!-- downloads:begin /,/^<!-- downloads:end -->/d' "$root/README.md" > "$1/Read me.md"; chmod 644 "$1/Read me.md" # whoever reads it there has downloaded it already
    for f in separate.py networks.py requirements.txt requirements-cpu.txt requirements-cu126-linux.txt; do install -m 644 "$root/helper/$f" "$1/helper/"; done; install -m 755 "$root/helper/setup.sh" "$1/helper/"
}
desktop() # command
{
    printf '%s\n' '[Desktop Entry]' 'Type=Application' 'Name=Yosegi' 'GenericName=Audio workstation' 'Comment=Record, mix and master music, all on your own computer' "Exec=$1 %f" 'Icon=yosegi' 'Terminal=false' 'StartupWMClass=Yosegi' 'Categories=AudioVideo;Audio;Recorder;Sequencer;Mixer;' 'Keywords=music;recording;mixing;mastering;DAW;VST3;MIDI;' 'MimeType=application/x-yosegi;'
}
kind='<?xml version="1.0" encoding="UTF-8"?><mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info"><mime-type type="application/x-yosegi"><comment>Yosegi project</comment><glob pattern="*.yosegi"/></mime-type></mime-info>'

# --- .deb
d="$stage/deb"; fill "$d/usr/lib/yosegi"; mkdir -p "$d/usr/bin" "$d/usr/share/applications" "$d/usr/share/icons/hicolor/512x512/apps" "$d/usr/share/mime/packages" "$d/usr/share/doc/yosegi" "$d/DEBIAN"
printf '#!/bin/sh\nexec /usr/lib/yosegi/Yosegi "$@"\n' > "$d/usr/bin/yosegi"; chmod 755 "$d/usr/bin/yosegi"; desktop yosegi > "$d/usr/share/applications/yosegi.desktop"; install -m 644 "$root/assets/icon.png" "$d/usr/share/icons/hicolor/512x512/apps/yosegi.png"; echo "$kind" > "$d/usr/share/mime/packages/yosegi.xml"
printf '%s\n' 'Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/' 'Upstream-Name: Yosegi' 'Source: https://github.com/MadhurSikarwar/yosegi' '' 'Files: *' 'Copyright: 2026 Madhur Sikarwar' 'License: AGPL-3.0-only' ' The texts of this and all other licences are in /usr/lib/yosegi.' > "$d/usr/share/doc/yosegi/copyright"
arch=$([ "$machine" = aarch64 ] && echo arm64 || echo amd64)
cat > "$d/DEBIAN/control" <<C
Package: yosegi
Version: $version
Section: sound
Priority: optional
Architecture: $arch
Installed-Size: $(du -sk "$d/usr" | cut -f1)
Depends: libc6 (>= 2.35), libasound2t64 | libasound2, libfreetype6, libfontconfig1, libx11-6, libxext6, libxcursor1, libxinerama1, libxrandr2, libxrender1, libxi6
Recommends: curl
Maintainer: Madhur Sikarwar <MadhurSikarwar@users.noreply.github.com>
Homepage: https://github.com/MadhurSikarwar/yosegi
Description: Record, mix and master music
 Yosegi records and edits sound, mixes it with 22 effects and your VST3
 plugins, separates songs into their instruments, and exports WAV, FLAC,
 MP3, AAC, Opus and MP4. All of it happens on your own computer.
C
find "$d" -type d -exec chmod 755 {} +; find "$d" -exec touch -hd @$SOURCE_DATE_EPOCH {} +; dpkg-deb --root-owner-group -Zxz --build "$d" "$out/Yosegi-Linux.deb" > /dev/null

# --- AppImage: a file system in a file, behind a small program that opens it. That one is always the same to the last bit.
a="$stage/app"; fill "$a/usr/lib/yosegi"; desktop Yosegi > "$a/yosegi.desktop"; cp "$root/assets/icon.png" "$a/yosegi.png"; ln -s yosegi.png "$a/.DirIcon"; printf '#!/bin/sh\nexec "$(dirname "$(readlink -f "$0")")/usr/lib/yosegi/Yosegi" "$@"\n' > "$a/AppRun"; chmod 755 "$a/AppRun"
case $machine in x86_64) sum=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d;; aarch64) sum=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444;; esac
curl -sSfL --retry 5 --proto '=https' --proto-redir '=https' -o "$stage/runtime" "https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-$machine"; echo "$sum  $stage/runtime" | sha256sum -c --quiet
mksquashfs "$a" "$stage/files" -root-owned -noappend -comp zstd -Xcompression-level 19 -no-progress -quiet > /dev/null; cat "$stage/runtime" "$stage/files" > "$out/Yosegi-Linux.AppImage"; chmod 755 "$out/Yosegi-Linux.AppImage"
cd "$out"; for f in Yosegi-Linux.deb Yosegi-Linux.AppImage; do sha256sum $f > $f.sha256; ls -l $f | awk '{printf "%s, %.1f MB\n", $9, $5 / 1000000}'; done; echo DONE
