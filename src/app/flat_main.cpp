// SPDX-License-Identifier: GPL-3.0-or-later
// The game in a plain window, through our backend. Baseline for everything else.
//   rds_flat <gameDir> [saveSlot]
#include <SDL.h>
#include "bridge/host.h"
#include "gamepad.h"
#include "window_keyboard.h"
#include <cstdlib>
#include <filesystem>

int main(int argc, char **argv) {
    if (argc < 2) { SDL_Log("usage: rds_flat <gameDir> [saveSlot]"); return 2; }
    SDL_SetMainReady();
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window *win = SDL_CreateWindow("rdscumm (flat)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 960, SDL_WINDOW_RESIZABLE);
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC);
    rds::HostOptions o;
    o.gameDir = argv[1]; o.dataDir = rds::saveDir(argv[1]);
    if (argc > 2) o.saveSlot = std::atoi(argv[2]);
    std::filesystem::create_directories(o.dataDir);
    rds::ScummHost host(o);
    host.start();
    SDL_Texture *tex = nullptr, *keyTex = nullptr; int tw = 0, th = 0;
    rds::WindowKeyboard keyboard;
    rds::Gamepad pad;
    Uint32 last = SDL_GetTicks();
    int lastX = -1, lastY = -1;
    bool clicks[2][2]{};
    auto click = [&](bool right, bool down, int x, int y, bool fromPad) {
        if (keyboard.click(host, right, down, x, y, fromPad)) return;
        auto &source = clicks[right];
        const bool held = source[0] || source[1];
        source[fromPad] = down;
        if (held != (source[0] || source[1])) host.mouseButton(right, down);
    };
    std::uint64_t seen = 0;
    while (host.running()) {
        int ww, wh; SDL_GetWindowSize(win, &ww, &wh);
        keyboard.layout(ww, wh);
        const SDL_Rect game = {0, 0, ww, wh - keyboard.footer()};
        for (SDL_Event e; SDL_PollEvent(&e);) {
            if (e.type == SDL_QUIT) host.quit();
            if ((e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) &&
                (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT)) {
                if (!keyboard.keys.open && e.button.y < game.h && e.type == SDL_MOUSEBUTTONDOWN && tw && game.w && game.h)
                    host.mouseMove(e.button.x * tw / game.w, e.button.y * th / game.h);
                click(e.button.button == SDL_BUTTON_RIGHT, e.type == SDL_MOUSEBUTTONDOWN, e.button.x, e.button.y, false);
            }
            if (e.type == SDL_TEXTINPUT) keyboard.text(host, e.text.text);
            if (e.type == SDL_KEYDOWN && !keyboard.key(host, e.key)) switch (e.key.keysym.sym) {
                case SDLK_ESCAPE: host.key(rds::Key::Escape); break;
                case SDLK_RETURN: host.key(rds::Key::Return); break;
                case SDLK_PERIOD: host.key(rds::Key::Period); break;
                case SDLK_SPACE: host.key(rds::Key::Space); break;
                case SDLK_F5: host.key(rds::Key::F5); break;
                default: break;
            }
        }
        const Uint32 now = SDL_GetTicks();
        const float dt = std::min(.05f, (now - last) * .001f);
        last = now;
        pad.update(SDL_GetKeyboardFocus() == win);
        int mx, my; SDL_GetMouseState(&mx, &my);
        pad.movePointer(win, ww, wh, mx, my, dt);
        if (pad.pressed(SDL_CONTROLLER_BUTTON_LEFTSTICK) || (keyboard.keys.open && pad.pressed(SDL_CONTROLLER_BUTTON_Y))) keyboard.toggle();
        if (!keyboard.keys.open && mx >= 0 && my >= 0 && mx < game.w && my < game.h && tw) {
            const int x = mx * tw / game.w, y = my * th / game.h;
            if (x != lastX || y != lastY) { host.mouseMove(x, y); lastX = x; lastY = y; }
        }
        if (pad.changed(SDL_CONTROLLER_BUTTON_A)) click(false, pad.down(SDL_CONTROLLER_BUTTON_A), mx, my, true);
        if (pad.changed(SDL_CONTROLLER_BUTTON_B)) click(true, pad.down(SDL_CONTROLLER_BUTTON_B), mx, my, true);
        SDL_ShowCursor(keyboard.keys.open || my >= game.h ? SDL_ENABLE : SDL_DISABLE);
        if (auto f = host.screen(); f && f->serial != seen) {
            seen = f->serial;
            if (!tex || tw != f->w || th != f->h) {
                if (tex) SDL_DestroyTexture(tex);
                tw = f->w; th = f->h;
                tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, tw, th);
            }
            SDL_UpdateTexture(tex, nullptr, f->rgba.data(), tw * 4);
        }
        rds::ScreenFrame keys;
        if (keyboard.refresh(keys, mx, my)) {
            if (keyTex) SDL_DestroyTexture(keyTex);
            keyTex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, keys.w, keys.h);
            SDL_UpdateTexture(keyTex, nullptr, keys.rgba.data(), keys.w * 4);
        }
        SDL_RenderClear(ren);
        if (tex) SDL_RenderCopy(ren, tex, nullptr, &game);
        if (keyTex) SDL_RenderCopy(ren, keyTex, nullptr, &keyboard.bounds());
        SDL_RenderPresent(ren);
    }
    const int rc = host.exitCode();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    return rc;
}
