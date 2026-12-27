# What Yosegi is made of, and under which terms

This page says what is inside the programs, what is downloaded later, and what follows from the licences. It is a list and no legal advice. Versions and checksums of everything that is downloaded are in [sbom.cdx.json](sbom.cdx.json). The licences of what comes with JUCE are those that JUCE names itself, in `JUCE.spdx.json` of version 9.0.7.

## Inside Yosegi.exe and YosegiSetup.exe

| Part | Version | Licence | What for |
|---|---|---|---|
| JUCE | 9.0.7, at the commit named in `CMakeLists.txt` | AGPL-3.0-only, or a commercial one that Yosegi does not have | Windows, sound cards, plugins, files |
| ASIO SDK | 2.3 | GPL-3.0-only, or Steinberg's own, which Yosegi does not have | ASIO drivers |
| VST3 SDK | 3.8.0 | MIT | VST3 plugins |
| pslextensions | | Public domain | VST3 plugins |
| FLAC, libogg, libvorbis | 1.5.0, 1.3.6, 1.3.7 | BSD-3-Clause | Come with JUCE's formats. Yosegi itself reads and writes files with FFmpeg |
| Opus, opusfile, libopusenc | 1.6.1, 0.12, 0.3 | BSD-3-Clause | The same |
| zlib | 1.3.2 | Zlib | The archive in the installer |
| libpng, jpeglib, libwebp | 1.6.58, 10.0, 1.6.0 | libpng-2.0, IJG, BSD-3-Clause | Pictures |
| LunaSVG, PlutoVG | 3.5.0, 1.3.2 | MIT | Drawings |
| HarfBuzz, SheenBidi | 15.0.0, 2.9.0 | MIT-Modern-Variant, Apache-2.0 | Text |
| Chromium cubic_bezier | | BSD-3-Clause | Comes with JUCE |
| IBM Plex Sans Condensed | | OFL-1.1, in [assets/fonts/LICENSE.txt](../assets/fonts/LICENSE.txt) | The typeface |

This software is based in part on the work of the Independent JPEG Group.

## Not inside, and only installed when somebody asks for it

"Set up extras" downloads these. They run as programs of their own.

| Part | Licence | What for |
|---|---|---|
| FFmpeg 9.1, the full build of gyan.dev | GPL-3.0, because of the parts that this build has. Its source is at ffmpeg.org | Reading and writing files |
| Demucs 4.1.0 and its models | MIT | Separation |
| PyTorch 2.14.1 | BSD-3-Clause, with parts of NVIDIA under NVIDIA's terms in the version for its cards | Separation |
| einops, julius, soxr, jinja2, markupsafe, mpmath, networkx, numpy, sympy, fsspec, setuptools, filelock, typing-extensions | MIT, BSD, LGPL-2.1 (soxr), PSF or public domain. Each package brings its own licence | Used by the two above |

## What follows from that

- **JUCE under the AGPLv3 decides.** Whoever hands out Yosegi has to offer the source of that very version, under terms that fit the AGPLv3. The GPLv3 of the ASIO SDK allows to be joined with it.
- **The repository has no licence of its own yet.** Without one, nobody else may use the source, although it can be read, and that does not go together with handing out programs under the AGPLv3. **Choosing one is up to the owner.** AGPL-3.0 is the one that needs nothing else. Another way is JUCE's commercial licence together with Steinberg's for ASIO.
- A release has to name the commit that it was built from. `YosegiSetup.provenance.json` does.
- The texts of these licences have to come with the programs. They are in [LICENCES.txt](LICENCES.txt), which the installer puts beside Yosegi. `scripts/licences.py` collects them from the source of JUCE, and CI compares them.
- "VST" and "ASIO" are trademarks of Steinberg Media Technologies GmbH.
