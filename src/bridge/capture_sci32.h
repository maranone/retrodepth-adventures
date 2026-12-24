// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace rds {
// Sierra's engine from 1993 on (SCI32). Engine thread only; called by capture_sci.cpp.
bool sci32();                                                 // the game running now is one of those
std::shared_ptr<RoomSnapshot> sci32Capture(const RoomSnapshot *prev);
bool sci32ChooseAct(int act);
void sci32Show(int pic);
void sci32Vars();
}
