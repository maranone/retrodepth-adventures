// SPDX-License-Identifier: GPL-3.0-or-later
// Coktel Vision's Gob engine: room picture, the pieces of scenery in front, goblins and moving things.
//
// The engine keeps the empty room (`_animSurf`), puts what moves on a copy of it in the order of the things, and after each of them
// draws those pieces of scenery again that are in front of it (their draw order is not below its own). So the pieces give the masks, and
// everything that moves is drawn once more, alone, into a buffer of our own. What neither explains is text or a picture of the scripts.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "common/scummsys.h"
#include "common/system.h"
#include "common/events.h"
#include "graphics/paletteman.h"
#include "gob/gob.h"
#include "gob/global.h"
#include "gob/draw.h"
#include "gob/game.h"
#include "gob/goblin.h"
#include "gob/hotspots.h"
#include "gob/inter.h"
#include "gob/map.h"
#include "gob/mult.h"
#include "gob/scenery.h"
#include "gob/surface.h"
#include "gob/util.h"
#include "gob/video.h"
#include "capture_gob.h"
#include "capture_sci.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>

namespace Gob {
extern void (*g_rdsGobHook)(GobEngine *);
extern int g_rdsGobPointer;

struct RdsGobCapture {
    using Bytes = std::vector<uint8_t>;
    static constexpr int W = 320, H = 200;
    inline static GobEngine *vm = nullptr;
    inline static void (*tell)() = nullptr;
    static void hook(GobEngine *e) { vm = e; if (tell) tell(); }

    // A thing that moves: which picture, where, and the scenery from which draw order on hides it.
    struct Thing { int id, layer, frame, animation, x, y, order, from, bottom; bool goblin, busy = false; };
    static std::vector<Thing> things() {
        std::vector<Thing> v; auto &g = *vm->_goblin; auto &m = *vm->_mult;
        if (vm->getGameType() == kGameTypeGob1 && g._objList) {
            for (Util::ListNode *p = g._objList->pHead; p; p = p->pNext) {
                auto *o = (Goblin::Gob_Object *)p->pData; if (!o || o->type != 0 || !o->visible || !o->stateMach) continue;
                auto *st = o->stateMach[o->state][o->stateColumn]; if (!st) continue;
                int id = 0; for (int i = 0; i < 4; ++i) if (g._goblins[i] == o) id = 1 + i; if (!id) for (int i = 0; i < 20; ++i) if (g._objects[i] == o) id = 10 + i;
                v.push_back({id ? id : 40 + (int)v.size(), st->layer, o->curFrame, o->animation, o->xPos, o->yPos, o->order, o->order, o->bottom, id > 0 && id < 10});
            }
        }
        if (m._objects && m._animSurf) {
            std::vector<Thing> w; for (int i = 0; i < m._objCount; ++i) {
                auto &o = m._objects[i]; if (!o.pAnimData || !o.pPosX || !o.pPosY || o.pAnimData->isStatic) continue; auto &a = *o.pAnimData;
                Thing t{100 + i, a.layer, a.frame, a.animation, (int)(int32)*o.pPosX, (int)(int32)*o.pPosY, a.order, a.order + 1, o.lastBottom, o.goblinStates != nullptr};
                if (vm->getGameType() != kGameTypeGob1 && o.lastLeft != -1) {        // the engine is one step ahead of the screen: what was drawn last, and where
                    t.layer = a.redrawLayer; t.frame = a.redrawFrame; t.animation = a.redrawAnimation; int x0 = 9999, y0 = 9999, x1 = -9999, y1 = -9999;
                    pieces(t, [&](const Surface &, int, int, int pw, int ph, int x, int y, bool) { x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x + pw - 1); y1 = std::max(y1, y + ph - 1); });
                    if (x1 >= x0) { const int dx = o.lastLeft > 0 ? o.lastLeft - x0 : o.lastRight - x1, dy = o.lastTop > 0 ? o.lastTop - y0 : o.lastBottom - y1; if (dx || dy) { if (t.x == 1000) t.x = vm->_scenery->_animations[t.animation].layers[t.layer].posX; if (t.y == 1000) t.y = vm->_scenery->_animations[t.animation].layers[t.layer].posY; t.x += dx; t.y += dy; } }
                }
                t.busy = a.isBusy == 1; w.push_back(t);
            }
            std::stable_sort(w.begin(), w.end(), [](auto &a, auto &b) { return a.order < b.order; });
            for (std::size_t i = 0; i < w.size(); ++i) if (w[i].goblin) for (std::size_t j = i + 1; j < w.size(); ++j) if (w[i].order == w[j].order && (w[i].bottom > w[j].bottom || (w[i].bottom == w[j].bottom && w[i].busy))) std::swap(w[i], w[j]);      // as the engine does it
            v.insert(v.end(), w.begin(), w.end());
        }
        return v;
    }

    // The pieces a frame is made of: where each goes and what of which picture.
    template <class F> static void pieces(const Thing &t, F f) {
        auto &s = *vm->_scenery; if (t.animation < 0 || t.animation >= 10 || t.layer < 0 || !s._animPictCount[t.animation] || t.layer >= s._animations[t.animation].layersCount) return;
        auto &an = s._animations[t.animation]; auto &l = an.layers[t.layer]; if (t.frame < 0 || t.frame >= l.framesCount) return;
        auto *p = l.frames; for (int i = 0; i < t.frame; ++i, ++p) while (p->notFinal == 1) ++p;
        for (;; ++p) {
            const int hx = (p->pictIndex & 0xC0) >> 6 << 7, hy = (p->pictIndex & 0x30) >> 4 << 7, pic = (p->pictIndex & 15) - 1;
            const int x = p->destX + (p->destX >= 0 ? hx : -hx) + (t.x == 1000 ? l.posX : t.x), y = p->destY + (p->destY >= 0 ? hy : -hy) + (t.y == 1000 ? l.posY : t.y);
            if (pic >= 0 && pic < s._animPictCount[t.animation] && an.pieces[pic] && p->pieceIndex < an.piecesCount[pic]) {
                const auto &d = an.pieces[pic][p->pieceIndex]; const SurfacePtr &from = vm->_draw->_spritesArray[(byte)s._animPictToSprite[t.animation * 7 + pic]];
                if (from && from->getBPP() == 1) f(*from, d.left, d.top, d.right - d.left + 1, d.bottom - d.top + 1, x, y, l.transp != 0);
            }
            if (p->notFinal != 1) break;
        }
    }
    template <class F> static void planes(F f) {
        auto &s = *vm->_scenery; auto one = [&](int index, int layer) {
            if (index < 0 || index >= 10 || layer < 0 || layer >= s._statics[index].layersCount) return; auto &st = s._statics[index]; auto &l = st.layers[layer]; if (!l.planes) return;
            for (int i = 0; i < l.planeCount; ++i) {
                auto &p = l.planes[i]; const int pic = p.pictIndex - 1; if (pic < 0 || pic >= s._staticPictCount[index] || !st.pieces || !st.pieces[pic] || p.pieceIndex >= st.piecesCount[pic]) continue;
                const auto &d = st.pieces[pic][p.pieceIndex]; const SurfacePtr &from = vm->_draw->_spritesArray[(byte)s._staticPictToSprite[index * 7 + pic]];
                if (from && from->getBPP() == 1) f(p.drawOrder, *from, d.left, d.top, d.right - d.left + 1, d.bottom - d.top + 1, p.destX, p.destY, p.transp != 0);
            }
        };
        if (s._curStatic == -1) return;
        if (s._curStatic >= 10000) { for (int i = 0; i < s._curStatic - 10000; ++i) one(i, 0); return; }
        one(s._curStatic & 0xFF, s._curStaticLayer & 0xFF); if (s._curStatic & 0xFF00) one((s._curStatic >> 8 & 0xFF) - 1, s._curStaticLayer >> 8 & 0xFF);
    }
    // The number of a room: that of its script. Those without a number, and the ones before the first room, count from 900.
    static constexpr const char *kOthers[] = {"intro.tot", "final.tot", "inter.tot", "avt00.tot", "menu.tot", "edit.tot", "joker.tot", "reglage.tot", "intro0.tot", "gob00.tot"};
    static int number() { const auto &f = vm->_game->_curTotFile; for (int i = 0; i < 10; ++i) if (f.equalsIgnoreCase(kOthers[i])) return 900 + i; int n = 0; for (char c : f) if (c >= '0' && c <= '9') n = n * 10 + c - '0'; return n; }

    static std::shared_ptr<rds::RoomSnapshot> take(const rds::RoomSnapshot *prev) {
        if (!vm || !vm->_mult || !vm->_mult->_animSurf || !vm->_draw->_frontSurface || !vm->_draw->_backSurface || vm->isTrueColor()) return nullptr;
        const Surface &empty = *vm->_mult->_animSurf, &seen = *vm->_draw->_frontSurface; const int w = empty.getWidth(), h = std::min<int>(empty.getHeight(), H);
        if (w < W || h < 100 || seen.getWidth() < W || seen.getHeight() < h || empty.getBPP() != 1 || seen.getBPP() != 1) return nullptr;
        auto out = std::make_shared<rds::RoomSnapshot>(); auto &s = *out; const std::size_t n = (std::size_t)W * h;
        s.game = vm->getGameType() == kGameTypeGob1 ? "gob1" : "gob2"; s.room = number(); s.w = W; s.h = h; s.viewW = W; s.viewH = H; s.viewTop = 0; s.lightsOn = true;
        s.clean.resize(n); s.native.resize(n); for (int y = 0; y < h; ++y) { memcpy(&s.clean[(std::size_t)y * W], empty.getData(0, y), W); memcpy(&s.native[(std::size_t)y * W], seen.getData(0, y), W); }
        s.picture = s.clean; g_system->getPaletteManager()->grabPalette(s.palette.data(), 0, 256);
        // Every draw order at which scenery begins that is not the whole picture.
        std::map<int, Bytes> at; planes([&](int order, const Surface &from, int l, int t, int pw, int ph, int x, int y, bool thin) {
            if (pw >= W && ph >= h - 20) return; auto &m = at[order]; if (m.empty()) m.resize(n);
            for (int j = 0; j < ph; ++j) for (int i = 0; i < pw; ++i) if (x + i >= 0 && x + i < W && y + j >= 0 && y + j < h && l + i < from.getWidth() && t + j < from.getHeight() && (!thin || *from.getData(l + i, t + j))) m[(std::size_t)(y + j) * W + x + i] = 1;
        });
        std::vector<int> levels; for (auto &q : at) levels.push_back(q.first);
        for (int l : levels) { Bytes m(n); for (auto &q : at) if (q.first >= l) for (std::size_t i = 0; i < n; ++i) m[i] |= q.second[i]; int foot = 0; for (std::size_t i = n; i-- > 0 && !foot;) if (at[l][i]) foot = (int)(i / W) + 1; s.masks.push_back(std::move(m)); s.maskStand.push_back(foot); }      // where they stand: their lowest row
        Bytes known(s.picture);
        for (auto &t : things()) {
            rds::ActorSprite a; a.id = t.id; a.costume = t.animation << 8 | t.layer; a.room = s.room; a.layer = t.order;
            int x0 = 9999, y0 = 9999, x1 = -9999, y1 = -9999; pieces(t, [&](const Surface &, int, int, int pw, int ph, int x, int y, bool) { x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x + pw); y1 = std::max(y1, y + ph); });
            x0 = std::max(x0, 0); y0 = std::max(y0, 0); x1 = std::min(x1, W); y1 = std::min(y1, h); if (x1 <= x0 || y1 <= y0) continue;
            a.bx = x0; a.by = y0; a.bw = x1 - x0; a.bh = y1 - y0; a.pixels.assign((std::size_t)a.bw * a.bh, 0); a.alpha.assign(a.pixels.size(), 0);
            pieces(t, [&](const Surface &from, int l, int tp, int pw, int ph, int x, int y, bool thin) {
                for (int j = 0; j < ph; ++j) for (int i = 0; i < pw; ++i) if (x + i >= x0 && x + i < x1 && y + j >= y0 && y + j < y1 && l + i < from.getWidth() && tp + j < from.getHeight()) if (const byte c = *from.getData(l + i, tp + j); c || !thin) { const std::size_t d = (std::size_t)(y + j - y0) * a.bw + x + i - x0; a.pixels[d] = c; a.alpha[d] = 255; }
            });
            int foot = -1; for (int y = a.bh; y-- > 0 && foot < 0;) for (int x = 0; x < a.bw; ++x) if (a.alpha[(std::size_t)y * a.bw + x]) { foot = y; break; } if (foot < 0) continue;
            a.x = a.bx + a.bw / 2; a.y = a.by + foot + 1;
            for (std::size_t i = 0; i < levels.size(); ++i) if (levels[i] >= t.from) { a.zplane = (int)i + 1; break; }
            const Bytes *mask = a.zplane ? &s.masks[a.zplane - 1] : nullptr;
            for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) if (const std::size_t i = (std::size_t)y * a.bw + x, d = (std::size_t)(a.by + y) * W + a.bx + x; a.alpha[i] && !(mask && (*mask)[d])) known[d] = a.pixels[i];
            s.actors.push_back(std::move(a));
        }
        if (vm->_draw->_showCursor & 6) g_rdsGobPointer = 20; else if (g_rdsGobPointer > 0) --g_rdsGobPointer; s.inputOn = g_rdsGobPointer > 0;      // the first game takes its pointer away and puts it back all the time
        if (vm->_draw->_cursorSprites && (vm->_draw->_showCursor & 2)) for (int y = std::max(0, (int)vm->_draw->_cursorY); y < std::min(h, vm->_draw->_cursorY + vm->_draw->_cursorHeight); ++y) for (int x = std::max(0, (int)vm->_draw->_cursorX); x < std::min(W, vm->_draw->_cursorX + vm->_draw->_cursorWidth); ++x) s.native[(std::size_t)y * W + x] = known[(std::size_t)y * W + x];      // the pointer is painted into the picture; it is no part of the room
        wrong[0] = wrong[1] = 999; wrong[2] = wrong[3] = -1; for (int i = 0; i < (int)n; ++i) if (known[i] != s.native[i]) { wrong[0] = std::min(wrong[0], i % W); wrong[1] = std::min(wrong[1], i / W); wrong[2] = std::max(wrong[2], i % W); wrong[3] = std::max(wrong[3], i / W); }
        items(s); s.text.assign(n, 0xFD); for (std::size_t i = 0; i < n; ++i) if (known[i] != s.native[i]) s.text[i] = s.native[i] == 0xFD ? 0xFC : s.native[i];
 s.ego = vm->getGameType() == kGameTypeGob1 ? 1 + std::max<int>(0, vm->_goblin->_currentGoblin) : 100;
        uint64 x = 1469598103934665603ull; for (byte b : s.clean) x = (x ^ b) * 1099511628211ull; s.roomHash = x;
        if (s.room >= 902 && prev && prev->roomHash == x && prev->game == s.game) s.room = prev->room;      // the strip of the menu, the bag: they lie over the room
        rds::gamePointer(s.cursor); return out;
    }
    inline static int wrong[4] = {};
    // The game's own map of things: which tiles of the picture belong to which. A click there does something with it.
    static void items(rds::RoomSnapshot &s) {
        if (vm->getGameType() != kGameTypeGob1) {            // the second game: areas that do something when the pointer enters them. While there are none, it does not listen.
            auto &spots = vm->_game->_hotspots->_hotspots; const auto mouse = g_system->getEventManager()->getMousePos(); int best = 1 << 30, n = 0;
            for (int i = 0; i < Hotspots::kHotspotCount && !spots[i].isEnd(); ++i) {
                auto &h = spots[i]; ++n; if (h.isDisabled() || h.getType() != Hotspots::kTypeMove) continue; Common::Rect r(h.left, h.top, h.right + 1, h.bottom + 1); if (h.left >= s.w || h.top >= s.h) continue; r.clip(Common::Rect(s.w, s.h)); if (r.width() < 4 || r.height() < 4 || r.width() > 200) continue;
                rds::RoomObject o; o.id = 1000 + i; o.x = r.left; o.y = r.top; o.w = r.width(); o.h = r.height(); o.usable = true; if (r.contains(mouse) && o.w * o.h < best) { best = o.w * o.h; s.onObject = o.id; } s.objects.push_back(std::move(o));
            }
            if (!n) { s.inputOn = false; s.onObject = 0; } return;
        }
        auto &m = *vm->_map; if (!m._itemsMap || m._mapWidth < 2 || m._mapHeight < 2) return; const int tw = m._tilesWidth > 0 ? m._tilesWidth : 12, th = m._tilesHeight > 0 ? m._tilesHeight : 6;
        std::map<int, Common::Rect> at; auto ids = [&](int x, int y, auto f) { const int i = (uint16)m._itemsMap[y][x]; if (i & 0xFF) f(i & 0xFF); if (i >> 8 && i >> 8 != (i & 0xFF)) f(i >> 8); };
        for (int y = 0; y < m._mapHeight; ++y) for (int x = 0; x < m._mapWidth; ++x) ids(x, y, [&](int id) { const Common::Rect r(x * tw, y * th, (x + 1) * tw, (y + 1) * th); auto f = at.find(id); if (f == at.end()) at[id] = r; else f->second.extend(r); });
        const auto mouse = g_system->getEventManager()->getMousePos(); int best = 1 << 30;
        for (auto &[id, r0] : at) {
            Common::Rect r(r0); r.clip(Common::Rect(s.w, s.h)); if (r.isEmpty()) continue; rds::RoomObject o; o.id = id; o.x = r.left; o.y = r.top; o.w = r.width(); o.h = r.height(); o.usable = true; o.area.assign((std::size_t)o.w * o.h, 0);
            for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x) ids(std::min((o.x + x) / tw, m._mapWidth - 1), std::min((o.y + y) / th, m._mapHeight - 1), [&](int i) { if (i == id) o.area[(std::size_t)y * o.w + x] = 1; });
            if (s.inputOn && r.contains(mouse) && o.area[(std::size_t)(mouse.y - o.y) * o.w + mouse.x - o.x] && o.w * o.h < best) { best = o.w * o.h; s.onObject = id; }
            s.objects.push_back(std::move(o));
        }
    }
    static bool naming() {
        if (!vm || vm->getGameType() == kGameTypeGob1 || !vm->_game->_curTotFile.equalsIgnoreCase("menu.tot")) return false; auto &h = vm->_game->_hotspots->_hotspots;
        for (int i = 0; i < Hotspots::kHotspotCount && !h[i].isEnd(); ++i) if (h[i].isInput() && !h[i].isDisabled()) return true; return false;
    }
    static void vars() {
        printf("GOB unexplained %d,%d - %d,%d pointer %d,%d %dx%d\n", wrong[0], wrong[1], wrong[2], wrong[3], vm->_draw->_cursorX, vm->_draw->_cursorY, vm->_draw->_cursorWidth, vm->_draw->_cursorHeight);
        if (vm->_game->_hotspots) for (int i = 0; i < Hotspots::kHotspotCount && !vm->_game->_hotspots->_hotspots[i].isEnd(); ++i) { auto &h = vm->_game->_hotspots->_hotspots[i]; printf("  hotspot %d id %x type %d cursor %d at %d,%d-%d,%d %s\n", i, h.id, h.getType(), h.getCursor(), h.left, h.top, h.right, h.bottom, h.isDisabled() ? "off" : ""); }
        printf("GOB tot %s static %d layer %d maxorder %d objects %d goblins %d front %dx%d anim %d cursor %d\n", vm->_game->_curTotFile.c_str(), vm->_scenery->_curStatic, vm->_scenery->_curStaticLayer, vm->_scenery->_maxDrawOrder, vm->_mult->_objCount, vm->_goblin->_gobsCount, vm->_draw->_frontSurface ? vm->_draw->_frontSurface->getWidth() : 0, vm->_draw->_frontSurface ? vm->_draw->_frontSurface->getHeight() : 0, vm->_mult->_animSurf ? vm->_mult->_animSurf->getWidth() : 0, vm->_draw->_showCursor);
        for (auto &t : things()) printf("  thing %d anim %d layer %d frame %d at %d,%d order %d from %d %s\n", t.id, t.animation, t.layer, t.frame, t.x, t.y, t.order, t.from, t.goblin ? "goblin" : "");
        planes([](int order, const Surface &, int l, int t, int w, int h, int x, int y, bool thin) { printf("  piece order %d at %d,%d %dx%d%s\n", order, x, y, w, h, thin ? "" : " full"); }); fflush(stdout);
    }
    static void jump(int room) { if (!vm || !vm->_inter) return; vm->_game->_totToLoad = room >= 900 && room < 910 ? Common::String(kOthers[room - 900]) : Common::String::format(vm->getGameType() == kGameTypeGob1 ? "avt%03d.tot" : "gob%02d.tot", room); if (vm->_inter->_terminate != 2) vm->_inter->_terminate = 1; }
};
} // namespace Gob

namespace rds {
using Cap = Gob::RdsGobCapture;
void gobStart(void (*what)()) { Cap::vm = nullptr; Cap::tell = what; Gob::g_rdsGobHook = what ? Cap::hook : nullptr; }
std::shared_ptr<RoomSnapshot> gobCapture(const RoomSnapshot *prev) { return Cap::take(prev); }
void gobJump(int room) { Cap::jump(room); }
void gobPlace(int, int) {}
bool gobNaming() { return Cap::naming(); }
void gobVars() { if (Cap::vm) Cap::vars(); }
void gobSave(int slot) { if (Cap::vm && Cap::vm->canSaveGameStateCurrently()) Cap::vm->saveGameState(slot, "rds"); }
}
