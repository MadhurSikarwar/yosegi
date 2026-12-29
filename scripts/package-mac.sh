#!/bin/bash
# Makes Yosegi-macOS.dmg from an app that is built already: a window in which Yosegi is dragged to the folder Applications.
# Usage: package-mac.sh BUILD_FOLDER FFMPEG_FOLDER OUTPUT_FOLDER
# With APPLE_IDENTITY (a "Developer ID Application" certificate in the keychain) it is signed with that, and with APPLE_PROFILE (made with notarytool store-credentials) Apple looks at it. Without both, macOS asks before the first start. docs/RELEASE.md says more.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"; built="$1"; ff="$2"; mkdir -p "$3"; out="$(cd "$3" && pwd)"; stage="$(mktemp -d)"; trap 'rm -rf "$stage"' EXIT; app="$(find "$built" -type d -name Yosegi.app | head -1)"; [ "$app" ] || { echo "error: there is no Yosegi.app in $built"; exit 1; }
cp -R "$app" "$stage/Yosegi.app"; in="$stage/Yosegi.app/Contents"; install -m 755 "$ff/ffmpeg" "$ff/ffprobe" "$in/MacOS/"; rm -rf "$in/Resources/helper"; mkdir -p "$in/Resources/helper"; for f in separate.py networks.py requirements.txt requirements-cpu.txt requirements-mac.txt; do install -m 644 "$root/helper/$f" "$in/Resources/helper/"; done; install -m 755 "$root/helper/setup.sh" "$in/Resources/helper/"
install -m 644 "$root/LICENSE" "$in/Resources/Licence of Yosegi.txt"; install -m 644 "$root/docs/LICENCES.txt" "$in/Resources/Licences.txt"; install -m 644 "$ff/Licence of FFmpeg.txt" "$in/Resources/"; strip -x "$in/MacOS/Yosegi"; xattr -cr "$stage/Yosegi.app"
cat > "$stage/rights.plist" <<'P'
<?xml version="1.0" encoding="UTF-8"?><!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict><key>com.apple.security.device.audio-input</key><true/><key>com.apple.security.cs.disable-library-validation</key><true/><key>com.apple.security.cs.allow-unsigned-executable-memory</key><true/><key>com.apple.security.cs.allow-jit</key><true/></dict></plist>
P
# Programs inside come first. Plugins of other makers are loaded by Yosegi, so it says that it wants that.
who="${APPLE_IDENTITY:--}"; how=(--force --sign "$who"); [ "$who" = - ] || how+=(--options runtime --timestamp); codesign "${how[@]}" "$in/MacOS/ffmpeg" "$in/MacOS/ffprobe"; codesign "${how[@]}" --entitlements "$stage/rights.plist" "$stage/Yosegi.app"; codesign --verify --deep --strict "$stage/Yosegi.app"
mkdir "$stage/window"; mv "$stage/Yosegi.app" "$stage/window/"; ln -s /Applications "$stage/window/Applications"
[ "$who" = - ] && cat > "$stage/window/Read me first.txt" <<'T'
This version for the Mac is experimental: it may or may not work.
Keep copies of your recordings, and tell us what goes wrong: https://github.com/MadhurSikarwar/yosegi/issues

1. Drag Yosegi onto the folder Applications beside it.
2. Open Applications and double-click Yosegi.

The first time, macOS says that it cannot check Yosegi, because Yosegi is not signed with a certificate from Apple yet.
Then open System Settings, choose Privacy & Security, scroll down, and choose "Open Anyway" beside Yosegi. You need to do that only once.

When Yosegi asks for the microphone, allow it. Without that macOS lets it record only silence.
T
hdiutil create -quiet -volname Yosegi -srcfolder "$stage/window" -fs HFS+ -format UDZO -imagekey zlib-level=9 -ov "$out/Yosegi-macOS.dmg"
if [ "$who" != - ]; then codesign --force --sign "$who" --timestamp "$out/Yosegi-macOS.dmg"; [ "${APPLE_PROFILE:-}" ] && { xcrun notarytool submit "$out/Yosegi-macOS.dmg" --keychain-profile "$APPLE_PROFILE" --wait; xcrun stapler staple "$out/Yosegi-macOS.dmg"; }; fi
cd "$out"; shasum -a 256 Yosegi-macOS.dmg > Yosegi-macOS.dmg.sha256; ls -l Yosegi-macOS.dmg | awk '{printf "%s, %.1f MB\n", $9, $5 / 1000000}'; echo DONE
