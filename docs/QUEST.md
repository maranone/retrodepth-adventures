# RetroDepth Adventures on a Meta Quest, without a PC

For Quest 2, Quest Pro, Quest 3 and Quest 3S. **This version is new. It has been tried on a real Quest 2, not yet on the others.** Please say in the
[Issues](https://github.com/maranone/retrodepth-adventures/issues) how it runs on yours: which Quest, which game and room, and what you saw.

## Install

The app does not come from Meta's store, so the headset must first allow such apps ("developer mode").

1. Switch on developer mode: Meta's phone app, your headset, *Headset settings*, *Developer mode*. Meta asks you to register as a developer first; it is free.
2. Download `retrodepth-adventures-...-quest.apk` from [Releases](https://github.com/maranone/retrodepth-adventures/releases/latest).
3. Connect the headset to the PC with a USB cable and allow the connection in the headset.
4. Install the file with [SideQuest](https://sidequestvr.com) (*Install APK file from folder*), or with `adb install -r` and the name of the file.
5. In the headset: *Library*, filter *Unknown sources*, **RetroDepth Adventures**. It asks whether it may use your files: allow it, because your games are read from a folder.

## Add your games

The first start makes a folder called `RetroDepth` in the headset's storage.

1. With the USB cable connected, open the headset in the Windows Explorer and go to its internal storage, `RetroDepth`, `roms`.
2. Copy each game's folder into it, unpacked, exactly as in the PC version. `PUT GAMES HERE.txt` lists the files of each game.
3. Choose *Look again* in the menu.

If you did not allow the use of files, the folder is `Android/data/io.github.maranone.retrodepth/files` instead.

Saves are in `RetroDepth/saves`. They are the same as those of the PC version: copy a folder over to go on playing there, if the game's folder has the same name on both.

## Playing

The controls are those of the PC version in VR: [CONTROLS.pdf](CONTROLS.pdf).

**Bare hands:** put the controllers down and point with your hand; a pinch is the trigger. Hand tracking must be on in the headset's settings.
**Your own room around the game:** hold the right stick pressed (or turn the left palm to your face and pinch), then *Your own room*.

**If it is not smooth:** the app lowers the detail of the picture by itself when the headset cannot keep up. If that is not enough, choose
*Pictures: Original* in the menu, or hold the left stick pressed: the smooth pictures are the most work for the headset.

**If something goes wrong:** `RetroDepth/log.txt` says what the app did last. It stays on your headset; please add it to your report.

**A newer version:** the menu tells you. Install its file over the old one; games and saves stay.
