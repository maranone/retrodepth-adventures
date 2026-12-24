// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace rds {
// Sierra's SCI games. Engine thread only.
enum class SciEvent { Frame, Movie, MovieOver };
void sciStart(void (*what)(SciEvent));                        // before the engine runs; null: after it
std::shared_ptr<RoomSnapshot> sciCapture(const RoomSnapshot *prev);     // null when there is no ordinary room on screen
bool sciChooseAct(int act);                                   // as if the player had chosen that button of the bar. False: not possible now
void sciJump(int room); void sciPlace(int x, int y); void sciVars();    // tools
void sciSave(int slot);
void hostMouse(int x, int y, int click);                      // host.cpp: 0 = only move, 1 = left, 2 = right button
bool gamePointer(UiPiece &p);                                 // host.cpp: the pointer's picture now; false: hidden
}
