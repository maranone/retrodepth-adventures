// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "room_scene.h"
namespace rds {
void updateDeep(RoomScene &scene, const RoomSnapshot &s, const std::string &roomDir);      // Blade Runner's rooms
void bounds(std::vector<Mesh> &l);                             // room_scene.cpp
}
