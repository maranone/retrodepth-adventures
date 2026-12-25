// SPDX-License-Identifier: GPL-3.0-or-later
// Revolution's Virtual Theatre, first version (Beneath a Steel Sky): room picture, scenery in front, characters, things carried, answers.
//
// Layer 0 is the empty room in blocks of 16 x 8 dots. Layers 1 to 3 hold the scenery in front, each with a grid that says which block is
// where. A figure is hidden by the blocks from the row of its feet upwards, as far as they go without a gap: so a column of blocks hides
// whoever stands on or above its lowest row. That row is where the scenery stands.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "common/scummsys.h"
#include "common/system.h"
#include "common/events.h"
#include "common/endian.h"
#include "graphics/paletteman.h"
#include "engines/engine.h"
#include "sky/compact.h"
#include "sky/control.h"
#include "sky/disk.h"
#include "sky/logic.h"
#include "sky/mouse.h"
#include "sky/screen.h"
#include "sky/sky.h"
#include "sky/skydefs.h"
#include "sky/struc.h"
#include "sky/text.h"
#include "capture_sky.h"
#include "capture_sci.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Sky {
extern void (*g_rdsSkyHook)(Screen *, int);

struct RdsSkyCapture {
    using Bytes = std::vector<uint8_t>;
    static constexpr int W = 320, H = 192, kGone = 0xFD;
    inline static Screen *sc = nullptr;
    inline static void (*tell)() = nullptr;
    inline static bool busy = false, film = false;
    inline static int jump = -1;
    static void hook(Screen *s, int part) { if (busy) return; sc = s; if (part) film = part == 1; busy = true; if (tell) tell(); busy = false; if (putX >= 0 && !part) { place(putX, putY); putX = -1; } }
    inline static int putX = -1, putY = 0;      // tools: where the hero is put after this picture, so that no picture is caught half way
    static SkyEngine *vm() { return (SkyEngine *)g_engine; }
    static uint32 &var(int i) { return Logic::_scriptVariables[i]; }
    static Compact *cpt(int id) { return sc->_skyCompact->fetchCpt((uint16)id); }
    static bool flag(uint32 f) { return SkyEngine::_systemVars->systemFlags & f; }

    // One piece as the engine draws it; false if nothing of it is in the picture.
    static bool piece(int id, const Compact &c, rds::ActorSprite &a) {
        const uint8 *d = (const uint8 *)SkyEngine::fetchItem(c.frame >> 6); if (!d) return false; const DataFileHeader &h = *(const DataFileHeader *)d;
        const int x = c.xcood + h.s_offset_x - TOP_LEFT_X, y = c.ycood + h.s_offset_y - TOP_LEFT_Y; const uint8 *p = d + (c.frame & 0x3F) * h.s_sp_size + sizeof(DataFileHeader);
        const int x0 = std::max(x, 0), y0 = std::max(y, 0), y1 = std::min(y + h.s_height, H); int x1 = std::min(x + h.s_width, W); if (x + h.s_width > W) --x1;      // the engine leaves the last column out
        if (x0 >= x1 || y0 >= y1 || h.s_height > 400) return false;
        a.id = id; a.costume = c.frame >> 6; a.room = var(SCREEN); a.bx = x0; a.by = y0; a.bw = x1 - x0; a.bh = y1 - y0; a.x = std::clamp(c.xcood - TOP_LEFT_X, x0, x1); a.y = y + h.s_height; a.layer = c.ycood + h.s_offset_y + h.s_height; a.pixels.resize((std::size_t)a.bw * a.bh); a.alpha.resize(a.pixels.size());
        bool any = false; for (int r = y0; r < y1; ++r) for (int q = x0; q < x1; ++q) { const uint8 v = p[(r - y) * h.s_width + q - x]; if (!v) continue; const std::size_t i = (std::size_t)(r - y0) * a.bw + q - x0; a.pixels[i] = v; a.alpha[i] = 255; any = true; }
        return any;
    }
    // The pieces of the frame in the order they are drawn. kind: 0 lies on the room, 1 sorted by the row of its feet, 2 over everything.
    struct Drawn { int id; Compact *c; int kind; rds::ActorSprite a; };
    static std::vector<Drawn> pieces() {
        std::vector<std::vector<int>> lists; const int screen = var(SCREEN);
        for (int n = DRAW_LIST_NO; var(n); ++n) { std::vector<int> l; const uint16 *p = (const uint16 *)cpt(var(n)); for (int guard = 0; *p && guard < 900; ++guard) { if (*p == 0xFFFF) { p = (const uint16 *)cpt(p[1]); continue; } l.push_back(*p++); } lists.push_back(std::move(l)); }
        std::vector<Drawn> out;
        auto add = [&](int bit, int kind) { for (auto &l : lists) { std::vector<Drawn> v; for (int id : l) { Compact *c = cpt(id); if (!c || !(c->status & bit) || c->screen != screen) continue; Drawn d{id, c, kind, {}}; if (piece(id, *c, d.a)) v.push_back(std::move(d)); } if (kind == 1) for (std::size_t i = 0; i + 1 < v.size(); ++i) for (std::size_t j = i + 1; j < v.size(); ++j) if (v[i].a.layer > v[j].a.layer) std::swap(v[i], v[j]);      /* the engine's own way, for the order of two in one row */ for (auto &d : v) out.push_back(std::move(d)); } };
        add(ST_BACKGROUND, 0); add(ST_SORT, 1); add(ST_FOREGROUND, 2); return out;
    }
    // Somebody standing about, drawn with the wall because the hero never goes behind them: the frames of all who walk have one size.
    static bool person(const Compact &c) { const auto *h = (const DataFileHeader *)SkyEngine::fetchItem(c.frame >> 6); return h && h->s_width == 32 && h->s_height == 56; }
    static bool isText(int id) { return id >= FIRST_TEXT_COMPACT && id < FIRST_TEXT_COMPACT + 11; }
    static bool isBag(int id) { if (!var(MENU)) return false; if (id >= 46 && id <= 62) return true; for (uint32 o : vm()->_skyLogic->_objectList) if (o && (int)o == id) return true; return false; }

    static std::shared_ptr<rds::RoomSnapshot> take(const rds::RoomSnapshot *prev) {
        if (film || !sc || !var(LAYER_0_ID) || sc->sequenceRunning() || !sc->_currentScreen || var(SCREEN) >= 100) return nullptr;      /* from 100 on: blackness between two rooms, and "restart?" */ const uint8 *l0 = (const uint8 *)SkyEngine::fetchItem(var(LAYER_0_ID)); if (!l0) return nullptr;
        auto out = std::make_shared<rds::RoomSnapshot>(); auto &s = *out; const std::size_t n = (std::size_t)W * H;
        s.game = "sky"; s.room = var(SCREEN); if (!s.room) s.room = 200; s.where = s.room; s.w = W; s.h = H; s.viewW = W; s.viewH = H; s.pointer = true; s.act = rds::ActNone;
        auto block = [&](const uint8 *from, int cx, int cy, auto &&f) { for (int y = 0; y < GRID_H; ++y) for (int x = 0; x < GRID_W; ++x) f((std::size_t)(cy * GRID_H + y) * W + cx * GRID_W + x, from[y * GRID_W + x]); };
        s.clean.resize(n); for (int cy = 0; cy < GRID_Y; ++cy) for (int cx = 0; cx < GRID_X; ++cx) block(l0 + (cy * GRID_X + cx) * GRID_W * GRID_H, cx, cy, [&](std::size_t i, uint8 v) { s.clean[i] = v; });
        s.picture = s.clean; s.native.assign(sc->_currentScreen, sc->_currentScreen + n); g_system->getPaletteManager()->grabPalette(s.palette.data(), 0, 256);
        // Scenery in front: for every dot the lowest row of its column of blocks, plus one.
        static Bytes low, over; low.assign(n, 0); over.assign(n, 0); bool rows[GRID_Y + 1] = {};
        for (int l = 0; l < 3; ++l) {
            const uint8 *data = (const uint8 *)(var(LAYER_1_ID + l) ? SkyEngine::fetchItem(var(LAYER_1_ID + l)) : nullptr); const uint16 *grid = (const uint16 *)(var(GRID_1_ID + l) ? SkyEngine::fetchItem(var(GRID_1_ID + l)) : nullptr); if (!data || !grid) continue;
            for (int cx = 0; cx < GRID_X; ++cx) { int foot = 0; for (int cy = GRID_Y - 1; cy >= 0; --cy) { const uint16 g = FROM_LE_16(grid[cy * GRID_X + cx]); if (!g) { foot = 0; continue; } if (!foot) foot = cy + 1; if (g & 0x8000) continue; block(data + (g - 1) * GRID_W * GRID_H, cx, cy, [&](std::size_t i, uint8 v) { if (v) { over[i] = v; if (foot > low[i]) low[i] = (uint8)foot; rows[foot] = true; } }); } }
        }
        std::vector<int> feet; for (int r = 1; r <= GRID_Y; ++r) if (rows[r]) { feet.push_back(r); Bytes m(n); for (std::size_t i = 0; i < n; ++i) m[i] = low[i] >= r; s.masks.push_back(std::move(m)); s.maskStand.push_back(r * GRID_H); }

        const bool choosing = flag(SF_CHOOSING); Bytes known(s.clean); s.text.assign(n, kGone); rds::UiPiece label; const auto mouse = g_system->getEventManager()->getMousePos();
        if (choosing) lines();
        for (auto &d : pieces()) {
            auto &a = d.a; const bool text = isText(d.id), bag = !text && isBag(d.id), choice = text && choosing && (d.c->status & ST_MOUSE), name = text && !choice && d.c->logic == L_CURSOR;
            const int foot = ((a.by + a.bh + GRID_H - 1) >> GRID_H_SHIFT); a.zplane = 0; if (d.kind != 2 && !(d.kind == 1 && (d.c->status & ST_NO_VMASK))) for (std::size_t k = 0; k < feet.size(); ++k) if (feet[k] >= foot) { a.zplane = (int)k + 1; break; }
            const Bytes *mask = a.zplane ? &s.masks[a.zplane - 1] : nullptr;
            for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) { const std::size_t i = (std::size_t)y * a.bw + x, k = (std::size_t)(y + a.by) * W + x + a.bx; if (mask && (*mask)[k]) known[k] = over[k]; else if (a.alpha[i]) { if (name) s.native[k] = known[k]; else known[k] = a.pixels[i]; } }
            if (choice || bag || name) {
                rds::UiPiece p; p.id = d.id; p.x = a.bx; p.y = a.by; p.w = a.bw; p.h = a.bh; p.pixels = std::move(a.pixels); p.alpha = std::move(a.alpha);
                if (name) { label = std::move(p); continue; } if (choice) { s.verbs.push_back({p.id, p.x, p.y, p.w, p.h, true}); for (auto &v : p.alpha) v = 255; } s.ui.push_back(std::move(p)); continue;
            }
            if (text) { for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) { const std::size_t i = (std::size_t)y * a.bw + x; if (a.alpha[i]) s.text[(std::size_t)(y + a.by) * W + x + a.bx] = a.pixels[i] == kGone ? 0xFC : a.pixels[i]; } continue; }
            if (d.kind == 0 && !person(*d.c)) a.box = -1; a.scaleX = a.scaleY = 255; if (d.c->logic == L_TALK) s.talker = d.id; s.actors.push_back(std::move(a));
        }
        // Pieces of the wall: what a later one covers is gone.
        for (std::size_t j = 1; j < s.actors.size(); ++j) if (const auto &b = s.actors[j]; b.box < 0) for (std::size_t i = 0; i < j; ++i) if (auto &a = s.actors[i]; a.box < 0)
            for (int y = std::max(a.by, b.by); y < std::min(a.by + a.bh, b.by + b.bh); ++y) for (int x = std::max(a.bx, b.bx); x < std::min(a.bx + a.bw, b.bx + b.bw); ++x) if (b.alpha[(std::size_t)(y - b.by) * b.bw + x - b.bx]) a.alpha[(std::size_t)(y - a.by) * a.bw + x - a.bx] = 0;
        for (int i = 0; i < (int)n; ++i) if (known[i] != s.native[i]) { if (s.text[i] == kGone) ++wrong; }
        s.ego = ID_FOSTER; s.asking = choosing; s.inputOn = !var(MOUSE_STOP) && (var(MOUSE_STATUS) & 6) == 6;
        s.page = choosing ? rds::RoomSnapshot::Answers : var(MENU) && !s.ui.empty() ? rds::RoomSnapshot::Box : rds::RoomSnapshot::NoPage; s.shut = {160, 110}; s.shutEdge = true; s.strip = 24;
        if (s.page == rds::RoomSnapshot::Box && var(OBJECT_HELD) && mouse.y >= s.strip) { s.page = rds::RoomSnapshot::NoPage; s.ui.clear(); }      // the game leaves its strip there while a thing is carried through the room
        if (s.inputOn && !s.page) s.bar.push_back(bagButton());
        things(s, mouse.x, mouse.y);
        // The pointer, with the thing in the hand and the name of what it is on.
        if (rds::UiPiece p; !choosing && (label.w || var(OBJECT_HELD)) && rds::gamePointer(p)) { if (label.w) { label.x -= mouse.x; label.y -= mouse.y; join(p, label); } s.cursor = std::move(p); s.label = !var(OBJECT_HELD); }
        uint64 x = 1469598103934665603ull; for (byte c : s.clean) x = (x ^ c) * 1099511628211ull; s.roomHash = x; return out;
    }
    inline static int wrong = 0;
    // Two pictures in one: p.x, p.y is its hot spot; q.x, q.y the place of the other seen from there.
    static void join(rds::UiPiece &p, const rds::UiPiece &q) {
        const int x0 = std::min(-p.x, q.x), y0 = std::min(-p.y, q.y), x1 = std::max(p.w - p.x, q.x + q.w), y1 = std::max(p.h - p.y, q.y + q.h); rds::UiPiece r; r.id = p.id; r.x = -x0; r.y = -y0; r.w = x1 - x0; r.h = y1 - y0; r.pixels.assign((std::size_t)r.w * r.h, 0); r.alpha.assign(r.pixels.size(), 0);
        auto lay = [&](const rds::UiPiece &o, int ox, int oy) { for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x) if (const std::size_t i = (std::size_t)y * o.w + x; o.alpha[i]) { const std::size_t k = (std::size_t)(y + oy - y0) * r.w + x + ox - x0; r.pixels[k] = o.pixels[i]; r.alpha[k] = 255; } };
        lay(p, -p.x, -p.y); lay(q, q.x, q.y); p = std::move(r);
    }
    // A bag for the button of the things carried: the game has no picture for it, its bar only opens at the upper edge.
    static rds::UiPiece bagButton() {
        static const char *art[] = {"....######....", "...##....##...", "...#......#...", ".############.", "##oooooooooo##", "#oooooooooooo#", "#oooooooooooo#", "#ooooo##ooooo#", "######oo######", "#ooooo##ooooo#", "#oooooooooooo#", "#oooooooooooo#", "##oooooooooo##", ".############."};
        rds::UiPiece p; p.id = rds::ActBox; p.w = 14; p.h = 14; for (auto *l : art) for (int x = 0; x < 14; ++x) { p.pixels.push_back(l[x] == '#' ? 247 : 249); p.alpha.push_back(l[x] == '.' ? 0 : 255); } return p;
    }
    // The answers begin at the upper edge, over the room. They are moved down to the lower edge, once, where the player's panel is.
    static void lines() {
        int top = 999, end = 0; for (int id = FIRST_TEXT_COMPACT; id < FIRST_TEXT_COMPACT + 11; ++id) if (Compact *c = cpt(id); (c->status & ST_MOUSE) && c->screen == var(SCREEN)) if (auto *h = (const DataFileHeader *)SkyEngine::fetchItem(c->flag)) { top = std::min<int>(top, c->ycood); end = std::max<int>(end, c->ycood + h->s_height); }
        if (top != TOP_LEFT_Y || end >= TOP_LEFT_Y + H) return; for (int id = FIRST_TEXT_COMPACT; id < FIRST_TEXT_COMPACT + 11; ++id) if (Compact *c = cpt(id); (c->status & ST_MOUSE) && c->screen == var(SCREEN)) c->ycood += TOP_LEFT_Y + H - end; sc->forceRefresh();
    }
    // What the pointer can be on. The floor and the like have no name and no effect of their own.
    static void things(rds::RoomSnapshot &s, int mx, int my) {
        if (s.page) return; const uint16 *p = (const uint16 *)cpt(var(MOUSE_LIST_NO)); bool found = false;
        for (int guard = 0; p && *p && guard < 900; ++guard) {
            if (*p == 0xFFFF) { p = (const uint16 *)cpt(p[1]); continue; } const int id = *p++; const Compact *c = cpt(id); if (!c || c->screen != var(SCREEN) || !(c->status & ST_MOUSE) || isText(id) || isBag(id)) continue;
            const int x0 = std::clamp(c->xcood + c->mouseRelX - TOP_LEFT_X, 0, W), y0 = std::clamp(c->ycood + c->mouseRelY - TOP_LEFT_Y, 0, H), x1 = std::clamp(c->xcood + c->mouseRelX + c->mouseSizeX + 1 - TOP_LEFT_X, 0, W), y1 = std::clamp(c->ycood + c->mouseRelY + c->mouseSizeY + 1 - TOP_LEFT_Y, 0, H); if (x1 - x0 < 2 || y1 - y0 < 3) continue;
            const bool on = mx >= x0 && mx < x1 && my >= y0 && my < y1 && !found; found |= on; if (!c->mouseClick || !c->cursorText || (x1 - x0) * (y1 - y0) > W * H / 3) continue;
            rds::RoomObject o; o.id = id; o.x = x0; o.y = y0; o.w = x1 - x0; o.h = y1 - y0; o.usable = true; if (on && s.inputOn) s.onObject = id; s.objects.push_back(std::move(o));
        }
    }
    static bool choose(int act) { if (act != rds::ActBox || !sc || var(MOUSE_STOP) || (var(MOUSE_STATUS) & 6) != 6) return false; rds::hostMouse(160, 1, 0); return true; }
    static void vars() {
        printf("SKY screen %d section %d layers %d %d %d %d grids %d %d %d menu %d held %d stop %d status %d unexplained %d\n", var(SCREEN), var(CUR_SECTION), var(41), var(42), var(43), var(44), var(45), var(46), var(47), var(MENU), var(OBJECT_HELD), var(MOUSE_STOP), var(MOUSE_STATUS), wrong); wrong = 0; { const Compact *h = cpt(ID_FOSTER), *p = cpt(h->place); printf("SKY hero at %d,%d place %d in screen %d getTo %d\n", h->xcood, h->ycood, h->place, p ? p->screen : -1, p ? p->getToTableId : -1); }
        for (auto &d : pieces()) printf("  piece %d kind %d status %x logic %d at %d,%d %dx%d frame %x\n", d.id, d.kind, d.c->status, d.c->logic, d.a.bx, d.a.by, d.a.bw, d.a.bh, d.c->frame);
        const uint16 *p = (const uint16 *)cpt(var(MOUSE_LIST_NO)); for (int g = 0; p && *p && g < 900; ++g) { if (*p == 0xFFFF) { p = (const uint16 *)cpt(p[1]); continue; } const int id = *p++; const Compact *c = cpt(id); if (c->screen == var(SCREEN) && (c->status & ST_MOUSE)) printf("  mouse %d at %d,%d %dx%d text %x click %x\n", id, c->xcood + c->mouseRelX - TOP_LEFT_X, c->ycood + c->mouseRelY - TOP_LEFT_Y, c->mouseSizeX, c->mouseSizeY, c->cursorText, c->mouseClick); }
        if (const char *to = getenv("RDS_SCRIPTS")) for (int i = 0; i < 8; ++i) if (vm()->_skyDisk->fileExists(F_MODULE_0 + i)) { uint8 *d = vm()->_skyDisk->loadFile(F_MODULE_0 + i); const uint32 size = vm()->_skyDisk->_lastLoadedFileSize; if (FILE *f = fopen((std::string(to) + "/module" + std::to_string(i) + ".bin").c_str(), "wb")) { fwrite(d, 1, size, f); fclose(f); } free(d); }      // to be read by a tool
        fflush(stdout);
    }
    static void place(int x, int y) { if (Compact *c = sc ? cpt(ID_FOSTER) : nullptr) { c->xcood = (uint16)((x + TOP_LEFT_X) & ~7); c->ycood = (uint16)((y + TOP_LEFT_Y) & ~7); } }
    // Tools: into any room, by the makers' own start of its part of the game and then by the script that leads into the room.
    struct Way { int room, script, at; };      // at: where in the script it begins, after the walk to the door
    static constexpr Way kWays[] = {{0, 0x103e, 4551}, {1, 0x1010, 1545}, {2, 0x1018, 2630}, {3, 0x1050, 5986}, {4, 0x1045, 4985}, {5, 0x2005, 517}, {6, 0x2018, 2012}, {7, 0x201e, 2469}, {8, 0x201c, 2321}, {9, 0x2010, 1457}, {10, 0x301d, 2433}, {11, 0x3003, 441}, {12, 0x209f, 12545}, {13, 0x207d, 9947}, {14, 0x20a0, 12682}, {15, 0x20a4, 12947}, {16, 0x20fe, 20265}, {17, 0x20f5, 19726}, {18, 0x200f, 1278}, {19, 0x3104, 18351}, {20, 0x306e, 8413}, {21, 0x303a, 4821}, {22, 0x302e, 3627}, {23, 0x3123, 20943}, {24, 0x3090, 10438}, {25, 0x308d, 10192}, {26, 0x3020, 2621}, {27, 0x30d6, 15118}, {28, 0x3126, 21171}, {29, 0x308b, 10023}, {30, 0x4040, 10038}, {31, 0x4024, 8231}, {32, 0x4043, 10252}, {33, 0x4027, 8416}, {34, 0x4091, 16397}, {36, 0x4039, 9629}, {37, 0x40aa, 18384}, {38, 0x401d, 7722}, {39, 0x4127, 27361}, {40, 0x4100, 24713}, {41, 0x4103, 24905}, {42, 0x402b, 8678}, {44, 0x413c, 28483}, {45, 0x4135, 28091}, {46, 0x413f, 28659}, {47, 0x4142, 28835}, {48, 0x415e, 30572}, {65, 0x4153, 29845}, {66, 0x5000, 0}, {67, 0x5042, 9569}, {68, 0x5060, 11479}, {69, 0x504c, 10168}, {70, 0x5048, 9921}, {71, 0x505c, 11045}, {72, 0x50c0, 18003}, {73, 0x50f4, 21032}, {74, 0x50c3, 18201}, {75, 0x510a, 22501}, {76, 0x50f7, 21237}, {77, 0x5147, 27606}, {78, 0x514f, 28050}, {79, 0x514a, 27767}, {80, 0x5159, 28696}, {81, 0x515b, 29043}, {82, 0x5177, 30346}, {90, 0x6024, 3184}, {91, 0x607c, 8913}, {92, 0x6066, 7747}, {93, 0x6043, 5035}, {94, 0x6013, 2146}, {95, 0x6070, 8250}, {96, 0x6080, 9100}};
    inline static int stage = 0, wait = 0;
    static void go(int room) {
        if (room == 200) room = 0; jump = room; stage = 1; wait = 0; const Way *w = nullptr; for (auto &k : kWays) if (k.room == room) w = &k; if (!w) { jump = -1; return; }
        const int part = room == 81 || room == 82 ? 6 : (w->script >> 12) - 1; static const int start[] = {START_ONE, START_S6, START_29, START_SC31, START_SC66, START_SC90, START_SC81};
        auto &l = *vm()->_skyLogic; l.fnEnterSection(part == 6 ? 4 : part, 0, 0); l.fnAssignBase(ID_FOSTER, start[part], 0); cpt(ID_FOSTER)->megaSet = 0;
    }
    static void going() {
        if (jump < 0) return; ++wait; if (stage == 1 && (int)var(SCREEN) == jump && wait > 8) { jump = -1; return; }
        if (stage == 1 && wait > 25 && jump == 66) { jump = -1; return; } if (stage == 1 && wait > 25) { for (auto &k : kWays) if (k.room == jump) { Compact *c = cpt(ID_FOSTER); c->mode = C_ACTION_MODE; c->actionSub = (uint16)k.script; c->actionSub_off = (uint16)k.at; c->logic = L_SCRIPT; c->baseSub = STD_BASE; c->baseSub_off = 158;      /* its "stand idle" */ } stage = 2; wait = 0; return; }
        if (stage == 2 && ((int)var(SCREEN) == jump || wait > 200)) jump = -1;
    }
};
} // namespace Sky

namespace rds {
using Cap = Sky::RdsSkyCapture;
void skyStart(void (*what)()) { Cap::sc = nullptr; Cap::film = false; Cap::jump = -1; Cap::tell = what; Sky::g_rdsSkyHook = what ? Cap::hook : nullptr; }
std::shared_ptr<RoomSnapshot> skyCapture(const RoomSnapshot *prev) { return Cap::take(prev); }
bool skyIntro() { return Cap::film; }
bool skyWaits() { Cap::going(); return Cap::jump >= 0; }
bool skyChooseAct(int a) { return Cap::choose(a); }
void skyJump(int room) { Cap::go(room); }
void skyPlace(int x, int y) { Cap::putX = x; Cap::putY = y; }
void skyVars() { if (Cap::sc && !Cap::film) Cap::vars(); }
void skySave(int slot) { if (g_engine) g_engine->saveGameState(slot, "rds"); }
}
