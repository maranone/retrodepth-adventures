// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace rds {
// LucasArts' Grim Fandango. Engine thread only.
enum class GrimEvent { Frame, Same, Page, Film };              // a new picture of a room; nothing new; a page of its own; a film
void grimStart(void (*what)(GrimEvent));                       // before the engine runs; null: after it
std::shared_ptr<RoomSnapshot> grimTake();
bool grimRuns();
bool grimCanSave();
bool grimChooseAct(int act);
void grimJump(int set);                                        // tools: the number the game gives a set
void grimVars();                                               // tools: runs output/grim/q.lua in the game
}
