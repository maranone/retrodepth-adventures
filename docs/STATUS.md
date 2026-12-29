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
  with the blurred colours of the picture fills the rest (`Renderer::drawAround`). How bright: `edgeLight` (slider in the quick menu, `QuickMenu::kSlider`; third word of `look.txt`), `Renderer::light`, also for the glow around flat pictures.
- **Far sky and ground**: `sky` outlines in the room files (62 rooms) put sky and sea far away, filled in behind roofs
  and trees; the ground goes on under the player at the floor's height; indoors the glow stays on the walls.
- **VR controls**: B / A move along the laser (up to the walls indoors), sticks move (left) and turn / tilt (right) at 100 % only, a tap of Y skips a scene that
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
- World size: hold Y / X, stops at life-size and at the normal size; a tap of X skips a line; a tap of Y skips scenes and films (the trigger no longer does, 2026-12-24); `vr-size.txt` next to the saves.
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

## Full Throttle (24 December 2026)
- Game folder `gamedata/ft-es` (CD, Spanish text, English voices); also `ft-en`. SCUMM 7: `build_scummvm.sh` now builds `scumm-7-8`. 187 rooms captured; `rooms/ft`: hand-made files for every picture that is played. Black rooms (music) have none. Room 2 (320x1200, a flight of the camera) and all films are shown on the flat screen, in VR 1.8 times as big (`flatScreen`).
- The badge (character 27), the skull (29) and its things (23 to 26) are taken out of the room (`ftState` in `capture.cpp`, page `Badge` / `Box`). In VR the badge opens where the hand points. Wide rooms: the game opens it only inside its own 320 pixels; `ftWide` does it for the rest of the room.
- A character that fills the whole picture (the road running past) is painted into the room picture.
- Fights and rides are the game's own (`video()` = Fight): the pointer steers, the trigger strikes. Tested by starting script 83; not played to the end.
- Home view: 0 wrong in every background; characters 19 (11), 37 (16), 38 (4), 174 (4). Walk check: 593 places, a few pixels (up to 56) in rooms 6, 19, 23, 37, 38, 54, 100, 174.
- Tests: `RDS_WATCH=ms` also photographs films, `RDS_PULL=1` pulls the trigger after each picture, `RDS_SCRIPT=1083012` starts script 83 with argument 12 (a fight).

## The Dig (24 December 2026)

- All 104 pictures have a hand-made file in `rooms/dig`. Films (SMUSH) run on the big screen; a tap of Y skips them.
- One click does it all, so there is no wheel: the trigger clicks, the grip opens the box (var 261 = 1). The game closes the box when the mouse touches the edge of the picture; in VR pointing away with a thing in the hand (var 243) does that. The strip of a talk is the blast picture 618, its subjects come after it.
- New for all games: see-through dots know which of the eight shading tables they use (glass in room 25, coloured shadows); sprites wider than the screen are captured whole; a sky that is a character behind everything (room 34) becomes the far backdrop, with its real picture behind the rocks; `cast 1.0` in pictures with a far wall and no floor.
- Home view: 0 wrong in every background, also from the far side of the 24 wide rooms, except 26 and 30 (water and camera moving while the picture is taken). Walk check: 352 places, usually under 25 pixels where anything differs; more in 82 (97), 30 (72) and 34 (46).
- Tests: `RDS_TALK=1` (a talk only), `FROM=6 GAMES=7 bash tools/menutest.sh` (the menu from the seventh card on).
- Not tried: playing it through; the lander game (room 103) shows its big number signs below the picture.

## The Curse of Monkey Island (24 December 2026)

- All 86 pictures have a hand-made file in `rooms/comi`. The game draws 640x480: `RoomSnapshot::scale()` is 2 and everything measured in dots follows it.
- Coin: actor 50, var 320 says which part (7 hand, 8 skull, 9 parrot). Chest: var 312 = 3, blast 1114, things are blasts from 1000 on; the game closes it when a thing is carried over its rim. Answers: verbs 500 to 539. Keys: e look, u hand, t talk, i chest.
- New for all games: `mask` (a layer takes exactly what the game's own masks cover inside a loose outline), `painted` (mist and glitter lie on what is behind them), layers go on a little behind nearer ones, and what shows behind cut-out things is now searched from matching pieces of the picture (`src/scene/fill.cpp`, on another thread, a moment after entering a room; until then the nearest dots are shown as before).
- Checks: capture 0 wrong; home view: up to about 170 dots in rooms 11, 18, 32, 33, 38, 56, 63, each with the colour of the dot beside it. Walk check: 525 places, at most 395 dots of 307200 (room 86). Desktop and VR self-tests ok, films play and are skipped by the trigger, menu with eight games ok.
- Not tried: playing it through; the ship battles and the banjo duel beyond their first picture. Only an English copy was at hand.

## Loom (24 December 2026)

- The CD version for DOS (SCUMM 4, 256 colours, voices). 76 pictures have a hand-made file in `rooms/loom`; 61 and 65 are black. The capture takes version 4 only for Loom: Monkey Island 1 on floppy disks stays flat until somebody checks it.
- Room 69 (skill level) is drawn on an empty screen and stays flat. A dark cave (30) is black until there is light.
- The things have no names the engine knows of: usable is what has class 1 (129 in the scripts) or a script for being clicked (55) or reached (56). One click chooses, a second within 40 ticks uses: the grip and the right mouse button send both, two game frames apart.
- The distaff is verbs 1 to 8, the chosen thing verb 54, the draft is played again by verb 53. Keys 1 to 8 on the desktop send q w e r t y u i. A draft is given up three seconds after its last note.
- Test saves: start a chapter with scripts 1125110, then 1120110 (`rds_probe`, `room:`).
- Not tried: playing it through; the EGA versions (they stay flat).

## Indiana Jones and the Last Crusade (24 December 2026)

- The DOS versions, 256 and 16 colours (SCUMM 3); FM-Towns stays flat. 88 pictures have a hand-made file in `rooms/indy3`, shared by both; room 92 (the question from the manual) exists only in 16 colours.
- Speech is written in a strip above the picture: `speechStrip()` moves it over the speaker's head. Dark rooms show only the spot of the lamp.
- A verb needs the thing clicked twice (`RoomSnapshot::verbOn`): wheel, grip and right mouse button do that. Travel and the two "to Indy / Henry" need no thing.
- Fist fights (verb script 19, the other fighter in var 219) and the biplane (room 70) only listen to the digits: `fightKey()` turns a place in the room into one. Test: `RDS_FIGHT=1` with a save in the middle of a fight, or `--room 70`.
- Checks: capture 0 wrong in both; home view 0 wrong except 94, where the checking tool does not draw the writing. Walk check: 307 places, at most 54 dots. Desktop and VR self-tests ok, whole opening in depth.
- Not tried: playing it through; the real manual question; loading and saving with the game's own page (room 14 wants a name typed on a keyboard: use the menu instead).

## Maniac Mansion (24 December 2026)

- The enhanced DOS version (SCUMM 2, 16 colours); the other versions stay flat. 52 of 53 pictures have a hand-made file in `rooms/maniac`, written by one script; 53 is black. `RDS_LIGHT=1` shows the dark rooms (5, 8, 9, 15, 22, 23) lit, for work on them.
- The sentence is in var 26 (verb), 27, 28 (things), 29 (preposition). `RoomSnapshot::ready` says it is complete; only then the wheel, the grip and the right mouse button send the second click. The Last Crusade uses the same.
- `RoomSnapshot::usual`: the verb the grip chooses, from the verb scripts the thing has.
- The things carried are drawn by the engine itself: they are handed over as buttons 101 to 104, with 107 and 108 for the arrows.
- New for all games: an empty panel is not there (it stood in the way of the pointer); the wheel grows with the number of verbs; `local` in room files (a moon at the edge does not colour the surroundings).
- Checks: capture and home view 0 wrong, but for 222 dots in room 12: there the engine itself shifts a mirrored figure by one dot when the edge of the screen cuts it. Both languages alike. Desktop and VR self-tests ok, choice of kids and opening in VR ok.
- Not tried: playing it through; the number locks and the game's own page for saving in VR.

## King's Quest VI (24 December 2026)

- First game of Sierra's SCI engine: `src/bridge/capture_sci.cpp`, with small hooks in `engines/sci`. Picture, priority and control screens are copied when a picture is drawn; each member of the cast is drawn alone; what neither explains is a window, shown as a solid board.
- A room file is named after the picture; rooms that add pieces to a shared picture (the catacombs, 405 to 435) and 781 have their own number.
- The bar of icons is replaced by our row of buttons (`barOf()` per game). An action is chosen as a player would, with the right mouse button. The inventory is the game's own window.
- 77 rooms have a hand-made file in `rooms/kq6`. Checks: capture 0 wrong in 149 rooms, home view 0 wrong but for 8 dots in 680 and 1 in 710; about 4000 places of the hero, none wrong except those 8 dots in 680 (four rooms ran out of time). Desktop and VR self-tests ok.
- Entering 455 to 458 by number stops the game's own script (they need what happened before): not checked.
- Not tried: playing it through; the floppy version (it starts, looks and points the same). Voices come from the middle of the room, not from the speaker. Only films can be skipped.
- Pictures no room number leads to (close-ups, letters, the map): `rds_probe ... pic:N` draws one, `--room 100000+N` in `rds_view` shows it in depth. Colours are wrong there, the palette is that of the room before.

## Space Quest IV (24 December 2026)

- Same bridge. The bar has two more actions, smell and taste. The floppy version keeps bar and player elsewhere: `bar()` and `player()` find them by what they have.
- Heads are drawn on their own: the capture joins them to the body. Things have a text (`lookStr`) instead of a number; their shape is rectangle and polygon or colour of the control screen together.
- New for Sierra's games: the eyes are level with row 48 or lower down, also where the picture looks down from above (`horizon` negative); the floor slopes instead. `eye ROW` sets it.
- 108 room files in `rooms/sq4`; flat: advertisements, box covers and the page after dying. Checks: capture 0 wrong in 118 rooms, home view 0 wrong but for 8 and 6 dots on figures in 16 and 510; about 4400 places of the hero, at most 23 dots in 12 rooms. Desktop and VR self-tests ok, CD and floppy.
- The test tools run the game's clock fast; it now also drives the time of day, which this game waits for.
- Not tried: playing it through; the arcade games; the 16 colour version (flat).

## Quest for Glory 1, VGA (24 December 2026)

- Same bridge. Two buttons more open menus of their own (`ActDeeds`, `ActMagic`). The bar is global 69; global 63 is the save panel, of the same class. No buttons on the title, the hero's page and in fights: there the game's own pad is used.
- The text layer keeps colour 253 for "nothing"; this game writes with it, so those dots get the nearest other colour.
- 81 room files in `rooms/qfg1vga`, named by picture; one forest picture serves up to 9 rooms. Checks: capture 0 wrong in 143 rooms, home view 0 wrong but for 7 dots on figures in 202; 8716 places of the hero, wrong in rooms 37 and 40 only (31 dots at most); 204 (hero's page) gave no result there. Desktop, VR and bag self-tests ok.
- Not tried: playing it through, spells (needs a magic user), a whole fight.

## Gobliiins and Gobliins 2 (24 December 2026)

- New bridge `src/bridge/capture_gob.*`, called at the end of `Video::retrace`. The empty room is `_animSurf`; what moves is drawn once more alone. Only the first game has pieces of scenery in front (masks).
- Things to click: the first game's map of tiles; in the second the areas that react to the pointer. The strip of commands and the bag of the second are scripts of their own (`menu.tot`): the room keeps its number while they are open.
- The first game cannot save: the host writes `level.NNN` beside the saves, "Continue" jumps there. The second asks for a name: date and time are typed in, a click is Return.
- Exact cut-outs: `drop` with one dot of every colour of the sky (`output/gobkeep.py` made the lists). So these files fit the 256 colour versions only; the 16 colour version is not in the launcher.
- `rooms/gob1` 22 files, `rooms/gob2` 24. Checks: capture 0 wrong in both; home view 0 wrong but for 14 dots on figures in room 17 of the second. VR self-test (things, trigger, grip) ok.
- Not tried: playing them through; the floppy versions; other languages than English and Spanish.

## The Legend of Kyrandia (24 December 2026)

- New bridge `src/bridge/capture_kyra.*`, called at the end of `Screen::updateScreen`. Page 2 is the room with everything painted in; each moving thing keeps what it covers, so the empty room is known. Seven layers of scenery in front come from the mask page, the row where each begins from `_drawLayerTable`.
- `kyra.dat` of ScummVM is needed: in `engine-data` beside the program.
- Room files are named by picture (81 in `rooms/kyra1`), 246 scenes share them. The frame's 8 columns at either side are the room mirrored.
- Things to click: characters, things on the ground, and the rectangles the click script of the scene asks for (read out of its code: four numbers, then a call of its own routine at 0).
- The options menu is shown as a flat picture. A saved game gets date and time as its name (`g_rdsKyraName`).
- CD and floppy version share all numbers; both are in the launcher. Languages other than English were not tried.
- Checks: capture 0 wrong in all 236 scenes there are, also from the right; home view at most 3 dots; hero at 4786 places, wrong at two in 209 (31 dots) and by 4 dots in 44. VR and desktop self-tests ok, taking a thing, menu, save name, Continue ok.
- Not tried: playing it through; the second and third game (their engine shares little of this).

## Gabriel Knight (25 December 2026)

- Bridge `src/bridge/capture_sci32.*` for Sierra's engine from 1993 on: planes with pieces, each painted alone. Other games of that engine stay flat.
- Icons of the bar are pressed by the clock (`hostMouse(..., 3)`), for the game stops drawing meanwhile. Conversations are flat. Speech lines come from the strip below the room to the room's lower edge.
- 46 rooms capture 0 wrong, also from the right; home view wrong only in 470 (25 dots), 490 (1), 700 (14), on characters. Hero at 1657 places.
- Films (SEQ) seen and skipped: `RDS_REAL=1 RDS_FILM=motor.seq` with `rds_probe ... f z:900 s:a`. The DOS CD has no INTRO.SEQ: INTRO goes straight to Day 1, that is the game.
- Desktop and VR self-tests ok. Not tried: playing it through; the box line of the VR self-test; languages other than English.

## Smooth pictures (25 December 2026, asked for by the owner; the default)

- `smoothLook` (host.h) is the setting, kept in `look.txt` beside the saves; `smoothEdges` tells the scene builder. `RDS_LOOK=original|smooth` for tests. The checks against the original (`rds_view`, `check_game.py`) always use the original look.
- Outlines: `curve()` in room_scene.cpp moves the corners of the pixel grid along an outline, at most half a pixel; `cutout()` and the edge of the sky use it. What is clicked does not change.
- Pictures: `finer()` in renderer.cpp: xBR level 2 for slanted lines, then similar neighbours are blended. Depth first, then colour, so each dot is coloured once. Films up to 640 wide get the same. Speech, verbs, inventories, icons and other flat pictures (menus, question screens) keep their pixels (owner, 2026-12-25).
- VR and desktop draw with four samples for every dot (both looks).
- Speed: 0.26 ms for one eye of 2500 x 2600, original 0.17 (RTX 5080, simulated headset). Not measured on weaker cards.
- Weak spots: long flat slopes are still a little wavy, single dots of detail become blobs, painted pictures get softer, not richer.

## Beneath a Steel Sky (25 December 2026)

- Bridge: `src/bridge/capture_sky.cpp`, called at every flip of the engine and during the opening film. Layer 0 is the empty room in blocks of 16 x 8;
  layers 1 to 3 are scenery in front. A column of blocks hides whoever has the feet above its lowest row: masks nested by that row.
- 70 rooms by hand (`rooms/sky`); room 0 of the game is room 200 here; from 100 on (lifts, "restart?") a flat screen. Rooms 12 and 48 have scripts but never opened.
- Capture and home view exact in 65 rooms. Left: 3 dots in 33, 22 in 72, 5 in 76, and some 50 to 200 in 68 and 69, where the engine
  itself leaves dots of the previous picture of the pulsing plant.
- Pieces drawn with the wall lie on it, except standing people (frames of 32 x 56): they stand on the floor. Order of two in one row: the engine's own exchange sort.
- The strip of things opens at the upper two rows. In VR only its button opens it (`strip` in the snapshot); with a thing in the hand it counts as closed as soon
  as the pointer leaves it. Answers are moved to the lower edge.
- `Logic::fnGetTo` ran past the end of its table when there is no way to the place asked for; it stops now. Seen only after a jump of our tools.
- Tools: `j:N` in rds_probe jumps to a room by the makers' script. The walk test puts the hero anywhere, which crashes the game's own code in 82, 90 and 91 and stops it in 13; normal play does not.
- Not done: played from start to finish; the floppy versions were not tried.

## 2026-12-26: Meta Quest
- `quest/` (build) and `src/quest/` (files, sound, menu drawing, network in place of Windows'). The rest is the PC's code.
- Tests: `QABI=x86_64 bash quest/build.sh test` puts the simulated headset into the package, for Android's emulator; orders in `RetroDepth/args.txt`.
  The emulator cannot run the ARM build: its translator lacks an instruction. Runs on a real Quest 2 since 1.5.0 (2026-12-26).
- `steady()` in `vr_main.cpp`: lowers the detail (100 to 60 %) when pictures come late.

## Blade Runner (26 December 2026)

- Bridge `src/bridge/capture_blade.*`, scene `src/scene/deep_scene.*`. The engine keeps a 16-bit distance for every dot of its rooms (640x480) and a camera
  for every picture: the room becomes one mesh, torn where the distance jumps; behind it a coarse sheet fills what comes into view when leaning.
- Characters are stacks of slices in the engine; they become solid bodies with the engine's own light.
- Rooms: scene number + 1. All 108 scenes with a view open in 3D (67, the lift's panel, is flat by nature). From home at most 2.8 % of the dots differ, mostly well under 1 %.
- 28 rooms have a file, for parts without a distance.
- The view is turned so that the floor is level, up to 13 degrees.
- Answers are drawn up to four times larger at the lower edge; `g_rdsAnswerTop/Line` tell the engine where its lines are. They only appear with the mood "user choice".
- Films, KIA, ESPER, the Voigt-Kampff test and the lift are flat screens.
- Checks: `RDS_BLADE=1` with `--selftest` (VR: films, speech, pointing, people, walking, gun, KIA; `RDS_TALK=1` also a conversation), ok on the PC and in the Quest emulator; desktop self-test ok.
- Tried with the French version only. Not tried: playing it through, a fight, ESPER and Voigt-Kampff by hand, the subtitles from scummvm.org, a real headset.

## Touch, tabletop, bare hands, the real room (26 December 2026)

- `src/app/hands.h`: `HandIn` is a hand, with a controller or bare; the rest of `vr_main.cpp` does not know the difference. A controller always comes first.
- Touch: the same ray as the laser, begun 12 cm behind the tip; what it meets at the tip is touched. So every game, panel and menu works without code of its own.
- Bare hands: `XR_EXT_hand_tracking`; with `XR_FB_hand_tracking_aim` its beam and pinches. A pinch counts 90 ms late, so that the second hand can join in to grab.
- Tabletop: `table`, `put` (where the player moved it), `grown`; kept in `vr-view.txt` beside the saves, with the real room.
- The real room: `XR_FB_passthrough` (Quest), else the blend mode ALPHA_BLEND; the surroundings are not drawn then.
- Tests: `RDS_TOUCH=1` with `--selftest`; simulated headset: `XRMOCK_HANDS=1|2` (2: with aim), `XRMOCK_BARE=1`, `XRMOCK_REAL=1|2`. Ok in DOTT, Monkey Island 2, Sam & Max, Gabriel Knight, King's Quest VI and Blade Runner, on the PC and (the last two) in the Quest emulator.
- Tried by the owner on a Quest 2 (native app): works well. In the first minute of Blade Runner 57 to 71 of 72 pictures per second, detail lowered to 79 % by itself. Not known: which PC connections offer hands and the real room.

## Grim Fandango (26 December 2026, for 1.6.0)

- Bridge `src/bridge/capture_grim.*`, scene `deep_scene` as for Blade Runner. The software renderer (TinyGL) keeps a distance for every dot of a room; people are the engine's own triangles
  with its light on every corner (`Solid::tint`) and their pictures in one (`Solid::skin`, kept by the graphics chip as long as it stays the same object).
- Rooms: set number + 1000 for every further camera. 98 sets open. Four (ck, fe, pf, su) have no distances: their floor is where the game lets people walk, walls stand at its end,
  and people are pulled in front of what we made up, as the game paints them over the picture.
- The game knows only keys. `kScript` (in the game's own Lua) lists things and people, walks there, looks, takes, uses, talks, chooses answers. It is removed before saving: the game stores all its variables.
- Driving and other steering: a press at an edge holds that arrow key, the middle uses, the buttons below the room work. The coat is a flat screen.
- Needs `gfupd101.exe` in the game's folder (the engine asks for it, with the address) and `engine-data/grim-patch.lab` (ScummVM's own, in our packages).
- Checks: `RDS_GRIM=1 RDS_BLADE=1` with `--selftest`, `RDS_TALK=1` for a conversation: ok on the PC and in the Quest emulator; Continue and Return to Launcher ok. `RDS_CLOCK=1` shows where the time goes (2 to 5 ms a picture on the PC).
- Not tried: playing it through, really driving the bone wagon or the forklift (only the keys were checked), other languages, a real headset.

## Changing depths in the game (26 December 2026, for 1.6.0)

- `src/scene/adjust.*`: storage, undo, sharing. `depthRevision()` grows with every change; the scene is built again when it has. The step is absolute, so a change that we ship later does not count twice.
- Drawn cut-outs (27 December 2026): `depthDraw()` turns a line into a `cut`, `add` or `rub` of the same list, `buildFixed()` gives every pixel to whoever got it last (`claim`) before it cuts. The game's own shapes are worked out first and without the drawings (`raw`, `Mesh::core`), so a thing keeps its name and depth however it is repaired.
- Tests: `RDS_DRAW=room,room` with `rds_play --selftest` (draws, moves, adds, rubs out, repairs, reads again, takes back), with `RDS_SHAPES` for pictures of given outlines; `RDS_ADJUST=1` with the VR self-test draws too.
- Tests: `RDS_ADJUST=room,room` with `rds_play --selftest` (moves, saves, reads and takes back every cut-out), `RDS_ADJUST=1` with the VR self-test (by hand). `RDS_NO_BROWSER=1` keeps the browser closed.
- Jumping into a room of Monkey Island 2 in the middle of its intro crashes the engine (a costume that is not there). Only our test tools jump; tests of that game start from a saved game.

## Flat things (27 December 2026, issue 1, for 1.7.0)

- `flatThings` (host.h) is the setting, the second word of `look.txt`; `flatCards` tells the scene builder; `RDS_THINGS=flat` for tests, also of `rds_view`. `cutout()` then makes no rims and no rounded fronts, `letters()` one sheet.
- Buttons and the games' own boxes (`pieces()`) keep their sides. Games with `deep` scenes (Blade Runner, Grim Fandango) are not touched: nothing is added to them.
- Checked: 82 rooms of 19 games are the same from home, solid and flat. The VR self-test with `--room` switches it on and off.

## A frame for rooms with their own depth (27 December 2026, issue 1, for 1.7.1)

- The picture of a `deep` room is a cone of view: whoever leans sees its cut edges. With `flatCards` the room is seen through a window (`RoomScene::window`, its depth, from `frameAt`).
- `margin()` (deep_scene.cpp) goes on past the picture, colours mirrored, 160 dots each way; `Mesh::extra` counts those corners, they are only drawn with a frame and never picked.
- `Renderer::setFrame` before each eye; `drawFrame` covers all outside the window after the room, with the surroundings or (real room, desktop) with nothing. Not in tabletop (`noFrame`).
- Check: `RDS_EDGES=1 RDS_BLADE=1 RDS_THINGS=flat` with `--selftest`: five views leaning and looking around. A real headset has not been tried.

## Adventure Game Studio (27 December 2026, for 1.8.0)

- `src/bridge/capture_ags.cpp`, one hook at the end of `render_graphics` (engines/ags/engine/ac/draw.cpp). The engine draws in software; its object caches hold every figure before it is cut off by scenery.
- Walk-behind areas become `masks` with `maskStand` = their baseline; for `ags-*` all of them are cut-outs (as with `bands all`). Areas that are black and as wide as the room are borders (`border`): they hide people but are no things. Walkable areas become strips of `WalkBox` with their scale.
- True colours become a palette per room: 190 for the picture, the rest as figures bring new ones, then the nearest. Half-transparent dots are a `Veil` (true colours, `RoomScene::veils`, `Renderer::veils`: after everything solid, back to front, no depth written), unless they only smooth an edge. The check from home does not know them; `rds_roomdump` measures them (`SOFT`).
- The game's windows are `ui` with `windows` set; VR draws them on `windowSheet`, where they are seen from home. A soft one that takes no clicks (fog, vignette) becomes a veil in front of the room. `top`: a window opens at the upper edge (`topEdge`), VR shows a bag for it.
- `g_rdsAgsWide` in the engine lets the pointer leave the view when more of the room is shown than the screen holds.
- The answers of a conversation (and the engine's save box) are the `extraBitmap` of `render_graphics`, neither window nor overlay: `g_rdsAgsExtra`, piece 3150, always on top. Windows from 3000 on that overlap are lifted 6 units per level (`pieces`).
- `RDS_AGSTEST=talkN:R` opens conversation N in room R (VR with `RDS_WINDOWS=1`; desktop with `RDS_CLICKS`) and compares the answers with the engine's own picture.
- Tests: `RDS_WINDOWS=1` (VR), `RDS_AGSTEST=tall|topN` (a view smaller than the room; window N opens at the edge), `RDS_NEEDS=1` with `rds_roomdump` (what a room uses).
- Flat: rooms without walkable areas, zoomed views, rooms more than three times as high as the view. A black curtain over everything gives no room at all.
- Room files would be `rooms/ags-<id>/NNN.room`; there are none. The launcher knows the games by the mark at the end (or start) of their file.
- FreeType is built by build_scummvm.sh and quest/build_deps.sh: the games need it for their letters. `.999` is the game's own "start again", not a save for Continue.
- Tests: `RDS_CLICKS="w60 800,416 K s3"` with `rds_play --selftest` (clicks in the window, Escape, save); `rds_view`, `rds_roomdump` as for other games.

## Wintermute Engine (27 December 2026)

- `src/bridge/capture_wme.cpp`. Hooks in the engine tell who draws (`rdsTag`), what (`BaseRenderOSystem::drawSurface`, before anything off screen is dropped), which picture is gone, and the finished frame. We put the pictures together ourselves, for the whole scene.
- Main layer: pictures before the first region are the empty room (`clean`); later ones stand in front of the people of that region and become planes (`masks`, `maskStand` = lower end of the region, or of the picture if that is lower). Layers before the main one, seen through holes in it, are the far background (`far_`). A picture that moves (several frames, or three changes) is an actor.
- `known`: `clean` really shows what is behind a plane, so nothing is searched for. Not where the thing is also in the room's own picture. A blurred thing (too near for the camera) is a veil as a whole.
- True colours: `Rich` (5:6:5, dithered for the room) beside the palette numbers, which still serve shapes and searches; `paint` does both. `fade` for the engine's fades.
- `g_rdsWmeWide`: places outside the screen answer when the whole scene is in sight. The wall ignores the way through doors (`layout`).
- Scene number: 1000 + hash of its file name; `RDS_NEEDS=1` with `rds_roomdump` lists all scenes and what is drawn. `rds_view` compares in true colours (`nativeTrue`). VR: `RDS_WINDOWS=1`, with `RDS_NOINTRO=1` to jump out of the intro, `RDS_TIMES=1`.
- Needs `wintermute.zip` and the two Liberation Sans fonts in `engine-data`, libjpeg-turbo and libtheora. Built without `wme3d`: games with 3D characters stop at the start.

## Broken Sword 1 (27 December 2026)

- `src/bridge/capture_sword1.cpp`. The engine calls `g_rdsSwordHook` at the end of `Screen::draw` (its lists of what is drawn still exist then), at the start and end of films and of its own panel, and in fades (nothing is drawn there: only the palette is sent again).
- Rooms: layer 0 is the empty room. Each layer's grid of blocks becomes planes, one per piece, at the lowest row of a column of blocks. The nearest parallax layer is the nearest plane, held in its middle position. The floor is what is connected with the walk nodes inside the walk bars; the horizon comes from the floor object's own scale (`o_scale_a/b`), not from the walk file. Rooms from 80 on (maps, close-ups) have no floor.
- Rooms by hand (`rooms/sword1`): only 10, small corrections.
- Pockets and subjects are the engine's own menus: `strip` 40 opens at the upper edge (ids 100+), subjects at `kTalkY` (ids 200+). Clicks go through `hostMouse`.
- Some editions have MPEG-2 films (`.mp2` in an AVI): libmpeg2, and a screen of 65536 colours only for them (`films()` in host.cpp). `mpeg2_accel(0)`: the library's SSE2 code crashes in 64 bit Windows programs.
- The engine only knew complete folders; `detection_tables.h` got entries for two files, for flat folders and `clusters/`. The international disc holds five languages of subtitles: it follows the language of the system.
- Tests: `RDS_GIVE=n` (things in the pockets), `RDS_GO="x,y;x,y"` (walking), `RDS_TALK=1`, `RDS_DIE=n` (the panel after a death), `RDS_MS=1` (time of the capture). `rds_view`: 0 wrong dots in most rooms; the rest are the edges of subtitles.
- Not played through. Not tried on a real headset yet.

## I Have No Mouth, and I Must Scream (28 December 2026)

- `src/bridge/capture_saga.cpp`, engine `saga` with `ENABLE_IHNM`. `g_rdsSagaHook` is called after the picture is drawn (0), before and after the engine writes speech over it (1, 2: the difference is the text), and in the title film (3).
- Depth: the room's mask has 16 levels; a dot covers whoever stands at its level or farther. A level becomes a floor row between the lower edge and the horizon, and the horizon is the row where the engine's own scaling reaches zero. Rooms without scaling are backdrops.
- Rooms by hand (`rooms/ihnm`): 14, 20, 44, where the mask is cut off in a straight line above what people can reach.
- Flat on purpose: chapter 8 (the choice of the five), the title film, cutaways, placards, option and save pages.
- Changes in the engine: no notice box about the AdLib instrument files (GOG's copy lacks `SAMPLE.AD` and `SAMPLE.OPL`; ScummVM's own instruments are used), and loading a game saved before any music has played.
- Tests: `RDS_ROOM=<room>` starts in a room (its chapter is chosen by itself; `chapter*1000+room` forces one), `RDS_TALK=1`, `RDS_TRACE=1`, `RDS_CHAPTER=1`. `rds_view`: 0 wrong dots in the scenery of all 94 rooms. Scene numbers without a picture (23, 26, 27, 32, 43, 45-50 and others) are unused and stop the engine.
- Checked from the real start: each of the five stories begins; saving, `--slot`, the option page. Not played through. Not tried on a real headset yet.

## Movie view in VR (28 December 2026)

- `movieLook` (saved in `vr-view.txt`), `Vr::slant()`. A picture on a screen, drawn for eyes that never leave the room's own place, looks to a moving head exactly like the room slanted around the screen: a point at `d` times the screen's distance moves by `(1 - d)` times the head. So the room is drawn with that slant, by ordinary means, and `world()` / `local()` / `onward()` carry it: pointing, speech, voices and depth order need nothing of their own.
- The frame is the one of *Edges: framed* (`window`, .85 where the game has no depth of its own); only the columns of the original view are shown, and `pan` follows the game's camera. No curved rooms, no levelling of tilted cameras, and entering a room does not turn the screen.
- Tests: `RDS_MOVIE=1` (or another room), `bash output/movie.sh`: every dot of the screen shows the same dot of the game from eight places of the head. `RDS_SHOW=<folder>`: one recording filmed in every view.
- Not tried on a real headset yet.

## Mouse and keyboard in VR (1.13.0, Windows)

- `src/app/mouse.h` remembers the events, `Vr::mouseHand()` turns them into the right hand (`HandIn::mouse`): its beam starts between the eyes, so the dot lies on what is seen. It never leaves the player's sight (`kWide`, `kUp`, `kDown`).
- While the mouse is in use controllers and hands are ignored; a trigger takes over after two seconds without the mouse (bare hands: five, and raised).
- The main loop takes the mouse (SDL's relative mode) while the window is in front and the headset is worn.
- Tests: `RDS_MOUSE=1` with `XRMOCK_GONE=1` (no controllers), in a game and in the menu. Not tried on a real headset yet.
