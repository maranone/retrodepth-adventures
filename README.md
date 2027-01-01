# RetroDepth Adventures

*Powered by [ScummVM](https://www.scummvm.org), but not made or endorsed by the ScummVM team.*

Classic point-and-click adventures **inside** their rooms: lean, look around and walk about, in a VR headset or on a normal screen.
For Windows, and now also directly on a **Meta Quest** without a PC.
The pictures are the original ones. The rooms were given depth by hand; Blade Runner and Grim Fandango bring their own.

## Games that are ready

| Game | Version | Since |
|---|---|---|
| Day of the Tentacle | DOS, floppy or CD | 1.0 |
| The Secret of Monkey Island | DOS, 256 colours | 1.0 |
| Monkey Island 2 | DOS | 1.0 |
| Indiana Jones and the Fate of Atlantis | DOS, floppy or CD | 1.0 |
| Sam & Max Hit the Road | DOS, floppy or CD | 1.0 |
| Full Throttle | DOS | **1.1** |
| The Dig | DOS | **1.1** |
| The Curse of Monkey Island | Windows | **1.1** |
| Loom | DOS, CD | **1.1** |
| Indiana Jones and the Last Crusade | DOS, 256 or 16 colours | **1.1** |
| Maniac Mansion | DOS, enhanced version | **1.1** |
| King's Quest VI | DOS or Windows | **1.1** |
| Space Quest IV | DOS, 256 colours | **1.1** |
| Quest for Glory 1 | DOS, the 256 colour version | **1.1** |
| Gobliiins, Gobliins 2 | DOS, CD or 256 colours | **1.1** |
| The Legend of Kyrandia (the first one) | DOS, CD or floppy | **1.1** |
| Gabriel Knight: Sins of the Fathers | DOS, CD or floppy | **1.2** |
| Beneath a Steel Sky (a [free game](https://www.scummvm.org/games/)) | DOS, CD or floppy | **1.2** |
| Blade Runner | Windows, the original of 1997 | **1.4** |
| Grim Fandango | Windows, the original of 1998, with its [official update](https://downloads.scummvm.org/frs/extras/patches/gfupd101.exe) | **1.6** |
| Broken Sword: The Shadow of the Templars (the first one) | Windows, the original, not the Director's Cut | **1.10** |
| I Have No Mouth, and I Must Scream | DOS, also from GOG or Steam | **1.11** |
| **Games made with Adventure Game Studio** | the ones ScummVM knows; depth made automatically | **1.8** |
| **Games made with the Wintermute Engine** | the ones ScummVM knows, without 3D characters; depth made automatically | **1.10** |

**Adventure Game Studio** is behind hundreds of adventures, free and commercial, by Wadjet Eye Games, Postmodern Adventures and many others. Their rooms get their depth by themselves,
from what the game knows about them; nobody has worked on them by hand, so expect less than in the games above. Close-ups, maps and zoomed views stay flat. In VR, a bag below the room opens the items in games that keep them at the upper edge.
Tried so far, not played through: *Billy Masters Was Right* and *Urban Witch Story* (both at [postmodernadventures.itch.io](https://postmodernadventures.itch.io)), *A Date in the Park*, *The Terrible Old Man*, *Stranger in Utopia*.
Please tell us in the [Issues](https://github.com/maranone/retrodepth-adventures/issues) how others do.

**Wintermute Engine** games get their depth by themselves too, and more of it: the makers cut out the scenery and painted what is behind it. Tried so far, not played through:
*Dirty Split*, *The White Chamber*, *Rosemary*. Games with 3D characters (*J.U.L.I.A.*, for example) do not work yet.

**New in 1.5, in VR:** hold the right stick pressed for the new quick menu. *Tabletop* turns the room into a small model in front of you, *Your own room* shows
your real room around it (passthrough), and you can touch things with the controller, grab and turn the room, or play with bare hands.
Hands and passthrough need a headset, and on Windows a connection, that offers them.

**Virtual keyboard (1.14.0)**

When a game asks for a name or number code, select the text field first.

- In VR or on Quest, press and hold the right stick to open the quick menu and choose Keyboard.
  Point at a key and pull the trigger or pinch to type.
- On desktop, click Keyboard at the bottom right and select keys with the mouse.
- On Windows, F7 or a click of the Xbox left stick opens the keyboard directly.
  Use the left stick to point and A to type.

Shift capitalizes the next letter. Backspace deletes one character.
Enter sends the Return key and closes the keyboard. Close hides it without pressing Return.

**Xbox controllers on Windows (1.13.1)**

Connect your Xbox controller by USB or Bluetooth before or during play. Click the game window to give it focus.
In PC VR, put on the headset first.

- Move the pointer with the left stick. A left-clicks and B right-clicks.
- X skips a line of speech. Y skips a scene.
- Pan with the D-pad, turn or tilt with the right stick, and press the right stick to recenter.
- LT moves the room farther away and RT brings it closer.
- On desktop, Menu opens save/load. In PC VR, Menu opens the quick menu and View opens save/load.

If the pointer stays still, press Win+R, run joy.cpl and check that the buttons respond in Properties.
A saved Bluetooth pairing alone doesn't mean the controller is connected.

**New in 1.13, in VR on Windows: mouse and keyboard.** No controllers needed. Put the headset on and move the mouse: a pointer appears where you look, also in the menu of games.

| Mouse and keys, in the headset | |
|---|---|
| Left button | do it; hold it on a thing for the wheel of actions, move to one, let go |
| Right button | the usual action |
| Mouse wheel, E / Q | nearer, farther |
| W A S D, arrow keys | move; turn and tilt |
| + / - | bigger, smaller world |
| Tab or middle button | quick menu: tabletop, movie, sizes, your own room |
| Home | start again from here |
| Esc, . (period), F5 | skip a scene, skip a line, save and load |
| F3 | adjust depths: point at a thing and turn the wheel |

The game's window must be in front on the PC: click into it once if the mouse does nothing (needed if you have used a controller before). Alt+Tab gives the mouse back to Windows. To go back to a controller, leave the mouse alone for two seconds and pull a trigger.

**No games are included.** You need your own copies.

## Play

**On a Meta Quest without a PC** (tried on a Quest 2; please report how it runs on yours): see [QUEST.md](docs/QUEST.md). On Windows:

1. Download the zip from [Releases](https://github.com/maranone/retrodepth-adventures/releases/latest) and unpack it ([what is new](CHANGELOG.md)). Windows 10 or 11, 64 bit.
2. Put each game's folder into `roms` (unpacked, not as a zip).
3. Start `retrodepth-vr.exe` (connect the headset first: Virtual Desktop, Meta Link or SteamVR) or `retrodepth-desktop.exe`.

| Card | Meaning |
|---|---|
| Green, "3D ready" | rooms made by hand, or "Automatic depth" |
| Yellow, "Basic" | runs on a flat screen, no depth yet (some older games of the same engine) |
| Red, "Not supported" | files missing, or a game this version cannot play |

### Games from GOG

GOG copies should work if they contain the original game files. Not every GOG release has been tested: please report one that does not work.

1. Install the game from GOG as usual.
2. Find its folder. In GOG Galaxy: right-click the game, *Manage installation*, *Show folder*. With the offline installer it is usually in `C:\GOG Games`.
3. Copy the whole folder into `roms`. No need to pick out files: subfolders are searched too.

The new editions do not work directly, because their files are packed differently: Day of the Tentacle Remastered, Full Throttle Remastered,
and the Special Editions of Monkey Island 1 and 2. Those games need their original versions. Blade Runner's Enhanced Edition does not work either,
but GOG delivers the original game with it: use the folder with `STARTUP.MIX`. Grim Fandango Remastered does not work: it needs the original of 1998.

**Smooth or original pictures:** outlines are drawn as curves and colours flow into each other, without AI, from your own game files. Text and the
games' own menus stay as they are. If you prefer the pixels everywhere: the button *Pictures* in the menu, F2, or hold the left stick pressed. It is remembered.

**Darker edges, in VR:** the blurred colours around the picture too bright? Hold the right stick pressed and drag the slider *Blurred edges* at the bottom of the quick menu, down to black if you like. It is remembered.

**Solid or flat things:** people and things have sides, like models in a box. The games never drew those sides, so leaning far can show odd edges. If you prefer flat cut-outs that
still stand at their own distance, like a film in 3D: the button *Things* in the menu and in the VR quick menu, or F6. It is remembered.
Blade Runner and Grim Fandango bring their own 3D, without added sides. There the same button is called *Edges*: *framed* shows the room through a clean window and hides what sticks out of the picture when you lean.

**Movie, in VR (new in 1.12):** you would rather have depth like a film in 3D than a room to look around in? Hold the right stick pressed and choose *Movie*. The game becomes a screen with depth that stays
still: leaning does not change the picture, so there are no gaps behind things. B / A bring the screen nearer or push it away, Y / X make it bigger or smaller. It works in all games and is remembered.

All controls are in [CONTROLS.pdf](docs/CONTROLS.pdf). Any language works.

### Something stands at the wrong depth? Move it

- **In VR:** hold the right stick pressed, choose *Adjust depth*. Point at a thing (it gets a green line), hold the trigger, and move your hand towards you or away, or use B / A. Let go: saved. The grip undoes a step. *Adjust depth* again finishes.
- **On the desktop:** F3, point at a thing, turn the mouse wheel. Backspace undoes a step, Del puts the thing back as it was, F3 finishes.

Something is painted into the background and does not move, or is cut out badly? Draw it yourself, see below. Blade Runner and Grim Fandango bring their own depth and need none of this.

## The cut-out editor

A cut-out is a piece of the picture that stands in the room by itself: a chair, a tree, a lamp. We have made thousands of them, and in games made with Adventure Game Studio the program makes them by itself.
With the editor you add the ones that are missing and repair the ones that are not right. Once drawn, a cut-out is a thing like all the others: point at it, move it, repair it, at any time.

### On the desktop, with the mouse

1. Start a game, go to the scene and press **F3**. A bar at the top says what you can do. The game gets no clicks meanwhile.
2. **Make a new cut-out:** hold the **left button** and draw a line around the thing. Let go: the line closes by itself. Esc, while you draw, forgets the line.
3. **Put it at the right depth:** turn the **mouse wheel** right after drawing. Later: point at it, it gets a green line, and turn the wheel.
4. **Add a missing piece:** hold **Shift**, start on the thing that lacks it, and draw around the missing piece.
5. **Rub out what does not belong:** hold **Ctrl**, start on the thing, and draw around the piece of background that came along.
6. **Look at it from the side:** W A S D move you, Home brings you back.
7. **F3** again finishes. Everything is saved by itself.

| Key | What it does |
|---|---|
| F3 | start and finish |
| Drag | draw a new cut-out |
| Shift + drag | add a piece to a thing |
| Ctrl + drag | rub a piece out of a thing |
| Mouse wheel, + and - | move the thing nearer or further |
| Backspace | undo, step by step, until you close the program |
| Del | a cut-out of your own: remove it. Any other thing: back to how we made it |
| F4 | write all your changes into a file to share |

### In VR, with the laser

1. Go to the scene, **hold the right stick pressed** for the quick menu and choose ***Draw cut-outs***. Pull the trigger beside the menu to close it.
2. **Make a new cut-out:** hold the **trigger** and draw around the thing with the laser. Let go: the line closes by itself.
3. **Put it at the right depth:** after a new cut-out the trigger moves things again. Hold it on the cut-out and move your hand towards you or away, or press B / A meanwhile.
4. **Repair a thing:** press *Draw cut-outs* again. Every press goes one further: *a new one*, *add to one*, *rub out*, no more drawing. Then start the line on the thing you mean.
5. The **grip** undoes a step. *Adjust depth* in the quick menu finishes.

### Tips

- Draw from the place where the scene starts, without leaning. From there the picture is exactly as it was painted. In VR *Recentre* brings you back.
- Draw a little inside the edge rather than outside: a rim of wall around a thing shows more than a missing dot. You can add and rub out as often as you like.
- A new cut-out begins just in front of what it is taken from. Move it only as far as it looks right, and look from the side.
- Things standing on the floor look best at the depth of the floor they stand on. If their feet hang in the air, they are too near.
- Nothing can be pushed through the wall or floor behind it.
- Each piece has one depth. For a long table that runs into the room, draw two or three pieces.
- What was hidden behind a thing is filled in from the picture around it. That is a guess, and big things leave big guesses.
- People still walk in front of and behind things as in the game, whatever you draw.

### Where your changes are, and how to share them

They are small text files in the folder `my-rooms` beside `roms`, one for each scene. A newer version never touches them. To start a scene over, delete its file.

**Share them, so that everyone gets the better version:** F4 while adjusting on the desktop, or *Share my changes* in the VR quick menu. Both write one text file into `my-rooms/share`.
On the desktop your browser also opens our [Issues](https://github.com/maranone/retrodepth-adventures/issues) page with the text filled in, or asks you to drag the file into the box if it is long. Nothing is sent until you press the button there
(a free GitHub account is needed). From VR, post the file there later. Good ones become part of the next version. The file only holds names of things, numbers and the outlines you have drawn, nothing of the game's pictures.

**Newer versions:** at the start the program reads one small file from this page and says so in the menu when a newer version is out and
which games it adds. It downloads nothing else and sends nothing about you or your games. To switch it off, put an empty file called
`no-update-check.txt` into the `saves` folder.

**Honest limits:** tested mostly in a simulated headset and on a Quest 2, not played from start to finish in every game. Please report what looks wrong in
[Issues](https://github.com/maranone/retrodepth-adventures/issues): the game, its language and a picture help most.

## How it works

ScummVM runs inside the program and hands over each room as data: picture, masks, walkable floor, sizes, characters. The room is rebuilt
in 3D so that it matches the original picture exactly from the starting position. A small text file for each room (`rooms/`) says where
things stand: see [ROOM_FILES.md](docs/ROOM_FILES.md). They hold no game art. State and open points: [STATUS.md](docs/STATUS.md).

## Build

Windows, with [MSYS2](https://www.msys2.org) in `C:\msys64`. In its MINGW64 window:

    pacman -S mingw-w64-x86_64-{gcc,cmake,ninja,pkgconf,SDL2,libvorbis,libpng,zlib} make git zstd

Then, in the folder of the source:

    bash tools/get_deps.sh       ScummVM 2026.3.0 with our patch, FLAC and libmad
    build.bat                    the programs, in output\bin
    bash tools/dist.sh           the folder to share, in dist

For the Quest: Android's SDK with NDK 27, CMake 3.31.5 and build tools 35, and the Java of Android Studio. Then `bash quest/build_deps.sh`,
`bash quest/build_scummvm.sh` (in the MINGW64 window) and `bash quest/build.sh`.

`Play-VR.bat`, `Play-3D.bat` and the others start a game directly from `gamedata\...`.

## Thanks

This stands on the work of the [ScummVM](https://www.scummvm.org) team, who have kept these games alive for over twenty years. ScummVM runs
the games here; this project only adds the depth. If you enjoy it, please visit and support them. Problems with this program belong in the
Issues here, not with them. Thanks also to the makers of SDL, FLAC, libmad, Ogg Vorbis, libpng, zlib, Munt (MT-32), OpenXR, glad and stb.

## Licence

GNU GPL version 3 or later, like ScummVM: see [LICENSE](LICENSE). It contains [ScummVM](https://www.scummvm.org) (changes: `patches/`)
and the libraries listed in `docs/licenses` and in the `licenses` folder of a release. Not made or endorsed by the ScummVM team or by the
owners of the games; all names belong to their owners.
