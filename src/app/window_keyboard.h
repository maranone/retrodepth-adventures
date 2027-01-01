// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "bridge/host.h"
#include "bridge/keyboard.h"
#include <SDL.h>
#include <algorithm>

namespace rds {

class WindowKeyboard {
public:
    VirtualKeyboard keys;

    void layout(int w, int h) {
        barHeight = std::min(h / 5, 36);
        const int bh = std::max(0, barHeight - 4), bw = std::min(w, bh * VirtualKeyboard::buttonWidth / VirtualKeyboard::buttonHeight);
        button = {w - bw - 2, h - barHeight + 2, bw, bh};
        const int pw = std::min({w * 94 / 100, 960, (h - barHeight) * VirtualKeyboard::width / VirtualKeyboard::height});
        const int ph = pw * VirtualKeyboard::height / VirtualKeyboard::width;
        panel = {(w - pw) / 2, h - barHeight - ph, pw, ph};
    }

    int footer() const { return barHeight; }
    const SDL_Rect &bounds() const { return keys.open ? panel : button; }
    void toggle() { keys.toggle(); }

    bool click(ScummHost &host, bool right, bool down, int x, int y, bool pad) {
        bool &taken = capture[right][pad];
        if (!down) {
            const bool consumed = taken;
            taken = false;
            return consumed;
        }
        if (taken || keys.open) {
            if (!taken && !right) { hover(x, y); keys.press(host); }
            return taken = true;
        }
        if (!right && inside(button, x, y)) { toggle(); return taken = true; }
        if (y >= button.y - 2) return taken = true;
        return false;
    }

    bool key(ScummHost &host, const SDL_KeyboardEvent &event) {
        const int key = event.keysym.sym;
        if (key == SDLK_F7 || (keys.open && key == SDLK_ESCAPE)) {
            if (!event.repeat) toggle();
            return true;
        }
        if (!keys.open) return false;
        if (key == SDLK_BACKSPACE) host.textKey('\b');
        if (!event.repeat && (key == SDLK_RETURN || key == SDLK_KP_ENTER)) { host.textKey('\r'); toggle(); }
        return true;
    }

    void text(ScummHost &host, const char *input) const {
        if (keys.open) for (const char *p = input; *p; ++p) host.textKey(*p);
    }

    bool refresh(ScreenFrame &frame, int x, int y) {
        hover(x, y);
        if (drawnOpen == keys.open && drawnHot == keys.hot && drawnShift == keys.shift) return false;
        if (keys.open) keys.draw(frame);
        else VirtualKeyboard::drawButton(frame, keys.hot >= 0);
        drawnOpen = keys.open;
        drawnHot = keys.hot;
        drawnShift = keys.shift;
        return true;
    }

private:
    static bool inside(const SDL_Rect &r, int x, int y) {
        return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
    }

    void hover(int x, int y) {
        const auto &r = bounds();
        keys.hot = -1;
        if (inside(r, x, y))
            keys.hot = keys.open ? keys.hit((x - r.x) * float(VirtualKeyboard::width) / r.w,
                                           (y - r.y) * float(VirtualKeyboard::height) / r.h) : 0;
    }

    SDL_Rect button{}, panel{};
    int barHeight = 0, drawnHot = -2;
    bool drawnOpen = false, drawnShift = false, capture[2][2]{};
};

} // namespace rds
