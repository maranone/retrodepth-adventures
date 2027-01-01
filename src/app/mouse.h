// SPDX-License-Identifier: GPL-3.0-or-later
// Mouse and keyboard in the headset (Windows). The mouse is a hand that points from between the eyes: its dot lies on what is seen there.
// Included by vr_main.cpp. This part only remembers what happened; `Vr` does something with it once per picture.
#pragma once
#include <deque>
#include <utility>

struct Mouse {
    bool on = false;                           // it points now, not a controller or a hand
    float yaw = 0, pitch = 0, dx = 0, dy = 0;  // where, in tracked space; and how far it has moved since the last picture
    bool left = false, right = false; Uint32 at = 0; std::deque<std::pair<bool, bool>> clicks;      // clicks: right?, down?; one per picture, so that none is too short to be seen
    bool clickSources[2][2]{}; // [left/right][mouse/gamepad]
    float roll = 0, notches = 0;               // the wheel: gliding, and as single steps
#ifdef __ANDROID__                             // the Quest app has neither: nothing ever happens here
    bool key[1]{}; int along() const { return 0; } int bigger() const { return 0; } int side() const { return 0; } int up() const { return 0; } int turn() const { return 0; } int tilt() const { return 0; }
#else
    bool key[SDL_NUM_SCANCODES]{};
    int axis(int plus, int minus) const { return (int)key[plus] - (int)key[minus]; }
    int padAlong = 0, padSide = 0, padUp = 0;
    float padTurn = 0, padTilt = 0;
    int along() const { return axis(SDL_SCANCODE_E, SDL_SCANCODE_Q) + padAlong; }
    int side() const { return axis(SDL_SCANCODE_D, SDL_SCANCODE_A) + padSide; }
    int up() const { return axis(SDL_SCANCODE_W, SDL_SCANCODE_S) + padUp; }
    float turn() const { return axis(SDL_SCANCODE_RIGHT, SDL_SCANCODE_LEFT) + padTurn; }
    float tilt() const { return axis(SDL_SCANCODE_UP, SDL_SCANCODE_DOWN) + padTilt; }
    // By their place: plus and minus of an American, a Spanish or German, and a number keyboard.
    int bigger() const { return std::clamp(axis(SDL_SCANCODE_EQUALS, SDL_SCANCODE_MINUS) + axis(SDL_SCANCODE_RIGHTBRACKET, SDL_SCANCODE_SLASH) + axis(SDL_SCANCODE_KP_PLUS, SDL_SCANCODE_KP_MINUS), -1, 1); }
#endif
    static constexpr float kSpeed = .0012f, kWide = .62f, kUp = .6f, kDown = .78f;      // radians per step; it never leaves the player's sight, but reaches the verbs below the room
    void used(float gazeYaw, float gazePitch) { const Uint32 t = SDL_GetTicks(); if (!on && t - at > 5000) { yaw = gazeYaw; pitch = gazePitch; } on = true; at = t; }
    void press(bool r, bool down, bool fromPad = false) {
        auto &sources = clickSources[r];
        const bool held = sources[0] || sources[1];
        sources[fromPad] = down;
        if (held != (sources[0] || sources[1])) clicks.push_back({r, down});
    }
    void next() { if (clicks.empty()) return; (clicks.front().first ? right : left) = clicks.front().second; clicks.pop_front(); }
    void move(float gazeYaw, float gazePitch) {
        yaw -= dx * kSpeed; pitch -= dy * kSpeed; dx = dy = 0;
        yaw = gazeYaw + std::clamp(std::remainder(yaw - gazeYaw, 6.2831853f), -kWide, kWide); pitch = std::clamp(std::clamp(pitch, gazePitch - kDown, gazePitch + kUp), -1.5f, 1.5f);
    }
    int glide(float dt) { if (std::fabs(roll) < .01f) { roll = 0; return 0; } const int w = roll > 0 ? 1 : -1; roll = w * std::max(0.f, std::fabs(roll) - dt); return w; }
    void dropClicks() { left = right = false; clicks.clear(); clickSources[0][0] = clickSources[0][1] = clickSources[1][0] = clickSources[1][1] = false; }
    void drop() { dropClicks(); dx = dy = roll = notches = 0; std::fill(std::begin(key), std::end(key), false); }
};
