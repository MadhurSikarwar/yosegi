# Contributing

Yosegi is in beta and is made by one person. Reports from real work are the most useful thing right now, more than new features.

## Reporting something

- **A fault:** use the [form for bug reports](https://github.com/MadhurSikarwar/yosegi/issues/new/choose). A fault that can be repeated with a few steps is usually found quickly.
- **A plugin or a sound card that does not work:** the same form. Say its name and version, and what happens.
- **An idea:** use the form for features. Say what you are trying to do. That matters more than how it could look.
- **A security problem:** not in public, please. See [SECURITY.md](SECURITY.md).

Do not attach recordings, plugins or projects that are not yours to share.

## Proposing a change

**The licence of Yosegi has not been chosen yet.** Until there is a `LICENSE` file, please send reports and ideas, but no code. After that, whatever you send in is offered under the licence of the repository, and you confirm that you may do so.

1. Open an issue first, unless it is a small correction. It saves you work that does not fit.
2. Keep one change to one pull request, as small as it can be, without tidying up around it.
3. Bring a test that fails without your change. For a change to an effect, say what was measured before and after. See [docs/FIDELITY.md](docs/FIDELITY.md).
4. No new dependency without talking about it, and about its licence.

## Building and testing

The [README](README.md#build-from-source) says how to build. [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) explains how it works inside.

```powershell
scripts\build.cmd yosegi_tests yosegi_window_tests
```

`yosegi_tests` tries the engine, and `yosegi_window_tests` drives the real window with a sound card that is imitated. Name a group to run only that one, for example `yosegi_window_tests saving`. They download nothing. The tests of the installer change the registry, so they only run on GitHub.

GitHub runs nine jobs for every push to `main`. All of them have to pass. A test is not weakened to make it pass. If it is wrong, say why.

Things that the code relies on:

- The thread of the sound card takes no lock and no memory, and waits for nothing but a plugin, with a limit.
- `src/core` knows nothing of the window.
- Nothing that somebody has made is written over before the new one is complete.
