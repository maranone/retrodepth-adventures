// SPDX-License-Identifier: GPL-3.0-or-later
// Revolution's Virtual Theatre as Broken Sword uses it: room picture, scenery in front, characters, things carried, subjects to talk about.
//
// The picture of the room is whole, with everything in it. Up to three more layers repeat the scenery in front in blocks of 16 x 8 dots, each
// with a grid that says which block is where. Whoever has been drawn is covered by the blocks from the row of the feet upwards, as far as
// they go without a gap: the lowest row of a column of blocks is where the scenery stands. Some rooms have one more picture, wider than
// the room, that moves faster than it: pillars, leaves, a window frame right before the camera. (In the climb of room 54 it is the
// view far below instead.) A floor knows the size of people on it: scale = a * row + b, which is all it takes to know its slope.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "common/scummsys.h"
#include "common/system.h"
#include "common/config-manager.h"
#include "common/events.h"
#include "common/endian.h"
#include "graphics/paletteman.h"
#include "graphics/surface.h"
#include "engines/engine.h"
#include "sword1/animation.h"
#include "sword1/control.h"
#include "sword1/logic.h"
#include "sword1/menu.h"
#include "sword1/mouse.h"
#include "sword1/object.h"
#include "sword1/objectman.h"
#include "sword1/resman.h"
#include "sword1/router.h"
#include "sword1/screen.h"
#include "sword1/sword1.h"
#include "sword1/sworddefs.h"
#include "sword1/swordres.h"
#include "sword1/text.h"
#include "capture_sword1.h"
#include "capture_sci.h"
#ifdef USE_MPEG2
extern "C" unsigned int mpeg2_accel(unsigned int);
#endif
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>

namespace Sword1 {
enum { MENU_CLOSED, MENU_CLOSING, MENU_OPENING, MENU_OPEN };      // as in menu.cpp
extern void (*g_rdsSwordHook)(Screen *, int);
extern int g_rdsSwordStart;

struct RdsSwordCapture {
    using Bytes = std::vector<uint8_t>;
    static constexpr int kGone = 0xFD, kFirst = 128, kTop = 40;      // the engine counts from 128; the room is shown 40 rows down
    inline static Screen *sc = nullptr;
    inline static void (*tell)(rds::SwordEvent) = nullptr;
    inline static bool busy = false;
    static void hook(Screen *s, int part) {
        if (busy || !tell) return; busy = true; if (s) sc = s;
        tell(part == 0 ? rds::SwordEvent::Frame : part == 1 ? rds::SwordEvent::Film : part == 3 ? rds::SwordEvent::Page : part == 4 ? rds::SwordEvent::Fade : rds::SwordEvent::Back); busy = false;
    }
    static SwordEngine *vm() { return (SwordEngine *)g_engine; }
    static uint32 &var(int i) { return Logic::_scriptVars[i]; }
    static Object *obj(uint32 id) { return sc->_objMan->fetchObject(id); }

    // One piece as the engine draws it, in dots of the room; false if nothing of it is in the picture.
    static bool piece(uint32 id, const Object &c, rds::ActorSprite &a) {
        ResMan *rm = sc->_resMan; const bool text = c.o_type == TYPE_TEXT, small = c.o_status & STAT_SHRINK;
        FrameHeader *h = text ? sc->_textMan->giveSpriteData((uint8)c.o_target) : rm->fetchFrame(rm->openFetchRes(c.o_resource), c.o_frame); if (!h) return false;
        struct Close { ResMan *rm; uint32 res; bool on; ~Close() { if (on) rm->resClose(res); } } close{rm, (uint32)c.o_resource, !text};
        const int scale = small ? (c.o_scale_a * c.o_ycoord + c.o_scale_b) / 256 : 256; int w = rm->readUint16(&h->width), ht = rm->readUint16(&h->height);
        const int x = (int16)(c.o_anim_x + (int16)rm->readUint16(&h->offsetX) * scale / 256) - kFirst, y = (int16)(c.o_anim_y + (int16)rm->readUint16(&h->offsetY) * scale / 256) - kFirst;
        if (scale <= 0 || w <= 0 || ht <= 0) return false;
        static Bytes raw, shrunk; uint8 *p = (uint8 *)h + sizeof(FrameHeader); const uint32 size = rm->readUint32(&h->compSize);
        if (h->runTimeComp[3] == '7' || h->runTimeComp[3] == '0' || h->runTimeComp[1] == 'I') { raw.assign(std::max<std::size_t>(RLE_BUFFER_SIZE, (std::size_t)w * ht) + 256, 0); if (h->runTimeComp[3] == '7') sc->decompressRLE7(p, size, raw.data()); else if (h->runTimeComp[3] == '0') sc->decompressRLE0(p, size, raw.data()); else sc->decompressTony(p, size, raw.data()); p = raw.data(); }
        if (small) { shrunk.assign(std::max<std::size_t>(SHRINK_BUFFER_SIZE, (std::size_t)w * ht) + 256, 0); sc->fastShrink(p, w, ht, scale, shrunk.data()); p = shrunk.data(); w = scale * w / 256; ht = scale * ht / 256; }
        const int W = sc->_scrnSizeX, H = sc->_scrnSizeY, x0 = std::max(x, 0), y0 = std::max(y, 0), x1 = std::min(x + w, W), y1 = std::min(y + ht, H); if (x0 >= x1 || y0 >= y1) return false;
        a.id = (int)(id & 0x7FFFFFFF); a.costume = c.o_resource; a.room = var(SCREEN); a.bx = x0; a.by = y0; a.bw = x1 - x0; a.bh = y1 - y0; a.scaleX = a.scaleY = std::clamp(scale * 255 / 256, 1, 255); a.facing = c.o_dir;
        a.x = std::clamp(small ? c.o_anim_x - kFirst : x + w / 2, x0, x1); a.y = small ? std::clamp(c.o_anim_y - kFirst, y0 + 1, H + 60) : y + ht; a.layer = a.y;
        a.pixels.resize((std::size_t)a.bw * a.bh); a.alpha.resize(a.pixels.size()); bool any = false;
        for (int r = y0; r < y1; ++r) for (int q = x0; q < x1; ++q) if (const uint8 v = p[(std::size_t)(r - y) * w + q - x]) { const std::size_t i = (std::size_t)(r - y0) * a.bw + q - x0; a.pixels[i] = v; a.alpha[i] = 255; any = true; }
        return any;
    }

    // --- what stays the same in a room
    struct Fixed { uint32 room; const void *art; const void *front[2]; int at[2]; uint32 floor; Bytes clean, picture, known, over, low, far_, farPicture; std::vector<Bytes> masks; std::vector<int> stand; std::vector<rds::WalkBox> boxes; uint64_t hash; };
    inline static Fixed fx{};
    static void sheet(const uint8 *data, Bytes &px, Bytes &on, int &w, int &h) {      // a picture of its own, by rows: so many dots empty, so many full
        ResMan *rm = sc->_resMan; const auto *head = (const ParallaxHeader *)data; w = rm->getUint16(head->sizeX); h = rm->getUint16(head->sizeY); px.assign((std::size_t)w * h, 0); on.assign(px.size(), 0); const uint32 *rows = (const uint32 *)(data + sizeof(ParallaxHeader));
        for (int y = 0; y < h; ++y) { const uint8 *s = data + rm->readUint32(rows + y); int x = 0; for (int guard = 0; x < w && guard < 4096; ++guard) { x += *s++; if (x >= w) break; const int n = *s++; for (int k = 0; k < n && x + k < w; ++k) { px[(std::size_t)y * w + x + k] = s[k]; on[(std::size_t)y * w + x + k] = 1; } x += n; s += n; } }
    }
    static void build(bool checks) {
        const int W = sc->_scrnSizeX, H = sc->_scrnSizeY, gx = sc->_gridSizeX, gy = sc->_gridSizeY; const std::size_t n = (std::size_t)W * H; const auto &def = Screen::_roomDefTable[sc->_currentScreen]; const int room = sc->_currentScreen;
        fx.clean.assign(sc->_layerBlocks[0], sc->_layerBlocks[0] + n); fx.known.assign(n, 0); fx.low.assign(n, 0); fx.over.assign(n, 0); fx.far_.clear(); fx.farPicture.clear(); fx.masks.clear(); fx.stand.clear(); std::vector<bool> rows(gy + 1);
        fx.hash = 1469598103934665603ull; for (uint8 c : fx.clean) fx.hash = (fx.hash ^ c) * 1099511628211ull;
        const int gw = gx + 2 * (SCREEN_LEFT_EDGE / SCRNGRID_X);
        for (int l = def.totalLayers - 2; l >= 0; --l) for (int cx = 0; cx < gx; ++cx) { int foot = 0; for (int cy = gy - 1; cy >= 0; --cy) {
            const uint16 g = sc->_resMan->readUint16(sc->_layerGrid[l] + (cy + SCREEN_TOP_EDGE / SCRNGRID_Y) * gw + cx + SCREEN_LEFT_EDGE / SCRNGRID_X); if (!g) { foot = 0; continue; } if (!foot) foot = cy + 1; const uint8 *b = sc->_layerBlocks[l + 1] + (g - 1) * 128;
            for (int y = 0; y < SCRNGRID_Y; ++y) for (int x = 0; x < SCRNGRID_X; ++x) if (const uint8 v = b[y * SCRNGRID_X + x]) { const std::size_t i = (std::size_t)(cy * SCRNGRID_Y + y) * W + cx * SCRNGRID_X + x; fx.over[i] = v; if (foot > fx.low[i]) fx.low[i] = (uint8)std::min(foot, 254); rows[std::min(foot, 254)] = true; } } }
        // The pictures that move by themselves: laid where the camera stands (checks), else as they lie when it is in the middle of the room.
        Bytes front(n), frontOn(n); bool any = false;
        for (int k = 0; k < 2; ++k) if (sc->_parallax[k]) {
            Bytes px, on; int w, h; sheet(sc->_parallax[k], px, on, w, h); const int spareX = W - SCREEN_WIDTH, spareY = H - SCREEN_DEPTH, sx = checks ? (int)var(SCROLL_OFFSET_X) : spareX / 2, sy = checks ? (int)var(SCROLL_OFFSET_Y) : spareY / 2;
            const int dx = spareX ? (int)(sx * ((w - SCREEN_WIDTH) / (double)spareX)) - sx : 0, dy = spareY ? (int)(sy * ((h - SCREEN_DEPTH) / (double)spareY)) - sy : 0; const bool back = room == 54 && !k;
            if (back) { fx.far_.assign(n, 0); fx.farPicture.assign(n, 0); }
            for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const int X = x + dx, Y = y + dy; const std::size_t i = (std::size_t)y * W + x; const bool in = X >= 0 && Y >= 0 && X < w && Y < h && on[(std::size_t)Y * w + X]; if (back) { const int X2 = checks ? std::clamp(X, 0, w - 1) : x * w / W, Y2 = checks ? std::clamp(Y, 0, h - 1) : y * h / H;      /* as a whole it is smaller than the room */ const uint8 v = px[(std::size_t)Y2 * w + X2]; fx.far_[i] = fx.clean[i] ? 2 : 1; fx.farPicture[i] = v; if (!fx.clean[i]) fx.clean[i] = v; } else if (in) { front[i] = px[(std::size_t)Y * w + X]; frontOn[i] = 1; any = true; } }
        }
        fx.picture = fx.clean;
        for (int r = 1; r <= std::min(gy, 254); ++r) if (rows[r]) { Bytes m(n); for (std::size_t i = 0; i < n; ++i) m[i] = fx.low[i] >= r || (frontOn[i] != 0); fx.masks.push_back(std::move(m)); fx.stand.push_back(r * SCRNGRID_Y); }
        if (any) { for (std::size_t i = 0; i < n; ++i) if (frontOn[i]) { fx.picture[i] = front[i]; fx.known[i] = 1; } fx.masks.push_back(std::move(frontOn)); fx.stand.push_back(H + SCRNGRID_Y); }
    }
    // The floor somebody stands on: the ground that can be reached from its corners without crossing one of its lines.
    static void walk(const Object &floor) {
        fx.boxes.clear(); if (floor.o_type != TYPE_FLOOR || !floor.o_resource || sc->_currentScreen >= 80) return;      /* from 80 on: maps and close-ups */ ResMan *rm = sc->_resMan; const int W = sc->_scrnSizeX, H = sc->_scrnSizeY, D = 4, gw = W / D, gh = H / D; const uint8 *p = (const uint8 *)rm->openFetchRes(floor.o_resource) + sizeof(Header); const auto *head = (const WalkGridHeader *)p;
        const Object &hero = *obj(PLAYER); const bool own = floor.o_scale_a || floor.o_scale_b; const int32 a = own ? floor.o_scale_a : hero.o_scale_a, b = own ? floor.o_scale_b : hero.o_scale_b; const int bars = (int)rm->readUint32(&head->numBars), nodes = (int)rm->readUint32(&head->numNodes); p += sizeof(WalkGridHeader); Bytes g((std::size_t)gw * gh, 0);
        auto num = [&](const uint8 *q) { return (int)(int16)rm->readUint16(q) - kFirst; };
        if (bars > 0 && bars < 400 && nodes >= 0 && nodes < 400) {
            for (int i = 0; i < bars; ++i, p += 24) { const int x0 = num(p), y0 = num(p + 2), x1 = num(p + 4), y1 = num(p + 6), len = std::max({std::abs(x1 - x0), std::abs(y1 - y0), 1}); for (int k = 0; k <= len; ++k) { const int X = (x0 + (x1 - x0) * k / len), Y = (y0 + (y1 - y0) * k / len); if (X >= 0 && Y >= 0 && X / D < gw && Y / D < gh) g[(std::size_t)(Y / D) * gw + X / D] = 1; } }
            std::vector<int> todo; auto go = [&](int x, int y) { if (x < 0 || y < 0 || x >= gw || y >= gh) return; auto &c = g[(std::size_t)y * gw + x]; if (!c) { c = 2; todo.push_back(y * gw + x); } };
            for (int i = 0; i < nodes; ++i, p += 4) { const int X = num(p), Y = num(p + 2); if (X >= 0 && Y >= 0) go(X / D, Y / D); }
            while (!todo.empty()) { const int i = todo.back(); todo.pop_back(); const int x = i % gw, y = i / gw; go(x - 1, y); go(x + 1, y); go(x, y - 1); go(x, y + 1); }
        }
        rm->resClose(floor.o_resource); auto size = [&](int y) { return (a * (y + kFirst) + b) / 256; }; int most = 1; for (int y : {0, H - 1}) most = std::max(most, size(y)); const int step = 2;
        for (int x = 0; x < gw; x += step) { int from = -1; for (int y = 0; y <= gh; ++y) { const bool on = y < gh && g[(std::size_t)y * gw + x] == 2; if (on) { if (from < 0) from = y; continue; } if (from >= 0 && y - from >= 1) { rds::WalkBox q; const int y0 = from * D, y1 = std::min(H - 1, y * D - 1), X = x * D, X1 = std::min(W, X + step * D); q.ul = {X, y0}; q.ur = {X1, y0}; q.lr = {X1, y1}; q.ll = {X, y1}; const int s = std::clamp(size(y0) * 250 / most, 1, 250), t = std::clamp(size(y1) * 250 / most, 1, 250); q.scale = {s, s, t, t}; fx.boxes.push_back(q); } from = -1; } }
    }

    static std::shared_ptr<rds::RoomSnapshot> take(bool checks) {
        if (!sc || SwordEngine::isPsx() || !sc->_screenBuf || sc->_currentScreen >= TOTAL_ROOMS || !Screen::_roomDefTable[sc->_currentScreen].totalLayers) return nullptr; const int W = sc->_scrnSizeX, H = sc->_scrnSizeY; const std::size_t n = (std::size_t)W * H;
        const Object *hero = obj(PLAYER); const int ox = var(SCROLL_OFFSET_X), oy = var(SCROLL_OFFSET_Y);
        if (fx.room != sc->_currentScreen || fx.art != sc->_layerBlocks[0] || fx.front[0] != sc->_parallax[0] || fx.front[1] != sc->_parallax[1] || (checks && (sc->_parallax[0] || sc->_parallax[1]) && (fx.at[0] != ox || fx.at[1] != oy))) { if (fx.room != sc->_currentScreen) fx.floor = 0; fx.room = sc->_currentScreen; fx.art = sc->_layerBlocks[0]; fx.front[0] = sc->_parallax[0]; fx.front[1] = sc->_parallax[1]; fx.at[0] = ox; fx.at[1] = oy; build(checks); }
        if (!fx.floor) { const uint32 place = hero->o_place, sect = place / ITM_PER_SEC; if (sect == fx.room && (int)(place % ITM_PER_SEC) < (int)sc->_objMan->fetchNoObjects(sect) && obj(place)->o_type == TYPE_FLOOR) { fx.floor = place; walk(*obj(place)); } else { fx.boxes.clear(); if (sc->_objMan->sectionAlive(fx.room)) for (uint32 i = 0; i < sc->_objMan->fetchNoObjects(fx.room) && fx.boxes.empty(); ++i) if (const Object *f = obj(fx.room * ITM_PER_SEC + i); f->o_type == TYPE_FLOOR) walk(*f); } }
        auto out = std::make_shared<rds::RoomSnapshot>(); auto &s = *out; s.game = "sword1"; s.room = fx.room; s.w = W; s.h = H; s.viewW = std::min(W, SCREEN_WIDTH); s.viewH = SCREEN_FULL_DEPTH; s.camLeft = ox; s.viewTop = kTop - oy; s.pointer = true; s.act = rds::ActNone; s.roomHash = fx.hash;
        s.clean = fx.clean; s.picture = fx.picture; s.known = fx.known; s.masks = fx.masks; s.maskStand = fx.stand; s.boxes = fx.boxes; s.far_ = fx.far_; s.farPicture = fx.farPicture; g_system->getPaletteManager()->grabPalette(s.palette.data(), 0, 256);
        s.native.resize((std::size_t)s.viewW * H); for (int y = 0; y < H; ++y) std::copy_n(sc->_screenBuf + (std::size_t)y * W + ox, s.viewW, &s.native[(std::size_t)y * s.viewW]);
        if (H > SCREEN_DEPTH && sc->_parallax[0]) for (int y = 0; y < H; ++y) if (y < oy || y >= oy + SCREEN_DEPTH) std::copy_n(&fx.picture[(std::size_t)y * W + ox], s.viewW, &s.native[(std::size_t)y * s.viewW]);      // the engine only finishes what is seen
        s.text.assign((std::size_t)s.viewW * H, kGone); s.ego = PLAYER;
        auto add = [&](uint32 id, int kind) {      // 0 lies on the room, 1 sorted by the row of its feet, 2 over everything
            const Object &c = *obj(id); rds::ActorSprite a; if (!piece(id, c, a)) return;
            if (c.o_type == TYPE_TEXT) { for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) { const std::size_t i = (std::size_t)y * a.bw + x; const int X = x + a.bx - ox; if (a.alpha[i] && X >= 0 && X < s.viewW) s.text[(std::size_t)(y + a.by) * s.viewW + X] = a.pixels[i] == kGone ? 0xFC : a.pixels[i]; } return; }
            const int foot = std::min(H, (a.by + a.bh + SCRNGRID_Y - 1) / SCRNGRID_Y * SCRNGRID_Y); if (!(c.o_status & STAT_FORE)) for (std::size_t k = 0; k < s.maskStand.size(); ++k) if (s.maskStand[k] >= foot) { a.zplane = (int)k + 1; break; }
            if (kind == 0 && c.o_type != TYPE_MEGA && !(c.o_type == TYPE_NON_MEGA && a.bh > a.bw * 5 / 4) && c.o_type != TYPE_PLAYER && !(c.o_status & STAT_SHRINK)) a.box = -1; if (kind == 2) a.y = std::max(a.y, H - 1);
            if (c.o_logic == LOGIC_speech) s.talker = a.id; s.actors.push_back(std::move(a));
        };
        for (int i = 0; i < sc->_backLength; ++i) add(sc->_backList[i], 0); for (int i = 0; i < sc->_sortLength; ++i) add(sc->_sortList[i].id, 1); for (int i = 0; i < sc->_foreLength; ++i) add(sc->_foreList[i], 2);
        // Pieces of the wall: what a later one covers is gone.
        for (std::size_t j = 1; j < s.actors.size(); ++j) if (const auto &b = s.actors[j]; b.box < 0) for (std::size_t i = 0; i < j; ++i) if (auto &a = s.actors[i]; a.box < 0)
            for (int y = std::max(a.by, b.by); y < std::min(a.by + a.bh, b.by + b.bh); ++y) for (int x = std::max(a.bx, b.bx); x < std::min(a.bx + a.bw, b.bx + b.bw); ++x) if (b.alpha[(std::size_t)(y - b.by) * b.bw + x - b.bx]) a.alpha[(std::size_t)(y - a.by) * a.bw + x - a.bx] = 0;
        s.inputOn = var(MOUSE_STATUS) & 1; bars(s); things(s);
        if (rds::UiPiece p; rds::gamePointer(p)) { s.cursor = std::move(p); s.label = !var(OBJECT_HELD) || s.asking; }
        return out;
    }
    // The things carried lie along the upper edge, the subjects to talk about along the lower one. Both are there only while they are needed.
    static void bars(rds::RoomSnapshot &s) {
        Menu &m = *vm()->_menu; const bool talk = m._subjectBarStatus == MENU_OPEN || m._subjectBarStatus == MENU_OPENING, open = m._objectBarStatus == MENU_OPEN || m._objectBarStatus == MENU_OPENING; const Graphics::Surface *seen = g_system->lockScreen();
        auto lay = [&](int k, int y, int id) { rds::UiPiece p; p.id = id; p.x = k * 40; p.y = y; p.w = p.h = 40; p.pixels.resize(1600); p.alpha.assign(1600, 255); for (int r = 0; r < 40; ++r) std::copy_n((const uint8 *)seen->getBasePtr(p.x, y + r), 40, &p.pixels[(std::size_t)r * 40]); s.verbs.push_back({p.id, p.x, p.y, p.w, p.h, true}); s.ui.push_back(std::move(p)); };
        if (open) for (int k = 0; k < 16; ++k) if (m._objects[k]) { lay(k, 0, 100 + k); if (talk) s.ui.back().y = s.verbs.back().y = rds::kTalkY; }      /* while talking right above the subjects; the host takes clicks there to the upper edge */ if (talk) for (int k = 0; k < 16; ++k) if (m._subjects[k]) lay(k, 440, 200 + k);
        g_system->unlockScreen(); s.asking = talk; if (talk) s.inputOn = m._subjectBarStatus == MENU_OPEN && obj(PLAYER)->o_logic == LOGIC_choose; s.shut = {320, 240}; s.shutEdge = true; s.strip = kTop; s.page = talk ? rds::RoomSnapshot::Answers : open && !s.ui.empty() ? rds::RoomSnapshot::Box : rds::RoomSnapshot::NoPage; if (!talk) s.verbs.clear();
        const auto mouse = g_system->getEventManager()->getMousePos(); if (s.page == rds::RoomSnapshot::Box && var(OBJECT_HELD) && mouse.y >= s.strip) { s.page = rds::RoomSnapshot::NoPage; s.ui.clear(); }
        bool any = false; for (int i = 0; i < TOTAL_pockets; ++i) any |= var(POCKET_1 + i) != 0; if (s.inputOn && !s.page && any && !var(TOP_MENU_DISABLED)) s.bar.push_back(bagButton());
    }
    static rds::UiPiece bagButton() {      // the game has no picture for it, its bar only opens at the upper edge
        static const char *art[] = {"....######....", "...##....##...", "...#......#...", ".############.", "##oooooooooo##", "#oooooooooooo#", "#oooooooooooo#", "#ooooo##ooooo#", "######oo######", "#ooooo##ooooo#", "#oooooooooooo#", "#oooooooooooo#", "##oooooooooo##", ".############."};
        rds::UiPiece p; p.id = rds::ActBox; p.w = p.h = 28; for (int y = 0; y < 28; ++y) for (int x = 0; x < 28; ++x) { const char c = art[y / 2][x / 2]; p.pixels.push_back(c == '#' ? 193 : 200); p.alpha.push_back(c == '.' ? 0 : 255); } return p;
    }
    // What the pointer can be on. The floor has no effect of its own but walking.
    static void things(rds::RoomSnapshot &s) {
        if (s.page) return; Mouse &m = *vm()->_mouse; const uint32 on = var(SPECIAL_ITEM);
        for (int i = 0; i < m._numObjs; ++i) {
            const Object &c = *m._objList[i].compact; const int id = m._objList[i].id & 0x7FFFFFFF; if (c.o_type == TYPE_FLOOR || c.o_type == TYPE_TEXT || !c.o_mouse_click) continue;
            const int x0 = std::clamp((int)c.o_mouse_x1 - kFirst, 0, s.w), y0 = std::clamp((int)c.o_mouse_y1 - kFirst, 0, s.h), x1 = std::clamp((int)c.o_mouse_x2 + 1 - kFirst, 0, s.w), y1 = std::clamp((int)c.o_mouse_y2 + 1 - kFirst, 0, s.h); if (x1 - x0 < 3 || y1 - y0 < 3 || (long)(x1 - x0) * (y1 - y0) > 640L * 400 / 3) continue;
            const bool person = c.o_type == TYPE_MEGA || (c.o_status & (STAT_SORT | STAT_FORE | STAT_BACK)); bool drawn = false; if (person) for (auto &a : s.actors) drawn |= a.id == id && a.box != -1;
            if (s.inputOn && (int)(on & 0x7FFFFFFF) == id && on) (drawn ? s.onActor : s.onObject) = id;
            rds::RoomObject o; o.id = id; o.x = x0; o.y = y0; o.w = x1 - x0; o.h = y1 - y0; o.usable = true; s.objects.push_back(std::move(o));
        }
    }
    static bool choose(int act) { if (act != rds::ActBox || !sc || !(var(MOUSE_STATUS) & 1) || var(TOP_MENU_DISABLED)) return false; rds::hostMouse(320, 2, 0); return true; }

    inline static int putX = -1, putY = 0;
    static void vars() {
        const Object *h = obj(PLAYER); const auto &def = Screen::_roomDefTable[sc->_currentScreen];
        if (fx.floor || !fx.boxes.empty()) { const Object &f = *obj(fx.floor ? fx.floor : (uint32)h->o_place); ResMan *rm = sc->_resMan; if (f.o_type == TYPE_FLOOR && f.o_resource) { const auto *q = (const WalkGridHeader *)((const uint8 *)rm->openFetchRes(f.o_resource) + sizeof(Header)); printf("SWORD floor scale %d %d bars %d nodes %d\n", f.o_scale_a, f.o_scale_b, (int)rm->readUint32(&q->numBars), (int)rm->readUint32(&q->numNodes)); rm->resClose(f.o_resource); } }
        printf("SWORD screen %d %dx%d layers %d scroll %d,%d flag %d mouse %d held %d hero %d,%d dir %d place %x floor %x boxes %d planes", sc->_currentScreen, sc->_scrnSizeX, sc->_scrnSizeY, def.totalLayers, var(SCROLL_OFFSET_X), var(SCROLL_OFFSET_Y), var(SCROLL_FLAG), var(MOUSE_STATUS), var(OBJECT_HELD), h->o_xcoord - kFirst, h->o_ycoord - kFirst, h->o_dir, h->o_place, fx.floor, (int)fx.boxes.size()); for (int r : fx.stand) printf(" %d", r); printf("\n");
        auto list = [&](const char *t, uint32 id) { const Object &c = *obj(id); rds::ActorSprite a; const bool on = piece(id, c, a); printf("  %s %x type %d status %x logic %d at %d,%d %dx%d res %x frame %d scale %d %d%s\n", t, id, c.o_type, c.o_status, c.o_logic, a.bx, a.by, a.bw, a.bh, c.o_resource, c.o_frame, c.o_scale_a, c.o_scale_b, on ? "" : " (nothing)"); };
        for (int i = 0; i < sc->_backLength; ++i) list("back", sc->_backList[i]); for (int i = 0; i < sc->_sortLength; ++i) list("sort", sc->_sortList[i].id); for (int i = 0; i < sc->_foreLength; ++i) list("fore", sc->_foreList[i]);
        Mouse &m = *vm()->_mouse; for (int i = 0; i < m._numObjs; ++i) { const Object &c = *m._objList[i].compact; printf("  mouse %x type %d prio %d at %d,%d - %d,%d on %x click %x\n", m._objList[i].id, c.o_type, c.o_priority, c.o_mouse_x1 - kFirst, c.o_mouse_y1 - kFirst, c.o_mouse_x2 - kFirst, c.o_mouse_y2 - kFirst, c.o_mouse_on, c.o_mouse_click); } fflush(stdout);
    }
    static void place(int x, int y) { if (Object *c = sc ? obj(PLAYER) : nullptr) { vm()->_logic->fnStandAt(c, PLAYER, x + kFirst, y + kFirst, c->o_dir & 7, STAND, 0, 0); } }

    // Tools: into any room, by the makers' own starts; a room without one is entered from another, on the first floor it has.
    inline static int want = 0, stage = 0, wait = 0;
    static bool starts(int r) { return r > 0 && r <= 75 && Logic::_startData[r]; }
    static void go(int room) { want = room; stage = 0; wait = 0; }
    static void going() {
        static int die = getenv("RDS_DIE") ? atoi(getenv("RDS_DIE")) : 0; if (die && !want && !--die) { SwordEngine::_systemVars.saveGameFlag = SGF_SAVE; SwordEngine::_systemVars.snrStatus = SNR_MAINPANEL; SwordEngine::_systemVars.controlPanelMode = CP_DEATHSCREEN; }      // the panel after a death, after so many frames
        if (!want) return; ++wait;
        if (stage == 0) { g_rdsSwordStart = starts(want) ? want : 1; SwordEngine::_systemVars.saveGameFlag = SGF_RESTART; stage = 1; wait = 0; return; }
        if (stage == 1 && starts(want)) { if ((int)sc->_currentScreen == want || wait > 60) want = 0; return; }
        if (stage == 1 && wait > 6) {
            const int r = want; Logic &l = *vm()->_logic; Object *h = obj(PLAYER); if (!sc->_objMan->sectionAlive(r)) l.fnEnterSection(h, PLAYER, r, 0, 0, 0, 0, 0);
            var(NEW_SCREEN) = r; var(CHANGE_X) = kFirst + 320; var(CHANGE_Y) = kFirst + 340; var(CHANGE_DIR) = 4; var(CHANGE_STANCE) = STAND; for (uint32 i = 0; i < sc->_objMan->fetchNoObjects(r); ++i) if (obj(r * ITM_PER_SEC + i)->o_type == TYPE_FLOOR) { const uint32 id = r * ITM_PER_SEC + i; var(CHANGE_PLACE) = id; const Object &f = *obj(id); if (f.o_resource) { ResMan *rm = sc->_resMan; const uint8 *p = (const uint8 *)rm->openFetchRes(f.o_resource) + sizeof(Header); const auto *q = (const WalkGridHeader *)p; const int bars = rm->readUint32(&q->numBars), nodes = rm->readUint32(&q->numNodes); if (nodes > 0 && nodes < 400 && bars < 400) { p += sizeof(WalkGridHeader) + bars * 24; for (int k = 0; k < nodes; ++k, p += 4) { const int y = rm->readUint16(p + 2), big = (f.o_scale_a * y + f.o_scale_b) / 256; if (big < 30 || big > 330) continue; var(CHANGE_X) = rm->readUint16(p); var(CHANGE_Y) = y; break; } } rm->resClose(f.o_resource); } break; }      /* one of the floor's corners: elsewhere he may be larger than the engine has room for */ stage = 2; wait = 0; return;
        }
        if (stage == 2 && ((int)sc->_currentScreen == want || wait > 60)) want = 0;
    }
};
} // namespace Sword1

namespace rds {
void hostEvent(const Common::Event &e);      // host.cpp
using SwCap = Sword1::RdsSwordCapture;
void swordStart(void (*what)(SwordEvent)) {
#ifdef USE_MPEG2
    if (what) mpeg2_accel(0);      // the first call counts: its SSE2 code crashes in 64 bit Windows programs, and the plain one is fast enough
#endif
    SwCap::sc = nullptr; SwCap::want = 0; SwCap::putX = -1; SwCap::fx = SwCap::Fixed{}; SwCap::tell = what; Sword1::g_rdsSwordStart = 0; Sword1::g_rdsSwordHook = what ? SwCap::hook : nullptr; }
std::shared_ptr<RoomSnapshot> swordCapture(bool checks) { return SwCap::take(checks); }
bool swordRuns() { return g_engine && Common::String(ConfMan.get("engineid")) == "sword1"; }
bool swordChooseAct(int a) { return SwCap::choose(a); }
void swordKey() { Common::Event e; e.kbd = Common::KeyState(Common::KEYCODE_ESCAPE, Common::ASCII_ESCAPE); e.type = Common::EVENT_KEYDOWN; hostEvent(e); e.type = Common::EVENT_KEYUP; hostEvent(e); }
void swordJump(int room) { SwCap::go(room); }
bool swordWaits() { const bool was = SwCap::want != 0; SwCap::going(); if (was && !SwCap::want && getenv("RDS_GIVE")) for (int i = 0; i < atoi(getenv("RDS_GIVE")); ++i) SwCap::var(Sword1::POCKET_1 + i * 3) = 1; return SwCap::want != 0; }
void swordPlace(int x, int y) { SwCap::place(x, y); }
void swordVars() { if (SwCap::sc) SwCap::vars(); }
void swordSave(int slot) { if (g_engine) g_engine->saveGameState(slot, "rds"); }
}
