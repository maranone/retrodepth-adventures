// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace rds {
// Coktel Vision's Gob engine (Gobliiins, Gobliins 2). Engine thread only.
void gobStart(void (*what)());                                // before the engine runs: called for every frame shown; null: after it
std::shared_ptr<RoomSnapshot> gobCapture(const RoomSnapshot *prev);     // null when there is no ordinary room on screen
void gobJump(int room); void gobPlace(int x, int y); void gobVars(); void gobSave(int slot);    // tools
bool gobNaming();                                             // Gobliins 2 asks for the name of a saved game
}
