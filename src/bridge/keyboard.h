// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "snapshot.h"

namespace rds {

class ScummHost;

struct VirtualKeyboard {
    static constexpr int width = 1280, height = 510;
    static constexpr int buttonWidth = 240, buttonHeight = 64;

    bool open = false, shift = false;
    int hot = -1;

    void toggle() { const bool wasOpen = open; *this = {}; open = !wasOpen; }
    int hit(float x, float y) const;
    void press(ScummHost &host);
    void draw(ScreenFrame &frame) const;
    static void drawButton(ScreenFrame &frame, bool hot);
};

} // namespace rds
