// SPDX-License-Identifier: GPL-3.0-or-later
// The game in a plain window, through our backend. Baseline for everything else.
//   rds_flat <gameDir> [saveSlot]
#include <SDL.h>
#include "bridge/host.h"
#include <cstdlib>
#include <filesystem>

int main(int argc, char **argv) {
    if (argc < 2) { SDL_Log("usage: rds_flat <gameDir> [saveSlot]"); return 2; }
    SDL_SetMainReady();
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window *win = SDL_CreateWindow("rdscumm (flat)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 960, SDL_WINDOW_RESIZABLE);
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC);
    SDL_ShowCursor(SDL_DISABLE);
    rds::HostOptions o;
    o.gameDir = argv[1]; o.dataDir = rds::saveDir(argv[1]);
    if (argc > 2) o.saveSlot = std::atoi(argv[2]);
    std::filesystem::create_directories(o.dataDir);
    rds::ScummHost host(o);
    host.start();
    SDL_Texture *tex = nullptr; int tw = 0, th = 0;
    std::uint64_t seen = 0;
    while (host.running()) {
        for (SDL_Event e; SDL_PollEvent(&e);) {
            int ww, wh; SDL_GetWindowSize(win, &ww, &wh);
            if (e.type == SDL_QUIT) host.quit();
            if (e.type == SDL_MOUSEMOTION && tw) host.mouseMove(e.motion.x * tw / ww, e.motion.y * th / wh);
            if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) host.mouseButton(e.button.button == SDL_BUTTON_RIGHT, e.type == SDL_MOUSEBUTTONDOWN);
            if (e.type == SDL_KEYDOWN) switch (e.key.keysym.sym) {
                case SDLK_ESCAPE: host.key(rds::Key::Escape); break;
                case SDLK_RETURN: host.key(rds::Key::Return); break;
                case SDLK_PERIOD: host.key(rds::Key::Period); break;
                case SDLK_SPACE: host.key(rds::Key::Space); break;
                case SDLK_F5: host.key(rds::Key::F5); break;
                default: break;
            }
        }
        if (auto f = host.screen(); f && f->serial != seen) {
            seen = f->serial;
            if (!tex || tw != f->w || th != f->h) {
                if (tex) SDL_DestroyTexture(tex);
                tw = f->w; th = f->h;
                tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, tw, th);
            }
            SDL_UpdateTexture(tex, nullptr, f->rgba.data(), tw * 4);
        }
        SDL_RenderClear(ren);
        if (tex) SDL_RenderCopy(ren, tex, nullptr, nullptr);
        SDL_RenderPresent(ren);
    }
    const int rc = host.exitCode();
    SDL_Quit();
    return rc;
}
