// SPDX-License-Identifier: GPL-3.0-or-later
// Depths changed by the player inside the game. They lie on top of the room files, as small text files of their own:
//   my-rooms/<game>/<number>.depth     and, for those who like to write a whole room file, my-rooms/<game>/<number>.room
// Our own rooms folder may hold .depth files too: accepted ones that players have sent. Depths are stored as they are, not as a
// difference, so a change that comes back with a new version is not applied twice.
#pragma once
#include "scene/room_scene.h"
#include <string>
#include <vector>

namespace rds {

// What the player points at. `ok`: it can be moved.
struct DepthThing {
    bool ok = false, wall = false; std::string game; int room = 0, width = 0; DepthMove move; float t = 1; bool stuck = false;      // stuck: it already touches the wall or floor behind it
    std::vector<std::uint8_t> mask;            // its shape in the room picture
    bool same(const DepthThing &o) const { return ok == o.ok && game == o.game && room == o.room && move.kind == o.move.kind && move.name == o.move.name && move.n == o.move.n && (move.kind != DepthMove::Mask || mask == o.mask); }
    std::string name() const;
};

void depthFolder(const std::string &saves);    // my-rooms, beside the folder of the saves
std::string ownRoomFile(const std::string &game, int room);      // the player's own whole room file, or ""
DepthThing depthThing(const RoomScene &s, const std::string &game, const Mesh *hit, float col, float row);
Glow depthGlow(const RoomScene &s, const DepthThing &k);

void depthBegin(const DepthThing &k);          // one step for `depthUndo` starts here
bool depthSet(const DepthThing &k, float t);   // false: no further
void depthReset(const DepthThing &k);          // back to what we ship
bool depthUndo(std::string &game, int &room);  // which room it was in
void depthSave();                              // writes what has changed

struct DepthPack { int rooms = 0; std::string file, text; };      // everything of the player's in one text file: my-rooms/share/
DepthPack depthShare();
std::string depthPage(const DepthPack &p);     // the address of a new message on our page with the text filled in, nothing is sent by itself; without the text if that is too long
} // namespace rds
