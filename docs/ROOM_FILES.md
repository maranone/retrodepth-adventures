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
| `tunnel x,y R` | a tunnel towards x,y; t = 1 at radius R |
| `layer NAME t T` | a cut-out at depth T |
| `layer NAME stand ROW` | a cut-out standing on the floor at ROW |
| `layer NAME slant x,y T x,y T` | a cut-out on a sloping plane, with its depth at two points |

A layer is followed by its shape. Layers are listed front to back.

| Line | Meaning |
|---|---|
| `poly x,y ...` | exact outline |
| `around x,y ...` | loose outline; background colours are peeled away from the outside in |
| `object ID` | instead of an outline: what the game draws for its object ID, as long as it is switched on (a parked car) |
| `keep x,y ...` | `poly`: only the colours at these pixels. `around`: never peel these colours |
| `drop x,y ...` | the colours at these pixels are not part of the object |

Check: `bash tools/rooms.sh out.png ROOM...` lists rooms with wrong pixels from home and draws the leaning views.
