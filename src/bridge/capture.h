// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace Scumm { class ScummEngine; class Actor; }
namespace rds {
// Engine thread only. Null when there is no ordinary room on screen. `prev` avoids redoing unchanged work.
std::shared_ptr<RoomSnapshot> captureRoom(Scumm::ScummEngine &e, const RoomSnapshot *prev);
// Call for every actor right after the engine drew it: its next line of code moves the animation on.
void captureActor(Scumm::ScummEngine &e, Scumm::Actor &a);
void captureBlast(Scumm::ScummEngine &e, const Scumm::BompDrawData &d, int id);
void captureStage(Scumm::ScummEngine &e, int part);           // engine version 7: 0 = before pictures and text go over the room, 1 = its text
bool chooseAct(Scumm::ScummEngine &e, int act);               // Sam & Max: as if the player had changed the pointer. False: not possible now
void jumpToRoom(Scumm::ScummEngine &e, int room);
void placeHero(Scumm::ScummEngine &e, int x, int y);          // tools
void saveGame(Scumm::ScummEngine &e, int slot);
void printVars(Scumm::ScummEngine &e);
int roomCount(Scumm::ScummEngine &e);
}
