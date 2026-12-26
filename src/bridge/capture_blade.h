// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace rds {
// Westwood's Blade Runner. Engine thread only.
enum class BladeEvent { Frame, Same, Page, Film };             // a new picture of a room; nothing new; a page of its own (KIA, photographs, map); a film or a moving camera
void bladeStart(void (*what)(BladeEvent));                     // before the engine runs; null: after it
std::shared_ptr<RoomSnapshot> bladeTake();
bool bladeRuns();
bool bladeChooseAct(int act);
bool bladeCanSave();
void bladeKey(int key);                                        // 0 Escape: past a film, else its menu; 1 only past a film; 2 past a line of speech
void bladeJump(int scene); void bladePlace(int x, int y); void bladeVars(); void bladeSave(int slot, const char *name);
}
