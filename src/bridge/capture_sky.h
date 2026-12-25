// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace rds {
// Revolution's first engine (Beneath a Steel Sky). Engine thread only.
void skyStart(void (*what)());                                 // before the engine runs: called for every frame shown; null: after it
std::shared_ptr<RoomSnapshot> skyCapture(const RoomSnapshot *prev);      // null when there is no ordinary room on screen
bool skyIntro();                                               // the opening film is running
bool skyWaits();                                               // a room asked for has not been entered yet
bool skyChooseAct(int act);                                    // opens the things carried
void skyJump(int room); void skyPlace(int x, int y); void skyVars(); void skySave(int slot);    // tools
}
