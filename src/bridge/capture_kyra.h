// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace rds {
// Westwood's engine (The Legend of Kyrandia, the first part). Engine thread only.
void kyraStart(void (*what)());                                // before the engine runs: called for every frame shown; null: after it
std::shared_ptr<RoomSnapshot> kyraCapture(const RoomSnapshot *prev);     // null when there is no ordinary room on screen
bool kyraIntro();                                             // the opening film is running
bool kyraWaits();                                             // a room asked for has not been entered yet
bool kyraMenu();                                              // the game's own menu is open
void kyraJump(int room); void kyraPlace(int x, int y); void kyraVars(); void kyraSave(int slot);    // tools
}
