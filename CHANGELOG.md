# Changelog

All versions that people have got, the newest first. Versions follow [Semantic Versioning](https://semver.org). Before 1.0, anything may still change, but projects of older versions keep opening.

## On the way to 0.2.0, not in any release

- **Separating songs** has four more models beside the three of Demucs: SCNet, SCNet XL, BS-RoFormer and Mel-Band RoFormer. The dialog asks what you want instead of naming networks, shows only the stems that a model really makes, and lets you choose which of them go onto tracks. **File, Separation models** shows, downloads and removes them.
- **The installer lets you choose the models for separating songs**, with their sizes, and adds up what that downloads. One that cannot be downloaded does not stop the installation. `/models` does the same without a window. Separating a song then begins with a model that you have.
- A small graphics card works in shorter pieces before the processor has to take over.
- **The README has a button for each download**, with its size, its checksum and the steps to install it. The buttons are there only for files that everybody can download, and each is tried before it appears.
- **Projects go from Windows to Linux and back.** Recordings, rooms, sounds of samplers and the cover are found wherever the folder lies. **Copy recordings next to the project** takes the separated stems along.
- **Linux**: packages that install themselves. A version for the Mac was tried and [given up](docs/PLATFORM-COMPATIBILITY.md#macos-discontinued) before anybody got it.
- Everything in the window says what it is for when the pointer rests on it.
- A sound card at another rate than the project made everything 0.09 dB too quiet, and a microphone that is heard 0.17 dB. Both are right now.
- A file that is being saved is without a name for a shorter moment on Linux.
- **Linux: the sound goes before everything else.** Until now it had to wait whenever the computer was busy.
- **Yosegi no longer grows with what you do.** A little memory stayed behind for each removed track and for each edit, export and recording.
- To cancel the search for plugins could end Yosegi, in rare cases. It no longer does.
- To close the window of a plugin that had crashed could make Yosegi stand still for good. It no longer does.
- When the installer of a newer version is broken off at a bad moment, and the earlier version is installed again, nothing of the newer one stays behind.
- **Harder to misuse**: calls and copies are checked, the installer takes libraries only from Windows, whatever lies beside it in the folder for downloads, and a plugin does not get one from the folder of a project. On Linux nobody else can look into Yosegi's folder. [What protects whom from what](docs/SECURITY-ARCHITECTURE.md).
- [What Yosegi does with your recordings, and when it goes online](docs/PRIVACY.md) is written down.

## 0.1.0 Beta, not published yet

The first version for the public. [Its release notes](docs/releases/0.1.0.md) describe what it does, how to install it, and what is not possible yet.
