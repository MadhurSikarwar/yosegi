# Third-party software and licences

What is inside Yosegi, what is downloaded later, and what follows from the licences. Versions and checksums are in [sbom.cdx.json](sbom.cdx.json), and the full licence texts are in [LICENCES.txt](LICENCES.txt).

This is an assessment by reading the licences. It is not legal advice, and no lawyer has looked at it.

## Inside Yosegi.exe and YosegiSetup.exe

These are compiled in, so everybody who gets the programs gets them.

| Part | Version | Licence that Yosegi uses | What for |
|---|---|---|---|
| JUCE | 9.0.7, at the commit named in `CMakeLists.txt` | AGPL-3.0-only. The other choice is a commercial licence, which Yosegi does not have | Windows, sound cards, plugins, files |
| ASIO SDK | 2.3 | GPL-3.0-only. The other choice is a signed agreement with Steinberg, which Yosegi does not have | ASIO drivers |
| VST3 SDK | 3.8.0 | MIT | VST3 plugins |
| pslextensions | | Public domain | VST3 plugins |
| FLAC, libogg, libvorbis | 1.5.0, 1.3.6, 1.3.7 | BSD-3-Clause | Come with JUCE's formats. Yosegi itself reads and writes files with FFmpeg |
| Opus, opusfile, libopusenc | 1.6.1, 0.12, 0.3 | BSD-3-Clause | The same |
| zlib | 1.3.2 | Zlib | The archive in the installer |
| libpng, jpeglib, libwebp | 1.6.58, 10.0, 1.6.0 | libpng-2.0, IJG, BSD-3-Clause | Pictures |
| LunaSVG, PlutoVG | 3.5.0, 1.3.2 | MIT | Drawings |
| HarfBuzz, SheenBidi | 15.0.0, 2.9.0 | MIT-Modern-Variant, Apache-2.0 | Text |
| Chromium cubic_bezier | `3e1a26c` | BSD-3-Clause | Comes with JUCE |
| IBM Plex Sans Condensed | | OFL-1.1, in [assets/fonts/LICENSE.txt](../assets/fonts/LICENSE.txt) | The typeface |

JUCE contains more than that, among it LV2, AAX, Oboe, QuickJS and Box2D. They are switched off or never linked, and a search through the finished program found none of them.

This software is based in part on the work of the Independent JPEG Group.

## Inside the packages for Linux: FFmpeg

The packages for Linux bring an FFmpeg along, as two programs of their own beside Yosegi. `scripts/ffmpeg.sh` builds it from the unchanged sources, without a network and with only what Yosegi uses.

| Part | Version | Licence |
|---|---|---|
| FFmpeg, with the parts under the GPL | 9.1 | GPL-3.0-or-later |
| x264 | b35605ac | GPL-2.0-or-later |
| LAME | 4.1 | LGPL-2.0-or-later |
| Opus | 1.6.1 | BSD-3-Clause |
| The SoX Resampler Library | 0.1.3 | LGPL-2.1-or-later |

**Whoever passes these packages on has to offer the source of this FFmpeg as well.** The script puts it into a folder `sources`, with itself. A release with these packages has to have that beside it. The texts of the licences are in the packages, as `Licence of FFmpeg.txt`.

## Not inside: optional downloads

Yosegi does not contain or pass on any of these, apart from the FFmpeg above. They come from their makers straight to the computer of whoever installs Yosegi, and each runs as a program of its own: FFmpeg with the installer, which says so before it begins, and the rest only for those who tick separating songs there or choose it in Yosegi.

| Part | From | Licence | What for |
|---|---|---|---|
| FFmpeg 9.1, the full build of gyan.dev | github.com/GyanD/codexffmpeg | GPL-3.0-or-later. Its source is at ffmpeg.org | Reading and writing files |
| Python 3.13.17, the archive of its makers | nuget.org | PSF-2.0 | Runs Demucs. It lies in the folder of Yosegi, and nothing else uses it |
| The runtime of Visual C++ (msvc-runtime 14.51) | pypi.org | Terms of Microsoft for the Visual C++ runtime | PyTorch needs it, and a new Windows does not have it |
| Demucs 4.1.0, the code | pypi.org | MIT | Separation |
| **The models of Demucs** | huggingface.co/adefossez | **Not settled**, see below | Separation |
| The models SCNet, SCNet XL, BS-RoFormer and Mel-Band RoFormer | github.com/ZFTurbo, huggingface.co/KimberleyJSN | MIT, see below | Separation, each one only when somebody chooses it |
| PyTorch (torch) 2.14.1 | download.pytorch.org | BSD-3-Clause, with parts under Apache-2.0, BSD-2-Clause, BSL-1.0 and MIT. The version for NVIDIA cards also has libraries of NVIDIA under NVIDIA's terms | Separation |
| soxr | pypi.org | LGPL-2.1-or-later | Changing the sample rate for Demucs |
| numpy, fsspec, jinja2, markupsafe, mpmath, networkx, sympy | pypi.org | BSD-3-Clause, numpy with parts under others | Used by the two above |
| einops, julius, filelock, setuptools | pypi.org | MIT | The same |
| typing-extensions | pypi.org | PSF-2.0 | The same |
| Python 3.13.18 for Linux ("Python for x86_64-unknown-linux-gnu", and "Python for aarch64-unknown-linux-gnu", which is not supported), a build of python-build-standalone | github.com/astral-sh/python-build-standalone | PSF-2.0. It brings along libraries that Python itself uses, under licences of their own | Runs Demucs on Linux. It lies in the folder of Yosegi, and nothing else uses it |
| cuda-bindings, cuda-pathfinder | pypi.org | Apache-2.0 | PyTorch for NVIDIA cards on Linux |
| triton | pypi.org | MIT | The same |
| nvidia-cublas-cu12, nvidia-cuda-cupti-cu12, nvidia-cuda-nvrtc-cu12, nvidia-cuda-runtime-cu12, nvidia-cudnn-cu12, nvidia-cufft-cu12, nvidia-cufile-cu12, nvidia-curand-cu12, nvidia-cusolver-cu12, nvidia-cusparse-cu12, nvidia-cusparselt-cu12, nvidia-nccl-cu12, nvidia-nvjitlink-cu12, nvidia-nvshmem-cu12, nvidia-nvtx-cu12 | pypi.org | **Terms of NVIDIA**, no free software. Whoever sets up separation on a Linux computer with an NVIDIA card gets them from NVIDIA's own packages | The same. On Windows they are inside PyTorch |

### The models of Demucs

The code of Demucs is under the MIT licence. **For the models its author does not say so.** The [README of Demucs](https://github.com/adefossez/demucs#license) says that the licence of the weights "is not clear", because they were trained with recordings that were only meant for research, and that the model with six stems probably falls under CC BY-NC, which rules out commercial use. The page of the models on Hugging Face has carried an MIT label for a time, and [a question about that](https://huggingface.co/adefossez/HTDemucs/discussions/1) has had no answer (looked at on 27 December 2026).

So Yosegi does not hand the models out, and says in the dialog for separating that this is not settled. **Whoever wants to use separated stems commercially has to find out for themselves.** Everything else in Yosegi works without them.

### The other models

Their makers say themselves that they are under the MIT licence:

| File | Maker | Where it is said |
|---|---|---|
| `scnet_checkpoint_musdb18.ckpt` (SCNet) | starrytong | [The maker's answer](https://github.com/starrytong/SCNet/issues/35) of 17 July 2026: the weights that were given out are under the MIT licence and may be passed on |
| `model_scnet_ep_36_sdr_10.0891.ckpt` (SCNet XL) and `model_bs_roformer_ep_17_sdr_9.6568.ckpt` (BS-RoFormer) | ZFTurbo | [The maker's answer](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/245) of 13 December 2026: trained by ZFTurbo alone, with nothing but MUSDB18-HQ. "Both licensed under MIT" |
| `MelBandRoformer.ckpt` (Mel-Band RoFormer) | KimberleyJSN | [The page of the model](https://huggingface.co/KimberleyJSN/melbandroformer) says `license: mit` |

**That is the licence of the models, and not of the recordings that they learned from.** MUSDB18-HQ was given out for research and teaching. Nobody has settled whether that reaches a model, and its makers say so. What the voice model learned from is not said anywhere. The dialog for separating says that as well. Yosegi does not hand any model out; each comes from its maker's own page, and is used only if it is the very file that was looked at.

`helper/networks.py` is part of Yosegi. It is written after the code of BS-RoFormer (Copyright (c) 2023 Phil Wang), SCNet (Copyright (c) 2024 starrytong) and Music-Source-Separation-Training (Copyright (c) 2024 Roman Solovyev), all MIT, and has their notice in it.

**Looked at and left out:** DeFormer by Meta (2026) has twelve stems, one of them a sitar. Its code and its weights are under CC BY-NC 4.0, which forbids commercial use, so it cannot be joined with a program under the AGPL. For the BS-RoFormer in the edition of viperx and for the six-stem one that goes round as SW, people have asked who made them and under which licence ([316](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/316), [248](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/248)), and no word of the maker was found.

## What follows for the licence of Yosegi

1. **JUCE decides.** Yosegi is built on it and cannot be handed out without a licence for it. Without the commercial one, that is the AGPL, version 3. Its section 5 wants the whole program to be under the AGPLv3 as well when it is passed on.
2. **The ASIO SDK fits.** It is under the GPL, version 3. Section 13 of both licences allows joining the two. The ASIO part stays under the GPL, and the rest is under the AGPL.
3. **All others fit too.** MIT, BSD, Zlib, libpng, IJG and OFL ask for their notices, which are in LICENCES.txt. Apache-2.0 is compatible with version 3 of these licences.
4. **So AGPL-3.0 is the licence that fits Yosegi**, and one that is less strict, such as MIT, would not be enough for the finished program. The other way would be to buy JUCE's commercial licence and sign Steinberg's agreement.
5. **All commits are by one author.** Nobody else has to agree.

**Yosegi is under AGPL-3.0-only.** Copyright (C) 2026 Madhur Sikarwar. The owner decided this on 28 December 2026. The text is in [LICENSE](../LICENSE), unchanged from gnu.org. "Only" means version 3 and no later one, as JUCE and the ASIO SDK have it. A release without that file is refused by the workflow.

What the licences ask for, and where it is:

| | Where |
|---|---|
| The text of each licence comes with the programs | `Licence of Yosegi.txt` and `Licences.txt`, which the installer puts beside the program. `scripts/licences.py` collects the texts from the pinned source of JUCE, and CI compares them |
| The source of exactly this version is offered in the same place (AGPL, section 6d) | The tag on GitHub. `YosegiSetup.provenance.json` names the commit, and **File, About Yosegi** opens it. JUCE is pinned by its commit in `CMakeLists.txt`, and the scripts for building and packing are in the repository |
| The program shows a legal notice (AGPL, section 5d) | **File, About Yosegi** |
| "VST is a registered trademark of Steinberg Media Technologies GmbH." and the same for ASIO | About Yosegi, the README and this page |

Steinberg's guidelines also want the "VST Compatible" logo wherever the name is used. The official picture is only in the SDK that Steinberg hands out, and Yosegi does not show it. Whether to add it is up to the owner.

VST is a registered trademark of Steinberg Media Technologies GmbH. ASIO is a registered trademark of Steinberg Media Technologies GmbH.
