// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"
namespace rds {
// The Dreamers Guild's SAGA, second version (I Have No Mouth, and I Must Scream). Engine thread only.
enum class SagaEvent { Frame, Film };                          // a picture; one of the title films
void sagaStart(void (*what)(SagaEvent));                       // before the engine runs; null: after it
std::shared_ptr<RoomSnapshot> sagaCapture(bool checks);        // null when there is no ordinary room on screen
bool sagaRuns();
bool sagaScene();                                              // a film between two rooms, or a chapter's page: a flat picture
int sagaKey(int key, char letter);                             // 1 Escape: skip a scene, leave a page; 2 the next line; 0: the letter as it is. Returns 0 if the engine should see it itself
void sagaJump(int room); bool sagaWaits(); void sagaPlace(int x, int y); void sagaVars(); void sagaSave(int slot);    // tools
}
