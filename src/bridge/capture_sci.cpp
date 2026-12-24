// SPDX-License-Identifier: GPL-3.0-or-later
// Sierra's SCI engine (versions 0 to 1.1): room picture, priorities, the cast, windows over the room.
//
// The engine draws a picture with a priority for every pixel, then its cast: a sprite's pixel is seen where its own priority is not below
// the picture's. It takes most of the cast off the screen again right after showing it. So the empty room is copied when the picture is
// drawn, and every member of the cast is drawn once more, alone, into buffers of our own. What neither explains is a window or text.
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
#include "sci/graphics/palette16.h"
#include "sci/graphics/animate.h"
#include "sci/graphics/cache.h"
#include "sci/graphics/paint16.h"
#include "sci/graphics/ports.h"
#include "sci/graphics/screen.h"
#include "sci/graphics/view.h"
#include "sci_objects.h"
#include "capture_sci.h"
#include "capture_sci32.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>

namespace Sci {
extern void (*g_rdsSciHook)(int);

struct RdsSciCapture : RdsSciObjects {
    using Bytes = std::vector<uint8_t>;
    static constexpr int W = 320, H = 200;
    struct One { rds::ActorSprite a; int priority = 0; reg_t object; };
    inline static Bytes back, prio, control, wasV, wasP;
    inline static std::vector<One> cast;
    inline static std::map<uint32, int> ids;
    inline static int pic = -1, drawing = -1, version = 0; inline static bool mirrored = false, busy = false, more = false;
    inline static void (*tell)(rds::SciEvent) = nullptr;

    static GfxScreen &screen() { return *g_sci->_gfxScreen; }
    static bool plain() { auto *s = g_sci ? g_sci->_gfxScreen : nullptr; return s && s->_width == W && s->_height == H && s->_displayWidth == W; }
    static void reset() { back.clear(); prio.clear(); control.clear(); cast.clear(); ids.clear(); pic = drawing = -1; busy = false; barAt = -1; user = NULL_REG; }

    static void hook(int part) {
        if (part == 20) { if (tell) tell(rds::SciEvent::Frame); return; }      // the engine of 1993 and later has shown a frame
        if (part == 7 || part == 8) { cast.clear(); if (tell) tell(part == 7 ? rds::SciEvent::Movie : rds::SciEvent::MovieOver); return; }
        if (part == 4) { if (tell) tell(rds::SciEvent::Frame); return; }
        if (!plain()) return;
        auto &s = screen(); const int n = W * H; auto copy = [&](Bytes &b, const byte *p) { b.assign(p, p + n); };
        if (part == -1) { more = true; part = 1; }                  // a picture drawn over the picture
        if (part >= 10) drawing = part - 10;
        else if (part == 0 || part == 9) { copy(back, s._visualScreen); copy(prio, s._priorityScreen); copy(control, s._controlScreen); pic = drawing; mirrored = part == 9; more = false; cast.clear(); ++version; }
        else if (part == 1) { copy(wasV, s._visualScreen); copy(wasP, s._priorityScreen); }
        else if (part == 2 && (int)back.size() == n && (int)wasV.size() == n) { for (int i = 0; i < n; ++i) if (s._visualScreen[i] != wasV[i] || s._priorityScreen[i] != wasP[i]) { back[i] = s._visualScreen[i]; prio[i] = s._priorityScreen[i]; } copy(control, s._controlScreen); ++version; }
        else if (part == 3) takeCast();
        else if (part == 5) busy = true; else if (part == 6) busy = false;
    }

    static int idOf(reg_t o) { auto &i = ids[(uint32)o.getSegment() << 16 | o.getOffset()]; if (!i) i = (int)ids.size(); return i; }

    static void takeCast() {
        auto &s = screen(); auto &an = *g_sci->_gfxAnimate; auto &ports = *g_sci->_gfxPorts; const Port *port = ports.getPort();
        static Bytes v(W * H), p(W * H), c(W * H); cast.clear();
        byte *const keep[4] = {s._visualScreen, s._priorityScreen, s._controlScreen, s._displayScreen};
        static Bytes d(W * H); s._visualScreen = v.data(); s._priorityScreen = p.data(); s._controlScreen = c.data(); s._displayScreen = d.data();
        const reg_t ego = g_sci->getEngineState()->variables[VAR_GLOBAL][kGlobalVarEgo];
        for (auto it = an._list.begin(); it != an._list.end(); ++it) {
            if ((it->signal & kSignalHidden) && !(it->signal & kSignalAlwaysUpdate)) continue;
            Common::Rect r = it->celRect; r.clip(port->rect); if (r.isEmpty()) continue; r.translate(port->left, port->top); r.clip(Common::Rect(W, H)); if (r.isEmpty()) continue;
            One o; o.object = it->object; o.priority = it->priority; auto &a = o.a; a.id = it->object == ego ? 1 : idOf(it->object) + 1; a.costume = it->viewId;
            a.x = it->x + port->left; a.y = it->y + port->top; a.elevation = it->z; a.scaleX = std::min(255, it->scaleX * 2 - 1); a.scaleY = std::min(255, it->scaleY * 2 - 1); a.facing = it->loopNo; a.layer = it->priority;
            a.bx = r.left; a.by = r.top; a.bw = r.width(); a.bh = r.height(); a.pixels.resize((std::size_t)a.bw * a.bh); a.alpha.assign(a.pixels.size(), 255);
            for (int pass = 0; pass < 2; ++pass) {
                for (int y = r.top; y < r.bottom; ++y) { memset(&v[y * W + r.left], pass ? 255 : 0, r.width()); memset(&p[y * W + r.left], 0, r.width()); }
                g_sci->_gfxPaint16->drawCel(it->viewId, it->loopNo, it->celNo, it->celRect, it->priority, it->paletteNo, it->scaleX, it->scaleY, it->scaleSignal);
                for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) { const uint8_t q = v[(y + r.top) * W + r.left + x]; auto &px = a.pixels[(std::size_t)y * a.bw + x]; if (!pass) px = q; else if (px != q) { px = 0; a.alpha[(std::size_t)y * a.bw + x] = 0; } }
            }
            if (std::find(a.alpha.begin(), a.alpha.end(), 255) != a.alpha.end()) cast.push_back(std::move(o));
        }
        s._visualScreen = keep[0]; s._priorityScreen = keep[1]; s._controlScreen = keep[2]; s._displayScreen = keep[3];
        // Whoever has the higher priority hides the others, whatever the order they are drawn in.
        std::stable_sort(cast.begin(), cast.end(), [](auto &a, auto &b) { return a.priority < b.priority; });
    }

    // --- the bar of icons and the inventory (SCI 1.1)
    struct Bar { std::vector<std::pair<int, int>> icons; int box = -1, item = -1, cut = 5; bool texts = false; int deeds = -1, magic = -1, at = 60; };      // at: from where on to look for the bar among the globals      // texts: things have a text of their own, no number       // number of the icon, what it does here
    static const Bar &barOf() {
        static const Bar kq6{{{0, rds::ActWalk}, {2, rds::ActLook}, {1, rds::ActUse}, {3, rds::ActTalk}}, 5, 4}, sq4{{{0, rds::ActWalk}, {1, rds::ActLook}, {2, rds::ActUse}, {3, rds::ActTalk}, {4, rds::ActSmell}, {5, rds::ActTaste}}, 7, 6, 2, true},
            qfg{{{1, rds::ActWalk}, {2, rds::ActLook}, {3, rds::ActUse}, {4, rds::ActTalk}}, 8, 7, 2, false, 5, 6, 69}, none;
        switch (g_sci->getGameId()) { case GID_KQ6: return kq6; case GID_SQ4: return sq4; case GID_QFG1VGA: return qfg; default: return none; }
    }
    // One cel, alone. `cut`: take that much off all round (the frame of a button).
    static rds::UiPiece picture(int view, int loop, int cel, int cut = 0) {
        rds::UiPiece q; auto &gfx = *g_sci; GfxView *v = gfx._gfxCache->getView(view); if (!v || loop >= v->getLoopCount() || cel >= v->getCelCount(loop)) return q;
        const int w = std::min<int>(v->getWidth(loop, cel), W), h = std::min<int>(v->getHeight(loop, cel), H); if (w - 2 * cut < 4 || h - 2 * cut < 4) return q;
        static Bytes a(W * H), p(W * H), c(W * H), d(W * H); auto &s = screen(); byte *const keep[4] = {s._visualScreen, s._priorityScreen, s._controlScreen, s._displayScreen}; Port *const port = gfx._gfxPorts->_curPort; Port whole(0); whole.rect = Common::Rect(W, H);
        s._visualScreen = a.data(); s._priorityScreen = p.data(); s._controlScreen = c.data(); s._displayScreen = d.data(); gfx._gfxPorts->_curPort = &whole; Bytes first;
        for (int pass = 0; pass < 2; ++pass) { std::fill(a.begin(), a.end(), pass ? 255 : 0); std::fill(p.begin(), p.end(), 0); gfx._gfxPaint16->drawCel(view, loop, cel, Common::Rect(w, h), 15, 0); if (!pass) first = a; }
        s._visualScreen = keep[0]; s._priorityScreen = keep[1]; s._controlScreen = keep[2]; s._displayScreen = keep[3]; gfx._gfxPorts->_curPort = port;
        q.w = w - 2 * cut; q.h = h - 2 * cut; for (int y = cut; y < h - cut; ++y) for (int x = cut; x < w - cut; ++x) { const int i = y * W + x; q.pixels.push_back(first[i]); q.alpha.push_back(first[i] == a[i] ? 255 : 0); } return q;
    }
    static constexpr int kInventory = 9, kActive = 0x20;
    static inline int barAt = -1; static inline reg_t user;       // not in the same place in all games: told by what they have
    static reg_t bar() {
        const int sel = g_sci->getKernel()->findSelector("curIcon"); if (barAt >= 0 && has(global(barAt), sel)) return global(barAt);
        barAt = -1; for (int i = barOf().at, n = state().variablesMax[VAR_GLOBAL]; i < n && i < 130; ++i) if (has(global(i), sel)) { barAt = i; break; } return barAt < 0 ? NULL_REG : global(barAt);
    }
    static reg_t player() {
        auto is = [](reg_t o) { auto *k = g_sci->getKernel(); return has(o, k->findSelector("input")) || has(o, k->findSelector("canInput")); }; if (is(global(kGlobalVarUser))) return global(kGlobalVarUser);
        if (!is(user)) user = seg().findObjectByName("User", 0); return is(user) ? user : NULL_REG;
    }
    static bool boxOpen() { return barOf().box >= 0 && (num(global(kInventory), "state") & kActive); }
    static bool handsOn() {
        const reg_t user = player(), game = global(kGlobalVarGame); auto off = [](reg_t o, const char *n) { return has(o, g_sci->getKernel()->findSelector(n)) && !num(o, n); };
        return !off(user, "input") && !off(user, "canInput") && !off(user, "controls") && !off(user, "canControl") && !off(game, "isHandsOn");
    }
    static void buttons(rds::RoomSnapshot &s) {
        const Bar &b = barOf(); const auto icons = elements(bar()); if (b.icons.empty() || icons.size() <= (std::size_t)b.box) return;
        static std::map<int, rds::UiPiece> had; static std::string of; if (of != s.game) { had.clear(); of = s.game; }
        auto pic = [&](int view, int loop, int cel, int cut) -> const rds::UiPiece & { auto &p = had[view << 12 | loop << 6 | cel]; if (!p.w) p = picture(view, loop, cel, cut); return p; };
        const reg_t now = prop(bar(), "curIcon"); auto works = [&](reg_t o) { return !(num(o, "signal") & 4); }; s.pointer = true;
        if (const int r = s.where; g_sci->getGameId() == GID_QFG1VGA && (r < 10 || r == 100 || (r > 170 && r < 300) || r >= 400)) return;      // the title, the hero's page, fights: nothing to do with the bar
        auto put = [&](int icon, int act) { const reg_t o = icons[icon]; s.bar.push_back(pic(num(o, "view"), num(o, "loop"), 0, b.cut)); s.bar.back().id = act; };
        for (auto [icon, act] : b.icons) { if (icons[icon] == now) s.act = act; if (works(icons[icon]) || icons[icon] == now) put(icon, act); }
        if (const reg_t thing = prop(bar(), "curInvIcon"); seg().isObject(thing) && works(icons[b.item])) { s.bar.push_back(pic(num(thing, "view"), num(thing, "loop"), num(thing, "cel"), 0)); s.bar.back().id = rds::ActItem; if (icons[b.item] == now) s.act = rds::ActItem; }
        if (b.deeds >= 0 && works(icons[b.deeds])) put(b.deeds, rds::ActDeeds);
        if (b.magic >= 0 && works(icons[b.magic])) put(b.magic, rds::ActMagic);
        put(b.box, rds::ActBox);
    }
    // Brings the wanted button up as a player would: the right mouse button goes from one to the next; the inventory by its picture in the bar.
    static bool choose(int act) {
        static int wait = 0, clicks = 0, want = 0; const Bar &b = barOf(); if (b.icons.empty()) return true; if (act != want) { want = act; clicks = wait = 0; }
        if (wait > 0) { --wait; return false; } const auto icons = elements(bar()); auto done = [&] { want = 0; return true; };
        if (icons.size() <= (std::size_t)b.box || !handsOn() || boxOpen()) return done(); if (++clicks > 12) return done();
        if (rds::opens(act)) {
            const int at = act == rds::ActBox ? b.box : act == rds::ActDeeds ? b.deeds : b.magic; if (at < 0) return done(); const reg_t o = icons[at]; if (clicks == 1) { rds::hostMouse(300, 1, 0); wait = 12; return false; }
            if (clicks < 4) { rds::hostMouse((num(o, "nsLeft") + num(o, "nsRight")) / 2, 14, clicks - 2); wait = clicks == 2 ? 6 : 30; return false; } return done();
        }
        const reg_t now = prop(bar(), "curIcon"); int is = icons[b.item] == now ? rds::ActItem : 0; for (auto [icon, a] : b.icons) if (icons[icon] == now) is = a;
        if (is == act) return done(); rds::hostMouse(-1, -1, 2); wait = 4; return false;
    }

    // What the pointer can be on: members of the cast and places in the picture that have a name.
    static bool named(reg_t o) { return num(o, "noun") || (barOf().texts && has(o, g_sci->getKernel()->findSelector("lookStr"))); }
    static void things(rds::RoomSnapshot &s, const Bytes &over) {
        const int top = s.viewTop, h = s.h; const auto mouse = g_system->getEventManager()->getMousePos(); int best = -1, bestY = -30000; bool who = false;
        const bool free_ = s.inputOn && mouse.x >= 0 && mouse.y >= top && mouse.x < W && mouse.y < top + h && !over[(std::size_t)(mouse.y - top) * W + mouse.x];
        auto better = [&](int id, int y, bool cast_) { if (y >= bestY) { bestY = y; best = id; who = cast_; } };
        for (auto &o : cast) if (o.a.id != 1 && named(o.object) && free_) { const auto &a = o.a; const int x = mouse.x - a.bx, y = mouse.y - a.by; if (x >= 0 && y >= 0 && x < a.bw && y < a.bh && prio[(std::size_t)mouse.y * W + mouse.x] <= o.priority) better(a.id, a.y, true); }
        each(global(32), [&](reg_t o) {
            if (!named(o)) return; rds::RoomObject k; k.id = 10000 + idOf(o); k.state = 1; k.usable = true;
            Bytes on(W * h); const int l = num(o, "nsLeft"), r = num(o, "nsRight"), t = num(o, "nsTop"), b = num(o, "nsBottom"); const reg_t check = prop(o, "onMeCheck");
            auto dot = [&](int x, int y) { if (x >= 0 && y >= 0 && x < W && y < h) on[(std::size_t)y * W + x] = 1; };
            const bool frame = l || r || t || b; if (seg().isObject(check)) {
                auto shape = [&](reg_t p) { const int n = num(p, "size"); const reg_t pts = prop(p, "points"); if (n < 3 || n > 200 || !pts.getSegment()) return; std::vector<rds::Pt> q; const SegmentRef ref = seg().dereference(pts); for (int i = 0; i < n; ++i) { if (ref.isRaw) { if ((int)ref.maxSize < i * 4 + 4) return; q.push_back({(int16)READ_SCIENDIAN_UINT16(ref.raw + i * 4), (int16)READ_SCIENDIAN_UINT16(ref.raw + i * 4 + 2)}); } else { if ((int)ref.maxSize / 2 < i * 2 + 2) return; q.push_back({ref.reg[i * 2].toSint16(), ref.reg[i * 2 + 1].toSint16()}); } }
                    for (int y = 0; y < h; ++y) for (int x = 0; x < W; ++x) { bool in = false; for (std::size_t i = 0, j = q.size() - 1; i < q.size(); j = i++) if ((q[i].y > y) != (q[j].y > y) && x < (q[j].x - q[i].x) * (y - q[i].y) / float(q[j].y - q[i].y) + q[i].x) in = !in; if (in) dot(x, y); } };
                if (num(check, "size") > 0 && prop(check, "points").getSegment()) shape(check); else each(check, shape);
            }
            else if (const int bits = (uint16)check.toSint16(); bits && bits != 26505) { for (int y = 0; y < h; ++y) for (int x = 0; x < W; ++x) if (bits >> (control[(std::size_t)(y + top) * W + x] & 15) & 1) dot(x, y); }
            else if (frame) std::fill(on.begin(), on.end(), 1);
            if (frame) for (int y = 0; y < h; ++y) for (int x = 0; x < W; ++x) if (x < l || x >= r || y < t || y >= b) on[(std::size_t)y * W + x] = 0;
            int x0 = W, y0 = h, x1 = 0, y1 = 0; for (int y = 0; y < h; ++y) for (int x = 0; x < W; ++x) if (on[(std::size_t)y * W + x]) { x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = std::max(y1, y + 1); }
            if (x1 <= x0 || std::count(on.begin(), on.end(), 1) * 2 > W * h) return;       // nothing, or just the whole room
            k.x = x0; k.y = y0; k.w = x1 - x0; k.h = y1 - y0; for (int y = y0; y < y1; ++y) k.area.insert(k.area.end(), on.begin() + (std::size_t)y * W + x0, on.begin() + (std::size_t)y * W + x1);
            if (free_ && on[(std::size_t)(mouse.y - top) * W + mouse.x]) better(k.id, num(o, "y"), false);
            s.objects.push_back(std::move(k));
        });
        if (best >= 0) (who ? s.onActor : s.onObject) = best;
    }

    // Windows are solid: a pixel that happens to have the colour of the room behind it is part of the window all the same.
    static void close(Bytes &on, int w, int h) {
        Bytes out(on.size()); std::vector<int> st; auto go = [&](int x, int y) { if (x < 0 || y < 0 || x >= w || y >= h) return; const int i = y * w + x; if (!on[i] && !out[i]) { out[i] = 1; st.push_back(i); } };
        for (int x = 0; x < w; ++x) { go(x, 0); go(x, h - 1); } for (int y = 0; y < h; ++y) { go(0, y); go(w - 1, y); }
        while (!st.empty()) { const int i = st.back(); st.pop_back(); go(i % w - 1, i / w); go(i % w + 1, i / w); go(i % w, i / w - 1); go(i % w, i / w + 1); }
        for (std::size_t i = 0; i < on.size(); ++i) on[i] = !out[i];
    }

    static std::shared_ptr<rds::RoomSnapshot> take(const rds::RoomSnapshot *prev) {
        if (!plain() || busy || pic < 0 || (int)back.size() != W * H || !state().variables[VAR_GLOBAL]) return nullptr;
        const Port *win = g_sci->_gfxPorts->_picWind; if (!win) return nullptr;
        const int top = std::clamp<int>(win->top + win->rect.top, 0, 100), h = std::min(H, win->top + win->rect.bottom) - top; if (h < 40) return nullptr;
        auto out = std::make_shared<rds::RoomSnapshot>(); auto &s = *out; const std::size_t n = (std::size_t)W * h, off = (std::size_t)top * W;
        s.game = g_sci->getGameIdStr(); s.where = global(kGlobalVarCurrentRoomNo).toUint16(); s.room = (more || s.where == 781) && s.where ? s.where : pic; s.w = W; s.h = h; s.viewW = W; s.viewH = H; s.viewTop = top; s.camLeft = 0; s.ego = 1; s.lightsOn = true;
        s.clean.assign(back.begin() + off, back.begin() + off + n); s.picture = s.clean;
        screen().grabPalette(s.palette.data(), 0, 256);
        const Graphics::Surface *seen = g_system->lockScreen(); s.native.resize(n); Bytes all(W * H);
        for (int y = 0; y < H; ++y) memcpy(&all[(std::size_t)y * W], seen->getBasePtr(0, y), W);
        g_system->unlockScreen(); std::copy_n(all.begin() + off, n, s.native.begin());
        // A mask for every priority there is: what hides a member of the cast is anything above its own.
        bool there[256] = {}; for (std::size_t i = 0; i < n; ++i) there[prio[off + i]] = true;
        std::vector<int> levels; for (int p = 1; p < 256; ++p) if (there[p]) levels.push_back(p);
        for (int p : levels) { Bytes m(n); for (std::size_t i = 0; i < n; ++i) m[i] = prio[off + i] >= p; s.masks.push_back(std::move(m)); s.maskStand.push_back(std::max(0, g_sci->_gfxPorts->kernelPriorityToCoordinate(p) - top + win->top)); }
        Bytes known(s.picture), high(prio.begin() + off, prio.begin() + off + n);
        std::map<uint32, const decltype(cast)::value_type *> bodies;      // heads drawn on their own (Space Quest IV) stand where the body stands
        auto key = [](reg_t r) { return (uint32)r.getSegment() << 16 | r.getOffset(); };
        for (auto &o : cast) if (const reg_t h = prop(o.object, "_head"); seg().isObject(h)) bodies[key(h)] = &o;
        for (auto &o : cast) {
            auto a = o.a; if (auto b = bodies.find(key(o.object)); b != bodies.end()) { a.x = b->second->a.x; a.y = b->second->a.y; a.elevation = b->second->a.elevation; } a.by -= top; const bool head = bodies.count(key(o.object)); a.y -= top; a.room = pic; a.zplane = 0; for (std::size_t i = 0; i < levels.size(); ++i) if (levels[i] > o.priority) { a.zplane = (int)i + 1; break; }
            for (int y = std::max(0, -a.by); y < a.bh && a.by + y < h; ++y) for (int x = 0; x < a.bw; ++x) if (const std::size_t i = (std::size_t)y * a.bw + x, d = (std::size_t)(a.by + y) * W + a.bx + x; a.alpha[i] && high[d] <= o.priority) known[d] = a.pixels[i];
            if (head) for (auto &m : s.actors) if (m.id == bodies[key(o.object)]->a.id && m.zplane == a.zplane) {      // one picture of both: they never come apart
                const int x0 = std::min(m.bx, a.bx), y0 = std::min(m.by, a.by), w = std::max(m.bx + m.bw, a.bx + a.bw) - x0, hh = std::max(m.by + m.bh, a.by + a.bh) - y0; auto pixels = m.pixels; auto alpha = m.alpha; pixels.assign((std::size_t)w * hh, 0); alpha.assign((std::size_t)w * hh, 0);
                for (auto *q : {&m, &a}) for (int y = 0; y < q->bh; ++y) for (int x = 0; x < q->bw; ++x) if (const std::size_t i = (std::size_t)y * q->bw + x, d = (std::size_t)(q->by - y0 + y) * w + q->bx - x0 + x; q->alpha[i]) { pixels[d] = q->pixels[i]; alpha[d] = q->alpha[i]; }
                m.bx = x0; m.by = y0; m.bw = w; m.bh = hh; m.pixels = std::move(pixels); m.alpha = std::move(alpha); a.bw = 0; break;
            }
            if (a.bw) s.actors.push_back(std::move(a));
        }
        Bytes over(n); for (std::size_t i = 0; i < n; ++i) over[i] = known[i] != s.native[i]; close(over, W, h);
        s.inputOn = handsOn(); const bool open = boxOpen(); buttons(s);
        if (s.pointer && (num(bar(), "state") & kActive)) for (int i = 0, m = std::max(0, num(bar(), "height") - top) * W; i < m; ++i) over[i] = 0;        // its place is taken by our row of buttons
        if (open) {                                      // the inventory: one board, and the places on it that can be clicked
            s.page = rds::RoomSnapshot::Box; s.bar.clear(); int x0 = W, y0 = h, x1 = 0, y1 = 0; for (int y = 0; y < h; ++y) for (int x = 0; x < W; ++x) if (over[(std::size_t)y * W + x]) { x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = std::max(y1, y + 1); }
            if (x1 > x0) { rds::UiPiece q; q.id = 3000; q.x = x0; q.y = y0 + top; q.w = x1 - x0; q.h = y1 - y0; for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) { const std::size_t i = (std::size_t)y * W + x; q.pixels.push_back(s.native[i]); q.alpha.push_back(over[i] ? 255 : 0); } s.ui.push_back(std::move(q)); }
            const Port *box = nullptr; for (Port *p : g_sci->_gfxPorts->_windowList) if (p->isWindow() && p != g_sci->_gfxPorts->_picWind) { box = p; break; }
            const reg_t ok = prop(global(kInventory), "okButton"); int id = 1; if (box) each(global(kInventory), [&](reg_t o) { ++id; const int l = num(o, "nsLeft"), t = num(o, "nsTop"), w = num(o, "nsRight") - l, b = num(o, "nsBottom") - t; if (w < 3 || b < 3 || (num(o, "signal") & 4)) return; rds::UiPiece q; q.id = id; q.x = l + box->left; q.y = t + box->top; q.w = w; q.h = b; q.pixels.assign((std::size_t)w * b, 0); q.alpha.assign(q.pixels.size(), 0); if (o == ok) s.shut = {q.x + w / 2, q.y + b / 2}; s.ui.push_back(std::move(q)); });
        }
        // Colour 253 stands for "nothing" in the text layer; a game that writes with it gets the colour next to it.
        int near = 0, best = 1 << 30; for (int c = 0; c < 256; ++c) if (c != 0xFD) { int d = 0; for (int k = 0; k < 3; ++k) { const int e = s.palette[c * 3 + k] - s.palette[0xFD * 3 + k]; d += e * e; } if (d < best) { best = d; near = c; } }
        for (std::size_t i = 0; i < n; ++i) if (over[i] && s.native[i] == 0xFD) s.native[i] = (byte)near;
        s.text.assign(n, 0xFD); for (std::size_t i = 0; i < n; ++i) if (over[i] && (!open || known[i] != s.native[i])) s.text[i] = s.native[i];
        if (open) std::fill(s.text.begin(), s.text.end(), 0xFD);
        things(s, over); if (open) s.onActor = s.onObject = 0;
        uint64 x = 1469598103934665603ull; for (byte b : s.clean) x = (x ^ b) * 1099511628211ull; s.roomHash = x;
        rds::gamePointer(s.cursor);
        return out;
    }

    static void place(int x, int y) { const reg_t ego = global(kGlobalVarEgo); if (!seg().isObject(ego)) return; writeSelectorValue(&seg(), ego, SELECTOR(x), x); writeSelectorValue(&seg(), ego, SELECTOR(y), y); }
    static void vars() {
        static std::map<int, uint32> old; auto &st = state(); printf("SCI pic %d room %d input user\n", pic, st.currentRoomNumber());
        const int n = st.variablesMax[VAR_GLOBAL];
        for (int i = 0; i < n; ++i) { const reg_t v = global(i); const uint32 k = (uint32)v.getSegment() << 16 | v.getOffset(); const bool had = old.count(i); if (had && old[i] == k) continue; if (had || seg().isObject(v)) printf(" %d:%s%s", i, had ? (std::to_string(old[i]) + ">").c_str() : "", seg().isObject(v) ? seg().getObjectName(v) : std::to_string(k).c_str()); old[i] = k; }
        puts("");
        for (auto &o : cast) printf("  cast %d %s view %d loop %d at %d,%d z %d pri %d rect %d,%d %dx%d\n", o.a.id, seg().getObjectName(o.object), o.a.costume, o.a.facing, o.a.x, o.a.y, o.a.elevation, o.priority, o.a.bx, o.a.by, o.a.bw, o.a.bh);
        if (const char *k = getenv("RDS_LOOK")) { const reg_t o = global(atoi(k)); auto show = [&](reg_t o) { if (!seg().isObject(o)) { printf("  %04x:%04x\n", o.getSegment(), o.getOffset()); return; } const Object *q = seg().getObject(o); printf("  %s:", seg().getObjectName(o)); const Object *cl = q->getClass(&seg()); if (!cl) cl = q; for (uint i = 0; i < q->getVarCount() && i < cl->getVarCount(); ++i) if (const uint sel = cl->getVarSelector(i); sel < g_sci->getKernel()->getSelectorNamesSize()) { const reg_t v = q->getVariable(i); printf(" %s=%s", g_sci->getKernel()->getSelectorName(sel).c_str(), seg().isObject(v) ? seg().getObjectName(v) : v.getSegment() ? "ptr" : std::to_string(v.toSint16()).c_str()); } puts(""); }; show(o); each(o, show); if (seg().isObject(o)) if (const reg_t s = prop(o, "script"); seg().isObject(s)) show(s); }
        fflush(stdout);
    }
};
} // namespace Sci

namespace rds {
using Cap = Sci::RdsSciCapture;
void sciStart(void (*what)(SciEvent)) { Cap::reset(); Cap::tell = what; Sci::g_rdsSciHook = what ? Cap::hook : nullptr; }
std::shared_ptr<RoomSnapshot> sciCapture(const RoomSnapshot *prev) { return sci32() ? sci32Capture(prev) : Cap::take(prev); }
bool sciChooseAct(int a) { if (sci32()) return sci32ChooseAct(a); return !Cap::plain() || Cap::choose(a); }
void sciJump(int room) {
    if (room < 100000) { Cap::state().setRoomNumber(room); return; }
    if (sci32()) { sci32Show(room - 100000); return; }
    Sci::g_sci->_gfxPaint16->kernelDrawPicture(room - 100000, 100, false, false, false, 0); Sci::g_sci->_gfxPalette16->setOnScreen(); Sci::g_sci->_gfxScreen->copyToScreen();      // one of its pictures, just to look at
}
void sciPlace(int x, int y) { Cap::place(x, y); }
void sciVars() { Cap::vars(); if (sci32()) sci32Vars(); }
void sciSave(int slot) { Sci::g_sci->saveGameState(slot, "RetroDepth Adventures"); }
}
