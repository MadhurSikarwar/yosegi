# Security

## Which versions get corrections

Only the newest one. Yosegi is in beta, and there are no separate branches for older versions.

## Reporting a problem

Please do not open a public issue. Use **[Report a vulnerability](https://github.com/MadhurSikarwar/yosegi/security/advisories/new)** on the Security page of the repository. Only the owner sees it. If that page does not open, open an issue that says only that you have found something, without what it is, and you will be told where to send it.

Say which version it is (**File, About Yosegi**), what somebody could do with it, and how to repeat it. A file that shows the problem helps. Yosegi is made by one person in their spare time, so there is no promise about how fast an answer comes.

## What counts

- A project, recording, picture or MIDI file that makes Yosegi run something, or read or write files that it should not
- FFmpeg getting out of its cage: the AppContainer on Windows, Landlock and seccomp on Linux
- Something being installed whose checksum is not the one in the repository
- The installer writing or deleting outside of its folder

## What does not

- **A VST3 plugin can do whatever you can do.** Neither running it inside Yosegi nor in a process of its own changes that. A process of its own contains crashes, and it is no sandbox. Install only plugins that you trust.
- **The installer is not signed yet.** That is known, and [docs/RELEASE.md](docs/RELEASE.md) says what is missing. Compare the SHA-256 with the one on the page of the release. That shows whether the file was changed on its way, and not who made it.

[docs/SECURITY-ARCHITECTURE.md](docs/SECURITY-ARCHITECTURE.md) says what stands in the way of what, and what does not. [docs/PRIVACY.md](docs/PRIVACY.md) is about your recordings and the internet.
