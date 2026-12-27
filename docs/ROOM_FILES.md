# Room files

`rooms/tentacle/NNN.room` describes the depth of one room by hand. Without a file, depth comes from the game's own walk areas
and masks; scenes that have neither are flat. The files hold no game art. They are read when the room is entered.

Coordinates are pixels of the room picture. `python tools/grid.py out.png 3 ROOM...` draws a dumped picture with a grid.
Depth `t`: 1 = the picture's own plane, 0.8 = nearer, 6 = the limit. Seen from the home position the picture never changes,
whatever the depths are.

| Line | Meaning |
|---|---|
| `# text` | comment |
| `horizon ROW` | eye height; the floor runs towards it |
| `eye ROW` | the eyes are level with this row, not with the horizon: for pictures that look down, where the horizon is far above the picture |
| `front ROW` | floor row where t = 1 (default: the last row) |
| `base x,y x,y ...` | where the floor ends and the walls start |
| `wall T` | everything above `base` (or everything, without `base`) at depth T |
| `sky x,y ...` | outline of sky or sea: shown very far away. Stay a little inside: it grows up to 7 pixels over its own colours, and a missed fringe is hardly seen, but a piece of roof in the sky is. Several are allowed |
| `open` | no ground around the picture (roofs, masts) |
| `indoors` | the sky is only seen through windows: walls, not sky, go on around the player |
| `contour N` | layers take the line drawn around them along, up to N pixels (Sam & Max is a cartoon with contours) |
| `cast T` | characters are at depth T, for scenes without a floor: cutaways, views from above (things they pass still decide) |
| `title HUE T x,y ...` | lettering the game paints into the picture, found by its hue (0 to 360) inside the outline, at depth T |
| `thick X` | thickness of the layers (default 0.055; above 0.058 the room is a title scene with raised lettering) |
| `round R` | before the first layer: how far, in pixels from the edge, layers swell towards the viewer (default 5, 0 = flat). After a `layer` line: only that layer. Flat things such as walls and signs want 0, trunks, barrels and rocks 8 or more |
| `plain x,y ...` | outline where the game's own masks are ignored (light or a carpet on the floor) |
| `local x,y ...` | what stands in this outline does not go on in the surroundings (a moon cut by the edge of the picture); the colour at the first corner does |
| `painted x,y ...` | moving pictures whose middle lies inside this outline (never the hero) lie on what is behind them (mist, glitter on water, a cinema screen) |
| `bands ROW ... \| all` | Sierra's games: the priority zones of the picture that begin at these rows become cut-outs standing there (`python tools/sci_sheet.py` shows them). Without it they only hide characters |
| `tunnel x,y R` | a tunnel towards x,y; t = 1 at radius R |
| `layer NAME t T` | a cut-out at depth T |
| `layer NAME stand ROW` | a cut-out standing on the floor at ROW |
| `layer NAME slant x,y T x,y T` | a cut-out on a sloping plane, with its depth at two points |

A layer is followed by its shape. Layers are listed front to back.

| Line | Meaning |
|---|---|
| `poly x,y ...` | exact outline |
| `around x,y ...` | loose outline; background colours are peeled away from the outside in |
| `mask x,y ...` | what one of the game's own masks covers inside this loose outline: exact edges, with a depth of our own |
| `object ID` | instead of an outline: what the game draws for its object ID, as long as it is switched on (a parked car) |
| `keep x,y ...` | `poly`: only the colours at these pixels. `around`: never peel these colours |
| `drop x,y ...` | the colours at these pixels are not part of the object |

**Blade Runner** (`rooms/bladerunner`) is different: the game has a distance for every dot, so most rooms need no file. A file only helps where
the game has no distance or a false one. There `plain x,y ...` means: continue the surroundings of this outline over it; `layer NAME t N`
with `poly` puts everything inside the outline at depth N.

Check: `bash tools/rooms.sh out.png ROOM...` lists rooms with wrong pixels from home and draws the leaning views.

## Changed depths

Things moved inside the game (F3, or *Adjust depth* in the VR quick menu) are kept apart from the room files, in `my-rooms/<game>/NNN.depth`:

| Line | Meaning |
|---|---|
| `layer NAME N T` | the N-th layer called NAME stands at depth T |
| `mask Z x,y T` | the cut-out made from the game's own mask Z that covers this pixel stands at depth T |
| `wall T` | the walls |
| `cut ID T x,y x,y x,y ...` | a cut-out drawn by a player: its outline, standing at depth T. ID: 8 hexadecimal digits made from the outline |
| `add THING x,y x,y x,y ...` | everything inside this outline belongs to THING too: `cut ID`, `layer NAME N` or `mask Z x,y` |
| `rub THING x,y x,y x,y ...` | and this no longer |

The order of `cut`, `add` and `rub` counts: a pixel belongs to whoever was given it last. What is rubbed off a thing goes to the one behind it, or to the wall.

`rooms/<game>/NNN.depth` is the same for depths that players have sent; the player's own come after it and win. Depths are stored as they are, not as differences.
A whole room file of your own goes to `my-rooms/<game>/NNN.room` and replaces ours. Nothing behind a thing can be passed: walls and floor stop it.

Taking in what was sent: `python tools/take_depths.py FILE` checks and lists it, `--write` merges it into `rooms`. Then look at the scenes before releasing.
