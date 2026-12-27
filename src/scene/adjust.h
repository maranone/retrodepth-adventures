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
    std::vector<std::uint8_t> mask, core;      // its shape in the room picture; what the game gave it, if that is something else
    bool same(const DepthThing &o) const { return ok == o.ok && game == o.game && room == o.room && move.kind == o.move.kind && move.name == o.move.name && move.n == o.move.n && move.x == o.move.x && move.y == o.move.y; }
    std::string name() const;
};

void depthFolder(const std::string &saves);    // my-rooms, beside the folder of the saves
std::string ownRoomFile(const std::string &game, int room);      // the player's own whole room file, or ""
DepthThing depthThing(const RoomScene &s, const std::string &game, const Mesh *hit, float col, float row);
DepthThing depthFind(const RoomScene &s, const std::string &game, const DepthMove &m);      // the same thing in the scene as it is now
DepthThing depthUnder(const RoomScene &s, const std::string &game, float col, float row, const DepthMove *last);      // for a line that starts here: the nearest thing at this pixel, whoever stands before it, or else the last one chosen
Glow depthGlow(const RoomScene &s, const DepthThing &k);

// Drawing cut-outs: a line in pixels of the room picture, closed by itself.
enum class Draw { New, Add, Rub };
struct Line { std::vector<Pt> q; bool add(float col, float row, const RoomScene &s); Glow glow(const RoomScene &s) const; };      // add: false if it is still the same pixel
// Makes it a cut-out, or adds it to `k`, or takes it off `k`. False: `why` it did not work. `made`: what to point at from now on.
bool depthDraw(const RoomScene &s, const std::string &game, const Line &line, Draw how, const DepthThing &k, DepthMove &made, std::string &why);

void depthBegin(const DepthThing &k);          // one step for `depthUndo` starts here
bool depthSet(const DepthThing &k, float t);   // false: no further
void depthReset(const DepthThing &k);          // back to what we ship
bool depthUndo(std::string &game, int &room);  // which room it was in
void depthSave();                              // writes what has changed

struct DepthPack { int rooms = 0; std::string file, text; };      // everything of the player's in one text file: my-rooms/share/
DepthPack depthShare();
std::string depthPage(const DepthPack &p);     // the address of a new message on our page with the text filled in, nothing is sent by itself; without the text if that is too long
} // namespace rds
