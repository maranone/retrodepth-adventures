// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <set>
#include <zlib.h>

// Day of the Tentacle's ScummVM save dialog supplies a real text field.
static int keyboardTest(Vr &a, const std::string &out, auto run, auto snap, auto aimAt) {
    auto until = [&](auto condition, Uint32 timeout) {
        const auto start = SDL_GetTicks();
        while (a.host.running() && SDL_GetTicks() - start < timeout) {
            run(2);
            if (condition()) return true;
        }
        return false;
    };
    auto screenshot = [&](const char *name) {
        if (a.scr) stbi_write_png((out + name + ".png").c_str(), a.scr->w, a.scr->h, 4, a.scr->rgba.data(), a.scr->w * 4);
    };
    auto clickGame = [&](float x, float y) {
        a.host.mouseMove(int(x * a.scr->w), int(y * a.scr->h));
        a.host.mouseButton(false, true);
        run(8);
        a.host.mouseButton(false, false);
        run(16);
    };
    auto pointAt = [&](const V3 *quad, float u, float v) {
        aimAt(quad[0] + (quad[1] - quad[0]) * u + (quad[2] - quad[0]) * v);
        run(6);
    };
    auto press = [&] {
        env("XRMOCK_RIGHT_TRIGGER", 1); run(5);
        env("XRMOCK_RIGHT_TRIGGER", 0); run(5);
    };
    Uint32 skipped = 0;
    if (!until([&] {
        if (a.room() && a.cur->snap->inputOn && !a.cur->snap->skippable) return true;
        const auto now = SDL_GetTicks();
        if (now - skipped > 900) { a.host.key(Key::Escape); skipped = now; }
        return false;
    }, 30000)) { std::puts("VR keyboard: game didn't become ready"); return 3; }
    a.host.key(Key::F5);
    if (!until([&] { return a.scr && a.scr->overlay; }, 5000)) { std::puts("VR keyboard: game menu didn't open"); return 3; }
    run(20);
    clickGame(.5f, .436f);
    clickGame(.12f, .16f);
    screenshot("_slot");

    _putenv_s("XRMOCK_BUTTONS", "32");
    const bool quick = until([&] { return a.quick.open; }, 2500);
    _putenv_s("XRMOCK_BUTTONS", "0");
    if (!quick) { std::puts("VR keyboard: quick menu didn't open"); return 3; }
    int x, y;
    QuickMenu::middle(Vr::kKeyboard, x, y);
    pointAt(a.quick.c, x / float(QuickMenu::kW), y / float(QuickMenu::kH));
    press();
    if (!a.keyboard.open) { std::puts("VR keyboard: keyboard didn't open"); return 3; }
    const int lastX = a.lastX, lastY = a.lastY;
    pointAt(a.keyboardQuad, .5f, -.3f);
    press();
    if (!a.keyboard.open || a.lastX != lastX || a.lastY != lastY || a.wasTrig[1]) {
        std::puts("VR keyboard: a click beside the keyboard reached the game"); return 3;
    }
    snap("_keyboard");
    auto type = [&](int px, int py) {
        pointAt(a.keyboardQuad, px / float(VirtualKeyboard::width), py / float(VirtualKeyboard::height));
        if (!a.keyboard.open || a.keyboard.hot != a.keyboard.hit(px, py) || a.keyboard.hot < 0) return false;
        press();
        return true;
    };
    std::set<std::filesystem::path> existing;
    std::error_code err;
    for (const auto &file : std::filesystem::directory_iterator(out + "_data", err)) existing.insert(file.path());
    const bool entered = type(112, 350) && type(143, 254) && type(82, 58) && type(206, 58) &&
                         type(1166, 350) && type(1198, 58) && type(1155, 450) && !a.keyboard.open;
    if (!entered) { std::puts("VR keyboard: could not enter Shift A 1 2 Backspace 0 Enter"); return 3; }
    screenshot("_after");
    const bool saved = until([&] {
        std::error_code err;
        for (const auto &file : std::filesystem::directory_iterator(out + "_data", err)) {
            const auto &path = file.path();
            if (!path.filename().string().starts_with("tentacle.s") || existing.contains(path)) continue;
            auto stream = gzopen(path.string().c_str(), "rb");
            if (!stream) continue;
            char header[16]{};
            const int size = gzread(stream, header, sizeof header);
            gzclose(stream);
            if (size == sizeof header && std::memcmp(header, "SCVM", 4) == 0 && std::memcmp(header + 12, "A10", 4) == 0) return true;
        }
        return false;
    }, 3000);
    std::printf("VR keyboard: Shift, letters, digits, Backspace and Enter saved A10: %s\n", saved ? "ok" : "WRONG");
    return saved ? 0 : 3;
}
