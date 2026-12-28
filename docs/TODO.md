# The twenty games

One game at a time, each finished by hand before the next one starts. The order follows the engines, not the popularity:
what one game needs is then already there for the next. The number in brackets is the place in the popularity list.

| Order | Game | Engine | State |
|---|---|---|---|
| - | Day of the Tentacle [2] | SCUMM 6 | done, 1.0.0 |
| - | The Secret of Monkey Island [1] | SCUMM 5 | done, 1.0.0 |
| - | Monkey Island 2 [4] | SCUMM 5 | done, 1.0.0 |
| - | Indiana Jones and the Fate of Atlantis [5] | SCUMM 5 | done, 1.0.0 |
| - | Sam & Max Hit the Road [8] | SCUMM 6 | done, 1.0.0 |
| 1 | Full Throttle [7] | SCUMM 7 | done, 1.1.0 |
| 2 | The Dig [17] | SCUMM 7 | done, 1.1.0 |
| 3 | The Curse of Monkey Island [9] | SCUMM 8, 640x480 | done, 1.1.0 |
| 4 | Loom [19] | SCUMM 4 (CD) | done, 1.1.0 |
| 5 | Indiana Jones and the Last Crusade [15] | SCUMM 3 | done, 1.1.0 |
| 6 | Maniac Mansion [12] | SCUMM 2 | done, 1.1.0 |
| 7 | King's Quest VI [10] | SCI: new bridge | done, 1.1.0 |
| 8 | Space Quest IV [16] | SCI | done, 1.1.0 |
| 9 | Quest for Glory 1, VGA [20] | SCI | done, 1.1.0 |
| 10 | Leisure Suit Larry 1, VGA [14] | SCI | skipped: the owner is not interested (2026-12-24) |
| 10a | Gobliiins | Gob: new bridge | added by the owner, before the rest (2026-12-24); done, 1.1.0 |
| 10b | Gobliins 2 | Gob | added by the owner; done, 1.1.0 |
| 10c | The Legend of Kyrandia | Kyra: new bridge | added by the owner; done, 1.1.0 |
| 11 | Gabriel Knight [11] | SCI 32 | done, released in 1.2.0 |
| 12 | Beneath a Steel Sky [13] | Sky: new bridge | done, released in 1.2.0 |
| 13 | Simon the Sorcerer [18] | AGOS: new bridge | not planned: the owner is happy with the games there are (2026-12-25) |
| 14 | Broken Sword [6] | Sword1: new bridge, 640x400 | done, released in 1.10.0 |
| 18 | I Have No Mouth, and I Must Scream | Saga: new bridge, 640x480 | asked for by a player; done, 1.11.0 |
| 16 | Blade Runner | Blade Runner: new bridge, 640x480, depth from the game | added by the owner (2026-12-26); done, 1.4.0 |
| 17 | Grim Fandango | Grim: new bridge, 640x480, depth and bodies from the game | added by the owner (2026-12-26); done, for 1.6.0 |
| 15 | Myst [3] | Mohawk: new bridge, first person | skipped: the owner decided (2026-12-25) |

A game is done when
- every picture the player sees has a room file, or a reason to stay flat (black, film);
- `tools/check_game.py` finds no wrong pixels from home, also with `--right`;
- the desktop and VR self-tests pass (pointing, actions, inventory, answers, voices, menu, saves);
- the games already done still give the same results;
- the launcher, the README files and the controls PDF know it.
A game that turns out far too hard may be skipped (owner, 2026-12-24): note it here with the reason.
Releases are made only when the owner asks for one.

## Decided: rooms keep their full depth (100 %; the owner tried it in the headset, 2026-12-24)

The old games shrink characters less than our depth does, so whoever goes to the back of a room finds everything there too big: median about 1.5 times in the LucasArts games, 2.2 in King's Quest VI, 2.8 to 3 in Quest for Glory (`python tools/size.py GAME`). `RDS_ROOM_DEPTH=70` makes all rooms shallower at once (no room file changes, the view from home stays the same): 1.8 instead of 2.8 there. Default 100.

Border around things with their real shape (asked by the owner, 2026-12-25), not done yet: about two thirds of the things are painted into the background and the game only knows a rectangle. Tried: finding the outline by colour (`output/hd/shapes.py`, `cut.py`) gives a shape for about one in five of them, most of them good. Plan: run it over all rooms, look at the results, store the good ones as outlines (points only, no art) beside the room files, draw the important missing ones by hand, and give the rest a frame with round corners.

Done in between, for all games: smooth pictures (2026-12-25), the default; see STATUS.md.

## After the list: ideas only

The owner decided on 2026-12-25: finish Beneath a Steel Sky, release, and no more games. The list below stays as a collection of ideas.

In this order. The owner's own favourites and what players ask for go first.

1. Finish the list above: Gabriel Knight, Beneath a Steel Sky, Simon the Sorcerer, Broken Sword.
2. Have the finished games played from start to finish (the owner, players) and fix what they report. So far they were checked room by room, not played through.
3. Same engines as games already done, so mostly room files:
   - first Gobliins 3, Kyrandia 2, Zak McKracken
   - then King's Quest V, Space Quest I (VGA), Space Quest V, Quest for Glory III, Freddy Pharkas, Laura Bow 2
   - Simon the Sorcerer 2, once the first one is done
4. Blade Runner: new engine. Check first whether the game's data really holds the depth of its scenes and whether we can use it.
5. New engines, each needs its own bridge: Discworld, Flight of the Amazon Queen, Broken Sword 2.

Not planned: games made mostly of filmed video (Phantasmagoria).

Uploaded as 1.2.0 after Beneath a Steel Sky (owner, 2026-12-25). Nothing more is planned.

Idea, needs a copy to test with: read the original data out of the new editions (Day of the Tentacle and Full Throttle Remastered, Monkey Island 1 and 2 Special Edition). Many players only have those.

Separate idea, not decided: a version that runs directly on Quest, without a PC. A big job of its own.
