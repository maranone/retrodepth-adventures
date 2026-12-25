// SPDX-License-Identifier: GPL-3.0-or-later
// Sierra's SCI engine from 1993 on: planes with a list of pieces each. A room is a plane with a picture; the picture itself is made of
// pieces with a priority, so what stands in front of whom is known piece by piece. Every piece is painted alone, with the engine's own code.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "common/scummsys.h"
#include "common/system.h"
#include "common/events.h"
#include "graphics/surface.h"
#include "sci/sci.h"
#include "sci/engine/kernel.h"
#include "sci/engine/seg_manager.h"
#include "sci/engine/selector.h"
#include "sci/engine/state.h"
#include "sci/engine/vm.h"
#include "sci/resource/resource.h"
#include "sci/graphics/frameout.h"
#include "sci/graphics/plane32.h"
#include "sci/graphics/screen_item32.h"
#include "sci/graphics/celobj32.h"
#include "sci/graphics/palette32.h"
#include "sci/graphics/cursor32.h"
#include "sci/graphics/video32.h"
#include "sci_objects.h"
#include "capture_sci.h"
#include "capture_sci32.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>

namespace Sci {
extern void (*g_rdsSciHook)(int);
struct RdsSci32Capture : RdsSciObjects {
    using Bytes = std::vector<uint8_t>;
    static constexpr int W = 320, H = 200;
    inline static std::map<uint32, int> ids;
    static int idOf(reg_t o) { auto &i = ids[(uint32)o.getSegment() << 16 | o.getOffset()]; if (!i) i = (int)ids.size(); return i; }
    static bool isPic(const ScreenItem &q) { return q._celInfo.type == kCelTypePic; }

    // One piece alone: painted on two different grounds; where both agree, it is there. A piece that only darkens what is behind it is painted on `ground`.
    static bool paint(const ScreenItem &q, Bytes &v, Bytes &on, const Bytes *ground = nullptr) {
        static Buffer b; if (!b.getPixels()) b.create(W, H, Graphics::PixelFormat::createFormatCLUT8());
        const Common::Rect r = q._screenRect; if (r.isEmpty() || r.left < 0 || r.top < 0 || r.right > W || r.bottom > H) return false;
        CelObj &cel = q.getCelObj(); byte *p = (byte *)b.getPixels(); const int pitch = b.pitch; const bool mirror = q._mirrorX ^ cel._mirrorX; std::fill(on.begin(), on.end(), 0);
        auto lay = [&](int c) { for (int y = r.top; y < r.bottom; ++y) if (ground) memcpy(p + y * pitch + r.left, &(*ground)[(std::size_t)y * W + r.left], r.width()); else memset(p + y * pitch + r.left, c, r.width()); cel.draw(b, q, r, mirror); };
        lay(0); for (int y = r.top; y < r.bottom; ++y) memcpy(&v[(std::size_t)y * W + r.left], p + y * pitch + r.left, r.width());
        if (ground) { for (int y = r.top; y < r.bottom; ++y) for (int x = r.left; x < r.right; ++x) { const std::size_t i = (std::size_t)y * W + x; on[i] = v[i] != (*ground)[i]; } return true; }
        lay(255); for (int y = r.top; y < r.bottom; ++y) for (int x = r.left; x < r.right; ++x) { const std::size_t i = (std::size_t)y * W + x; on[i] = v[i] == p[y * pitch + x]; } return true;
    }
    static std::vector<const ScreenItem *> pieces(const Plane &p) {
        std::vector<const ScreenItem *> v; for (uint i = 0; i < p._screenItemList.size(); ++i) if (const ScreenItem *q = p._screenItemList[i]; q && !q->_deleted && !q->_screenRect.isEmpty()) v.push_back(q);
        std::stable_sort(v.begin(), v.end(), [](auto *a, auto *b) { return *a < *b; }); return v;
    }
    // The room: the topmost picture that fills most of the screen.
    static const Plane *stage() {
        const Plane *best = nullptr; for (Plane *p : g_sci->_gfxFrameout->_planes) if (!p->_deleted && p->_type == kPlaneTypePicture && p->_priority >= 0 && p->_screenRect.width() * p->_screenRect.height() >= W * H * 2 / 5) best = p; return best;
    }
    static std::string nameOf(const Plane &p) { return p._object.isNumber() ? "" : seg().getObjectName(p._object); }
    static bool handsOn() {
        const reg_t user = global(kGlobalVarUser), game = global(kGlobalVarGame); auto off = [](reg_t o, const char *n) { return has(o, g_sci->getKernel()->findSelector(n)) && !num(o, n); };
        return !off(user, "input") && !off(user, "canInput") && !off(user, "controls") && !off(user, "canControl") && !off(game, "isHandsOn");
    }

    // --- the bar of icons (Gabriel Knight)
    static reg_t bar() { return global(69); }
    struct Icon { int at, act; };
    static constexpr Icon kIcons[] = {{0, rds::ActWalk}, {3, rds::ActLook}, {8, rds::ActAsk}, {9, rds::ActTalk}, {1, rds::ActPick}, {2, rds::ActOpen}, {6, rds::ActUse}, {7, rds::ActMove}, {12, rds::ActItem}, {4, rds::ActBox}, {10, rds::ActTape}, {11, rds::ActPanel}};      // at: its place in the list of the bar
    static bool works(reg_t o) { return seg().isObject(o) && !(num(o, "signal") & 4); }
    static rds::UiPiece picture(int view, int loop, int cel) {
        rds::UiPiece q; if (view < 0 || view > 65000 || loop >= CelObjView::getNumLoops(view)) return q; CelObjView c(view, loop, cel); const int w = std::min<int>(c._width, W), h = std::min<int>(c._height, H); if (w < 4 || h < 4) return q;
        static Buffer b; if (!b.getPixels()) b.create(W, H, Graphics::PixelFormat::createFormatCLUT8()); byte *p = (byte *)b.getPixels(); q.w = w; q.h = h; q.pixels.resize((std::size_t)w * h); q.alpha.resize(q.pixels.size());
        for (int pass = 0; pass < 2; ++pass) { memset(p, pass ? 255 : 0, (std::size_t)b.pitch * H); c.draw(b, Common::Rect(w, h), Common::Point(0, 0), false); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { const std::size_t i = (std::size_t)y * w + x; const byte d = p[y * b.pitch + x]; if (!pass) q.pixels[i] = d; else q.alpha[i] = q.pixels[i] == d ? 255 : 0; } } return q;
    }
    static void buttons(rds::RoomSnapshot &s) {
        if (g_sci->getGameId() != GID_GK1) return; const auto icons = elements(bar()); if (icons.size() < 13) return; s.pointer = true; if (s.page || !s.inputOn) return; const reg_t now = prop(bar(), "curIcon");
        static std::map<int, rds::UiPiece> had;
        for (auto [at, act] : kIcons) { const reg_t o = icons[at]; if (!works(o)) continue; const int v = num(o, "view"), l = num(o, "loop"); auto &p = had[v << 6 | l]; if (!p.w) p = picture(v, l, 0); if (!p.w) continue; if (o == now) s.act = act; s.bar.push_back(p); s.bar.back().id = act; }
    }
    // Chosen as a player would: the pointer goes to the upper edge, the bar comes down, a click on the picture.
    static bool choose(int act) {
        static int wait = 0, step = 0, want = 0; if (act != want) { want = act; step = wait = 0; } if (wait > 0) { --wait; return false; }
        auto done = [&] { want = 0; return true; }; const auto icons = elements(bar()); if (g_sci->getGameId() != GID_GK1 || icons.size() < 13 || (!step && !handsOn())) return done();
        int at = -1; for (auto k : kIcons) if (k.act == act) at = k.at; if (at < 0 || (!step && !works(icons[at])) || (!step && !rds::opens(act) && prop(bar(), "curIcon") == icons[at])) return done();
        const reg_t o = icons[at]; const int x = (num(o, "nsLeft") + num(o, "nsRight")) / 2, y = (num(o, "nsTop") + num(o, "nsBottom")) / 2;
        switch (++step) { case 1: rds::hostMouse(x, 1, 0); wait = 6; return false; case 2: rds::hostMouse(x, y, 0); wait = 4; return false; case 3: rds::hostMouse(x, y, 3); wait = 10; return false; default: return done(); }      // the game wants the button held for a moment
    }

    static void pointer(rds::UiPiece &p) {
        auto &c = *g_sci->_gfxCursor32; p = {}; if (c._hideCount || !c._cursor.data || c._width < 2 || c._height < 2) return;
        p.w = c._width; p.h = c._height; p.x = c._hotSpot.x; p.y = c._hotSpot.y; p.pixels.assign(c._cursor.data, c._cursor.data + p.w * p.h); p.alpha.resize(p.pixels.size()); for (std::size_t i = 0; i < p.pixels.size(); ++i) p.alpha[i] = p.pixels[i] == 255 ? 0 : 255;
    }

    // Windows over the room: the inventory, the settings, the recorder. Each a board, with the places on it that can be clicked.
    static void windows(rds::RoomSnapshot &s, const Plane &room, int y0, int y1) {
        const Buffer &shown = g_sci->_gfxFrameout->_currentBuffer; const reg_t own = prop(bar(), "plane"); int id = 1; bool over = false;
        for (Plane *p : g_sci->_gfxFrameout->_planes) {
            if (p == &room) { over = true; continue; } if (!over || p->_deleted || p->_priority < room._priority || p->_object == own) continue;
            const Common::Rect r = p->_screenRect; if (r.isEmpty() || r.bottom <= y0 || r.top >= y1) continue; const auto all = pieces(*p); if (all.size() < 3 || r.width() * r.height() < 1500) continue;
            rds::UiPiece q; q.id = 3000 + (int)s.ui.size(); q.x = r.left; q.y = r.top; q.w = r.width(); q.h = r.height(); for (int y = r.top; y < r.bottom; ++y) { const byte *d = (const byte *)shown.getBasePtr(r.left, y); q.pixels.insert(q.pixels.end(), d, d + q.w); } q.alpha.assign(q.pixels.size(), 255); s.page = rds::RoomSnapshot::Box; s.ui.push_back(std::move(q));
            for (auto *i : all) { ++id; const Common::Rect k = i->_screenRect; if (i->_object.isNumber() || k.width() < 5 || k.height() < 5 || k.width() * k.height() * 2 > r.width() * r.height() || !works(i->_object)) continue;
                rds::UiPiece c; c.id = id; c.x = k.left; c.y = k.top; c.w = k.width(); c.h = k.height(); c.pixels.assign((std::size_t)c.w * c.h, 0); c.alpha.assign(c.pixels.size(), 0); std::string n = seg().getObjectName(i->_object); if (n.find("Exit") != std::string::npos || n.find("exit") != std::string::npos) s.shut = {c.x + c.w / 2, c.y + c.h / 2}; s.ui.push_back(std::move(c)); }
        }
    }

    // What the pointer can be on: pieces with a name and places in the picture.
    static void things(rds::RoomSnapshot &s, const Plane &room, const std::vector<const ScreenItem *> &all, const Bytes &top, int y0) {
        const auto mouse = g_system->getEventManager()->getMousePos(); const int dy = room._gameRect.top - y0, h = s.h; const int mx = mouse.x, my = mouse.y - y0; int best = -1, bestY = -30000; bool who = false; const bool free_ = s.inputOn && mx >= 0 && my >= 0 && mx < W && my < h;
        auto better = [&](int id, int y, bool cast_) { if (y >= bestY) { bestY = y; best = id; who = cast_; } }; std::map<int, bool> named; for (auto *q : all) if (!q->_object.isNumber()) named[idOf(q->_object) + 1] = num(q->_object, "noun") != 0;
        if (free_) for (auto &a : s.actors) if (a.id != 1 && named[a.id]) { const int x = mx - a.bx, y = my - a.by; if (x >= 0 && y >= 0 && x < a.bw && y < a.bh && a.alpha[(std::size_t)y * a.bw + x] && (!a.zplane || !s.masks[a.zplane - 1][(std::size_t)my * W + mx])) better(a.id, a.y, true); }
        each(global(32), [&](reg_t o) {
            if (!num(o, "noun")) return; rds::RoomObject k; k.id = 10000 + idOf(o); k.state = 1; k.usable = true; Bytes on(W * h); auto dot = [&](int x, int y) { y += dy; if (x >= 0 && y >= 0 && x < W && y < h) on[(std::size_t)y * W + x] = 1; };
            const int l = num(o, "nsLeft"), r = num(o, "nsRight"), t = num(o, "nsTop"), b = num(o, "nsBottom"); const reg_t check = prop(o, "onMeCheck");
            auto shape = [&](reg_t p) { const int n = num(p, "size"); reg_t pts = prop(p, "points"); if (seg().isObject(pts)) pts = prop(pts, "data"); if (n < 3 || n > 200 || !pts.getSegment()) return; const SegmentRef ref = seg().dereference(pts); std::vector<rds::Pt> q;
                for (int i = 0; i < n; ++i) { if (ref.isRaw) { if ((int)ref.maxSize < i * 4 + 4) return; q.push_back({(int16)READ_SCIENDIAN_UINT16(ref.raw + i * 4), (int16)READ_SCIENDIAN_UINT16(ref.raw + i * 4 + 2)}); } else { if (!ref.reg || (int)ref.maxSize / 2 < i * 2 + 2) return; q.push_back({ref.reg[i * 2].toSint16(), ref.reg[i * 2 + 1].toSint16()}); } }
                for (int y = -dy; y < h - dy; ++y) for (int x = 0; x < W; ++x) { bool in = false; for (std::size_t i = 0, j = q.size() - 1; i < q.size(); j = i++) if ((q[i].y > y) != (q[j].y > y) && x < (q[j].x - q[i].x) * (y - q[i].y) / float(q[j].y - q[i].y) + q[i].x) in = !in; if (in) dot(x, y); } };
            if (seg().isObject(check)) { if (num(check, "size") > 0 && prop(check, "points").getSegment()) shape(check); else each(check, shape); }
            else if (r > l && b > t) for (int y = t; y < b; ++y) for (int x = l; x < r; ++x) dot(x, y);
            int x0 = W, yy = h, x1 = 0, y1 = 0; for (int y = 0; y < h; ++y) for (int x = 0; x < W; ++x) if (on[(std::size_t)y * W + x]) { x0 = std::min(x0, x); x1 = std::max(x1, x + 1); yy = std::min(yy, y); y1 = std::max(y1, y + 1); }
            if (x1 <= x0 || std::count(on.begin(), on.end(), 1) * 2 > W * h) return;
            k.x = x0; k.y = yy; k.w = x1 - x0; k.h = y1 - yy; for (int y = yy; y < y1; ++y) k.area.insert(k.area.end(), on.begin() + (std::size_t)y * W + x0, on.begin() + (std::size_t)y * W + x1);
            if (free_ && on[(std::size_t)my * W + mx]) better(k.id, num(o, "y") + dy, false); s.objects.push_back(std::move(k));
        });
        if (best >= 0) (who ? s.onActor : s.onObject) = best;
    }

    // What is said stands in the black strip below the room: it comes up to the lower edge of the room, on a dark board as wide as its lines.
    static void speech(rds::RoomSnapshot &s, const Plane &room, int y1) {
        const Buffer &shown = g_sci->_gfxFrameout->_currentBuffer; const byte *pal = s.palette.data(); if (y1 > H - 12 || s.page) return;
        for (Plane *p : g_sci->_gfxFrameout->_planes) {
            if (p == &room || p->_deleted || p->_priority < room._priority || p->_screenRect.top < y1 - 2 || p->_screenItemList.size() == 0) continue; const Common::Rect r = p->_screenRect; if (r.isEmpty()) continue;
            int x0 = W, x1 = 0, a = H, b = 0, ground = -1; auto lit = [&](byte c) { return pal[c * 3] + pal[c * 3 + 1] + pal[c * 3 + 2] > 90; };
            for (int y = std::max<int>(r.top, y1); y < r.bottom; ++y) { const byte *d = (const byte *)shown.getBasePtr(0, y); for (int x = r.left; x < r.right; ++x) if (lit(d[x])) { x0 = std::min(x0, x); x1 = std::max(x1, x + 1); a = std::min(a, y); b = std::max(b, y + 1); } else ground = d[x]; }
            if (x1 - x0 < 4 || ground < 0 || b - a > s.h / 2) continue; if (ground == 0xFD) ground = 0xFC; const int up = b + 4 - s.h;      // row on the screen -> row of the room
            for (int y = a - 3; y < b + 3; ++y) for (int x = std::max(0, x0 - 4); x < std::min(W, x1 + 4); ++x) { const byte c = y >= a && y < b ? *(const byte *)shown.getBasePtr(x, y) : 0; const bool on = y >= a && y < b && lit(c); if (y - up >= 0 && y - up < s.h) s.text[(std::size_t)(y - up) * W + x] = on ? (c == 0xFD ? 0xFC : c) : (byte)ground; }
        }
    }

    static std::shared_ptr<rds::RoomSnapshot> take(const rds::RoomSnapshot *) {
        auto &fo = *g_sci->_gfxFrameout; const Buffer &shown = fo._currentBuffer; if (shown.w != W || shown.h != H || !state().variables[VAR_GLOBAL]) return nullptr;
        const Plane *room = stage(); if (!room) return nullptr; const auto all = pieces(*room);
        static Bytes full(W * H), top(W * H), v(W * H), on(W * H); std::fill(full.begin(), full.end(), room->_back); std::fill(top.begin(), top.end(), 0);
        std::vector<int> stand; int pics = 0;      // the pieces of the picture, back to front; top: the number of the frontmost one at every dot
        for (auto *q : all) if (isPic(*q)) { ++pics; stand.push_back(q->_priority); if (paint(*q, v, on)) for (int i = 0; i < W * H; ++i) if (on[i]) { full[i] = v[i]; top[i] = (uint8_t)std::min(pics, 255); } }
        if (!pics) return nullptr;
        auto same = [&](int y) { return std::all_of(full.begin() + y * W, full.begin() + (y + 1) * W, [&](uint8_t c) { return c == full[(std::size_t)y * W]; }); };
        int y0 = room->_screenRect.top, y1 = std::min<int>(H, room->_screenRect.bottom); while (y0 < y1 && same(y0)) ++y0; while (y1 > y0 && same(y1 - 1)) --y1; if (y1 - y0 < 60) return nullptr;      // black bars above and below are not part of the room
        const int h = y1 - y0; const std::size_t n = (std::size_t)W * h, off = (std::size_t)y0 * W; auto cut = [&](const Bytes &b) { return Bytes(b.begin() + off, b.begin() + off + n); };
        auto out = std::make_shared<rds::RoomSnapshot>(); auto &s = *out; s.game = g_sci->getGameIdStr(); s.where = state().currentRoomNumber(); s.room = room->_pictureId; s.w = W; s.h = h; s.viewW = W; s.viewH = H; s.viewTop = y0; s.ego = 1; s.lightsOn = true;
        s.clean = cut(full); s.picture = s.clean; g_sci->_gfxPalette32->getHardwarePalette(); { const byte *hw = g_sci->_gfxPalette32->getHardwarePalette(); std::copy_n(hw, 768, s.palette.begin()); }
        s.native.resize(n); for (int y = 0; y < h; ++y) memcpy(&s.native[(std::size_t)y * W], shown.getBasePtr(0, y + y0), W);
        for (int l = 2; l <= pics; ++l) { Bytes m(n); for (std::size_t i = 0; i < n; ++i) m[i] = top[off + i] >= l; s.masks.push_back(std::move(m)); s.maskStand.push_back(std::clamp(stand[l - 1] + room->_gameRect.top - y0, 0, h)); }
        const reg_t ego = global(kGlobalVarEgo); int before = 0; Bytes known(full);
        for (auto *q : all) {
            if (isPic(*q)) { ++before; if (paint(*q, v, on)) for (int i = 0; i < W * H; ++i) if (on[i]) known[i] = v[i]; continue; }
            const bool shade = q->getCelObj()._remap; if (!paint(*q, v, on, shade ? &known : nullptr)) continue;
            rds::ActorSprite a; a.id = q->_object == ego ? 1 : (q->_object.isNumber() ? 5000 + (int)q->_object.getOffset() : idOf(q->_object) + 1); a.room = s.room; a.costume = q->_celInfo.resourceId; a.layer = q->_priority; a.facing = q->_celInfo.loopNo;
            a.x = q->_position.x; a.y = (q->_fixedPriority && q->_priority > 0 && q->_priority < H ? q->_priority : q->_position.y) + room->_gameRect.top - y0; a.elevation = 0; a.scaleX = std::clamp(q->_ratioX.getNumerator() * 255 / std::max(1, q->_ratioX.getDenominator()), 1, 255); a.scaleY = std::clamp(q->_ratioY.getNumerator() * 255 / std::max(1, q->_ratioY.getDenominator()), 1, 255);
            const Common::Rect r = q->_screenRect; const int t = std::max<int>(r.top, y0), b = std::min<int>(r.bottom, y1); if (b <= t) continue;
            a.bx = r.left; a.by = t - y0; a.bw = r.width(); a.bh = b - t; a.pixels.resize((std::size_t)a.bw * a.bh); a.alpha.resize(a.pixels.size()); bool any = false;
            for (int y = t; y < b; ++y) for (int x = r.left; x < r.right; ++x) { const std::size_t i = (std::size_t)y * W + x, d = (std::size_t)(y - t) * a.bw + x - r.left; if (!on[i]) continue; any = true; a.pixels[d] = v[i]; a.alpha[d] = 255; known[i] = v[i]; }
            // Its row only says who hides whom: a coat on the wall or a cup on a table lies on what is behind it, a chair stands where it ends.
            if (const int low = r.bottom - y0 - a.y; a.id != 1) { if (a.y >= h && r.bottom >= y1 - 1) a.y = h; else if (low < -8 || a.y < 0) a.box = -1; else if (low > 3) a.y = r.bottom - y0; }
            if (a.box && r.width() * r.height() > 9000 && std::count(a.alpha.begin(), a.alpha.end(), 255) * 2 < (std::ptrdiff_t)a.alpha.size()) { a.box = 0; a.y = h; }      // big lettering ("Day 7") hangs in front
            a.zplane = before < pics ? before : 0;      // masks[k] = everything from piece k + 2 on
            if (any && before) s.actors.push_back(std::move(a));
        }
        s.inputOn = handsOn(); windows(s, *room, y0, y1); buttons(s); pointer(s.cursor);
        s.text.assign(n, 0xFD); wrong = 0; for (std::size_t i = 0; i < n; ++i) if (known[off + i] != s.native[i] && !rds::covered(s, (int)(i % W), (int)(i / W) + y0)) { ++wrong; s.text[i] = s.native[i] == 0xFD ? 0xFC : s.native[i]; }
        speech(s, *room, y1);
        if (!s.page) things(s, *room, all, top, y0);
        uint64 x = 1469598103934665603ull; for (byte c : s.clean) x = (x ^ c) * 1099511628211ull; s.roomHash = x;
        return out;
    }
    static void show(int pic) { if (auto *p = const_cast<Plane *>(stage())) { p->deleteAllPics(); p->_pictureId = pic; p->addPicInternal(pic, nullptr, false); g_sci->_gfxFrameout->frameOut(true); } }      // tools: one of the pictures
    inline static int wrong = 0;
    static void vars() {
        auto &fo = *g_sci->_gfxFrameout; printf("SCI32 room %d unexplained %d buffer %dx%d\n", state().currentRoomNumber(), wrong, fo._currentBuffer.w, fo._currentBuffer.h);
        for (Plane *p : fo._planes) {
            printf(" plane %s type %d pic %d pri %d screen %d,%d %dx%d back %d\n", p->_object.isNumber() ? "-" : seg().getObjectName(p->_object), p->_type, p->_pictureId, p->_priority, p->_screenRect.left, p->_screenRect.top, p->_screenRect.width(), p->_screenRect.height(), p->_back);
            for (uint i = 0; i < p->_screenItemList.size(); ++i) if (const ScreenItem *q = p->_screenItemList[i]) printf("   %s %s pri %d%s at %d,%d z %d rect %d,%d %dx%d scale %d remap %d\n", q->_object.isNumber() ? "-" : seg().getObjectName(q->_object), q->_celInfo.toString().c_str(), q->_priority, q->_fixedPriority ? "!" : "", q->_position.x, q->_position.y, q->_z, q->_screenRect.left, q->_screenRect.top, q->_screenRect.width(), q->_screenRect.height(), q->_scale.signal, q->_celObj ? (int)q->_celObj->_remap : -1);
        }
        if (getenv("RDS_SCENES")) for (auto t : {kResourceTypePic, kResourceTypeScript}) { printf("LIST %s", t == kResourceTypePic ? "pics" : "scripts"); auto l = g_sci->getResMan()->listResources(t); std::vector<int> v; for (auto &r : l) v.push_back(r.getNumber()); std::sort(v.begin(), v.end()); for (int i : v) printf(" %d", i); puts(""); }
        if (const char *k = getenv("RDS_METHODS")) for (int g = atoi(k), i = 0; i < 2; ++i) for (reg_t o = i ? (elements(global(g)).empty() ? NULL_REG : elements(global(g))[1]) : global(g); seg().isObject(o); ) {
            const Object *q = seg().getObject(o); printf("METHODS %s:", seg().getObjectName(o)); for (uint m = 0; m < q->getMethodCount(); ++m) printf(" %s", g_sci->getKernel()->getSelectorName(q->getFuncSelector(m)).c_str()); puts(""); const reg_t up = q->getSuperClassSelector(); if (up == o) break; o = up;
        }
        fflush(stdout);
    }
};
} // namespace Sci

namespace rds {
using Cap = Sci::RdsSci32Capture;
bool sci32() { return Sci::g_sci && Sci::g_sci->_gfxFrameout; }
// Only Gabriel Knight has room files; the other games of this engine stay on a flat screen.
std::shared_ptr<RoomSnapshot> sci32Capture(const RoomSnapshot *prev) { return Sci::g_sci->getGameId() == Sci::GID_GK1 ? Cap::take(prev) : nullptr; }
bool sci32ChooseAct(int a) { return Cap::choose(a); }
void sci32Show(int pic) { Cap::show(pic); }
void sci32Vars() { if (const char *film = getenv("RDS_FILM")) { Sci::g_rdsSciHook(7); Sci::g_sci->_video32->getSEQPlayer().play(film, 6, 0, 0); Sci::g_rdsSciHook(8); return; } Cap::vars(); }      // tools: a film by its name
}
