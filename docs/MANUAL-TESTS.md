# Tests by hand

Six tests matter most. They need a person and real hardware. The owner decided to publish 0.1.0 before they are done, so what they find is repaired in the version after that. Installing it by hand once has already shown that some models did not arrive. The files were withdrawn for that and repaired. The others below are good to know.

**No test on this page has been done yet.** Tick a box only when you have seen the result yourself.

## The six tests

They take about an hour together. Do them in this order, because each one uses what the one before has left.

**You need:** a laptop with Windows 10 or 11, a USB sound card or USB headset with a microphone, a USB stick with nothing on it that matters, a short video from a phone, and for test 14 a computer or at least a Windows account that has never seen Yosegi.

**The installer to test** is `YosegiSetup.exe` from the newest [release](https://github.com/MadhurSikarwar/yosegi/releases/latest). For a commit that is not released yet, take the one from the [release rehearsal](RELEASE-READINESS.md#the-installer-to-test).

**Use disposable material only.** Make a new project for these tests, and no recording that you would miss.

What computers have done already, on GitHub for each version, and what is left for you:

| Test | Done automatically, with imitated hardware or on a clean computer | Only you can do it |
|---|---|---|
| 14 Clean installation | The window of the installer is used: it installs, fetches FFmpeg, goes on after a break, sets up separating songs, separates one on the processor, and opens Yosegi, which asks for nothing more. Also without a connection. Importing a video and exporting an MP3 in the real window | All of it by hand, on a computer from real life |
| 2 Sound card unplugged | An imitated card disappears while recording. The clip is there with its length | A real plug |
| 6 Sleep | Windows' message about sleeping is imitated. The recording ends and is there afterwards | Real sleep |
| 9 Stick pulled while saving | The drive goes away at every step of saving. Real small drives with FAT32 and exFAT | A real stick |
| 15 Install over it | From a real earlier version, broken off 30 times, and back | With your own settings |
| 16 Remove and install again | Projects, recordings and settings stay | The same by hand |

### Test 14: clean installation

- [ ] 1. On a computer that has never seen Yosegi, run `YosegiSetup.exe`. If there is none, make a new Windows account (**Settings, Accounts, Other users**), and note that it was only an account.
- [ ] 2. Windows shows "Windows protected your PC". Choose **More info, Run anyway**. Leave Windows Defender on.
- [ ] 3. If the computer has an NVIDIA card, tick **Also set up separating songs**, because GitHub has none to try that with. A list opens. With 6 GB or more on the card, **High quality** is ticked, otherwise **Fast**. Choose **Install**. A bar shows the downloads. Wait for **Yosegi is ready**.
- [ ] 4. Choose **Open Yosegi**. It asks for nothing and has nothing to set up.
- [ ] 5. Drag the phone video into the window. Its sound appears on a track. Play it with `Space`. If you ticked the box, right-click the video under Media, choose **Separate into stems...**, and listen to the parts.
- [ ] 6. `Ctrl+E`, file type **MP3**, **Export...**, and choose the desktop.
- [ ] 7. Choose **Show in folder**, and play the MP3 in another program.
- [ ] 8. **File, About Yosegi** says Yosegi 0.1.0. **Licences** opens a text, **Source code** opens the page of the tag `v0.1.0`.

**Expected:** everything works without help, without administrator rights, and without a message that you do not understand.
**Fails when:** it cannot be installed or started, FFmpeg does not come along, Yosegi still wants something set up, the video cannot be imported, or the MP3 does not play or has another length.

Result: ☐ passed ☐ failed. Computer or account, date, notes:

### Test 2: sound card unplugged while recording

- [ ] 1. Plug the USB sound card in. Choose it in **File, Audio settings**, input and output.
- [ ] 2. Add a track, press **R** on it, and press `R` to record. Speak or play for 30 seconds, and count aloud.
- [ ] 3. Pull the plug. Do not touch the computer for ten seconds.
- [ ] 4. Play the clip that is on the track. On which number does it end?
- [ ] 5. Plug the card in again, wait ten seconds, and press `Space`.
- [ ] 6. Save the project with `Ctrl+S`, close Yosegi, open the project again.

**Expected:** a message that the card has stopped or is gone, with "The recording ended there, and what there is of it is kept." The clip is there and ends within about a second of the plug. The file is in `Music\Yosegi Recordings`. Yosegi can be used all the time, and plays again when the card is back.
**Fails when:** the recording is gone, empty or much too short, or Yosegi stands still and has to be ended by force.

Result: ☐ passed ☐ failed. Sound card, second of the last word, notes:

### Test 6: sleep while recording

- [ ] 1. Record as in test 2, for 30 seconds.
- [ ] 2. **Start, Power, Sleep** while it records. Not the lid, because that may be set to do something else.
- [ ] 3. Wait one minute. Wake the computer and sign in.
- [ ] 4. Play the clip. Then record for another ten seconds.
- [ ] 5. Save, close Yosegi and open the project again.

**Expected:** the recording ended when the computer went to sleep, and is on the track. Yosegi plays and records again without being started anew.
**Fails when:** the recording is gone or empty, what you changed is gone, or there is no sound until Yosegi is started again.

Result: ☐ passed ☐ failed. Notes:

### Test 9: the drive goes away while saving

**Read this first.** Pulling a stick while something is written can damage what is on it, and in rare cases its file system. Windows may then want to repair it. Use a stick with nothing on it that matters, never a drive with your work, and never an internal drive. Nothing in Yosegi does this for you. If you do not want to take the risk, part A is enough.

**Part A, without risk**

- [ ] 1. Save a small project to the stick. Change something, and save again. Beside it there is now a `.yosegi.bak`.
- [ ] 2. Change something. Do not save.
- [ ] 3. Eject the stick with the icon in the taskbar, and take it out.
- [ ] 4. Press `Ctrl+S`.
- [ ] 5. Put the stick in again, and press `Ctrl+S` once more.
- [ ] 6. Close Yosegi, and open the project from the stick.

**Expected:** in step 4 a message "Could not save to ...", and your changes are still in the window. In step 6 everything is there.

**Part B, with the risk named above**

- [ ] 7. Press `Ctrl+S` again and again, with a small change each time, and pull the stick while you do.
- [ ] 8. Put it in again. If Windows wants to look for faults, let it.
- [ ] 9. Open the project from the stick.

**Expected:** a version opens, the last one or the one before. If Yosegi found it under another name, it says so.
**Fails when:** no version can be opened, also not the `.yosegi.bak`.

Result: part A ☐ passed ☐ failed. Part B ☐ passed ☐ failed ☐ left out. Notes:

### Test 15: install over it

- [ ] 1. In the Yosegi from test 14, save a project, record something, and change a setting that you recognise, such as **Preserve source timing when importing**.
- [ ] 2. Close Yosegi. Run `YosegiSetup.exe` once more, into the same folder.
- [ ] 3. Start Yosegi. Open the project, look at the setting, and play the recording.

**Expected:** all three are as they were. There is one Yosegi in the Start menu and in **Settings, Apps**.
**Fails when:** a project, a recording or a setting is gone or changed.

There is no older version for the public, so the same one goes over itself here. The way from a real earlier version is tried on GitHub.

Result: ☐ passed ☐ failed. Notes:

### Test 16: remove it and install it again

- [ ] 1. **Settings, Apps, Installed apps, Yosegi, Uninstall.**
- [ ] 2. Look: the project is where you saved it, and the recording is in `Music\Yosegi Recordings`. The shortcuts are gone.
- [ ] 3. Install Yosegi again. Open the project and play it.

**Expected:** the project and the recording are untouched, and everything plays.
**Fails when:** something that you made is gone.

Result: ☐ passed ☐ failed. Notes:

### What the result means

**If one of these six fails, do not publish.** Write down what happened, with a picture of any message, and open an issue. Part B of test 9 may be left out. Then the release notes keep saying that it was not tried.

## Good to know, but not in the way

| | Do this | It should | It fails when | Blocks? |
|---|---|---|---|---|
| 1 | **Pull a USB sound card while a song plays.** Wait ten seconds, plug it in again | Stop, say which card is gone, go on working. When it is back, say so, and play when you press `Space` | The window stands still, or sound comes out of the speakers of the laptop by itself | Yes, if Yosegi has to be ended by force |
| 3 | **Switch a Bluetooth headset off** while a song plays, and on again | The same as 1 | The same as 1 | No |
| 4 | **Choose another standard device** in the Windows settings while a song plays | Go on with the card that is chosen in Yosegi | It crashes | No |
| 5 | **Sleep.** Change something, do not save, put the computer to sleep, wake it after two minutes | Be there with the change, and play when you press `Space` | The change is gone, or there is no sound until Yosegi is started again | Yes, if work is lost |
| 7 | **Change the sample rate** of the card in its own settings, from 48 to 44.1 kHz, while a song plays | Go on at the same speed and pitch | The song is faster, slower or silent | No |
| 8 | **ASIO.** Choose an ASIO driver in Audio settings, with 256, 128 and 64 samples. Play eight tracks with effects for five minutes each | Play without crackling at 256 and 128 | Crackling at 256 | No, say from which size on |
| 10 | **An hour on battery, and an hour while charging**, with a project that you really use | Play without gaps, and take no more memory than at the beginning (Task Manager) | Gaps, or memory that grows and grows | No |
| 11 | **Plugins that you have bought.** Add one, open its window, log in, change something, save, close Yosegi, open the project, export | Sound the same after opening, and be in the export | Its settings are gone, or the export sounds different | Yes, if an export is wrong without a word |
| 12 | The same with **Always in a process of its own** in the menu of the effect | The same | It does not start. Then note its name | No |
| 13 | **Two screens** with different scales. Move the window from one to the other | Be sharp and complete on both | Something is cut off or cannot be clicked | No |
| 17 | **Your own tabla.** Import a video of yours with a backing track, align, stretch a clip by a tenth, export. Listen to the strokes with headphones | Strokes as sharp as in the video, and together with the track | They are smeared, or run away from the track | Your ears decide |

Write down for each: the date, the computer, the card or plugin, and what happened. A picture of a message is worth more than its description.

## Also in 0.1.0

What no computer at GitHub could try, beside the tests above. None has been done.

### On a Windows computer with an NVIDIA card

- [ ] 1. **File, Set up extras**, install separating songs. **File, Separation models** lists seven models. Download SCNet, and remove it again.
- [ ] 2. Separate a song of three minutes with **Fast**, **High quality**, **Voice** and **Hand drums**. Each time the status says "on the graphics card". Write down how long it took.
- [ ] 3. While **High quality** runs, play another project. Nothing crackles.
- [ ] 4. Separate a recording of your own tabla with a song, with **Hand drums** and with **High quality**. Where are the strokes, and where does the bayan ring on? Compare by ear with the recording.
- [ ] 5. Untick two stems before separating. Only the others come onto tracks, and all are under Media.

### Plugins that you have bought

Yosegi checks every call through a pointer now (Control Flow Guard). Plugins that protect themselves against copying do unusual things, and none was tried.

- [ ] 1. Load each of them, once inside and once in a process of its own. Open its window, move a control, play, save, and open the project again.
- [ ] 2. Work for an evening with five to ten of them. In the task manager Yosegi takes about as much memory at the end as after the first half hour.

### Between two systems

- [ ] 1. On Windows, make a project with a recording, separated stems, a room and a cover. **File, Copy recordings next to the project**, and copy the project with its folder to a Linux computer.
- [ ] 2. Open it there. Nothing is missing, and it sounds the same. Export it on both, and compare.
- [ ] 3. Change something, save, and take it back.

### On Linux

- [ ] 1. Install the package: `sudo apt install ~/Downloads/Yosegi-Linux.deb`. Before a release it lies in `release-linux` of the newest [rehearsal](https://github.com/MadhurSikarwar/yosegi/actions/workflows/release.yml), and `readme-preview` beside it shows the steps that people will read. Look whether they are right.
- [ ] 2. **File, Audio settings**: all sound cards are there. Choose one with a microphone, and record while a song plays, with headphones. The take lies where it was played.
- [ ] 3. Pull the plug of the sound card while recording, and plug it in again.
- [ ] 4. Put the computer to sleep while recording, and wake it.
- [ ] 5. Load a VST3 plugin that you have, save, and open the project again.
- [ ] 6. While Yosegi is open: `ps -eLo rtprio,comm | grep -i -E "yosegi|juce|alsa"`. One line begins with a number instead of `-`: the thread that plays has its rank. Then keep all processors busy, for example with `yes > /dev/null &` once for each of them, and play a song for ten minutes. Nothing crackles. End it with `killall yes`.
- [ ] 7. Log in as another user of the same computer. `ls /home/the first one/.yosegi` is refused.
