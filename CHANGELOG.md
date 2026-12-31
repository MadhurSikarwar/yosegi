# Changelog

All versions that people have got, the newest first. Versions follow [Semantic Versioning](https://semver.org). Before 1.0, anything may still change, but projects of older versions keep opening.

## 0.1.0, 31 December 2026

The first version, for Windows and Linux. [Its release notes](docs/releases/0.1.0.md) describe what it does, how to install it, and what is not possible yet.

**Files with this number could be downloaded for some hours on 31 December 2026, before they were withdrawn.** Whoever has them installs this version over it. The checksums in the release notes on GitHub are those of the new files. What is different:

- On some computers the models Fast and High quality could not be downloaded ("certificate has expired"), although the connection was fine. Windows still kept an old certificate, and Yosegi took it for the one that counts. Now Windows itself decides whether a server is trusted, and on Linux the list of the system
- On a new computer the other models could have failed in a similar way
- A connection that is not trusted is called that, and no longer a connection that is missing. That also goes for FFmpeg, for example when the date of the computer is wrong
- The installer for Windows looks at what is here already, and shows what is here and what has to be downloaded, with its size. A good FFmpeg that is on the computer is used, and not downloaded again
- When Yosegi is removed, it shows what was downloaded for it, and a tick deletes that as well. A copy of the uninstaller from an earlier time goes with it
- When several files were converted at once into a folder that was not there yet, one of them could fail with "Could not make the folder", because two had made it at the same moment
