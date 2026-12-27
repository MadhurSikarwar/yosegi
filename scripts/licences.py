"""Collects the licence texts of everything that is inside Yosegi.exe into docs/LICENCES.txt, which the installer puts beside the program.

Most of these licences ask for that: whoever gets the program has to get their text as well.
Usage: licences.py JUCE_FOLDER            writes the file
       licences.py JUCE_FOLDER --check    says whether it is complete and up to date
Nothing is downloaded. The texts are those in the source of JUCE. That of the GPL is kept from the file as it is.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TARGET = ROOT / "docs" / "LICENCES.txt"
CODECS, IMAGES = "modules/juce_audio_formats/codecs/", "modules/juce_graphics/image_formats/"
VST3 = "modules/juce_audio_processors_headless/format_types/VST3_SDK/"
# What is compiled into the program, by the names in docs/THIRD-PARTY.md, and where its text is.
PARTS = [
    ("JUCE, under the GNU Affero General Public License, version 3", "modules/juce_gui_extra/native/typescript/webview-interop/LICENSE-AGPL.md"),
    ("ASIO SDK, used under the GNU General Public License, version 3", "modules/juce_audio_devices/native/asio/LICENSE.txt"),
    ("VST3 SDK", VST3 + "LICENSE.txt"),
    ("VST3 SDK, base", VST3 + "base/LICENSE.txt"),
    ("VST3 SDK, plugin interfaces", VST3 + "pluginterfaces/LICENSE.txt"),
    ("VST3 SDK, public.sdk", VST3 + "public.sdk/LICENSE.txt"),
    ("FLAC", CODECS + "flac/Flac Licence.txt"),
    ("libogg", CODECS + "ogg/COPYING"),
    ("libvorbis", CODECS + "vorbis/COPYING"),
    ("Opus", CODECS + "opus/opus/COPYING"),
    ("opusfile", CODECS + "opus/opusfile/COPYING"),
    ("libopusenc", CODECS + "opus/libopusenc/COPYING"),
    ("zlib", "modules/juce_core/zip/zlib/LICENSE"),
    ("libpng", IMAGES + "pnglib/LICENSE"),
    ("jpeglib", IMAGES + "jpglib/README"),
    ("libwebp", IMAGES + "libwebp/COPYING"),
    ("LunaSVG", "modules/juce_graphics/drawables/lunasvg/LICENSE"),
    ("PlutoVG", "modules/juce_graphics/drawables/lunasvg/plutovg/LICENSE"),
    ("HarfBuzz", "modules/juce_graphics/fonts/harfbuzz/COPYING"),
    ("SheenBidi", "modules/juce_graphics/unicode/sheenbidi/LICENSE"),
    ("Chromium cubic_bezier", "modules/juce_animation/detail/chromium/cubic_bezier.cc"),
]
CHROMIUM = """Copyright 2014 The Chromium Authors

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

   * Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
   * Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or other materials provided with the distribution.
   * Neither the name of Google LLC nor the names of its contributors may be used to endorse or promote products derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE."""
GPL = "The GNU General Public License, version 3"
LINE = "=" * 100


def clean(text: str) -> str:
    return "\n".join(l.rstrip() for l in text.replace("\r\n", "\n").replace("\f", "").split("\n")).strip("\n")


def main() -> int:
    juce, check = Path(sys.argv[1]), "--check" in sys.argv
    pinned = re.search(r"GIT_TAG ([0-9a-f]{40})", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")).group(1)
    old = TARGET.read_text(encoding="utf-8") if TARGET.exists() else ""
    head = f"""Yosegi contains the work of others. This file has their licences.

What each part is for, and what is only downloaded when you ask for it, is in docs/THIRD-PARTY.md of the source at https://github.com/MadhurSikarwar/yosegi. JUCE is that of commit {pinned}.
This software is based in part on the work of the Independent JPEG Group. "VST" and "ASIO" are trademarks of Steinberg Media Technologies GmbH.
"""
    out = [head]
    for name, where in PARTS:
        text = (juce / where).read_text(encoding="utf-8", errors="replace")
        if name == "Chromium cubic_bezier":
            if "Chromium Authors" not in text:
                raise SystemExit("The licence of cubic_bezier is another one now")
            text = CHROMIUM
        out.append(f"{LINE}\n{name}\n{LINE}\n\n{clean(text)}\n")
    out.append(f"{LINE}\nIBM Plex Sans Condensed\n{LINE}\n\n{clean((ROOT / 'assets/fonts/LICENSE.txt').read_text(encoding='utf-8'))}\n")
    gpl = old.partition(f"{LINE}\n{GPL}\n{LINE}\n\n")[2]
    for i, a in enumerate(sys.argv):
        if a == "--gpl":
            gpl = clean(Path(sys.argv[i + 1]).read_text(encoding="utf-8")) + "\n"
    if "GNU GENERAL PUBLIC LICENSE" not in gpl or "Version 3, 29 June 2007" not in gpl:
        raise SystemExit("The text of the GPL is missing. Give it with --gpl FILE")
    out.append(f"{LINE}\n{GPL}\n{LINE}\n\n{gpl}")
    text = "\n".join(out)
    if check:
        print("docs/LICENCES.txt is up to date" if text == old else "docs/LICENCES.txt is not that of this JUCE. Run scripts/licences.py")
        return 0 if text == old else 1
    TARGET.write_text(text, encoding="utf-8", newline="\n")
    print(f"{len(PARTS) + 2} texts, {len(text)} letters")
    return 0


if __name__ == "__main__":
    sys.exit(main())
