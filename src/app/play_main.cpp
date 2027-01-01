// SPDX-License-Identifier: GPL-3.0-or-later
// Play the game in 3D on a normal screen: click on the room itself; verbs and inventory below it.
//   rds_play <gameDir> [--slot N] [--room N] [--selftest <file prefix>]
#include <SDL.h>
#include <glad/glad.h>
#include "gamepad.h"
#include "window_keyboard.h"
#include "bridge/host.h"
#include "bridge/shelf.h"
#include "render/renderer.h"
#include "scene/room_scene.h"
#include "scene/adjust.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sstream>
using namespace rds;

struct App {
    ScummHost &host; Renderer r;
    std::shared_ptr<const RoomSnapshot> cur; std::shared_ptr<const ScreenFrame> scr; RoomScene scene;
    float dx = 0, dy = 0, dz = 0, yaw = 0, pitch = 0, pan = 160;
    int vx = 0, vy = 0, vw = 1, vh = 1;       // where the 320x200 picture goes, window pixels, y down
    int footer = 0;

    bool in3d() const { return cur && scr && !scr->overlay; }
    float split() const { return (cur->viewTop + cur->h) / (float)cur->viewH; }       // the room ends, the verbs begin

    void update() {
        r.smooth = smoothLook; r.film = host.video() == ScummHost::Movie;
        if (auto f = host.screen(); f && f != scr) { scr = f; r.setScreen(*f); }
        auto n = host.room();
        if (!n) { cur = nullptr; return; }
        const unsigned rev = depthRevision(); if (n == cur && smoothEdges == smoothLook && flatCards == flatThings && rev == scene.moved) return;
        smoothEdges = smoothLook.load(); flatCards = flatThings.load(); seen = nullptr; const bool room = !cur || cur->room != n->room; const unsigned had = scene.texture, shapes = scene.geometry;
        updateScene(scene, *n, cur.get(), "rooms/" + n->game);
        if (scene.texture != had) r.setRoom(scene, !scene.deep || room || scene.geometry != shapes);
        r.setActors(scene.actors); r.setVeils(scene.veils); r.setText(n->game == "gk1" ? std::vector<Mesh>{} : scene.text);      // here there is room for its lines below the picture
        r.setPalette(n->palette, n->fade); r.setGlow(adjusting ? drawing ? line.glow(scene) : depthGlow(scene, thing) : outline(scene, *n, n->onObject, n->onActor)); r.glow = 1;      // what the mouse is on
        if (cur && cur->room != n->room) home();
        if (n->pointer && !(cur && same(n->ui, cur->ui))) r.setBoard(0, pieces(n->ui, false, n->viewW, n->viewH));
        const float want = n->camLeft + n->viewW * .5f;
        pan = room ? want : pan + (want - pan) * .35f;
        cur = std::move(n);
    }
    static bool same(const std::vector<UiPiece> &a, const std::vector<UiPiece> &b) { return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](auto &x, auto &y) { return x.same(y); }); }
    // Adjusting depths: F3. The wheel moves what the mouse is on, the game gets no clicks meanwhile.
    bool adjusting = false; DepthThing thing, last; mutable const Mesh *seen = nullptr; mutable float seenX = 0, seenY = 0; Uint32 turned = 0, saidAt = 0; std::string said, hintBig, hintSmall; bool dirty = false;
    void tell(const std::string &s) { said = s; saidAt = SDL_GetTicks(); }
    void adjust(bool on) { if (!on && dirty) { depthSave(); dirty = false; } adjusting = on; thing = {}; drawing = locked = false; said.clear(); if (cur) r.setGlow(on ? Glow{} : outline(scene, *cur, cur->onObject, cur->onActor)); }
    void aimed(int px, int py) {                         // every frame while adjusting
        if (dirty && SDL_GetTicks() - turned > 700) { depthSave(); dirty = false; }
        int x, y; seen = nullptr; if (!in3d()) { thing = {}; drawing = locked = false; return; }
        if (drawing) { if (scene.room != from.room || cur->game != from.game) { drawing = false; return; } float c, w; if (spot(px, py, c, w) && line.add(c, w, scene)) r.setGlow(line.glow(scene)); return; }
        if (locked && std::hypot(px - lockX, py - lockY) < 30) { if (lockRev == scene.moved && thing.ok) return; lockRev = scene.moved; thing = depthFind(scene, cur->game, lock); r.setGlow(depthGlow(scene, thing)); if (thing.ok) return; } locked = false;
        mouse(px, py, x, y); DepthThing k = depthThing(scene, cur->game, seen, seenX, seenY); const bool other = !k.same(thing); thing = std::move(k); if (other) r.setGlow(depthGlow(scene, thing));
    }
    // Drawing: hold the left button and draw around something. The new cut-out stays chosen until the mouse goes away, so the wheel moves it.
    bool drawing = false, locked = false; Line line; Draw how = Draw::New; DepthThing from, chosen; DepthMove lock; int lockX = 0, lockY = 0; unsigned lockRev = 0;
    bool spot(int px, int py, float &c, float &w) const {
        int x, y; seen = nullptr; if (mouse(px, py, x, y) && seen) { c = seenX; w = seenY; return true; }
        float o[3], d[3]; beam((px + .5f - vx) / vw, (py + .5f - vy) / vh, o, d); return besidePixel(scene.p, o, d, c, w);
    }
    void press(int px, int py, Draw what) {
        if (drawing || !in3d()) return; if (scene.deep) { tell("This game brings its own depth"); return; } aimed(px, py);
        if (float c, w; what != Draw::New && (!thing.ok || thing.wall) && spot(px, py, c, w)) thing = depthUnder(scene, cur->game, c, w, chosen.ok ? &chosen.move : nullptr);
        if (what != Draw::New && (!thing.ok || thing.wall)) { tell("Start the line on the cut-out you want to change"); return; }
        how = what; from = thing; from.game = cur->game; from.room = scene.room; line = {}; drawing = true; locked = false; said.clear(); aimed(px, py);
    }
    void release(int px, int py) {
        if (!drawing) return; aimed(px, py); if (!drawing) return; drawing = false; std::string why;
        if (depthDraw(scene, cur->game, line, how, from, lock, why)) { locked = true; chosen = {}; chosen.ok = true; chosen.move = lock; lockX = px; lockY = py; lockRev = 0; thing = {}; tell(how == Draw::New ? "Cut out. Turn the wheel to move it" : how == Draw::Add ? "Added" : "Rubbed out"); } else { tell(why); r.setGlow(depthGlow(scene, thing)); }
    }
    float notches = 0;                                   // of the wheel since the last picture: one step for all
    void turn(float notches) {
        if (!thing.ok || drawing) return; const Uint32 now = SDL_GetTicks(); if (!thing.same(last) || now - turned > 1500) { depthBegin(thing); last = chosen = thing; } turned = now;
        if (!depthSet(thing, thing.t * std::pow(1.04f, notches))) tell(notches > 0 ? "No further: it touches what is behind it" : "No nearer"); else said.clear(); dirty = true;
    }
    void undo() { drawing = locked = false; std::string g; int n; tell(depthUndo(g, n) ? (cur && g == cur->game && n == scene.room ? "Undone" : "Undone, in another scene") : "Nothing to undo"); }
    void share() {
        const DepthPack p = depthShare(); if (!p.rooms) { tell("Nothing to share yet: nothing has been changed"); return; }
        tell(std::to_string(p.rooms) + (p.rooms == 1 ? " scene" : " scenes") + " saved in my-rooms/share. Your browser opens our page: send it there"); if (!std::getenv("RDS_NO_BROWSER")) SDL_OpenURL(depthPage(p).c_str());
    }
    void hint(int w, int h) {
        if (!adjusting || host.inMenu()) return; if (!said.empty() && SDL_GetTicks() - saidAt > 5000) said.clear(); char b[160]; std::snprintf(b, sizeof b, "%s: depth %.2f", thing.name().c_str(), thing.t);
        const std::string big = drawing ? how == Draw::New ? "Draw all around it" : how == Draw::Add ? "Add to it: draw around the missing piece" : "Rub out: draw around what does not belong" : !said.empty() ? said : !in3d() ? "Adjusting depth: not on this screen" : scene.deep ? "This game brings its own depth" : thing.ok ? b : "Point at a thing, or draw around one", small = drawing ? "Let go to finish    Esc: forget the line" : SDL_GetTicks() / 5000 % 2 ? "Backspace: undo    Del: as it was    F4: share    F3: done" : "Wheel: move    Drag: cut out    Shift+drag: add    Ctrl+drag: rub out";
        if (big != hintBig || small != hintSmall) { ScreenFrame f; QuickMenu::hint(f, big, small); r.setPlate(f); hintBig = big; hintSmall = small; }
        glViewport(0, 0, w, h); const float k = std::min(1.f, 900.f / w), y = 2 * k * w * 170 / 1280 / h; const float c[4][3] = {{-k, 1, 0}, {k, 1, 0}, {-k, 1 - y, 0}, {k, 1 - y, 0}}; r.drawPlate({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, c);
    }
    // Sam & Max: the pointer's shape says what a click does.
    void pointer() {
        static SDL_Cursor *plain = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_CROSSHAIR), *now = nullptr, *set = nullptr; static UiPiece had; static int size = 0; static std::array<std::uint8_t, 768> pal;
        SDL_Cursor *want = plain;
        if (in3d() && !adjusting && cur->pointer && cur->cursor.w > 0) {
            const UiPiece &p = cur->cursor; const int k = std::clamp((int)std::lround(vh / (float)cur->viewH * .8f), 1, 128 / std::max(p.w, p.h) + 1);
            if (!now || k != size || p.w != had.w || p.pixels != had.pixels || pal != cur->palette) {
                std::vector<std::uint32_t> o((std::size_t)p.w * k * p.h * k); for (int y = 0; y < p.h * k; ++y) for (int x = 0; x < p.w * k; ++x) { const std::size_t i = (std::size_t)(y / k) * p.w + x / k; const auto *c = &cur->palette[p.pixels[i] * 3]; if (p.alpha[i]) o[(std::size_t)y * p.w * k + x] = 0xFF000000u | c[0] | c[1] << 8 | c[2] << 16; }
                SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(o.data(), p.w * k, p.h * k, 32, p.w * k * 4, SDL_PIXELFORMAT_ABGR8888); SDL_Cursor *old = now;
                now = s ? SDL_CreateColorCursor(s, std::clamp(p.x * k + k / 2, 0, p.w * k - 1), std::clamp(p.y * k + k / 2, 0, p.h * k - 1)) : nullptr; if (s) SDL_FreeSurface(s); if (now) SDL_SetCursor(set = now); if (old) SDL_FreeCursor(old);
                had = p; size = k; pal = cur->palette;
            }
            if (now) want = now;
        }
        if (want != set) SDL_SetCursor(set = want);
    }
    // The buttons of the original's right mouse button, by number: walk, look, pick up, talk, use, what the pointer holds, Max, the box.
    void choose(int n) {
        if (in3d() && loom()) { if (cur->inputOn) host.key(Key::Letter, "qwertyui"[n]); return; }      // the eight threads of the distaff
        if (!in3d() || !cur->pointer || box) return;
        if (cur->game == "ft") { if (n < 5 && cur->inputOn && cur->page != RoomSnapshot::Answers) host.key(Key::Letter, "pketi"[n]); return; }      // fist, boot, eyes, mouth, inventory: the game's own keys
        if (cur->game == "comi") { if ((n < 4 || n == 7) && cur->inputOn && cur->page != RoomSnapshot::Answers) host.key(Key::Letter, n == 7 ? 'i' : "euti"[n]); return; }      // eyes, hand, mouth, chest
        if (cur->page == RoomSnapshot::Box) { if (n == 7) { if (cur->shutEdge) { press(cur->shut.x, cur->shut.y); box = 2; called = 0; } else if (cur->where) press(cur->shut.x, cur->shut.y); else press(220, 36); } }
        else if (cur->page == RoomSnapshot::NoPage) { int id = n == 5 ? ActItem : n == 6 ? ActMax : n == 7 ? ActBox : n + ActWalk; if (cur->where && (n == 2 || n == 6)) { const bool qfg = cur->game == "qfg1vga"; id = n == 2 ? qfg ? ActDeeds : ActSmell : qfg ? ActMagic : ActTaste; } for (auto &b : cur->bar) if (b.id == id) { if (id == ActBox && !cur->where && !cur->deep && !cur->strip) press(20, 188); else host.act(id); if (id == ActBox) called = std::max<Uint32>(SDL_GetTicks(), 1); } }
    }
    // Loom: one click takes a look, two use the thing. The right button does the two.
    bool loom() const { return cur && cur->game == "loom"; }
    // The Last Crusade's fists and biplane: the game wants digits, the mouse gives them.
    bool fighting() const { return in3d() && cur->fight; } char flown = 0;
    void punch(bool guard) { if (cur->fight == RoomSnapshot::Fists) if (const char k = fightKey(*cur, atX, atY, guard)) host.key(Key::Letter, k); }
    void fly(bool held) { if (!in3d() || cur->fight != RoomSnapshot::Flight) { flown = 0; return; } const char k = held ? fightKey(*cur, atX, atY, false) : flown ? '5' : 0; if (k && k != flown) host.key(Key::Letter, k); flown = held ? k : 0; }
    // Clicks one after the other, two game frames apart: the game looks at the mouse once per frame.
    struct Step { bool click; int x, y; bool again = false; }; std::vector<Step> steps; std::uint64_t next = 0; int atX = 0, atY = 0;
    void use() { if (steps.empty() && cur) steps = {{true, 0, 0}, {true, 0, 0}}; }
    void lookAt() {                                                          // The Last Crusade: the verb, then the thing
        if (!steps.empty() || !in3d() || !cur->inputOn) return;
        const int verb = cur->game == "maniac" ? cur->usual : 9;
        for (auto &b : cur->verbs) if (b.id == verb && b.text) steps = {{false, b.x + b.w / 2, b.y + b.h / 2}, {true, 0, 0}, {false, atX, atY}, {true, 0, 0}, {true, 0, 0, true}};
    }
    void stepping() {
        if (steps.empty()) return; if (!cur) { steps.clear(); return; }
        if (cur->frame < next && next < cur->frame + 9) return;
        const Step k = steps.front(); steps.erase(steps.begin()); next = cur->frame + 2;
        if (k.again && !cur->ready) return;
        if (k.click) { host.mouseButton(false, true); host.mouseButton(false, false); } else host.mouseMove(k.x, k.y);
    }
    // Opening and closing the box: a click on it, then the mouse goes back.
    int box = 0, boxX = 0, boxY = 0; Uint32 boxT = 0;
    // A box that is only a strip, opened by its key: it stays open while the mouse is on its way there; a click beside it closes it.
    Uint32 called = 0; bool beside(int gy) { if (!cur || !cur->strip || !called) return false; if (cur->page != RoomSnapshot::Box) { if (SDL_GetTicks() - called > 1500) called = 0; return called; } if (gy < cur->strip) called = 0; return called; }
    void press(int x, int y) { box = 1; boxX = x; boxY = y; boxT = SDL_GetTicks(); host.mouseMove(x, y); }
    void pressing() { const Uint32 t = SDL_GetTicks() - boxT; if (box == 1 && t > 80) { host.mouseButton(false, true); box = 2; } else if (box == 2 && t > 160) { host.mouseButton(false, false); box = 3; } else if (box == 3 && t > 260) box = 0; }
    void voice() {                                                         // speech comes from the speaker
        float m[3]; if (!in3d() || !mouth(scene, *cur, cur->talker, m)) { if (!in3d()) host.voicePlain(); return; }
        const float e[3] = {scene.p.eyeX + dx, -scene.p.horizon + dy, scene.p.dist + dz}, x = m[0] - e[0], y = m[1] - e[1], z = m[2] - e[2];
        const float turned = std::atan2(pan - scene.p.eyeX, scene.p.dist), c = std::cos(yaw - turned), s = std::sin(yaw - turned);   // the middle of the picture is ahead
        host.voiceFrom(x * c - z * s, y, x * s + z * c, loudness(scene.p, m, e));
    }
    void layout(int w, int h) {
        h -= footer;
        const float a = std::min(w / 4.f, h / 3.f); vw = (int)(a * 4); vh = (int)(a * 3); vx = (w - vw) / 2; vy = (h - vh) / 2;
    }
    void window3d(float &l, float &rr, float &b, float &t) const {        // edges of the view at distance 1
        const float D = scene.p.dist, H = scene.p.horizon, c = pan - scene.p.eyeX;
        l = (c - cur->viewW * .5f) / D; rr = (c + cur->viewW * .5f) / D; b = (H - cur->h) / D; t = H / D;
    }
    void draw(int w, int h) {
        layout(w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo); glViewport(0, 0, w, h); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (!scr) return;
        if (!in3d() && !host.inMenu() && (vx > 8 || vy > 8)) {                // light beside the flat picture
            const float x = (float)vw / w, y = (float)vh / h, c[4][3] = {{-x, y, 0}, {x, y, 0}, {-x, -y, 0}, {x, -y, 0}}; r.drawGlow({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, c);
        }
        if (!in3d()) { glViewport(vx, h - vy - vh, vw, vh); r.drawScreen(0, 1); return; }
        const float s = split(), top = cur->viewTop / (float)cur->viewH; float l, rr, b, t; window3d(l, rr, b, t);
        const int y0 = vy + (int)(vh * top), y1 = vy + (int)(vh * s);
        glViewport(vx, h - y1, vw, y1 - y0);
        const float n = 5; const Mat4 lens = frustum(l * n, rr * n, b * n, t * n, n, 20000), text = mul(lens, viewFrom(scene.p.eyeX, -scene.p.horizon, scene.p.dist, 0, 0));   // speech keeps its place on the screen
        const float cam[3] = {scene.p.eyeX + dx, -scene.p.horizon + dy, scene.p.dist + dz}; r.setFrame(scene, cam, false);
        r.draw(mul(lens, viewFrom(scene.p.eyeX + dx, -scene.p.horizon + dy, scene.p.dist + dz, yaw, pitch)), &text);
        if (cur->pointer && !cur->ui.empty()) { const float k = cur->scale(), w = cur->viewW / 2.f, h = cur->viewH / 2.f, X = 60 * k, Y = 70 * k, Z = 700 * k, m = 100 / Z; r.drawBoard(0, mul(frustum((-w - X) * m, (w - X) * m, (-h - Y) * m, (h - Y) * m, 100, 20000), viewFrom(X, Y, Z, 0, 0))); }   // what lies over the room: solid, seen a little from above
        if (vy + vh > y1) { glViewport(vx, h - vy - vh, vw, vy + vh - y1); r.drawScreen(s, 1); }
    }
    // Window pixel -> game mouse position. False: nothing there.
    void beam(float u, float v, float o[3], float d[3]) const {      // from the eye through a point of the view
        const float top = cur->viewTop / (float)cur->viewH, k = (v - top) / (split() - top); float l, rr, b, t; window3d(l, rr, b, t);
        const float X = l + (rr - l) * u, Y = t + (b - t) * k;             // in front of the eye, looking along -z
        const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        o[0] = scene.p.eyeX + dx; o[1] = -scene.p.horizon + dy; o[2] = scene.p.dist + dz;
        d[0] = X * cy + Y * sy * sp - sy * cp; d[1] = Y * cp + sp; d[2] = -X * sy + Y * cy * sp - cy * cp;
    }
    bool mouse(int px, int py, int &gx, int &gy) const {
        if (!scr) return false;
        const float u = (px + .5f - vx) / vw, v = (py + .5f - vy) / vh;
        if (u < 0 || v < 0 || u >= 1 || v >= 1) return false;
        if (!in3d() || v >= split() || (cur->pointer && (cur->page || covered(*cur, (int)(u * cur->viewW), (int)(v * cur->viewH))))) { gx = (int)(u * scr->w); gy = (int)(v * scr->h); return true; }
        const float top = cur->viewTop / (float)cur->viewH, k = (v - top) / (split() - top); if (k < 0) return false;
        float o[3], d[3]; beam(u, v, o, d);
        float c, row; seen = nullptr; if (!pick(scene, o, d, c, row, nullptr, &seen)) return false; seenX = c; seenY = row;
        gx = std::clamp((int)std::floor(c), 0, cur->w - 1) - cur->camLeft;   // may be left or right of the original screen
        gy = std::clamp((int)std::floor(row), 0, cur->h - 1) + cur->viewTop; return true;
    }
    // Moving, like the sticks and buttons in VR: pan sideways / up, turn right / up, go along the pointer. Speeds in room pixels and radians per second.
    void steer(float panX, float panY, float turnX, float turnY, float go, int px, int py, float dt) {
        if (!in3d()) return;
        const float v = 130 * dt; dx += std::cos(yaw) * panX * v; dz -= std::sin(yaw) * panX * v; dy += panY * v;
        yaw -= turnX * 1.05f * dt; pitch = std::clamp(pitch + turnY * 1.05f * dt, -1.2f, 1.2f);
        if (go != 0) {
            const float s = split(), top = cur->viewTop / (float)cur->viewH, u = std::clamp((px + .5f - vx) / vw, 0.f, 1.f), k = std::clamp(((py + .5f - vy) / vh - top) / (s - top), 0.f, 1.f);
            float l, rr, b, t; window3d(l, rr, b, t); const float X = l + (rr - l) * u, Y = t + (b - t) * k, cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
            const float d[3] = {X * cy + Y * sy * sp - sy * cp, Y * cp + sp, -X * sy + Y * cy * sp - cy * cp}, n = go * v / std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            dx += d[0] * n; dy += d[1] * n; dz += d[2] * n;
        }
        const float n = std::sqrt(dx * dx + dy * dy + dz * dz), far_ = 4 * scene.p.dist; if (n > far_) { dx *= far_ / n; dy *= far_ / n; dz *= far_ / n; }
        dy = std::max(dy, -(cur->h - scene.p.horizon) * .8f);              // stay above the floor
    }
    void home() { dx = dy = dz = yaw = pitch = 0; }
    unsigned fbo = 0;
};

static int selftest(App &a, const std::string &out) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const int W = 1280, H = 960; unsigned rb[2];
    glGenFramebuffers(1, &a.fbo); glBindFramebuffer(GL_FRAMEBUFFER, a.fbo); glGenRenderbuffers(2, rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[0]); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, W, H); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[1]); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, W, H); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
    auto shot = [&](const char *n) { a.draw(W, H); std::vector<std::uint32_t> p(W * H), f(p.size()); glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, p.data()); for (int y = 0; y < H; ++y) std::copy_n(&p[(H - 1 - y) * W], W, &f[y * W]); stbi_write_png((out + n).c_str(), W, H, 4, f.data(), W * 4); };
    auto wait = [&](int frames) { const auto f0 = a.cur ? a.cur->frame : 0; const Uint32 t = SDL_GetTicks(); while (a.host.running() && SDL_GetTicks() - t < 3000) { a.update(); if (a.cur && a.cur->frame >= f0 + frames) break; SDL_Delay(1); } };
    // Adventure Game Studio: a list of steps, "x,y" a click there in the window, "K" Escape, "." the next line, "wN" wait. Says where the hero is.
    if (const char *steps = std::getenv("RDS_CLICKS")) {
        std::istringstream in(steps); std::string c; int n = 0, X = 0, Y = 0; a.layout(W, H);
        while (in >> c && a.host.running()) {
            a.update(); if (c == "K") { a.host.key(Key::Escape); wait(30); } else if (c == "M") { a.host.key(Key::F5); wait(60); } else if (c == ".") { a.host.key(Key::Period); wait(30); } else if (c[0] == 's') { a.host.save(std::atoi(c.c_str() + 1)); wait(40); } else if (c[0] == 'w') wait(std::atoi(c.c_str() + 1));
            else if (std::sscanf(c.c_str(), "%d,%d", &X, &Y) == 2) { int gx = -1, gy = -1; const bool on = a.mouse(X, Y, gx, gy); a.host.mouseMove(gx, gy); wait(6); a.host.mouseButton(false, true); wait(4); a.host.mouseButton(false, false); wait(100); std::printf("PLAY click %d,%d -> %d,%d%s\n", X, Y, gx, gy, on ? "" : " (nothing there)"); }
            a.update(); const ActorSprite *me = nullptr; if (a.cur) for (auto &q : a.cur->actors) if (q.id == a.cur->ego) me = &q; std::printf("PLAY %d %s: room %d input %d hero %d,%d windows %d pointer %d\n", n, c.c_str(), a.cur ? a.cur->room : -1, a.cur ? a.cur->inputOn : 0, me ? me->x : -1, me ? me->y : -1, a.cur ? (int)a.cur->ui.size() : 0, a.cur ? a.cur->cursor.w : 0);
            shot(("_" + std::to_string(n++) + ".png").c_str());
        }
        return 0;
    }
    auto verbs = [&] { if (!a.in3d() || a.scr->w != 320 || a.split() > .95f) return 0; int n = 0; for (int y = (int)(a.split() * 200); y < 200; ++y) for (int x = 0; x < 320; ++x) n += (a.scr->rgba[y * 320 + x] & 0xFFFFFF) != 0; return n; };
    const Uint32 t0 = SDL_GetTicks(); int ready = 0;
    while (a.host.running() && SDL_GetTicks() - t0 < 45000 && ready < 5) { wait(15); if (verbs() > 1500 || (a.in3d() && a.cur->game == "ihnm" && a.cur->inputOn && !a.cur->asking && a.cur->verbs.size() > 8) || (a.in3d() && a.cur->twice && a.cur->inputOn && !a.cur->asking && a.cur->verbs.size() > 10) || (a.in3d() && a.cur->pointer && a.cur->inputOn && !a.cur->page && (a.cur->bar.size() > 4 || ((a.cur->game == "bladerunner" || a.cur->game == "grim" || a.cur->game == "ft" || a.cur->game == "dig" || a.cur->game == "sky" || a.cur->game == "sword1" || a.cur->game == "comi") && !a.cur->skippable)))) ++ready; else {
            ready = 0; const VerbButton *choice = nullptr;                 // a choice in the middle of the picture (difficulty): take the first
            if (a.in3d()) for (auto &b : a.cur->verbs) if (!choice && b.y + b.h < a.cur->viewTop + a.cur->h) choice = &b;
            VerbButton box; static int stuck = 0; ++stuck;                // or a box to tick (Monkey Island 2): the first object
            if (!choice && stuck > 20 && a.in3d() && a.cur->h >= 200 && !a.cur->objects.empty()) { const auto &k = a.cur->objects[stuck % a.cur->objects.size()]; box = {0, k.x - a.cur->camLeft, k.y, k.w, k.h}; choice = &box; }
            if (choice) { const int x = choice->x + choice->w / 2, y = choice->y + choice->h / 2; std::printf("PLAY choice in room %d at %d,%d\n", a.cur->room, x, y); shot("_choice.png"); a.host.mouseMove(x, y); wait(3); a.host.mouseButton(false, true); wait(3); a.host.mouseButton(false, false); wait(10); }
            else if (!a.cur || a.cur->game != "bladerunner") a.host.key(Key::Escape);      // there it opens the hero's computer
        } }
    shot("_start.png");
    std::printf("PLAY room %d verbs-visible=%s after %u ms\n", a.cur ? a.cur->room : -1, ready >= 5 ? "yes" : "no", SDL_GetTicks() - t0);
    if (a.cur) for (auto &b : a.cur->verbs) std::printf("PLAY button %d at %d,%d %dx%d%s\n", b.id, b.x, b.y, b.w, b.h, b.text ? " text" : "");
    if (ready < 5) return 1;
    a.host.save(1); wait(5);                                               // tools/check_game.py starts from here
    int bad = 0, n = 0;                                                    // home view: a click must land on the pixel under it
    const int VW = a.cur->viewW, VH = a.cur->viewH, step = VW / 320; a.pan = a.cur->camLeft + VW * .5f; a.layout(W, H);
    for (int y = 1; y < a.cur->h; y += 7 * step) for (int x = 1; x < VW; x += 11 * step) { int gx, gy; ++n; if (!a.mouse((int)((x + .5f) * W / VW), (int)((y + a.cur->viewTop + .5f) * H / VH), gx, gy) || gx != x || gy != y + a.cur->viewTop) ++bad; }
    std::printf("PLAY clicks home: %d of %d on the wrong pixel\n", bad, n);
    a.dx = 50; a.yaw = .1f; a.dy = 20;                                     // now play from a leaning position
    const auto ego = [&] { for (auto &k : a.cur->actors) if (k.id == a.cur->ego) return Pt{k.x, k.y}; return Pt{-1, -1}; };
    const Pt e0 = ego(); int moved = 0;
    for (int px : {250, 1000, 500, 800}) {
        int gx, gy; const int py = a.vy + (int)(a.vh * (a.cur->viewTop + a.cur->h * .9f) / VH);
        if (!a.mouse(px, py, gx, gy)) continue;
        const Pt b = ego(); a.host.mouseMove(gx, gy); wait(3); a.host.mouseButton(false, true); wait(3); a.host.mouseButton(false, false); wait(60); if (!a.cur) break;      // a scene has begun
        const Pt e = ego(); std::printf("PLAY click room pixel %d,%d: hero %d,%d -> %d,%d\n", gx + a.cur->camLeft, gy, b.x, b.y, e.x, e.y); moved += e.x != b.x || e.y != b.y;
        if (!a.in3d()) break;
    }
    if (!a.cur) std::puts("PLAY a scene has begun: the rest is left out");
    else if (a.loom()) {                                                        // Loom: a look by the left button, use by the right one, a note by its key and by the mouse
        a.dx = a.dy = a.yaw = 0; auto until = [&](auto ok) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < 5000 && !ok()) { a.update(); a.stepping(); SDL_Delay(2); } return ok(); };
        auto calm = [&] { for (int i = 0; i < 30 && !(a.cur->inputOn && !a.cur->talker); ++i) { a.host.key(Key::Period); wait(12); } wait(20); };
        auto below = [&] { std::uint64_t h = 1469598103934665603ull; for (int y = (int)(a.split() * a.scr->h); y < a.scr->h; ++y) for (int x = 0; x < a.scr->w; ++x) h = (h ^ a.scr->rgba[y * a.scr->w + x]) * 1099511628211ull; return h; };
        bool look = false, used = false, key = false, note = false; int tried = 0; calm(); const auto things = a.cur->objects;
        for (auto &k : things) { const int x = k.x + k.w / 2 - a.cur->camLeft, y = k.y + k.h / 2 + a.cur->viewTop; if (!k.usable || x < 10 || x > VW - 10 || tried > 5 || (look && used)) continue;
            a.host.mouseMove(x, y); wait(8); if (!a.cur->onObject) continue; ++tried; auto h = below(); a.host.mouseButton(false, true); wait(2); a.host.mouseButton(false, false); const bool l = until([&] { return below() != h; }); if (l && !look) shot("_look.png"); look |= l; wait(60); calm();
            const int x2 = k.x + k.w / 2 - a.cur->camLeft; if (x2 < 10 || x2 > VW - 10) continue; a.host.mouseMove(x2, y); wait(8); const auto t0 = a.cur->text; const int r0 = a.cur->room; a.use(); const bool u = until([&] { return !a.cur->inputOn || a.cur->talker || a.cur->text != t0 || a.cur->room != r0; }); if (u && !used) shot("_use.png"); used |= u; wait(30); calm(); if (a.cur->room != r0) break; }
        a.host.mouseMove(5, 150); wait(20); auto h = below(); a.choose(0); key = until([&] { return below() != h; }); shot("_key.png"); wait(80); calm(); h = below();
        for (auto &b : a.cur->verbs) if (b.id == 2) { a.host.mouseMove(b.x + b.w / 2, b.y + b.h / 2); wait(10); h = below(); a.host.mouseButton(false, true); wait(2); a.host.mouseButton(false, false); note = until([&] { return below() != h; }); shot("_note.png"); break; }
        const bool ok = look && used && key && note; std::printf("PLAY distaff: tried %d things, look %d, use %d; a note by its key %d, by the mouse %d: %s\n", tried, look, used, key, note, ok ? "ok" : "WRONG"); if (!ok) ++bad; wait(60); calm();
    } else if (a.cur->game == "ft") {                                             // Full Throttle: the badge by holding the button, the skull by its key
        auto until = [&](auto ok) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < 4000 && !ok()) { a.update(); a.pressing(); SDL_Delay(2); } return ok(); };
        bool badge = false, over = false; const auto things = a.cur->objects;
        for (auto &k : things) { if (!k.usable || k.x + k.w / 2 < a.cur->camLeft + 10 || k.x + k.w / 2 > a.cur->camLeft + 310) continue;
            a.host.mouseMove(k.x + k.w / 2 - a.cur->camLeft, k.y + k.h / 2 + a.cur->viewTop); wait(4); a.host.mouseButton(false, true); badge = until([&] { return a.cur->page == RoomSnapshot::Badge; }); wait(6);
            if (badge) { a.host.mouseMove(a.cur->badge.x, a.cur->badge.y - 35); over = until([&] { return a.cur->act == 8; }); wait(3); shot("_badge.png"); }
            a.host.mouseMove(a.cur->badge.x, a.cur->badge.y + 60); wait(4); a.host.mouseButton(false, false); wait(10); if (badge) break; }
        until([&] { return a.cur->page == RoomSnapshot::NoPage && a.cur->inputOn; }); a.host.key(Key::Letter, 'i'); const bool open = until([&] { return a.cur->page == RoomSnapshot::Box; }); wait(15); shot("_box.png");
        a.host.mouseMove(a.cur->shut.x, a.cur->shut.y); wait(3); a.host.mouseButton(true, true); wait(3); a.host.mouseButton(true, false); const bool shut = until([&] { return a.cur->page == RoomSnapshot::NoPage; });
        std::printf("PLAY badge: opened %d, eyes %d; skull: opened %d, closed %d: %s\n", badge, over, open, shut, badge && over && open && shut ? "ok" : "WRONG"); if (!(badge && over && open && shut)) ++bad;
    } else if (a.cur->game == "comi") {                                    // The Curse of Monkey Island: the coin by holding the button, the chest by the right one, the keys
        auto until = [&](auto ok) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < 5000 && !ok()) { a.update(); SDL_Delay(2); } return ok(); };
        auto calm = [&] { for (int i = 0; i < 30 && !(a.cur->inputOn && !a.cur->page); ++i) { a.host.key(Key::Period); wait(12); } };
        bool coin = false, eyes = false; int keys[3] = {}, tried = 0; calm(); const auto things = a.cur->objects;
        for (auto &k : things) { const int x = k.x + k.w / 2 - a.cur->camLeft, y = k.y + k.h / 2; if (!k.usable || x < 60 || x > VW - 60 || y < 70 || y > VH - 70 || tried++ > 5) continue;
            a.host.mouseMove(x, y); wait(6); if (!a.cur->onObject) continue;
            for (int n = 0; n < 3; ++n) { a.host.mouseMove(x, y); wait(4); const auto text = a.cur->text; a.choose(n); keys[n] += until([&] { return !a.cur->inputOn || a.cur->text != text || a.cur->talker; }); calm(); }
            if (!coin) { a.host.mouseMove(x, y); wait(6); a.host.mouseButton(false, true); coin = until([&] { return a.cur->page == RoomSnapshot::Badge; }); wait(6);
                if (coin) { a.host.mouseMove(a.cur->badge.x, a.cur->badge.y - 30); eyes = until([&] { return a.cur->act == 8; }); wait(3); shot("_coin.png"); }
                a.host.mouseMove(a.cur->badge.x, std::min(VH - 5, a.cur->badge.y + 160)); wait(4); a.host.mouseButton(false, false); wait(10); calm(); } }
        a.host.mouseButton(true, true); wait(3); a.host.mouseButton(true, false); const bool open = until([&] { return a.cur->page == RoomSnapshot::Box; }); wait(15); shot("_box.png");
        a.choose(7); const bool shut = until([&] { return a.cur->page == RoomSnapshot::NoPage; }); const bool ok = coin && eyes && open && shut && keys[0] && keys[1] && keys[2];
        std::printf("PLAY coin: opened %d, eyes %d; chest: opened %d, closed %d; keys on %d things: look %d, use %d, talk %d: %s\n", coin, eyes, open, shut, tried, keys[0], keys[1], keys[2], ok ? "ok" : "WRONG"); if (!ok) ++bad;
    } else if (a.cur->game == "sword1") {                                  // Broken Sword: the strip by its key, a thing taken out of it and put back, closed by a click beside it
        auto until = [&](auto ok) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < 4000 && !ok()) { a.update(); SDL_Delay(2); } return ok(); };
        auto click = [&](bool right) { a.host.mouseButton(right, true); wait(3); a.host.mouseButton(right, false); wait(3); };
        a.dx = a.dy = a.yaw = 0; until([&] { return a.cur && a.cur->inputOn && !a.cur->talker; }); a.host.mouseMove(320, 240); wait(20); a.choose(7); const bool open = until([&] { return a.cur->page == RoomSnapshot::Box; }); wait(25); shot("_box.png");
        bool taken = false, away = false; for (auto &p : std::vector<UiPiece>(a.cur->ui)) if (p.id >= 100 && p.id < 200) { a.host.mouseMove(p.x + p.w / 2, p.y + p.h / 2); wait(8); click(false); a.host.mouseMove(320, 240); taken = until([&] { return a.cur->page == RoomSnapshot::NoPage && !a.cur->label; }); wait(10); shot("_held.png"); click(true); away = until([&] { return a.cur->label; }); break; }
        until([&] { return a.cur->inputOn; }); wait(20); a.choose(7); const bool again = until([&] { return a.cur->page == RoomSnapshot::Box; }); wait(10); a.choose(7); const bool shut = until([&] { return a.cur->page == RoomSnapshot::NoPage; });
        std::printf("PLAY strip: opened %d, taken %d, put away %d, opened again %d, closed %d: %s\n", open, taken, away, again, shut, open && taken && away && again && shut ? "ok" : "WRONG"); if (!(open && taken && away && again && shut)) ++bad;
    } else if (a.cur->game == "dig" || a.cur->game == "sky") {                                     // The Dig: the box by its icon, closed by a click beside it
        auto until = [&](auto ok) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < 4000 && !ok()) { a.update(); a.pressing(); SDL_Delay(2); } return ok(); };
        for (int i = 0; i < 20 && !(a.cur->inputOn && !a.cur->page); ++i) { a.host.key(Key::Period); wait(15); }
        a.choose(7); const bool open = until([&] { return a.cur->page == RoomSnapshot::Box && !a.box; }); wait(10); shot("_box.png"); int gx = 0, gy = 0; const bool flat_ = a.mouse(640, 480, gx, gy) && gx == 160 && gy == 100;
        a.choose(7); const bool shut = until([&] { return a.cur->page == RoomSnapshot::NoPage && !a.box; });
        std::printf("PLAY box: open %d, mouse %d, closed %d: %s\n", open, flat_, shut, open && flat_ && shut ? "ok" : "WRONG"); if (!(open && flat_ && shut)) ++bad;
    } else if (a.cur->game == "bladerunner" || a.cur->game == "grim") {                             // Blade Runner: the hero's computer by its key, away by Escape
        auto until = [&](auto ok) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < 5000 && !ok()) { a.update(); a.pressing(); SDL_Delay(2); } return ok(); };
        for (int i = 0; i < 60 && !(a.cur && a.cur->inputOn && !a.cur->talker && !a.cur->bar.empty()); ++i) { a.host.key(Key::Period); wait(10); }
        a.host.act(ActWalk); a.choose(7); const bool open = until([&] { return !a.cur && a.scr; }); SDL_Delay(1500); a.update(); shot("_box.png"); a.host.key(Key::Escape); const bool shut = until([&] { return a.cur && a.cur->inputOn; });
        std::printf("PLAY KIA: open %d, closed %d: %s\n", open, shut, open && shut ? "ok" : "WRONG"); if (!shut) return 3; if (!open) ++bad;
    } else if (a.cur->pointer) {                                           // Sam & Max: the box by its key, what is in it by the mouse
        auto until = [&](auto ok) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < 4000 && !ok()) { a.update(); a.pressing(); SDL_Delay(2); } return ok(); };
        a.host.act(ActLook); const bool look = until([&] { return a.cur->act == ActLook; }); a.choose(7); const bool open = until([&] { return a.cur->page == RoomSnapshot::Box && !a.box; }); wait(10); shot("_box.png");
        int gx = 0, gy = 0; const bool flat_ = a.mouse(640, 480, gx, gy) && gx == 160 && gy == 100; a.choose(7); const bool shut = until([&] { return a.cur->page == RoomSnapshot::NoPage && !a.box; }); a.host.act(ActWalk);
        std::printf("PLAY box: look %d, open %d, mouse %d, closed %d: %s\n", look, open, flat_, shut, look && open && flat_ && shut ? "ok" : "WRONG"); if (!(look && open && flat_ && shut)) ++bad;
    }
    (void)e0; shot("_lean.png"); a.dx = a.dy = a.yaw = 0; shot("_home.png"); stbi_write_png((out + "_true.png").c_str(), a.scr->w, a.scr->h, 4, a.scr->rgba.data(), a.scr->w * 4);
    for (auto &k : a.cur->actors) std::printf("PLAY actor %d at %d,%d zplane %d box %d picture %d,%d %dx%d solid %d shadow %d t %.2f\n", k.id, k.x, k.y, k.zplane, k.box, k.bx, k.by, k.bw, k.bh, (int)std::count(k.alpha.begin(), k.alpha.end(), 255), (int)std::count(k.alpha.begin(), k.alpha.end(), 128), a.scene.actors[&k - a.cur->actors.data()].t);
    for (auto &k : a.scene.fixed) if (k.kind == Mesh::Prop) std::printf("PLAY prop plane %d t %.2f\n", k.id, k.t);
    return bad || !moved ? 3 : 0;
}

// The menu of games: found, clicked, left again.
static int menutest(App &a, SDL_Window *win, const std::string &out) {
    auto wait = [&](auto ok, Uint32 ms) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < ms) { a.update(); if (ok()) return true; SDL_Delay(5); } return false; };
    auto shot = [&](const char *n) { a.draw(1280, 960); std::vector<unsigned char> p(1280 * 960 * 4); glReadPixels(0, 0, 1280, 960, GL_RGBA, GL_UNSIGNED_BYTE, p.data()); stbi_flip_vertically_on_write(1); stbi_write_png((out + n).c_str(), 1280, 960, 4, p.data(), 1280 * 4); SDL_GL_SwapWindow(win); };
    auto press = [&](int px, int py) { a.layout(1280, 960); int x = -1, y = -1; const bool on = a.mouse(px, py, x, y); a.host.mouseMove(x, y); SDL_Delay(60); a.update(); a.host.mouseButton(false, true); a.host.mouseButton(false, false); return on && x == px && y == py; };
    if (!wait([&] { return a.host.inMenu() && a.scr && a.scr->w == 1280; }, 8000)) { std::puts("PLAY games menu: did not appear"); return 3; }
    const bool hit = press(40 + 288, 150 + 317), up = wait([&] { return !a.host.inMenu() && a.cur; }, 15000); SDL_Delay(500); a.update(); shot("_menugame.png");
    {
        wait([&] { return a.in3d(); }, 5000); a.home(); auto turnBy = [&](float px, float py, float tx, float ty, float go) { for (int i = 0; i < 20; ++i) a.steer(px, py, tx, ty, go, 640, 300, .02f); };
        turnBy(1, 0, 0, 0, 0); const float x1 = a.dx; a.home(); turnBy(0, 1, 0, 0, 0); const float y1 = a.dy; a.home(); turnBy(0, 0, 1, 1, 0); const float w1 = a.yaw, p1 = a.pitch; a.home(); turnBy(0, 0, 0, 0, 1); const float z1 = a.dz;
        int gx0, gy0, gx1, gy1; a.home(); const bool h0 = a.mouse(700, 300, gx0, gy0); a.home(); turnBy(0, 0, 0, 0, -1); const bool h1 = a.mouse(640, 300, gx1, gy1); a.home(); a.mouse(640, 300, gx0, gy0);
        const bool good = a.in3d() && x1 > 40 && y1 > 40 && w1 < -.3f && p1 > .3f && z1 < -40 && h0 && h1 && std::abs(gx0 - gx1) < 2 && std::abs(gy0 - gy1) < 2;
        std::printf("PLAY moving: right %.0f, up %.0f, turned right %.0f and up %.0f degrees, forward %.0f; same thing under the pointer while going back: %d,%d / %d,%d: %s\n", x1, y1, -w1 * 57.3f, p1 * 57.3f, -z1, gx0, gy0, gx1, gy1, good ? "ok" : "WRONG");
    }
    bool own = false;
    if (const char *k = std::getenv("RDS_MENU_LAUNCHER")) {      // as in VR: "Return to Launcher" in ScummVM's own menu
        int bx = 50, by = 50; std::sscanf(k, "%d,%d", &bx, &by); a.host.key(Key::F5); own = wait([&] { return a.scr && a.scr->overlay; }, 5000); wait([] { return false; }, 500);
        if (own) { a.host.mouseMove(a.scr->w * bx / 100, a.scr->h * by / 100); SDL_Delay(200); a.host.mouseButton(false, true); SDL_Delay(100); a.host.mouseButton(false, false); }
        std::printf("PLAY games menu: ScummVM's menu %s\n", own ? "open" : "NOT open");
    }
    if (!own) a.host.leaveGame();
    const bool back = wait([&] { return a.host.inMenu() && a.scr->w == 1280; }, 8000); shot("_menu.png"); press(1150, 906); const bool end = wait([&] { return !a.host.running(); }, 5000);
    std::printf("PLAY games menu: pointer %d, started %d, back %d, quit %d: %s\n", hit, up, back, end, hit && up && back && end ? "ok" : "WRONG"); return hit && up && back && end ? 0 : 3;
}

// Depths changed by hand, room after room (RDS_ADJUST=room,room...): every cut-out moves, is saved, read again and taken back; seen from home nothing changes.
static int adjusttest(App &a, const std::string &out) {
    auto wait = [&](auto ok, Uint32 ms) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < ms) { a.update(); if (ok()) return true; SDL_Delay(5); } return false; };
    auto shot = [&](const std::string &n) { a.draw(1280, 960); a.hint(1280, 960); std::vector<unsigned char> p(1280 * 960 * 4); glReadPixels(0, 0, 1280, 960, GL_RGBA, GL_UNSIGNED_BYTE, p.data()); if (!n.empty()) { stbi_flip_vertically_on_write(1); stbi_write_png((out + n).c_str(), 1280, 960, 4, p.data(), 1280 * 4); } return p; };
    int bad = 0; std::istringstream rooms(std::getenv("RDS_ADJUST")); const std::string saves = out + "_data/saves", own = out + "_data/my-rooms";
    { const Uint32 t = SDL_GetTicks(); Uint32 e = 0; while (SDL_GetTicks() - t < 40000 && !(a.in3d() && a.cur->inputOn && !a.cur->skippable)) { a.update(); SDL_Delay(5); if (SDL_GetTicks() - e > 1500) { a.host.key(Key::Escape); e = SDL_GetTicks(); } } }
    for (std::string w; std::getline(rooms, w, ',');) {
        const int room = std::atoi(w.c_str()); a.host.jumpToRoom(room); if (!wait([&] { return a.in3d() && a.cur->in(room); }, 12000)) { std::printf("DEPTH room %d: not reached\n", room); ++bad; continue; } wait([] { return false; }, 700); a.adjust(true); a.home();
        const std::string game = a.cur->game; int n = 0, moved = 0, again = 0, undone = 0, stuck = 0; double slow = 0; const std::size_t many = a.scene.fixed.size(); std::vector<DepthThing> done;
        for (std::size_t i = 0; i < many && i < a.scene.fixed.size(); ++i) {
            DepthThing k = depthThing(a.scene, game, &a.scene.fixed[i], 0, 0); if (!k.ok || std::any_of(done.begin(), done.end(), [&](auto &q) { return q.same(k); })) continue; done.push_back(k); ++n;
            auto now = [&] { for (std::size_t j = 0; j < a.scene.fixed.size(); ++j) if (const DepthThing q = depthThing(a.scene, game, &a.scene.fixed[j], 0, 0); q.ok && (q.same(k) || (k.move.kind == DepthMove::Mask && q.move.kind == DepthMove::Mask && q.move.n == k.move.n && q.mask[(std::size_t)k.move.y * a.scene.w + k.move.x])) && (j == i || k.move.kind != DepthMove::Layer)) return q.t; return -1.f; };
            a.thing = k; a.r.setGlow(depthGlow(a.scene, k)); if (n <= 2) shot("_r" + w + "_" + std::to_string(n) + "a.png"); const float to = std::max(.36f, k.t * .8f); depthBegin(k); const Uint64 c0 = SDL_GetPerformanceCounter(); depthSet(k, to); a.update(); slow = std::max(slow, (SDL_GetPerformanceCounter() - c0) * 1000. / SDL_GetPerformanceFrequency()); depthSave(); const float t1 = now(); moved += std::fabs(t1 - to) < .01f || (k.wall && std::fabs(a.scene.file.wall - std::max(1.f, to)) < .01f);
            if (std::fabs(t1 - to) >= .01f && !k.wall) std::printf("DEPTH room %d: %s from %.3f to %.3f stands at %.3f\n", room, k.name().c_str(), k.t, to, t1);
            depthFolder(saves); a.update(); again += std::fabs(now() - t1) < .002f; if (n <= 2) { a.dx = 60 * a.scene.p.scale; shot("_r" + w + "_" + std::to_string(n) + "b.png"); a.dx = 0; }
            if (k.stuck) ++stuck; std::string g; int r; depthBegin(k); depthReset(k); depthUndo(g, r); depthReset(k); a.update(); { const float b = now(); if (std::fabs(b - k.t) < .002f) ++undone; else std::printf("DEPTH room %d: %s was %.3f, now %.3f, asked %.3f\n", room, k.name().c_str(), k.t, b, a.scene.fixed[std::min(i, a.scene.fixed.size() - 1)].want); }
        }
        const bool gone = !std::filesystem::exists(own + "/" + game + "/" + (room < 10 ? "00" : room < 100 ? "0" : "") + std::to_string(room) + ".depth"); const bool good = moved == n && again == n && undone == n && gone; bad += !good;
        std::printf("DEPTH room %d: %d things, %d moved, %d read again, %d put back, %d touch what is behind, longest %.0f ms, no file left %d: %s\n", room, n, moved, again, undone, stuck, slow, gone, good ? "ok" : "WRONG");
        if (!done.empty()) { depthBegin(done[0]); depthSet(done[0], done[0].t * .9f); }
    }
    const DepthPack p = depthShare(); std::printf("DEPTH shared: %d scenes, %s, address %zu long, %s\n%s", p.rooms, p.file.c_str(), depthPage(p).size(), p.rooms && std::filesystem::exists(p.file) ? "ok" : "WRONG", p.text.c_str()); return bad ? 3 : 0;
}

// Cut-outs drawn with the mouse, in the rooms of RDS_DRAW: a new one, moved, made bigger and smaller, read again, a repair of one that was there, and all of it undone.
static int drawtest(App &a, const std::string &out) {
    auto wait = [&](auto ok, Uint32 ms) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < ms) { a.update(); if (ok()) return true; SDL_Delay(5); } return false; };
    auto grab = [&](const std::string &n, bool plain) { if (plain) a.r.setGlow({}); a.draw(1280, 960); if (!plain) a.hint(1280, 960); std::vector<unsigned char> p(1280 * 960 * 4); glReadPixels(0, 0, 1280, 960, GL_RGBA, GL_UNSIGNED_BYTE, p.data()); if (!n.empty()) { stbi_flip_vertically_on_write(1); stbi_write_png((out + n).c_str(), 1280, 960, 4, p.data(), 1280 * 4); } return p; };
    using Mask = std::vector<std::uint8_t>; int bad = 0; std::istringstream rooms(std::getenv("RDS_DRAW")); const std::string saves = out + "_data/saves", own = out + "_data/my-rooms";
    { const Uint32 t = SDL_GetTicks(); Uint32 e = 0; while (SDL_GetTicks() - t < 40000 && !(a.in3d() && a.cur->inputOn && !a.cur->skippable)) { a.update(); SDL_Delay(5); if (SDL_GetTicks() - e > 1500) { a.host.key(Key::Escape); e = SDL_GetTicks(); } } }
    for (std::string w; std::getline(rooms, w, ',');) {
        const int room = std::atoi(w.c_str()); a.host.jumpToRoom(room); if (!wait([&] { return a.in3d() && a.cur->in(room); }, 12000)) { std::printf("DRAW room %d: not reached\n", room); ++bad; continue; } wait([] { return false; }, 700); a.layout(1280, 960); a.adjust(true); a.home();
        auto say = [&](const char *what, bool ok) { bad += !ok; std::printf("DRAW room %d, %s: %s\n", room, what, ok ? "ok" : "WRONG"); }; const std::string game = a.cur->game; const int W = a.scene.w, H = a.scene.h; const float u = H / 144.f;
        auto screen = [&](float c, float y, int &px, int &py) { float l, rr, b, t; a.window3d(l, rr, b, t); const float X = (c - a.scene.p.eyeX) / a.scene.p.dist, Y = (a.scene.p.horizon - y) / a.scene.p.dist, top = a.cur->viewTop / (float)a.cur->viewH; px = (int)std::floor(a.vx + a.vw * (X - l) / (rr - l)); py = (int)std::floor(a.vy + a.vh * (top + (a.split() - top) * (Y - t) / (b - t))); };
        auto ring = [&](float cx, float cy, float rx, float ry, Draw how, float sx, float sy, const char *pic = "") {      // starts at sx, sy
            int px, py; screen(sx, sy, px, py); a.press(px, py, how); for (int i = 0; i <= 60; ++i) { const float f = i * 6.2831853f / 60; screen(cx + rx * std::cos(f), cy + ry * std::sin(f), px, py); a.aimed(px, py); if (i == 45 && *pic) grab("_d" + w + pic, false); }
            a.release(px, py); a.update(); a.aimed(px, py); return px * 10000 + py;
        };
        auto shapes = [&] { std::vector<std::pair<Mask, float>> r; for (auto &m : a.scene.fixed) if (m.kind == Mesh::Prop) r.push_back({m.mask, m.t}); return r; };
        auto differ = [](const std::vector<unsigned char> &p, const std::vector<unsigned char> &q) { long n = 0; for (std::size_t i = 0; i < p.size(); i += 4) n += std::abs(p[i] - q[i]) + std::abs(p[i + 1] - q[i + 1]) + std::abs(p[i + 2] - q[i + 2]) > 24; return n; }; auto size = [](const Mask &m) { return (long)std::count(m.begin(), m.end(), 1); };
        if (const char *e = std::getenv("RDS_SHAPES")) {      // pictures: outlines in room pixels, each "notches x,y x,y ...", separated by ;
            auto lean = [&](const char *n) { a.r.setGlow({}); a.dx = 40 * a.scene.p.scale; grab("_s" + w + n, true); a.dx = 0; }; lean("0.png"); std::istringstream all(e); int nr = 0;
            for (std::string one; std::getline(all, one, ';');) { std::istringstream i(one); float by = 0; i >> by; std::string v; std::vector<Pt> q; Pt p; while (i >> v) if (std::sscanf(v.c_str(), "%d,%d", &p.x, &p.y) == 2) q.push_back(p); if (q.size() < 3) continue; q.push_back(q[0]); int px = 0, py = 0; screen(q[0].x, q[0].y, px, py); a.locked = false; a.press(px, py, Draw::New);
                for (std::size_t k = 1; k < q.size(); ++k) for (int s = 1; s <= 8; ++s) { screen(q[k - 1].x + (q[k].x - q[k - 1].x) * s / 8.f, q[k - 1].y + (q[k].y - q[k - 1].y) * s / 8.f, px, py); a.aimed(px, py); if (!nr && k == q.size() - 2 && s == 8) grab("_s" + w + "1.png", false); }
                a.release(px, py); a.update(); a.aimed(px, py); a.turn(by); a.update(); a.aimed(px, py); std::printf("DRAW shape %d: %s\n", ++nr, a.thing.ok ? "ok" : a.said.c_str()); if (nr == 1) grab("_s" + w + "2.png", false); }
            lean("3.png"); a.adjust(false); continue;
        }
        const auto was = shapes(); auto before = grab("", true); wait([] { return false; }, 300); { const auto again = grab("", true); const long n = differ(before, again); std::printf("DRAW room %d: %ld pixels move by themselves\n", room, n); before = again; } const bool still = differ(before, grab("", true)) == 0; bool calm = true; wait([&] { calm = calm && shapes() == was; return false; }, 1500); if (!calm) std::printf("DRAW room %d: the game changes its things by itself\n", room);
        auto alike = [&](const std::vector<std::pair<Mask, float>> &q) { return wait([&] { return shapes() == q; }, calm ? 50 : 6000); }; int steps = 0; const float cx = a.cur->camLeft + a.cur->viewW * .5f, cy = H * .42f, R = 17 * u;
        auto people = [&] { std::string r; for (auto &m : a.scene.actors) { char b[48]; std::snprintf(b, sizeof b, " %d:%zu@%.3f", m.id, m.v.size(), m.t); r += b; } return r; }; std::printf("DRAW room %d: people%s\n", room, people().c_str());
        const int p0 = ring(cx, cy, R, R, Draw::New, cx + R, cy, "a.png"); std::printf("DRAW room %d: people%s\n", room, people().c_str()); DepthThing k = a.thing; const long round = size(k.mask), want = long(3.14159f * R * R); steps += k.ok;
        std::printf("DRAW room %d: %d x %d, %zu things, drawn %ld pixels of %ld at %.3f, %zu corners, %s\n", room, W, H, was.size(), round, want, k.t, k.move.q.size(), a.said.c_str()); say("a new cut-out", k.ok && k.move.kind == DepthMove::Cut && std::labs(round - want) < want / 12); if (!k.ok) continue;
        const auto after = grab("_d" + w + "after.png", true); stbi_write_png((out + "_d" + w + "before.png").c_str(), 1280, 960, 4, before.data(), 1280 * 4); { auto p = before; for (std::size_t i = 0; i < p.size(); i += 4) { const bool x = std::abs(p[i] - after[i]) + std::abs(p[i + 1] - after[i + 1]) + std::abs(p[i + 2] - after[i + 2]) > 24; if (x) p[i] = 255, p[i + 1] = p[i + 2] = 0; else for (int c = 0; c < 3; ++c) p[i + c] /= 3; } stbi_write_png((out + "_d" + w + "diff.png").c_str(), 1280, 960, 4, p.data(), 1280 * 4); } const long d0 = differ(before, after); const Uint64 c0 = SDL_GetPerformanceCounter(); a.turn(-6); a.update(); const double ms = (SDL_GetPerformanceCounter() - c0) * 1000. / SDL_GetPerformanceFrequency(); a.aimed(p0 / 10000, p0 % 10000); ++steps; const float t1 = a.thing.t; const long d1 = differ(before, grab("", true)); std::printf("DRAW room %d: moved from %.3f to %.3f in %.0f ms; from home %ld and %ld of 1228800 pixels differ\n", room, k.t, t1, ms, d0, d1); say("moved by the wheel", std::fabs(t1 - k.t * std::pow(1.04f, -6.f)) < .003f); say("from home the picture stays", d0 < (still ? 9000 : 40000) && d1 < (still ? 9000 : 40000));
        a.dx = 45 * a.scene.p.scale; a.r.setGlow(depthGlow(a.scene, a.thing)); grab("_d" + w + "b.png", false); a.dx = 0;
        ring(cx + R, cy, R * .5f, R * .5f, Draw::Add, cx + R * .7f, cy); k = a.thing; ++steps; const long more = size(k.mask); say("a piece added", k.ok && more > round && std::fabs(k.t - t1) < .002f);
        ring(cx - R * .6f, cy, R * .4f, R * .4f, Draw::Rub, cx - R * .5f, cy); if (!a.thing.ok) a.thing = depthFind(a.scene, game, k.move); k = a.thing; ++steps; const long less = size(k.mask); say("a piece rubbed out", k.ok && less < more && std::fabs(k.t - t1) < .002f);
        a.dx = 45 * a.scene.p.scale; a.r.setGlow(depthGlow(a.scene, a.thing)); grab("_d" + w + "c.png", false); a.dx = 0; const long d2 = differ(before, grab("", true)); std::printf("DRAW room %d: %ld, with a piece more %ld, less %ld; from home %ld differ\n", room, round, more, less, d2);
        // One that was there: its middle is the middle of a row of it.
        auto seenPart = [&](const Mask &m) { long n = 0; for (int y = 0; y < H; ++y) for (int x = std::max(0, a.cur->camLeft); x < std::min(W, a.cur->camLeft + a.cur->viewW); ++x) n += m[(std::size_t)y * W + x]; return n; };
        const Mesh *big = nullptr; for (auto &m : a.scene.fixed) if (m.kind == Mesh::Prop && !(m.layer >= 0 && !a.scene.file.layers[m.layer].cut.empty()) && seenPart(m.mask) > 400 * u * u && (!big || seenPart(m.mask) > seenPart(big->mask))) big = &m;
        if (big) {
            int bx = -1, by = -1, run = 0; for (int y = 4; y < H - 4; ++y) for (int x = std::max(0, a.cur->camLeft), n = 0; x < std::min(W, a.cur->camLeft + a.cur->viewW); ++x) { n = big->mask[(std::size_t)y * W + x] ? n + 1 : 0; if (n > run) { run = n; bx = x - n / 2; by = y; } }
            int px, py; screen(bx + .5f, by + .5f, px, py); a.locked = false; a.aimed(px, py); if (!a.thing.ok) std::printf("DRAW room %d: aimed at %d,%d (screen %d,%d), layer %d id %d; found %.1f,%.1f kind %d\n", room, bx, by, px, py, big->layer, big->id, a.seenX, a.seenY, a.seen ? (int)a.seen->kind : -1); const DepthThing o = a.thing; const float q = std::max(4 * u, std::min(run * .3f, 12 * u)); ring(bx, by, q, q, Draw::Rub, bx + .5f, by + .5f); ++steps; const DepthThing r1 = a.thing; ring(bx, by, q * .5f, q * .5f, Draw::Add, bx + run * .45f, by + .5f); ++steps; const DepthThing r2 = a.thing;
            std::printf("DRAW room %d: %s had %ld, rubbed %ld, given back %ld; depth %.3f, %.3f, %.3f; %s\n", room, o.name().c_str(), size(o.mask), size(r1.mask), size(r2.mask), o.t, r1.t, r2.t, a.said.c_str()); say("a thing of the game repaired", o.ok && r1.ok && r2.ok && size(r1.mask) < size(o.mask) && size(r2.mask) > size(r1.mask) && std::fabs(r1.t - o.t) < .1f); grab("_d" + w + "d.png", false);
        }
        const auto now = shapes(); depthFolder(saves); a.update(); say("read again the same", alike(now));
        if (!steps) continue; const DepthPack p = depthShare(); say("shared", p.rooms && p.text.find("cut ") != std::string::npos);
        // `depthFolder` forgets the steps: draw once more to have some.
        const auto mid = shapes(); ring(cx, H * .75f, R * .6f, R * .6f, Draw::New, cx + R * .6f, H * .75f); const bool changed = shapes() != mid; a.undo(); a.update(); say("undone", changed && alike(mid));
        for (int i = 0; i < 12; ++i) { bool any = false; for (std::size_t j = 0; j < a.scene.fixed.size(); ++j) if (const DepthThing q = depthThing(a.scene, game, &a.scene.fixed[j], 0, 0); q.ok && std::any_of(a.scene.moves.begin(), a.scene.moves.end(), [&](auto &m) { return m.same(q.move); })) { depthReset(q); a.update(); any = true; break; } if (!any) break; }
        say("put back as it was", alike(was) && a.scene.moves.empty()); a.adjust(false);
    }
    return bad ? 3 : 0;
}

int main(int argc, char **argv) {
    // Started without a game folder: the menu. In the shared folder everything lies next to the program.
    char *base = SDL_GetBasePath(); if (base) { std::error_code e; const auto dir = std::filesystem::u8path(base); if (std::filesystem::exists(dir / "rooms", e)) std::filesystem::current_path(dir, e); SDL_free(base); }
    int room = 0; std::string test; HostOptions o; o.wideMouse = true; const bool given = argc > 1 && argv[1][0] != '-'; if (given) { o.gameDir = argv[1]; o.dataDir = saveDir(argv[1]); }
    for (int i = given ? 2 : 1; i + 1 < argc; i += 2) { if (!std::strcmp(argv[i], "--room")) room = std::atoi(argv[i + 1]); if (!std::strcmp(argv[i], "--slot")) o.saveSlot = std::atoi(argv[i + 1]); if (!std::strcmp(argv[i], "--selftest")) test = argv[i + 1]; if (!std::strcmp(argv[i], "--roms")) o.romDir = argv[i + 1]; if (!std::strcmp(argv[i], "--saves")) o.saveRoot = argv[i + 1]; }
    if (!test.empty() && given) { o.fast = true; o.dataDir = test + "_data"; }
    if (given) std::filesystem::create_directories(o.dataDir);
    SDL_SetMainReady(); SDL_Init(SDL_INIT_VIDEO);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    if (test.empty()) { SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1); SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4); }
    SDL_Window *win = SDL_CreateWindow("RetroDepth Adventures", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 960, SDL_WINDOW_OPENGL | (test.empty() ? SDL_WINDOW_RESIZABLE : SDL_WINDOW_HIDDEN));
    if (!win) { SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0); SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0); win = SDL_CreateWindow("RetroDepth Adventures", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 960, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE); }
    SDL_GLContext gl = SDL_GL_CreateContext(win);
    if (!gl || !gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) { std::fprintf(stderr, "no OpenGL 3.3: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetSwapInterval(test.empty());
    depthFolder(given && !test.empty() ? o.dataDir + "/saves" : o.saveRoot); loadLook(given ? o.dataDir : o.saveRoot); smoothEdges = smoothLook.load(); ScummHost host(o); App a{host}; a.r.init(); host.start();
    if (!test.empty()) { const int rc = given && std::getenv("RDS_DRAW") ? drawtest(a, test) : given && std::getenv("RDS_ADJUST") ? adjusttest(a, test) : given ? selftest(a, test) : menutest(a, win, test); std::fflush(stdout); std::_Exit(rc); }
    Gamepad pad;
    WindowKeyboard keyboard;
    bool look = false; float wheel = 0; Uint32 last = SDL_GetTicks();
    bool clickSources[2][2]{}; // [left/right][mouse/gamepad]
    auto click = [&](bool right, bool down, int x, int y, bool fromPad) {
        if (keyboard.click(host, right, down, x, y, fromPad)) return;
        auto &sources = clickSources[right];
        const bool held = sources[0] || sources[1];
        sources[fromPad] = down;
        if (held == (sources[0] || sources[1])) return;
        if (a.adjusting && a.in3d()) {
            if (!right) {
                const auto m = SDL_GetModState();
                if (down) a.press(x, y, m & KMOD_SHIFT ? Draw::Add : m & KMOD_CTRL ? Draw::Rub : Draw::New);
                else a.release(x, y);
            }
        } else if (a.fighting()) { if (down) a.punch(right); }
        else if (right && a.loom()) { if (down) a.use(); }
        else if (right && a.cur && a.cur->twice) { if (down) a.lookAt(); }
        else if (a.called && a.cur && a.cur->strip && a.cur->page == RoomSnapshot::Box) { if (down) a.choose(7); }
        else host.mouseButton(right, down);
    };
    while (host.running()) {
        int ww, wh; SDL_GetWindowSize(win, &ww, &wh); keyboard.layout(ww, wh); a.footer = keyboard.footer(); a.layout(ww, wh);
        a.update();
        for (SDL_Event e; SDL_PollEvent(&e);) switch (e.type) {
            case SDL_QUIT: host.quit(); break;
            case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: {
                const bool down = e.type == SDL_MOUSEBUTTONDOWN;
                if (e.button.button == SDL_BUTTON_MIDDLE) { look = down && !keyboard.keys.open; SDL_SetRelativeMouseMode(look ? SDL_TRUE : SDL_FALSE); }
                else if (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT)
                    click(e.button.button == SDL_BUTTON_RIGHT, down, e.button.x, e.button.y, false);
                break; }
            case SDL_MOUSEWHEEL: if (keyboard.keys.open) break; if (a.adjusting && a.in3d()) a.notches += e.wheel.y; else wheel += e.wheel.y; break;
            case SDL_MOUSEMOTION: if (keyboard.keys.open) break; if (a.adjusting && a.drawing && !look) a.aimed(e.motion.x, e.motion.y); if (look) { a.yaw -= e.motion.xrel * .003f; a.pitch = std::clamp(a.pitch - e.motion.yrel * .003f, -1.2f, 1.2f); } break;
            case SDL_TEXTINPUT: keyboard.text(host, e.text.text); break;
            case SDL_KEYDOWN: if (keyboard.key(host, e.key)) break;
                if (e.key.keysym.sym == SDLK_F3) { if (!e.key.repeat && !host.inMenu()) a.adjust(!a.adjusting); break; }
                if (a.adjusting && a.in3d()) { bool mine = true; switch (e.key.keysym.sym) { case SDLK_ESCAPE: if (a.drawing) { a.drawing = false; a.r.setGlow(depthGlow(a.scene, a.thing)); } else a.adjust(false); break; case SDLK_F4: if (!e.key.repeat) a.share(); break; case SDLK_BACKSPACE: a.undo(); break; case SDLK_DELETE: if (a.thing.ok && !a.drawing) { depthReset(a.thing); a.locked = false; a.tell(a.thing.move.kind == DepthMove::Cut ? "Cut-out taken away" : "As it was"); } break; case SDLK_PLUS: case SDLK_KP_PLUS: a.notches += 1; break; case SDLK_MINUS: case SDLK_KP_MINUS: a.notches -= 1; break; case SDLK_HOME: case SDLK_F2: case SDLK_F5: mine = false; break; default: break; } if (mine) break; }
                switch (e.key.keysym.sym) {
                case SDLK_HOME: a.home(); break;
                case SDLK_ESCAPE: host.key(Key::Escape); break;
                case SDLK_PERIOD: host.key(Key::Period); break;
                case SDLK_SPACE: host.key(Key::Space); break;
                case SDLK_RETURN: host.key(Key::Return); break;
                case SDLK_F5: host.key(Key::F5); break;
                case SDLK_F2: if (!e.key.repeat) toggleLook(); break;               // smooth pictures, or the original pixels
                case SDLK_F6: if (!e.key.repeat) toggleThings(); break;             // people and things solid, or flat cut-outs
                case SDLK_F9: host.key(Key::F9); break;                             // Loom: texts on and off
                default: if (const int k = e.key.keysym.sym; a.fighting() && ((k >= SDLK_1 && k <= SDLK_9) || (k >= SDLK_KP_1 && k <= SDLK_KP_9))) { if (!e.key.repeat) host.key(Key::Letter, (char)(k >= SDLK_KP_1 ? '1' + (k - SDLK_KP_1) : k)); break; }
                    if (e.key.keysym.sym >= SDLK_1 && e.key.keysym.sym <= SDLK_8 && !e.key.repeat) a.choose(e.key.keysym.sym - SDLK_1); } break;
        }
        const Uint32 now = SDL_GetTicks(); const float dt = std::min(.05f, (now - last) * .001f); last = now;
        pad.update(SDL_GetKeyboardFocus() == win);
        if (pad.pressed(SDL_CONTROLLER_BUTTON_LEFTSTICK)) keyboard.toggle();
        else if (keyboard.keys.open) {
            if (pad.pressed(SDL_CONTROLLER_BUTTON_Y)) keyboard.toggle();
        } else {
            if (pad.pressed(SDL_CONTROLLER_BUTTON_X)) host.key(Key::Period);
            if (pad.pressed(SDL_CONTROLLER_BUTTON_Y)) host.key(Key::Escape);
            if (pad.pressed(SDL_CONTROLLER_BUTTON_START)) host.key(Key::F5);
            if (pad.pressed(SDL_CONTROLLER_BUTTON_RIGHTSTICK)) a.home();
        }
        if (look && keyboard.keys.open) { look = false; SDL_SetRelativeMouseMode(SDL_FALSE); }
        const Uint8 *k = SDL_GetKeyboardState(nullptr); auto axis = [&](int plus, int minus) { return (float)(k[plus] - k[minus]); };
        int mx, my; SDL_GetMouseState(&mx, &my); const float roll = std::clamp(wheel, -1.f, 1.f) * std::min(1.f, std::fabs(wheel) * 4); wheel *= std::exp(-dt * 12); if (std::fabs(wheel) < .05f) wheel = 0;
        if (!look) pad.movePointer(win, ww, wh, mx, my, dt);
        if (!keyboard.keys.open) {
            a.steer(axis(SDL_SCANCODE_D, SDL_SCANCODE_A) + pad.panX(), axis(SDL_SCANCODE_W, SDL_SCANCODE_S) + pad.panY(),
                axis(SDL_SCANCODE_RIGHT, SDL_SCANCODE_LEFT) + pad.rightX, axis(SDL_SCANCODE_UP, SDL_SCANCODE_DOWN) - pad.rightY,
                std::clamp(axis(SDL_SCANCODE_E, SDL_SCANCODE_Q) + roll * 1.5f + pad.travel, -2.f, 2.f), mx, my, dt);
            a.pointer(); a.pressing(); a.stepping();
            // Every frame: the thing under the pointer changes when the head or the game moves.
            if (host.inMenu() && a.adjusting) a.adjust(false); if (a.adjusting) { a.aimed(mx, my); if (a.notches) { a.turn(a.notches); a.notches = 0; } }
            if (!look && !(a.adjusting && a.in3d())) { int gx, gy; static int lx = -1, ly = -1; if (a.box || !a.steps.empty()) lx = -1; if (a.mouse(mx, my, gx, gy) && !a.box && a.steps.empty() && (gx != lx || gy != ly) && !a.beside(gy)) { host.mouseMove(gx, gy); a.atX = lx = gx; a.atY = ly = gy; } }
        }
        if (pad.changed(SDL_CONTROLLER_BUTTON_A)) click(false, pad.down(SDL_CONTROLLER_BUTTON_A), mx, my, true);
        if (pad.changed(SDL_CONTROLLER_BUTTON_B)) click(true, pad.down(SDL_CONTROLLER_BUTTON_B), mx, my, true);
        if (!keyboard.keys.open) a.fly(!look && !a.adjusting && (clickSources[0][0] || clickSources[0][1]));
        a.voice(); a.draw(ww, wh);
        if (!keyboard.keys.open) a.hint(ww, wh);
        ScreenFrame frame;
        if (keyboard.refresh(frame, mx, my)) a.r.setPlate(frame, Renderer::Plate::Keyboard);
        const auto &b = keyboard.bounds();
        if (b.w > 0 && b.h > 0) {
            constexpr Mat4 id = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            const float quad[4][3] = {{-1, 1, 0}, {1, 1, 0}, {-1, -1, 0}, {1, -1, 0}};
            glViewport(b.x, wh - b.y - b.h, b.w, b.h);
            a.r.drawPlate(id, quad, Renderer::Plate::Keyboard);
        }
        SDL_GL_SwapWindow(win);
        if (room && a.cur) { host.jumpToRoom(room); room = 0; }
    }
    depthSave(); return host.exitCode();
}
