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
| 1 | Full Throttle [7] | SCUMM 7 | done, not released yet |
| 2 | The Dig [17] | SCUMM 7 | done, not released yet |
| 3 | The Curse of Monkey Island [9] | SCUMM 8, 640x480 | done, not released yet |
| 4 | Loom [19] | SCUMM 4 (CD) | done, not released yet |
| 5 | Indiana Jones and the Last Crusade [15] | SCUMM 3 | done, not released yet |
| 6 | Maniac Mansion [12] | SCUMM 2 | done, not released yet |
| 7 | King's Quest VI [10] | SCI: new bridge | done, not released yet |
| 8 | Space Quest IV [16] | SCI | done, not released yet |
| 9 | Quest for Glory 1, VGA [20] | SCI | done, not released yet |
| 10 | Leisure Suit Larry 1, VGA [14] | SCI | skipped: the owner is not interested (2026-12-24) |
| 10a | Gobliiins | Gob: new bridge | added by the owner, before the rest (2026-12-24); done, not released yet |
| 10b | Gobliins 2 | Gob | added by the owner; done, not released yet |
| 10c | The Legend of Kyrandia | Kyra: new bridge | added by the owner; done, not released yet |
| 11 | Gabriel Knight [11] | SCI 32 | **in progress** |
| 12 | Beneath a Steel Sky [13] | Sky: new bridge | |
| 13 | Simon the Sorcerer [18] | AGOS: new bridge | |
| 14 | Broken Sword [6] | Sword1: new bridge, 640x400 | |
| 15 | Myst [3] | Mohawk: new bridge, first person | last: still pictures, needs its own kind of depth |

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
