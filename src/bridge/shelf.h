// SPDX-License-Identifier: GPL-3.0-or-later
// The menu inside the program: finds the games in a folder and lets the player choose. No ScummVM headers here.
#pragma once
#include "snapshot.h"
#include "update.h"
#include <memory>
#include <string>
#include <vector>

namespace rds {

struct ShelfGame {
    std::string title, note, dir, saves;       // note: language, voices; saves: its own folder
    enum Kind { Ready, Basic, No } kind = Ready;   // rooms made by hand; runs, on a flat screen; cannot be played
    int slot = -1;                             // newest saved position, or -1
};

std::string speaks(const std::string &dir); bool manyLanguages(const std::string &dir);      // discs with several languages: which one to use

// The quick menu of the headset, one picture of 1280 x 960: two columns of buttons. A label that starts with '-' cannot be used now, one with '*' is switched on.
struct QuickMenu { static constexpr int kW = 1280, kH = 960; static int hit(float x, float y, int n); static void middle(int i, int &x, int &y); static void draw(ScreenFrame &f, const std::vector<std::string> &labels, int hot, int percent);
    static constexpr int kSlider = 13, kWide = 12; static int slide(float x);      // the last row is a slider, as wide as both columns: x to per cent, in steps of 5
   
    static void hint(ScreenFrame &f, const std::string &big, const std::string &small); };      // a strip of 1280 x 170 with two lines

class Shelf {
public:
    Shelf(std::string romDir, std::string saveRoot);
    void scan();
    void draw(ScreenFrame &f, int letters = 99) const;   // letters of the name that have appeared so far
                      // w, h, rgba, overlay
    enum class Act { None, Play, Continue, Close };
    bool news();                                        // true: the answer about a newer version has just come
    bool move(int x, int y);                            // true: something changed, draw again
    bool onThing() const { return hot >= 0; }
    Act click(int &game);                               // at the last pointer position
    void message(std::string m) { say = std::move(m); }
    std::vector<ShelfGame> games;
    static void restart(const std::string &message);     // the program anew, with a message in the menu
    static void loading(ScreenFrame &f, const std::string &title);
    static void savePicture(const ScreenFrame &f, const std::string &saves);   // shown on the game's card next time
private:
    std::string roms, root, say; int zips = 0, page = 0, mx = -1, my = -1, hot = -1;
    UpdateCheck update; std::shared_ptr<const Release> release;
    int hit(int x, int y) const;
};

} // namespace rds
