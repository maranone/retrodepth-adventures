// SPDX-License-Identifier: GPL-3.0-or-later
// Developer tool: plays a list of commands without a window and writes what the game shows.
//   rds_probe <gameDir> <outPrefix> <command>...      (RDS_SLOT=n starts from a save)
//   k:x key x   K:esc   m:x,y move   c:x,y click   r:x,y right click   w:n wait n frames   z:n wait n ms   s:name picture   v variables that changed
//   save:n   room:n   say (one line about the room)   d:x,y press and hold   up let go
#include "bridge/host.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <thread>
using namespace rds;
int main(int argc, char **argv) {
    if (argc < 4) { std::puts("usage: rds_probe <gameDir> <outPrefix> <command>..."); return 2; }
    const std::string out = argv[2]; HostOptions o; o.gameDir = argv[1]; o.dataDir = out + "_data"; o.fast = !getenv("RDS_REAL"); o.wideMouse = true;
    if (const char *k = std::getenv("RDS_SLOT")) o.saveSlot = std::atoi(k);
    std::filesystem::create_directories(o.dataDir); ScummHost h(o); h.start();
    auto wait = [&](int n) { auto r = h.room(); const auto f = r ? r->frame : 0; const auto t = std::chrono::steady_clock::now(); while (h.running() && std::chrono::steady_clock::now() - t < std::chrono::seconds(6)) { r = h.room(); if (r && r->frame >= f + n) return; std::this_thread::sleep_for(std::chrono::milliseconds(1)); } };
    auto say = [&](const char *w) { if (auto r = h.room()) { std::printf("%-12s room %d %dx%d cam %d input %d skip %d ask %d obj %d act %d actors", w, r->room, r->w, r->h, r->camLeft, r->inputOn, r->skippable, r->asking, r->onObject, r->onActor); for (auto &a : r->actors) std::printf(" %d(%d,%d %dx%d z%d c%d)", a.id, a.bx, a.by, a.bw, a.bh, a.zplane, a.costume); std::printf(" verbs"); for (auto &b : r->verbs) std::printf(" %d(%d,%d %dx%d%s)", b.id, b.x, b.y, b.w, b.h, b.text ? "t" : ""); std::puts(""); } else std::printf("%-12s no room\n", w); std::fflush(stdout); };
    wait(3);
    for (int i = 3; i < argc; ++i) {
        const std::string c = argv[i]; int x = 0, y = 0; const bool xy = c.size() > 2 && std::sscanf(c.c_str() + 2, "%d,%d", &x, &y) == 2;
        if (c == "say") say("");
        else if (c == "o") { if (auto r = h.room()) for (auto &k : r->objects) if (k.usable) std::printf("object %d at %d,%d %dx%d state %d\n", k.id, k.x, k.y, k.w, k.h, k.state); }
        else if (c[0] == 'x' && c[1] == ':') for (int n = std::atoi(c.c_str() + 2), q = 0; q < n; ++q) {      // compare the layers with the engine's own picture, frame by frame
            wait(1); auto s = h.room(); if (!s) continue; auto comp = s->picture; int wrong = 0;
            for (auto &a : s->actors) for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) { const int k = y * a.bw + x; const std::size_t d = (std::size_t)(a.by + y) * s->w + a.bx + x; if (a.alpha[k] == 255 && !(a.zplane && a.zplane <= (int)s->masks.size() && s->masks[a.zplane - 1][d])) comp[d] = a.pixels[k]; }
            for (int y = 0; y < s->h; ++y) for (int x = 0; x < s->viewW; ++x) wrong += comp[(std::size_t)y * s->w + x + s->camLeft] != s->native[(std::size_t)y * s->viewW + x];
            std::printf("frame room %d cam %d wrong %d", s->room, s->camLeft, wrong); for (auto &a : s->actors) std::printf(" %d(%d,%d %d,%d)", a.id, a.x, a.y, a.bx, a.by); puts("");
        }
        else if (c == "K:esc") { h.key(Key::Escape); wait(3); }
        else if (c == "K:dot") { h.key(Key::Period); wait(3); }
        else if (c[0] == 'k') { h.key(Key::Letter, c[2]); wait(4); }
        else if (c[0] == 'w' && c[1] == ':') wait(std::atoi(c.c_str() + 2));
        else if (c[0] == 'j' && c[1] == ':') { const int to = std::atoi(c.c_str() + 2); h.jumpToRoom(to); for (int i = 0; i < 1500; ++i) { auto r = h.room(); if (r && r->in(to)) break; std::this_thread::sleep_for(std::chrono::milliseconds(5)); } }      // into a room
        else if (c[0] == 'z' && c[1] == ':') std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(c.c_str() + 2)));      // by the clock: during a film
        else if (c[0] == 'm' && xy) { h.mouseMove(x, y); wait(4); }
        else if ((c[0] == 'c' || c[0] == 'r') && xy) { h.mouseMove(x, y); wait(3); h.mouseButton(c[0] == 'r', true); wait(2); h.mouseButton(c[0] == 'r', false); wait(4); }
        else if (c[0] == 'd' && xy) { h.mouseMove(x, y); wait(3); h.mouseButton(false, true); wait(12); }   // press and hold
        else if (c == "up") { h.mouseButton(false, false); wait(4); }
        else if (c.rfind("save:", 0) == 0) { h.save(std::atoi(c.c_str() + 5)); wait(6); }
        else if (c.rfind("room:", 0) == 0) { h.jumpToRoom(std::atoi(c.c_str() + 5)); wait(14); }
        else if (c.rfind("pic:", 0) == 0) { h.jumpToRoom(100000 + std::atoi(c.c_str() + 4)); wait(6); }
        else if (c == "v") { h.debugVars(); wait(2); }
        else if (c == "f") h.debugVars();      // the same without waiting: RDS_FILM
        else if (c[0] == 'a' && c[1] == ':') { h.act(std::atoi(c.c_str() + 2)); wait(4); }
        else if (c[0] == 'u' && c[1] == ':') {   // what lies over the room: the pieces side by side, then the buttons, then the pointer
            auto r = h.room(); std::vector<std::uint32_t> o(640 * 400, 0xFF804080); int X = 0, Y = 0, H = 0; auto put = [&](const UiPiece &p, const char *w) { std::printf("  %s %d at %d,%d %dx%d\n", w, p.id, p.x, p.y, p.w, p.h); if (X + p.w > 640) { X = 0; Y += H + 2; H = 0; } for (int y = 0; y < p.h && Y + y < 400; ++y) for (int x = 0; x < p.w && X + x < 640; ++x) if (p.alpha[y * p.w + x]) { const auto *k = &r->palette[p.pixels[y * p.w + x] * 3]; o[(Y + y) * 640 + X + x] = 0xFF000000u | k[0] | k[1] << 8 | k[2] << 16; } X += p.w + 2; H = std::max(H, p.h); };
            if (!r) { std::puts("no room"); continue; } std::printf("%s page %d act %d\n", c.c_str(), r->page, r->act); for (auto &p : r->ui) put(p, "over"); for (auto &p : r->bar) put(p, "button"); put(r->cursor, "pointer"); stbi_write_png((out + "_" + c.substr(2) + ".png").c_str(), 640, 400, 4, o.data(), 2560);
            std::vector<std::uint32_t> q(r->picture.size()); for (std::size_t i = 0; i < q.size(); ++i) { const auto *k = &r->palette[r->picture[i] * 3]; q[i] = 0xFF000000u | k[0] | k[1] << 8 | k[2] << 16; } stbi_write_png((out + "_" + c.substr(2) + "_room.png").c_str(), r->w, r->h, 4, q.data(), r->w * 4);
        }
        else if (c[0] == 's' && c[1] == ':') { if (h.video()) std::printf("%s video %d\n", c.c_str() + 2, h.video()); else say(c.c_str() + 2); if (auto f = h.screen()) stbi_write_png((out + "_" + c.substr(2) + ".png").c_str(), f->w, f->h, 4, f->rgba.data(), f->w * 4); }
        else std::printf("? %s\n", c.c_str());
    }
    std::fflush(stdout); std::_Exit(0);
}
