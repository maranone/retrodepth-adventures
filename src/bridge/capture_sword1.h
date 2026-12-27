// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace rds {
// Revolution's Virtual Theatre, third version (Broken Sword: The Shadow of the Templars). Engine thread only.
enum class SwordEvent { Frame, Film, Page, Back, Fade };       // a picture of a room; a film; the game's own menu; back from both; the room fades
void swordStart(void (*what)(SwordEvent));                     // before the engine runs; null: after it
std::shared_ptr<RoomSnapshot> swordCapture(bool checks);       // null when there is no ordinary room on screen
bool swordRuns();
void swordKey();                                               // Escape: a film is skipped, the game's own menu left
bool swordChooseAct(int act);                                  // opens the things carried
void swordJump(int room); bool swordWaits(); void swordPlace(int x, int y); void swordVars(); void swordSave(int slot);    // tools
}
