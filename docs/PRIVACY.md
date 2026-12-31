# What Yosegi does with your recordings, and with the internet

**Your sound never leaves your computer through Yosegi.** There is no account, no server, no statistics, no advertising and no check for updates. Songs are separated on your own computer as well. Nothing is sent anywhere unless you start it.

This page says exactly what that means, and where it ends.

## When it goes online

| When | Where to | What the other side learns | Without it |
|---|---|---|---|
| The installer for Windows fetches FFmpeg, if there is none on the computer that Yosegi can use. It says so before it begins | github.com | Your address on the internet, and that somebody fetched this file | Yosegi is installed, and opens nothing until FFmpeg is there |
| **Set up separation**, or the box for it in the installer | nuget.org or github.com (Python), pypi.org, download.pytorch.org | The same. The program that fetches packages also names its version and the system | Everything but separating songs works |
| The first use of a model for separating songs, **File, Separation models**, or a model that you tick in the installer | huggingface.co or github.com | The same, and which model it is | The same |
| **Source code**, **Licences** and links in **About Yosegi** open your browser | github.com | What a browser tells | |

Nothing else. For each of these connections Windows decides whether the other side is who it says it is. For models and packages, the list that Mozilla keeps for Firefox counts as well. It may ask Microsoft, or whoever has vouched for that server, about a certificate that it does not know yet, as it does for a browser. To see what is on the computer already, the installer starts the FFmpeg and the Python that it finds there. Nothing about that is sent anywhere.

The packages for Linux bring FFmpeg along, so they go online only for separation. **Once these things are there, all of Yosegi works without a connection.**

FFmpeg itself cannot reach the network at all: Yosegi locks it in, see [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md). The Python program that separates songs could. It uses that only to fetch the model that you chose.

**What Yosegi cannot promise:** a VST3 plugin of another maker may go online by itself, as it may in every other program. And a folder that OneDrive, Dropbox or a similar program watches is copied to wherever that program takes it. Your folder for music may be one of those.

## What is kept on your computer

All of it lies in your own user folder. It is not encrypted: whoever can open your files can open these. On Linux other users of the computer cannot look into `.yosegi`.

| Where | What | How it goes away |
|---|---|---|
| `Yosegi Recordings` in your folder for music | Your recordings. They are yours, and Yosegi never deletes them | You delete them |
| Where you save | Projects, one version before (`.bak`), exports | You delete them |
| `.yosegi/cache` | Copies of imported recordings, edited clips, stems, waveforms | **File, Stored sounds** shows and empties it. It keeps to a size that you set |
| `.yosegi/cache/bounces` | Sound on its way into an export | At the end of the export, and at the next start after a crash |
| `.yosegi/autosave` | What is not saved yet | When you save or throw it away |
| `.yosegi`: `prefs.json`, `recent.txt`, `places.txt`, `audio.xml`, `plugins.xml` and a few more | Settings, the names of the last ten projects, where lost recordings were found again, sound card, plugins | Delete the folder. Yosegi starts as new |
| `.yosegi`: `ffmpeg`, `python`, `models` | What was downloaded for Yosegi. The packages for Linux have FFmpeg inside instead | On Windows with a tick when you remove Yosegi. On Linux delete the folders. **File, Separation models** deletes single models |
| `.yosegi/setup.log`, only on Linux | What the setup of separation said the last time that it failed | The next time that it works |

Removing Yosegi leaves all of these, unless you tick the box for what was downloaded. There is no log of what you do.

**Deleting is only deleting.** On today's drives a deleted file can often be brought back, and no program can promise otherwise. Against somebody who gets hold of the computer, encrypt the drive: device encryption or BitLocker on Windows, LUKS on Linux. [ENCRYPTION-PLAN.md](ENCRYPTION-PLAN.md) says what Yosegi itself could do one day.

## What others see when you give them something

- **An export** has the sound, the tags and the picture that you entered, and the name of the encoder. It names neither your computer nor your folders.
- **A project** has the full paths of its recordings, so that they are found again, for example `C:\Users\your name\Music\take 3.wav`. Whoever gets the project can read these, also the settings of plugins, and the names of tracks and clips.
- **A report of a problem** on GitHub is public. Look at a screenshot before you send it.

## When it crashes

Yosegi sends nothing and writes no report. Windows may write one of its own and may send it to Microsoft. That is up to **Settings, Privacy & security, Diagnostics & feedback** in Windows, and the same for every program.
