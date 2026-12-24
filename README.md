# RetroDepth Adventures

*Powered by [ScummVM](https://www.scummvm.org), but not made or endorsed by the ScummVM team.*

Classic point-and-click adventures **inside** their rooms: lean, look around and walk about, in a VR headset or on a normal screen.
The pictures are the original ones. Every room was given depth by hand.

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

Next: Gabriel Knight, Beneath a Steel Sky, Simon the Sorcerer, Broken Sword.

**New in 1.1, besides the games:** a short press of Y skips cutscenes and films (the trigger no longer does); the menu and the rooms start at
the height of your eyes, also when you put the headset on later.

**No games are included.** You need your own copies.

## Play

1. Download the zip from [Releases](https://github.com/maranone/retrodepth-adventures/releases/latest) and unpack it. Windows 10 or 11, 64 bit.
2. Put each game's folder into `roms` (unpacked, not as a zip).
3. Start `retrodepth-vr.exe` (connect the headset first: Virtual Desktop, Meta Link or SteamVR) or `retrodepth-desktop.exe`.

| Card | Meaning |
|---|---|
| Green, "3D ready" | rooms made by hand |
| Yellow, "Basic" | runs on a flat screen, no depth yet (some older games of the same engine) |
| Red, "Not supported" | files missing, or a game this version cannot play |

All controls are in [CONTROLS.pdf](docs/CONTROLS.pdf). Any language works.

**Newer versions:** at the start the program reads one small file from this page and says so in the menu when a newer version is out and
which games it adds. It downloads nothing else and sends nothing about you or your games. To switch it off, put an empty file called
`no-update-check.txt` into the `saves` folder.

**Honest limits:** tested mostly in a simulated headset, not played from start to finish in every game. Please report what looks wrong in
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

`Play-VR.bat`, `Play-3D.bat` and the others start a game directly from `gamedata\...`.

## Thanks

This stands on the work of the [ScummVM](https://www.scummvm.org) team, who have kept these games alive for over twenty years. ScummVM runs
the games here; this project only adds the depth. If you enjoy it, please visit and support them. Problems with this program belong in the
Issues here, not with them. Thanks also to the makers of SDL, FLAC, libmad, Ogg Vorbis, libpng, zlib, Munt (MT-32), OpenXR, glad and stb.

## Licence

GNU GPL version 3 or later, like ScummVM: see [LICENSE](LICENSE). It contains [ScummVM](https://www.scummvm.org) (changes: `patches/`)
and the libraries listed in `docs/licenses` and in the `licenses` folder of a release. Not made or endorsed by the ScummVM team or by the
owners of the games; all names belong to their owners.
