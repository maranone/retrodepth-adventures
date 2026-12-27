// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace rds {
// Wintermute Engine (many games, one engine). Engine thread only.
void wmeStart(void (*what)());                                 // before the engine runs: called for every frame shown; null: after it
std::shared_ptr<RoomSnapshot> wmeCapture(bool checks);         // null when there is no scene on screen
bool wmeRuns();
void wmeJump(int room); bool wmeWaits(); void wmeVars(); void wmeSave(int slot);    // tools
}
