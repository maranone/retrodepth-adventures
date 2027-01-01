// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rds {

class Gamepad {
public:
    Gamepad() {
        // Keep the sampled state current while unfocused. update() gates application input by focus.
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
#ifdef _WIN32
        // SDL normally disables its Xbox HID driver on Windows. Enable it for Bluetooth devices
        // that are exposed as HID but do not report through XInput.
        SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_XBOX, "1");
#endif
        ready = SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0;
        if (!ready) SDL_Log("Game controller initialization: %s", SDL_GetError());
    }

    ~Gamepad() {
        if (controller) SDL_GameControllerClose(controller);
        if (ready) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    }

    Gamepad(const Gamepad &) = delete;
    Gamepad &operator=(const Gamepad &) = delete;

    // Call after SDL has pumped events on the window thread.
    void update(bool focused) {
        if (controller && !SDL_GameControllerGetAttached(controller)) {
            SDL_GameControllerClose(controller);
            controller = nullptr;
            active = false;
        }
        if (ready && !controller) {
            const int count = SDL_NumJoysticks();
            for (int i = 0; i < count && !controller; ++i)
                if (SDL_IsGameController(i)) controller = SDL_GameControllerOpen(i);
        }
        previous = buttons;
        buttons = 0;
        leftX = leftY = rightX = rightY = travel = 0;
        if (!controller || !focused) {
            active = false;
            remainderX = remainderY = 0;
            return;
        }
        std::uint32_t raw = 0;
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; ++b)
            if (SDL_GameControllerGetButton(controller, static_cast<SDL_GameControllerButton>(b))) raw |= 1u << b;
        // A button already held when a device connects or the window gains focus must be
        // released before it can activate a menu item or click in the game.
        blocked = active ? blocked & raw : raw;
        active = true;
        buttons = raw & ~blocked;
        stick(SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, leftX, leftY);
        stick(SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY, rightX, rightY);
        travel = trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) - trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    }

    bool down(SDL_GameControllerButton b) const { return (buttons & (1u << b)) != 0; }
    bool changed(SDL_GameControllerButton b) const { return ((buttons ^ previous) & (1u << b)) != 0; }
    bool pressed(SDL_GameControllerButton b) const { return down(b) && changed(b); }
    int panX() const { return down(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) - down(SDL_CONTROLLER_BUTTON_DPAD_LEFT); }
    int panY() const { return down(SDL_CONTROLLER_BUTTON_DPAD_UP) - down(SDL_CONTROLLER_BUTTON_DPAD_DOWN); }

    void movePointer(SDL_Window *window, int width, int height, int &x, int &y, float dt) {
        if ((!leftX && !leftY) || width <= 0 || height <= 0) {
            remainderX = remainderY = 0;
            return;
        }
        const float speed = std::min(width, height) * dt;
        remainderX += leftX * speed;
        remainderY += leftY * speed;
        const int dx = static_cast<int>(remainderX), dy = static_cast<int>(remainderY);
        remainderX -= dx;
        remainderY -= dy;
        const int nextX = std::clamp(x + dx, 0, width - 1), nextY = std::clamp(y + dy, 0, height - 1);
        if (x != nextX || y != nextY) SDL_WarpMouseInWindow(window, nextX, nextY);
        x = nextX;
        y = nextY;
    }

    float leftX = 0, leftY = 0, rightX = 0, rightY = 0, travel = 0;

private:
    void stick(SDL_GameControllerAxis horizontal, SDL_GameControllerAxis vertical, float &x, float &y) const {
        constexpr float deadZone = .2f;
        const float sx = SDL_GameControllerGetAxis(controller, horizontal) / 32768.f;
        const float sy = SDL_GameControllerGetAxis(controller, vertical) / 32768.f;
        const float length = std::hypot(sx, sy);
        if (length <= deadZone) return;
        const float scale = (std::min(length, 1.f) - deadZone) / ((1.f - deadZone) * length);
        x = sx * scale;
        y = sy * scale;
    }

    float trigger(SDL_GameControllerAxis axis) const {
        return std::max(0.f, (SDL_GameControllerGetAxis(controller, axis) / 32767.f - .1f) / .9f);
    }

    SDL_GameController *controller = nullptr;
    bool ready = false, active = false;
    std::uint32_t buttons = 0, previous = 0, blocked = 0;
    float remainderX = 0, remainderY = 0;
};

} // namespace rds
