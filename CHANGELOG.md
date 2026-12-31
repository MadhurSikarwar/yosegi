# Changelog

All versions that people have got, the newest first. Versions follow [Semantic Versioning](https://semver.org). Before 1.0, anything may still change, but projects of older versions keep opening.

## 0.1.1, 31 December 2026

[Its release notes](docs/releases/0.1.1.md) say more.

**Repaired**

- On some computers the models Fast and High quality could not be downloaded ("certificate has expired"), although the connection was fine. Windows still kept an old certificate, and Yosegi took it for the one that counts. Now Windows itself decides whether a server is trusted, and on Linux the list of the system
- On a new computer the other models could have failed in a similar way
- A connection that is not trusted is called that, and no longer a connection that is missing. That also goes for FFmpeg, for example when the date of the computer is wrong
- Whoever removes Yosegi is no longer left with a copy of the uninstaller from the time before

**New in the installer for Windows**

- It looks at what is here already, and shows what is here and what has to be downloaded, with its size. A good FFmpeg that is on the computer is used, and not downloaded again
- When Yosegi is removed, it shows what was downloaded for it, and a tick deletes that as well

## 0.1.0, 31 December 2026

The first version, for Windows and Linux. [Its release notes](docs/releases/0.1.0.md) describe what it does, how to install it, and what is not possible yet.
