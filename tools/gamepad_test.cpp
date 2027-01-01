// SPDX-License-Identifier: GPL-3.0-or-later
// From the repository root in MSYS2 MinGW64:
// g++ -std=c++20 -I src tools/gamepad_test.cpp $(pkg-config --cflags --libs --static sdl2) -static -mconsole -o output/gamepad-test.exe
// output/gamepad-test.exe
#define SDL_MAIN_HANDLED
#undef main
#include "app/gamepad.h"
#include <cassert>
#include <cstdio>

int main() {
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_VIDEODRIVER, "dummy");
    // Make the virtual controller the only candidate even if hardware is connected.
    for (const char *hint : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_JOYSTICK_WGI,
                             SDL_HINT_DIRECTINPUT_ENABLED, SDL_HINT_XINPUT_ENABLED})
        SDL_SetHintWithPriority(hint, "0", SDL_HINT_OVERRIDE);
    assert(SDL_Init(SDL_INIT_VIDEO) == 0);
    SDL_Window *window = SDL_CreateWindow("test", 0, 0, 800, 600, SDL_WINDOW_HIDDEN);
    assert(window);
    {
        rds::Gamepad pad;
        assert(SDL_WasInit(SDL_INIT_GAMECONTROLLER));
        assert(SDL_NumJoysticks() == 0);
        auto sample = [&](bool focused = true) {
            SDL_PumpEvents();
            pad.update(focused);
        };
        sample();
        assert(!pad.down(SDL_CONTROLLER_BUTTON_A));
        auto attach = [&] {
            const int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
            assert(index >= 0);
            assert(SDL_IsGameController(index));
            return index;
        };
        int i = attach();
        SDL_Joystick *js = SDL_JoystickOpen(i);
        assert(js);
        auto button = [&](SDL_GameControllerButton b, bool held) { assert(SDL_JoystickSetVirtualButton(js, b, held) == 0); };
        auto axis = [&](SDL_GameControllerAxis a, Sint16 value) { assert(SDL_JoystickSetVirtualAxis(js, a, value) == 0); };
        button(SDL_CONTROLLER_BUTTON_A, true);
        sample();
        assert(!pad.down(SDL_CONTROLLER_BUTTON_A));
        button(SDL_CONTROLLER_BUTTON_A, false);
        sample();
        assert(!pad.changed(SDL_CONTROLLER_BUTTON_A));
        button(SDL_CONTROLLER_BUTTON_A, true);
        sample();
        assert(pad.down(SDL_CONTROLLER_BUTTON_A) && pad.pressed(SDL_CONTROLLER_BUTTON_A));
        sample();
        assert(pad.down(SDL_CONTROLLER_BUTTON_A) && !pad.pressed(SDL_CONTROLLER_BUTTON_A));
        axis(SDL_CONTROLLER_AXIS_LEFTX, 3000);
        sample();
        assert(pad.leftX == 0);
        axis(SDL_CONTROLLER_AXIS_LEFTX, 32767);
        axis(SDL_CONTROLLER_AXIS_RIGHTY, -32768);
        axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 32767);
        button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, true);
        sample();
        assert(pad.leftX > .99f && pad.rightY == -1.f && pad.travel > .99f && pad.panX() == 1);
        int x = 400, y = 300;
        pad.movePointer(window, 800, 600, x, y, .025f);
        assert(x > 400 && y == 300);
        sample(false);
        assert(pad.changed(SDL_CONTROLLER_BUTTON_A) && !pad.down(SDL_CONTROLLER_BUTTON_A) && pad.leftX == 0);
        sample();
        assert(!pad.down(SDL_CONTROLLER_BUTTON_A) && !pad.changed(SDL_CONTROLLER_BUTTON_A));
        button(SDL_CONTROLLER_BUTTON_A, false);
        sample();
        button(SDL_CONTROLLER_BUTTON_A, true);
        sample();
        assert(pad.pressed(SDL_CONTROLLER_BUTTON_A));
        assert(SDL_JoystickDetachVirtual(i) == 0);
        sample();
        assert(pad.changed(SDL_CONTROLLER_BUTTON_A) && !pad.down(SDL_CONTROLLER_BUTTON_A) && pad.leftX == 0);
        SDL_JoystickClose(js);
        i = attach();
        js = SDL_JoystickOpen(i);
        assert(js);
        sample();
        button(SDL_CONTROLLER_BUTTON_B, true);
        sample();
        assert(pad.pressed(SDL_CONTROLLER_BUTTON_B));
        SDL_JoystickClose(js);
        assert(SDL_JoystickDetachVirtual(i) == 0);
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::puts("SDL gamepad hotplug, reconnect, edges, focus, dead zone, movement and axes passed.");
}
