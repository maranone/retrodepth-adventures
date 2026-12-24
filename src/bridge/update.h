// SPDX-License-Identifier: GPL-3.0-or-later
// Is there a newer version, and which games does it add? Reads one small file from the latest release; sends nothing about the player
// or the games found, and downloads nothing else. A file "no-update-check.txt" next to the saves switches it off.
#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>
namespace rds {
struct Release { std::string version; std::vector<std::pair<std::string, std::string>> games; };   // games: ScummVM id, title
Release parseRelease(const std::string &text);
bool newer(const std::string &a, const std::string &b);      // 1.10.0 is newer than 1.9.2
class UpdateCheck {
public:
    void start(const std::string &saveRoot);                 // in the background; no answer, no message
    std::shared_ptr<const Release> answer() const;           // null: nothing (yet)
    static void openPage();                                  // in the browser of the PC
private:
    struct State; std::shared_ptr<State> state;
};
}
