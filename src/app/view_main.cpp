// SPDX-License-Identifier: GPL-3.0-or-later
// The game in 3D on a normal screen, with a free camera.
//   rds_view <gameDir> [--room N] [--slot N]
//   tools:   --shot <file prefix>: jump to --room, write home / left / right / up views and check home, then exit
// Playing with the mouse is not wired up here yet (use rds_flat). Hold the right button + WASD QE to move the head, Home to go back.
#include <SDL.h>
#include <glad/glad.h>
#include "bridge/host.h"
#include "render/renderer.h"
#include "scene/room_scene.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
using namespace rds;

struct Eye { float dx = 0, dy = 0, dz = 0, yaw = 0, pitch = 0; };
static Mat4 camera(const RoomScene &s, const Eye &e, float aspect) {
    // Window: the whole height of the room, seen from the (moved) eye.
    const float n = 10, k = n / s.p.dist, hh = s.h * .5f, up = s.p.horizon;
    const float cy = hh * k;                       // half height at the near plane
    const float mid = (up - hh) * k;               // the room's middle row relative to the eye
    return mul(frustum(-cy * aspect, cy * aspect, mid - cy, mid + cy, n, 20000), viewFrom(s.p.eyeX + e.dx, -s.p.horizon + e.dy, s.p.dist + e.dz, e.yaw, e.pitch));
}

static bool exact = true;      // false: true colours, a little may be lost
static bool differs(std::uint32_t a, std::uint32_t b) { if (exact) return a != b; for (int k = 0; k < 24; k += 8) if (std::abs((int)(a >> k & 255) - (int)(b >> k & 255)) > 28) return true; return false; }
int main(int argc, char **argv) {
    if (argc < 2) { std::puts("usage: rds_view <gameDir> [--room N] [--slot N] [--shot prefix]"); return 2; }
    int room = 0, slot = -1; std::string shot;
    for (int i = 2; i + 1 < argc; i += 2) { if (!std::strcmp(argv[i], "--room")) room = std::atoi(argv[i + 1]); if (!std::strcmp(argv[i], "--slot")) slot = std::atoi(argv[i + 1]); if (!std::strcmp(argv[i], "--shot")) shot = argv[i + 1]; }
    fillAtOnce = !shot.empty() && !std::getenv("RDS_WALK");
    SDL_SetMainReady(); SDL_Init(SDL_INIT_VIDEO);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window *win = SDL_CreateWindow("rdscumm", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 800, SDL_WINDOW_OPENGL | (shot.empty() ? SDL_WINDOW_RESIZABLE : SDL_WINDOW_HIDDEN));
    SDL_GLContext gl = SDL_GL_CreateContext(win);
    if (!gl || !gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) { std::fprintf(stderr, "no OpenGL 3.3: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetSwapInterval(shot.empty() ? 1 : 0);
    Renderer r; r.init();
    HostOptions o; o.gameDir = argv[1]; o.dataDir = shot.empty() ? saveDir(argv[1]) : shot + "_data"; o.saveSlot = slot; o.fast = !shot.empty();
    std::filesystem::create_directories(o.dataDir);
    ScummHost host(o); host.start();
    RoomScene scene; std::shared_ptr<const RoomSnapshot> cur; Eye eye;
    bool jumped = room == 0; std::uint64_t from = 0; const Uint32 t0 = SDL_GetTicks();
    auto adopt = [&](std::shared_ptr<const RoomSnapshot> n) {
        const unsigned had = scene.texture;
        updateScene(scene, *n, cur.get(), "rooms/" + n->game);
        if (scene.texture != had) r.setRoom(scene, true);
        r.setActors(scene.actors); r.setVeils(scene.veils); r.setPalette(n->palette, n->fade); cur = std::move(n);
    };

    if (!shot.empty()) {
        while (host.running() && SDL_GetTicks() - t0 < 40000) {
            auto n = host.room();
            if (n && !jumped && n->frame >= (slot >= 0 ? 3u : 1u)) { host.jumpToRoom(room); jumped = true; }
            else if (n && n->in(room)) { if (!from) from = n->frame; if (n->frame >= from + (n->where ? 150 : n->game.rfind("gob", 0) == 0 ? 90 : n->game == "sword1" ? 40 : 12) && (n->fade[0] > .99f || n->frame > from + 90)) { adopt(n); break; } }
            SDL_Delay(1);
        }
        if (!cur) { std::printf("VIEW %d FAIL no room\n", room); std::fflush(stdout); std::_Exit(1); }
        auto render = [&](const Eye &e, int sc, const char *name, const Mat4 *own = nullptr) {
            const int w = own ? 700 : cur->w * sc, h = own ? 700 : cur->h * sc;
            unsigned fb, rb[2]; glGenFramebuffers(1, &fb); glBindFramebuffer(GL_FRAMEBUFFER, fb); glGenRenderbuffers(2, rb);
            glBindRenderbuffer(GL_RENDERBUFFER, rb[0]); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
            glBindRenderbuffer(GL_RENDERBUFFER, rb[1]); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
            glViewport(0, 0, w, h); glClearColor(1, 0, 1, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            r.draw(own ? *own : camera(scene, e, (float)w / h));
            std::vector<std::uint32_t> p((std::size_t)w * h), f(p.size()); glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, p.data());
            for (int y = 0; y < h; ++y) std::copy_n(&p[(std::size_t)(h - 1 - y) * w], w, &f[(std::size_t)y * w]);
            if (name) stbi_write_png((shot + name).c_str(), w, h, 4, f.data(), w * 4);
            glDeleteFramebuffers(1, &fb); glDeleteRenderbuffers(2, rb); return f;
        };
        if (cur->deep) {                                   // Blade Runner: its own views and numbers
            r.smooth = true; const float L = scene.p.dist * .25f; const auto one = render({}, 1, nullptr); int holes = 0; long long off = 0; for (std::size_t i = 0; i < one.size() && i < cur->deep->rgb.size(); ++i) { const int c = cur->deep->rgb[i]; const int d = std::abs((int)(one[i] >> 8 & 255) - (c >> 5 & 63) * 255 / 63); off += d > 60; }
            const struct { Eye e; const char *n; } v[] = {{{}, "_home.png"}, {{-L, 0, 0, -.2f}, "_left.png"}, {{L, 0, 0, .2f}, "_right.png"}, {{0, L, 0, 0, -.25f}, "_up.png"}, {{L * .3f, 0, -L * 1.6f}, "_in.png"}};
            for (auto &k : v) { auto f = render(k.e, 2, k.n); if (k.n[1] != 'i') holes += (int)std::count(f.begin(), f.end(), 0xFFFF00FFu); }
            if (!cur->actors.empty()) { r.setGlow(outline(scene, *cur, 0, cur->actors[0].id)); r.glow = 1; render({}, 2, "_glow.png"); r.glow = 0; }
            const Uint64 a = SDL_GetPerformanceCounter(); for (int i = 0; i < 5; ++i) { scene.shape = 0; updateScene(scene, *cur, nullptr, ""); } const Uint64 b = SDL_GetPerformanceCounter(); for (int i = 0; i < 20; ++i) updateScene(scene, *cur, cur.get(), ""); const Uint64 c = SDL_GetPerformanceCounter(); const double q = 1000. / SDL_GetPerformanceFrequency();
            std::printf("DEEP %d triangles %zu + %zu, characters %zu, tilt %.0f, lens %.0f, off %.2f %%, shape %.1f ms, picture %.1f ms\n", room, (*scene.solid)[0].v.size() / 3, (*scene.solid)[1].v.size() / 3, scene.actors.size(), scene.tilt * 57.3f, scene.p.dist, off * 100. / one.size(), (b - a) * q / 5, (c - b) * q / 20);
            for (auto &m : scene.actors) std::printf("  body %d: %zu triangles, t %.2f\n", m.id, m.v.size() / 3, m.t); std::fflush(stdout); std::_Exit(0);
        }
        const auto home = render({}, 1, nullptr); render({}, 2, "_home.png");
        int bad = 0, badActor = 0, bx0 = 9999, by0 = 9999, bx1 = -1, by1 = -1;
        std::vector<std::uint8_t> act(cur->picture.size());
        for (auto &a : cur->actors) for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) if (a.alpha[(std::size_t)y * a.bw + x]) act[(std::size_t)(a.by + y) * cur->w + a.bx + x] = 1;
        exact = cur->nativeTrue.empty();
        for (int y = 0; y < cur->h; ++y) for (int x = 0; x < cur->viewW; ++x) {
            const std::size_t v = (std::size_t)y * cur->viewW + x, d = (std::size_t)y * cur->w + x + cur->camLeft; const std::uint8_t *c = &cur->palette[cur->native[v] * 3];
            if ((cur->where || !exact) && !cur->text.empty() && cur->text[v] != 0xFD) continue;      // under a window
            if (!covered(*cur, x, y + cur->viewTop) && differs(home[d], exact ? 0xFF000000u | c[0] | c[1] << 8 | c[2] << 16 : cur->nativeTrue[v])) { (act[d] ? badActor : bad)++; if (std::getenv("RDS_BAD")) std::fprintf(stderr, "BAD %d,%d %06x %06x\n", x, y, home[d] & 0xFFFFFF, exact ? c[0] | c[1] << 8 | c[2] << 16 : cur->nativeTrue[v] & 0xFFFFFF); bx0 = std::min(bx0, x); bx1 = std::max(bx1, x); by0 = std::min(by0, y); by1 = std::max(by1, y); }
        }
        // Lean a quarter of the viewing distance: about 40 cm for a room seen from 1.5 m.
        const float L = scene.p.dist * .25f; int holes = 0;
        const struct { Eye e; const char *n; } v[] = {{{-L, 0, 0}, "_left.png"}, {{L, 0, 0}, "_right.png"}, {{0, L * .7f, 0}, "_up.png"}, {{L * 1.2f, L * .5f, -L, .35f, -.12f}, "_in.png"}};
        for (auto &k : v) { auto f = render(k.e, 2, k.n); if (k.n[1] != 'i') holes += (int)std::count(f.begin(), f.end(), 0xFFFF00FFu); }
        if (std::getenv("RDS_GLOW")) {                     // the borders of everything that can be used, all at once
            Glow all; int n = 0, none = 0;
            for (auto &k : cur->objects) if (k.usable) { ++n; const Glow g = outline(scene, *cur, k.id, 0); none += g.px.empty(); if (all.px.empty()) all = g; else for (std::size_t i = 0; i < g.px.size(); ++i) all.px[i] |= g.px[i]; }
            r.setGlow(all); r.glow = 1; render({0, 0, 0}, 2, "_glow.png"); render({L * 1.2f, L * .5f, -L, .35f, -.12f}, 2, "_glowin.png");
            for (auto &a : cur->actors) if (a.bw * a.bh > 300) { r.setGlow(outline(scene, *cur, 0, a.id)); render({0, 0, 0}, 2, "_glowactor.png"); break; }
            for (auto &k : cur->objects) if (k.usable) { int px = 0, on = 0; const Glow g = outline(scene, *cur, k.id, 0); for (int y = std::max(0, k.y); y < std::min(cur->h, k.y + k.h); ++y) for (int x = std::max(0, k.x); x < std::min(cur->w, k.x + k.w); ++x) if (!g.px.empty()) { const bool rim = x == k.x || y == k.y || x == k.x + k.w - 1 || y == k.y + k.h - 1; if (g.px[(std::size_t)y * cur->w + x]) { ++px; on += rim; } }
                std::printf("SHAPE %d %d %d %d %d %d %s\n", room, k.id, k.x, k.y, k.w, k.h, g.px.empty() ? "none" : px && on >= px * 95 / 100 && on >= (k.w + k.h) * 2 * 85 / 100 ? "rectangle" : "shape"); }      // which things only have a frame
            r.glow = 0; std::printf("GLOW room %d: %d usable, %d too big for a border\n", room, n, none);
        }
        if (std::getenv("RDS_DEPTH")) {                    // which layer every pixel belongs to and its depth, for tools/work.py
            std::vector<std::uint8_t> q((std::size_t)cur->w * cur->h * 3); int id = 0;
            for (int y = 0; y < cur->h; ++y) for (int x = 0; x < cur->w; ++x) { auto *o = &q[((std::size_t)y * cur->w + x) * 3]; if (!scene.sky.empty() && scene.sky[(std::size_t)y * cur->w + x]) o[2] = 255; }
            for (auto &m : scene.fixed) if (m.kind == Mesh::Prop) { ++id; for (std::size_t i = 0; i < m.mask.size(); ++i) if (m.mask[i]) { q[i * 3] = (std::uint8_t)(id % 255 + 1); q[i * 3 + 1] = (std::uint8_t)std::clamp(m.t * 40, 1.f, 255.f); q[i * 3 + 2] = m.id ? 1 : 2; } }
            stbi_write_png((shot + "_depth.png").c_str(), cur->w, cur->h, 3, q.data(), cur->w * 3);
        }
        if (std::getenv("RDS_WALK")) {                     // the hero in the middle of every walkable area: is it hidden by the right things?
            const auto start = cur; int tried = 0, wrongAt = 0, most = 0; std::string list;
            std::vector<std::pair<int, int>> spots;
            for (auto &b : start->boxes) if (!(b.flags & 0x80)) spots.push_back({(b.ul.x + b.ur.x + b.lr.x + b.ll.x) / 4, (b.ul.y + b.ur.y + b.lr.y + b.ll.y) / 4});
            if (start->where) for (int y = (int)scene.p.horizon + 25; y < start->h; y += 14) for (int x = 20; x < start->w; x += 28) spots.push_back({x, y});   // Sierra has no such areas: all over the floor
            for (auto [x, y] : spots) {
                if (x < 0 || y < 0 || x >= cur->w || y >= cur->h) continue;
                const auto f = cur->frame; std::uint64_t still = 0; int cam = cur->camLeft; host.placeHero(x, y); const Uint32 t = SDL_GetTicks(); std::shared_ptr<const RoomSnapshot> n;
                while (host.running() && SDL_GetTicks() - t < 1500) { n = host.room(); if (n && n->in(room) && n->camLeft != cam) { cam = n->camLeft; still = n->frame; } if (n && n->frame >= f + 5 && n->frame >= still + 4) break; SDL_Delay(1); }   // the game's camera has come to rest
                if (!n || !n->in(room)) break;
                adopt(n); const auto p = render({}, 1, nullptr); int wrong = 0;
                exact = cur->nativeTrue.empty();
                for (int r = 0; r < cur->h; ++r) for (int c = 0; c < cur->viewW; ++c) { const std::uint8_t *q = &cur->palette[cur->native[(std::size_t)r * cur->viewW + c] * 3]; wrong += !covered(*cur, c, r + cur->viewTop) && !(cur->where && !cur->text.empty() && cur->text[(std::size_t)r * cur->viewW + c] != 0xFD) && differs(p[(std::size_t)r * cur->w + c + cur->camLeft], cur->nativeTrue.empty() ? 0xFF000000u | q[0] | q[1] << 8 | q[2] << 16 : cur->nativeTrue[(std::size_t)r * cur->viewW + c]); }
                bool seen = false; for (auto &a : cur->actors) seen |= a.id == cur->ego && a.bx < cur->camLeft + cur->viewW && a.bx + a.bw > cur->camLeft;
                if (std::getenv("RDS_SIZE")) for (std::size_t i = 0; i < cur->actors.size() && i < scene.actors.size(); ++i) if (const auto &a = cur->actors[i]; a.id == cur->ego && seen) std::printf("SIZE %d row %d scale %d high %d t %.3f\n", room, a.y, a.scaleY, a.bh, deep(scene.actors[i].t));      // high * t: how tall the hero really stands there
                tried += seen; if (wrong > 3) { ++wrongAt;
                    if (wrong > most) {                      // the worst place: original, ours, and where they differ
                        const int vw = cur->viewW, vh = cur->h; std::vector<std::uint32_t> o((std::size_t)vw * 3 * vh);
                        for (int r = 0; r < vh; ++r) for (int c = 0; c < vw; ++c) { const std::uint8_t *q = &cur->palette[cur->native[(std::size_t)r * vw + c] * 3]; const std::uint32_t is = cur->nativeTrue.empty() ? 0xFF000000u | q[0] | q[1] << 8 | q[2] << 16 : cur->nativeTrue[(std::size_t)r * vw + c], we = p[(std::size_t)r * cur->w + c + cur->camLeft]; auto *l = &o[(std::size_t)r * vw * 3]; l[c] = is; l[vw + c] = we; l[2 * vw + c] = !differs(is, we) ? (is >> 2 & 0x3F3F3F) | 0xFF000000u : 0xFF00FFFFu; }
                        stbi_write_png((shot + "_walk.png").c_str(), vw * 3, vh, 4, o.data(), vw * 12);
                    }
                    most = std::max(most, wrong); list += " " + std::to_string(x) + "," + std::to_string(y) + "(" + std::to_string(wrong) + ")"; }
            }
            std::printf("WALK room %d: hero seen at %d places, wrong at %d, at most %d pixels:%s\n", room, tried, wrongAt, most, list.c_str());
        }
        // The biggest thing of each kind from close by, 50 degrees from the side: shows how round it is.
        auto side = [&](const std::vector<Mesh> &l, Mesh::Kind kind, const char *name) {
            const Mesh *m = nullptr; for (auto &k : l) if (k.kind == kind && k.v.size() && (!m || k.v.size() > m->v.size())) m = &k;
            if (!m) return;
            float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f}; for (auto &q : m->v) { const float z[3] = {q.x, q.y, q.z}; for (int i = 0; i < 3; ++i) { lo[i] = std::min(lo[i], z[i]); hi[i] = std::max(hi[i], z[i]); } }
            const float c[3] = {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2}, d = std::max(hi[1] - lo[1], hi[0] - lo[0]) * 1.4f, yaw = std::atan2(scene.p.eyeX - c[0], scene.p.dist - c[2]) + .87f;
            const Mat4 q = mul(frustum(-4, 4, -4, 4, 10, 20000), viewFrom(c[0] + d * std::sin(yaw), c[1], c[2] + d * std::cos(yaw), yaw, 0)); render({}, 1, name, &q);
        };
        side(scene.actors, Mesh::Actor, "_actor.png"); side(scene.fixed, Mesh::Prop, "_prop.png");
        { const Uint64 a = SDL_GetPerformanceCounter(); for (int i = 0; i < 20; ++i) updateScene(scene, *cur, cur.get(), "rooms/" + cur->game); const Uint64 b = SDL_GetPerformanceCounter(); float col, row; const float o0[3] = {scene.p.eyeX + 9, -scene.p.horizon, scene.p.dist};
          int n = 0; for (int i = 0; i < 200; ++i) { const float dir[3] = {(i % 20 - 10) * .05f, (i / 20 - 5) * .04f, -1}; n += pick(scene, o0, dir, col, row); } const Uint64 c = SDL_GetPerformanceCounter(); const double f = 1000. / SDL_GetPerformanceFrequency();
          std::size_t v = 0; for (auto *l : {&scene.fixed, &scene.actors}) for (auto &m : *l) v += m.v.size(); std::fprintf(stderr, "TIME characters %.2f ms, pointing %.3f ms (%d hits), %zu triangles\n", (b - a) * f / 20, (c - b) * f / 200, n, v / 3); }
        int props = (int)scene.fixed.size() - 1;
        std::printf("VIEW %d %s horizon=%.0f%s props=%d wrong=%d wrong-on-actors=%d empty=%d\n", room, scene.flat ? "FLAT" : "3D", scene.p.horizon, scene.p.fromScale ? "(from scaling)" : "", props, bad, badActor, holes);
        if (bx1 >= 0) std::printf("VIEW %d   wrong pixels are inside %d,%d - %d,%d of the original view\n", room, bx0, by0, bx1, by1);
        for (std::size_t i = 1; i < scene.fixed.size(); ++i) std::fprintf(stderr, "prop plane %d t %.2f\n", scene.fixed[i].id, scene.fixed[i].t);
        for (auto &a : scene.actors) std::fprintf(stderr, "actor %d t %.2f\n", a.id, a.t);
        std::fflush(stdout); std::_Exit(bad || badActor ? 3 : 0);
    }

    bool look = false;
    while (host.running()) {
        int ww, wh; SDL_GetWindowSize(win, &ww, &wh);
        for (SDL_Event e; SDL_PollEvent(&e);) {
            if (e.type == SDL_QUIT) host.quit();
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT) { look = true; SDL_SetRelativeMouseMode(SDL_TRUE); }
            if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_RIGHT) { look = false; SDL_SetRelativeMouseMode(SDL_FALSE); }
            if (e.type == SDL_MOUSEMOTION && look) { eye.yaw -= e.motion.xrel * .003f; eye.pitch = std::clamp(eye.pitch - e.motion.yrel * .003f, -1.4f, 1.4f); }
            if (e.type == SDL_KEYDOWN) { if (e.key.keysym.sym == SDLK_HOME) eye = {}; if (e.key.keysym.sym == SDLK_ESCAPE) host.key(Key::Escape); if (e.key.keysym.sym == SDLK_PERIOD) host.key(Key::Period); if (e.key.keysym.sym == SDLK_F5) host.key(Key::F5); }
        }
        if (look) {
            const Uint8 *k = SDL_GetKeyboardState(nullptr); const float v = 2.f, f = k[SDL_SCANCODE_W] - k[SDL_SCANCODE_S], s = k[SDL_SCANCODE_D] - k[SDL_SCANCODE_A];
            eye.dx += (-std::sin(eye.yaw) * f + std::cos(eye.yaw) * s) * v; eye.dz += (-std::cos(eye.yaw) * f - std::sin(eye.yaw) * s) * v; eye.dy += (k[SDL_SCANCODE_E] - k[SDL_SCANCODE_Q]) * v;
        }
        if (auto n = host.room(); n && n != cur) { if (!jumped) { host.jumpToRoom(room); jumped = true; } else adopt(n); }
        glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, ww, wh); glClearColor(.02f, .02f, .03f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (cur) r.draw(camera(scene, eye, (float)ww / wh));
        SDL_GL_SwapWindow(win);
    }
    return host.exitCode();
}
