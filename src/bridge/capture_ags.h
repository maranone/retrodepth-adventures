// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace rds {
// Adventure Game Studio (many games, one engine). Engine thread only.
void agsStart(void (*what)());                                 // before the engine runs: called for every frame shown; null: after it
std::shared_ptr<RoomSnapshot> agsCapture(bool checks);                    // null when there is no room on screen
bool agsRuns();
extern bool agsButtons;        // the headset: a button for windows that open at the upper edge
void agsJump(int room); bool agsWaits(); void agsVars(); void agsSave(int slot);    // tools
}
