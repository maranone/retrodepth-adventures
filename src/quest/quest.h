// SPDX-License-Identifier: GPL-3.0-or-later
// What the Quest does differently from Windows: files, sound, the network and the life of the program.
#pragma once
#include <string>
struct android_app;
namespace rds::quest {
extern android_app *app;                                  // set before anything else runs
bool start();                                             // folders, permission, the files of the program; false: closed meanwhile
void pump(int waitMs);                                    // Android's messages
bool closing(); bool resumed();
const std::string &folder();                              // RetroDepth in the headset's storage: roms, saves, log.txt
bool folderIsPrivate();                                   // the player did not allow the shared storage
std::string language();                                   // of the headset: "es"
std::string fetch(const char *address);                   // a small file from the network, or nothing
void openPage(const char *address);
[[noreturn]] void restart(const std::string &message);    // the program anew, with a message in the menu
}
