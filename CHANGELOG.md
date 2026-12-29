# Changelog

All versions that people have got, the newest first. Versions follow [Semantic Versioning](https://semver.org). Before 1.0, anything may still change, but projects of older versions keep opening.

## On the way to 0.2.0, not in any release

- **Separating songs** has four more models beside the three of Demucs: SCNet, SCNet XL, BS-RoFormer and Mel-Band RoFormer. The dialog asks what you want instead of naming networks, shows only the stems that a model really makes, and lets you choose which of them go onto tracks. **File, Separation models** shows, downloads and removes them.
- A small graphics card works in shorter pieces before the processor has to take over.
- A Mac separates on its processor and not on its graphics part, which made worse stems on macOS 26 and did not say so.
- **Projects go from Windows to Linux and Mac and back.** Recordings, rooms, sounds of samplers and the cover are found wherever the folder lies. **Copy recordings next to the project** takes the separated stems along.
- **Linux and macOS**: packages that install themselves. The one for the Mac is experimental.
- Everything in the window says what it is for when the pointer rests on it.
- A sound card at another rate than the project made everything 0.09 dB too quiet, and a microphone that is heard 0.17 dB. Both are right now.
- A file that is being saved is without a name for a shorter moment on Linux and macOS.

## 0.1.0 Beta, not published yet

The first version for the public. [Its release notes](docs/releases/0.1.0.md) describe what it does, how to install it, and what is not possible yet.
