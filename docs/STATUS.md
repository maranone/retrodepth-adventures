# Status

## 2026-12-23
- **M0** ScummVM 2026.3.0 (SCUMM engine only) builds with MinGW64 and runs behind our backend (`src/bridge/host.cpp`).
- **M1** `RoomSnapshot` (`src/bridge/capture.cpp`). Check: `tools/dump_one.sh <room>` puts the layers back together and
  compares with the engine's picture. 86 of 89 rooms captured, 84 with 0 wrong pixels; room 26 has 33 (actor cut at the
  screen edge), room 61 has 4. Rooms 60, 70, 74 are 8 to 48 px wide storage rooms and cannot be shown by the engine.
- **M2** Automatic 3D (`src/scene/room_scene.cpp`) and viewer. Check: `tools/view_one.sh <room>` compares the home view
  with the engine's picture and writes leaning views. Rooms 7..59: 42 of 53 have 0 wrong pixels.

- **Playable 3D on the desktop** (`src/app/play_main.cpp`, `Play-3D.bat`): clicks go through the 3D room back to a room
  pixel; original verb panel below; speech text in front of the room; close-ups and menus flat. Check:
  `rds_play <gameDir> --selftest <prefix>` (skips the intro, tests 609 click points, walks the hero from a leaning view).

- **VR** (`src/app/vr_main.cpp`, `Play-VR.bat`). Checked in the simulated headset only (`tools/vrtest.sh`): pointing,
  walking, verb wheel (the hero answers to "look at"), panel, menu. **Not yet tried on a real headset.**
- **Room files** (`docs/ROOM_FILES.md`) for 23 scenes the game gives no layers for: opening, cutscenes, time tunnel, end.

- **English** (official CD version) is the default: `gamedata/dott-en`. The French copy works too: pass `gamedata/dott-fr`.
  Both use the same uncompressed English `MONSTER.SOU`; our build cannot read `.sof` (FLAC) or `.so3` (MP3) voices.
  Saves are kept apart: `output/data/<game folder>`. The tools take the game folder from `RDS_GAME`.

- **Monkey Island 1 and 2** run through the same code (engine version 5). French text; 1 has no voices, 2 has English voices
  (fan talkie edition). Hand-made scenes: `rooms/monkey` (10), `rooms/monkey2` (17). In 3D: 68 of 81 and 87 of 101 rooms;
  the rest are maps, cards and titles, shown flat.
- **Surround** (VR only, on by default): the room is bent on a cylinder around the player (`Perspective::bend`), and a sphere
  with the blurred colours of the picture fills the rest (`Renderer::drawAround`).
- **Far sky and ground**: `sky` outlines in the room files (62 rooms) put sky and sea far away, filled in behind roofs
  and trees; the ground goes on under the player at the floor's height; indoors the glow stays on the walls.
- **VR controls**: B / A move along the laser (up to the walls indoors), sticks move (left) and turn / tilt (right) at 100 % only, trigger or grip skips a scene that
  the game allows to skip (`RoomSnapshot::skippable`), once it has run for 0.7 s.
- Checks: `tools/check_game.py GAME [--right] [rooms]` (all rooms from a save, both ends of wide rooms), `rds_play --selftest`
  (609 clicks, 0 wrong in all three games), `tools/vrtest.sh`; with `--room N --slot 1` it needs a save in `<prefix>_data`.
  The room checks measure the flat projection, not the surround.

- **Shareable folder** (`tools/dist.sh` -> `dist/`): `retrodepth-vr.exe` and `retrodepth-desktop.exe` from the same code, no DLLs. Without
  a game folder on the command line `ScummHost` shows the menu (`src/bridge/shelf.cpp`) of what is in `roms/`, and comes back to
  it after each game; saves in `saves/<folder>`. Test: `tools/menutest.sh`.
- **Sound**: FLAC, MP3, OGG and original voices; AdLib, or MT-32 if its ROMs are in the game's folder. `RDS_SOUND=1` measures it.

### Open
- Wrong pixels from home (background, characters), all rooms, left end of the room (24 December 2026):
  - Tentacle: 26 (18, 15). Monkey 1: 33 (3, 0). Monkey 2: 53 (34, 29), 63 (1, 0). Atlantis: 26 (0, 8), 54 (0, 6), 65 (0, 4)
- Rooms 2, 65 (blueprint, a flat sheet) and the other playable rooms have no room file: automatic depth only.
- The `empty` number of `rds_view --shot` counts everything outside the room, so it does not measure holes yet.
- Horizon is a fixed guess (40 % of the height) where the game's actor scaling does not vary enough.
- Hidden art is a simple nearest-pixel fill; small specks from object edges show when leaning (room 1).
- Cutscenes were checked by jumping to each room, not by watching them play.
- Not tested: sound, saving and loading, dialogue choices in VR, Use/Give with two objects, a full playthrough.

Rules: never commit game data, extracted art, MT-32 ROMs or saves (`.gitignore` covers `gamedata/`, `output/`).
The engine flags in `CMakeLists.txt` (`ENABLE_SCUMM`...) must equal those ScummVM was built with.

## Darker sides (23 December 2026)
Sides of characters, objects and layers use one sun at the upper right (left 28 %, right 50 %, top 44 %, underside 32 %, fading to 62 % at the back). Thickness: characters 0.045 (was 0.015), layers 0.055 (was 0.02). No shade where a cut runs through one colour or ends at the picture edge.

## Rounding, voices, size, layers (23 December 2026)
- Rounded fronts: `swell()` in `room_scene.cpp`; over 9 px for characters, 5 px for layers (`round` in room files), flattened by `kSwell` = 0.5 (1 was too round for the owner). `RDS_ROUND=0` turns it off for comparisons.
- Voices: `src/bridge/voice.h` places speech at the speaker's mouth (time, loudness and dullness per ear). Music and effects as before.
- Speech text (`placeText` in `vr_main.cpp`): stays where the game wrote it while the player can see it from near the home position, else it comes to the player, towards the speaker. On the desktop it keeps its place on the screen.
- World size: hold Y / X, stops at life-size and at the normal size; a tap of X skips a line; only the trigger skips scenes; `vr-size.txt` next to the saves.
- Hand-made layers for most rooms of the three games (`# Things in the room`). Tools: `work.py` (sheet with grid and outlines), `addrooms.py`, `lean.py`.
- The automatic wall is always behind what stands in the room (`stand`), and slanted layers never go through the floor.
- Known: DOTT 26 (18, 47), 32 (0, 18) and 53 (0, 28) wrong pixels from home; the others as before.

## Pointer and drift (24 December 2026)
- What the pointer is on comes from the engine (`onObject`, `onActor` in the snapshot: named things and characters only, the same ones the game names in its line of text). Quiet in scenes and while a line of dialogue has to be chosen (`asking`).
- Border: `outline()` in `room_scene.cpp` (the silhouette of a character or drawn object, the shape of a matching layer, else the object's rectangle), one pixel wide, coloured by the shader in `renderer.cpp`. Desktop and VR. `tools/glow.sh GAME room...` draws all borders of a room at once.
- Sticks: only at 100 % (99 % does nothing), the stronger direction, and only once seen near the middle. Thumb detection was tried and removed: it did not work on the owner's left controller.
- Tilt (right stick up / down) is a fixed turn of the room (`hinge`, `shift`), changed by the stick only. It used to follow the head and swung the room by over 20 degrees when looking around: very nauseating. The self-test "VR still" guards this: the head alone must never move the room. In scenes the room is only turned towards the picture right after the game moves its camera.

## Fate of Atlantis, and characters behind things (24 December 2026)
- Game folder `gamedata/atlantis-es` (CD, Spanish text, English voices as MP3). 90 rooms, all captured with 0 wrong pixels. `rooms/atlantis`: 86 files; 9, 47, 68, 75 are pages and stay flat.
- The buttons of the balloon are pictures in the game's data and say "Degonfler / Jeter du lest" (French) in this copy.
- New check `tools/walk.py GAME [room...]`: puts the hero on every walkable area and compares with the original each time. Found 81 rooms in four games where somebody was hidden by the wrong thing. Now about 20, nearly all of a few pixels at an edge; bigger: Monkey 2 rooms 52, 53, 57, 85 (up to 143), Atlantis 29 (somebody at the very edge of the view, one animation step late).
- Fixed in `buildActors`: whether a thing hides a character is decided by the game's mask where the two meet (a boat hides one and carries another), also for hand-made layers; pixels that nothing nearer hides are left out.
- See-through shadows (`_shadowPalette`) were solid black before.
- New lines in room files: `cast T` (cutaways, views from above), `indoors` (sky only through windows).

## Sam & Max Hit the Road (24 December 2026)
- Game folder `gamedata/samnmax-es` (CD, Spanish text, English voices). 79 rooms; `rooms/samnmax`: hand-made files for all rooms that are played. No verb row: rooms are 200 rows high. The pointer's picture, the box, the answers and the icon in the corner are taken out of the room (`ui`, `bar`, `cursor`, `page`, `act` in the snapshot) and drawn as solid pictures over it, in VR as a floating box and a row of buttons.
- This copy of the disc is damaged: in 25 + 6 sectors of `SAMNMAX.001` and 658 of `MONSTER.SOU` the sector's own header stands in front of the data and its last four bytes are lost. `rdsRepair` (`file_engine.cpp`) puts that right while reading, only for files of exactly this size with exactly these faults; the player's files are not changed. Without it rooms 41 and 49 stop the game and ten voices are missing.
- Pictures the game throws onto the screen for one frame ("blast objects": the road, car and signs of Highway Surfing) are captured like characters, with ids from 1000 (`captureBlast`).
- Black-and-white mode (film noir) works: the palette is turned grey.
- Developer tool `rds_probe`: plays a list of commands without a window. VR: `RDS_BOXES=1 ... --room 7` checks the box and a conversation.
- Home view: 0 wrong except 1, 68, 77 (moving writing, counted by the check), 9 (Max at the very edge), 48, 83, 85, 87, 88, 89 (2 to 52, at an edge). Walk check: room 30 hides Sam completely behind the glass tank, the original shows him through it.
