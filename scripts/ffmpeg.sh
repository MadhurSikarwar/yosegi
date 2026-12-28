#!/bin/bash
# Builds the FFmpeg that comes with Yosegi on Linux and macOS, and nothing that Yosegi does not need: no network, no devices, no libraries of the computer that builds it.
# Usage: ffmpeg.sh OUTPUT_FOLDER            on macOS for both kinds of processors in one file
# Afterwards the folder has ffmpeg, ffprobe, "Licence of FFmpeg.txt", and in sources/ everything they were made of. The GPL asks for that: whoever hands the programs on has to offer these files as well.
set -euo pipefail
ffmpeg=9.1; x264=b35605ace3ddf7c1a5d67a2eb553f034aef41d55; mkdir -p "$1"; out="$(cd "$1" && pwd)"; here="$(cd "$(dirname "$0")" && pwd)"; work="${WORK:-$(mktemp -d)}"; mkdir -p "$work" "$out/sources"; jobs=$(getconf _NPROCESSORS_ONLN); mac=$([ "$(uname)" = Darwin ] && echo 1 || echo "")
sum() { if [ "$mac" ]; then shasum -a 256 "$1"; else sha256sum "$1"; fi | cut -d' ' -f1; }
# Every source is this one to the last bit, or nothing is built.
fetch() { f="$out/sources/$(basename "$1")"; [ -f "$f" ] && [ "$(sum "$f")" = "$2" ] || curl -sSfL --retry 5 --proto '=https' --proto-redir '=https' -o "$f" "$1"; [ "$(sum "$f")" = "$2" ] || { echo "error: $1 is not the file that was expected, but $(sum "$f")"; exit 1; }; }
fetch https://ffmpeg.org/releases/ffmpeg-$ffmpeg.tar.xz 1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
fetch https://downloads.sourceforge.net/project/lame/lame/4.1/lame-4.1.tar.gz 9e429838b6f7d222c1c8b13aba22adf51a3dbb5e85ef835a1a9dc3d17967bb11
fetch https://ftp.osuosl.org/pub/xiph/releases/opus/opus-1.6.1.tar.gz 6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1
fetch https://downloads.sourceforge.net/project/soxr/soxr-0.1.3-Source.tar.xz b111c15fdc8c029989330ff559184198c161100a59312f5dc19ddeb9b5a15889
if [ ! -f "$out/sources/x264-${x264:0:8}.tar.gz" ]; then rm -rf "$work/x264.git"; git init -q "$work/x264.git"; git -C "$work/x264.git" fetch -q --depth 1 https://code.videolan.org/videolan/x264.git $x264; [ "$(git -C "$work/x264.git" rev-parse FETCH_HEAD)" = $x264 ]; git -C "$work/x264.git" archive --prefix="x264-${x264:0:8}/" --format=tar.gz -o "$out/sources/x264-${x264:0:8}.tar.gz" FETCH_HEAD; fi
cp "$here/ffmpeg.sh" "$out/sources/"

build() # processor, or nothing for the one of this computer
{
    a="$1"; w="$work/${a:-here}"; p="$w/lib"; rm -rf "$w"; mkdir -p "$w" "$p"; for f in "$out"/sources/*.tar.*; do tar -xf "$f" -C "$w"; done
    host=""; cross=""; flags="-O2"; [ "$mac" ] && flags="$flags -arch $a -mmacosx-version-min=11.0" && host="--host=$([ "$a" = arm64 ] && echo aarch64 || echo x86_64)-apple-darwin"; export CFLAGS="$flags" CXXFLAGS="$flags" LDFLAGS="$([ "$mac" ] && echo "$flags")" PKG_CONFIG_LIBDIR="$p/lib/pkgconfig"
    (cd "$w"/lame-4.1 && ./configure -q $host --prefix="$p" --disable-shared --enable-static --disable-frontend --disable-decoder && make -s -j"$jobs" && make -s install)
    (cd "$w"/opus-1.6.1 && ./configure -q $host --prefix="$p" --disable-shared --enable-static --disable-doc --disable-extra-programs && make -s -j"$jobs" && make -s install)
    (cd "$w"/soxr-0.1.3-Source && cmake -S . -B b -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_INSTALL_PREFIX="$p" -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF -DWITH_OPENMP=OFF -DBUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF -DWITH_LSR_BINDINGS=OFF ${mac:+-DCMAKE_OSX_ARCHITECTURES=$a -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 -DCMAKE_SYSTEM_PROCESSOR=$a} > /dev/null && cmake --build b -j "$jobs" > /dev/null && cmake --install b > /dev/null)
    (cd "$w"/x264-* && ./configure $host ${mac:+--extra-cflags="$flags" --extra-ldflags="$flags" --extra-asflags="-arch $a"} --prefix="$p" --enable-static --enable-pic --disable-cli --disable-opencl --disable-lavf --disable-swscale > /dev/null && make -s -j"$jobs" && make -s install)
    [ "$mac" ] && cross="--arch=$a --enable-cross-compile --target-os=darwin --host-cc=clang"; echo "Requires.private:" > /dev/null
    (cd "$w/ffmpeg-$ffmpeg" && ./configure $cross --cc="${CC:-$([ "$mac" ] && echo clang || echo gcc)}" --prefix="$p" --pkg-config-flags=--static --extra-cflags="$flags -I$p/include" --extra-ldflags="-L$p/lib $([ "$mac" ] && echo "$flags" || echo -static)" --extra-libs="-lm $([ "$mac" ] || echo -lpthread)" --extra-version=yosegi \
        --disable-autodetect --disable-shared --enable-static --disable-debug --disable-doc --disable-ffplay --disable-network --disable-devices --enable-indev=lavfi --enable-gpl --enable-version3 --enable-zlib --enable-libsoxr --enable-libmp3lame --enable-libopus --enable-libx264 > configure.log || { tail -30 ffbuild/config.log; exit 1; }
     make -s -j"$jobs" ffmpeg ffprobe); strip "$w/ffmpeg-$ffmpeg/ffmpeg" "$w/ffmpeg-$ffmpeg/ffprobe"
}
if [ "$mac" ]; then build arm64; build x86_64; for n in ffmpeg ffprobe; do lipo -create "$work/arm64/ffmpeg-$ffmpeg/$n" "$work/x86_64/ffmpeg-$ffmpeg/$n" -output "$out/$n"; codesign -f -s - "$out/$n"; done; src="$work/arm64"
else build ""; for n in ffmpeg ffprobe; do cp "$work/here/ffmpeg-$ffmpeg/$n" "$out/$n"; done; src="$work/here"; fi

{
    echo "ffmpeg and ffprobe are programs of their own, which Yosegi starts to open and save files. They are FFmpeg $ffmpeg (https://ffmpeg.org) with LAME 4.1, Opus 1.6.1, x264 ${x264:0:8} and the SoX Resampler Library 0.1.3, unchanged, and are under the GNU General Public License, version 3 or later. What they were made of, with the script that makes them, is beside each release of Yosegi as ffmpeg-sources.tar."; echo
    for f in "ffmpeg-$ffmpeg/COPYING.GPLv3" "lame-4.1/COPYING" "opus-1.6.1/COPYING" "x264-${x264:0:8}/COPYING" "soxr-0.1.3-Source/LICENCE" "soxr-0.1.3-Source/COPYING.LGPL"; do echo "==================== $f"; echo; cat "$src/$f"; echo; done
} > "$out/Licence of FFmpeg.txt"
# It has to be able to do all that Yosegi asks of it.
"$out/ffmpeg" -hide_banner -version | head -3; for x in "encoders libmp3lame" "encoders libopus" "encoders libx264" "protocols fd" "filters ebur128" "decoders dca" "decoders mp3float"; do set -- $x; "$out/ffmpeg" -hide_banner -$1 2>/dev/null | grep -qw "$2" || { echo "error: this FFmpeg has no $2"; exit 1; }; done
"$out/ffmpeg" -v error -f lavfi -i sine=d=0.2 -af aresample=44100:resampler=soxr -f null -; "$out/ffmpeg" -hide_banner -protocols 2>/dev/null | grep -qwE 'tcp|http|https' && { echo "error: this FFmpeg can reach the network"; exit 1; }
if [ "$mac" ]; then lipo -archs "$out/ffmpeg"; otool -L "$out/ffmpeg" | grep -vE '/usr/lib|/System|ffmpeg' && { echo "error: it needs something of this computer"; exit 1; }; else { ldd "$out/ffmpeg" 2>&1 || true; } | grep -qE 'not a dynamic|statically linked' || { echo "error: it needs something of this computer"; exit 1; }; fi
ls -l "$out" | awk '{print $5, $9, $10, $11}'; echo DONE
