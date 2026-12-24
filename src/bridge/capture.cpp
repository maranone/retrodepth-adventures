// SPDX-License-Identifier: GPL-3.0-or-later
// Reads one RoomSnapshot out of the running SCUMM engine, on the engine's thread, after a complete game frame.
//
// SCUMM only keeps the visible 320 pixels of a room up to date. The rest is produced by letting the engine draw
// into its own buffers one screen-wide window at a time; every buffer and flag it touches is restored afterwards.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "common/scummsys.h"
#include "scumm/file.h"
#include "scumm/scumm.h"
#include "scumm/sound.h"
#include "scumm/actor.h"
#include "scumm/boxes.h"
#include "scumm/gfx.h"
#include "scumm/object.h"
#include "scumm/resource.h"
#include "scumm/scumm_v6.h"
#include "scumm/usage_bits.h"
#include "scumm/verbs.h"
#include "scumm/base-costume.h"
#include "scumm/bomp.h"

#include "capture.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace Scumm {

struct RdsCapture {
    ScummEngine &vm;
    VirtScreen &vs;
    Gdi &gdi;
    byte *front, *back, *mask;
    std::size_t frontSize, backSize, maskSize, planeSize;
    int strips;

    // saved engine state
    std::vector<byte> sFront, sBack, sMask;
    VirtScreen sVs;
    std::vector<uint32> sUsage;
    int sStart, sEnd;
    bool sBgRedraw;

    static std::size_t bufSize(ScummEngine &vm, int i) { return vm._res->_types[rtBuffer][i]._size; }

    explicit RdsCapture(ScummEngine &e) : vm(e), vs(e._virtscr[kMainVirtScreen]), gdi(*e._gdi) {
        front = vm.getResourceAddress(rtBuffer, 1);
        back = vm.getResourceAddress(rtBuffer, 5);
        mask = vm.getResourceAddress(rtBuffer, 9);
        frontSize = bufSize(vm, 1); backSize = bufSize(vm, 5); maskSize = bufSize(vm, 9);
        strips = gdi._numStrips;
        planeSize = gdi._numZBuffer > 1 ? (std::size_t)gdi._imgBufOffs[1] : maskSize;
        sFront.assign(front, front + frontSize);
        sBack.assign(back, back + backSize);
        sMask.assign(mask, mask + maskSize);
        sVs = vs;
        sUsage.assign(vm.gfxUsageBits, vm.gfxUsageBits + ARRAYSIZE(vm.gfxUsageBits));
        sStart = vm._screenStartStrip; sEnd = vm._screenEndStrip;
        sBgRedraw = vm._bgNeedsRedraw;
    }
    ~RdsCapture() {
        memcpy(front, sFront.data(), frontSize);
        memcpy(back, sBack.data(), backSize);
        memcpy(mask, sMask.data(), maskSize);
        vs = sVs;
        std::copy(sUsage.begin(), sUsage.end(), vm.gfxUsageBits);
        vm._screenStartStrip = sStart; vm._screenEndStrip = sEnd;
        vm._bgNeedsRedraw = sBgRedraw;
    }

    void window(int strip) {
        vs.xstart = strip * 8;
        vm._screenStartStrip = strip;
        vm._screenEndStrip = strip + strips - 1;
    }

    static void copyWindow(const byte *base, int pitch, int x0, int w, int h, std::vector<uint8_t> &dst, int roomW) {
        for (int y = 0; y < h; ++y)
            memcpy(&dst[(std::size_t)y * roomW + x0], base + (std::size_t)y * pitch + x0, w);
    }

    void copyMasks(const byte *src, int strip, int n, rds::RoomSnapshot &s) const {
        for (std::size_t z = 0; z < s.masks.size(); ++z)
            for (int y = 0; y < s.h; ++y)
                for (int c = 0; c < n; ++c) {
                    const byte bits = src[gdi._imgBufOffs[z + 1] + y * strips + strip + c]   /* the engine addresses masks by room strip, not screen strip */;
                    uint8_t *d = &s.masks[z][(std::size_t)y * s.w + (strip + c) * 8];
                    for (int b = 0; b < 8; ++b) d[b] = (bits >> (7 - b)) & 1;
                }
    }

    // ---- Sam & Max. Numbers of variables and pictures are those of the game's own scripts (48: a click in a room, 60: in the box,
    // 16: in a conversation); they are the same in every language.
    enum { kMode = 177, kItem = 181, kItemPicture = 182, kHover = 175, kPockets = 178, kMaxItem = 35, kMaxPicture = 1008, kHand = 93, kThings = 94 };
    static bool sam(ScummEngine &vm) { return vm._game.id == GID_SAMNMAX; }
    static int samPage(ScummEngine &vm) { const int v = vm.VAR(vm.VAR_VERB_SCRIPT); return v == 60 ? rds::RoomSnapshot::Box : v == 16 ? rds::RoomSnapshot::Answers : rds::RoomSnapshot::NoPage; }
    static bool samUi(const ObjectData &o) { return o.fl_object_index && ((o.obj_nr >= 879 && o.obj_nr <= 888) || (o.obj_nr >= 995 && o.obj_nr <= 1086)); }
    static bool samIcon(const Actor &a) { return a._number == 1 && a._costume == 1; }     // the box in the corner is a character
    static int samAct(int mode) {
        switch (mode) { case 889: case 890: return rds::ActWalk; case 883: case 875: return rds::ActLook; case 884: case 876: return rds::ActPick; case 885: case 877: return rds::ActTalk; case 886: case 878: return rds::ActUse; case kMaxPicture: return rds::ActMax; }
        return mode >= 995 ? rds::ActItem : rds::ActNone;
    }
    static bool samMaxHere(ScummEngine &vm) { return vm._actors[3]->_room == vm._currentRoom && vm._actors[3]->_visible && !vm.getClass(3, kObjectClassUntouchable); }
    static void samSet(ScummEngine &vm, int picture, int room) {
        vm._scummVars[kMode] = picture; auto &v6 = static_cast<ScummEngine_v6 &>(vm); v6.setCursorFromImg(picture, room, 1);
        if (room == kThings) for (int c : {180, 176, 178, 0, 6}) v6.setCursorTransparency(c);
    }
    static bool act(ScummEngine &vm, int a) {              // false: not now, try again
        if (!sam(vm)) return true; if (vm.VAR(vm.VAR_VERB_SCRIPT) != 48 || vm._userPut <= 0) return false;
        int none[NUM_SCRIPT_LOCAL] = {}; auto &v = vm._scummVars;
        switch (a) {
            case rds::ActWalk: samSet(vm, 889, kHand); break;
            case rds::ActLook: samSet(vm, 883, kHand); break;
            case rds::ActPick: samSet(vm, 884, kHand); break;
            case rds::ActTalk: samSet(vm, 885, kHand); break;
            case rds::ActUse: samSet(vm, 886, kHand); break;
            case rds::ActItem:
                if (!v[kItem] || vm.getOwner(v[kItem]) != vm.VAR(vm.VAR_EGO)) return true;
                vm.runObjectScript(v[kItem], 91, false, true, none); samSet(vm, v[kItemPicture], kThings); break;
            case rds::ActMax:                               // what the game does when Max is picked up
                if (v[kItem] == kMaxItem) { samSet(vm, kMaxPicture, kThings); break; }
                if (!samMaxHere(vm)) return true;
                if (v[kItem]) { none[0] = v[kItem]; vm.runScript(52, false, true, none); }
                none[0] = kMaxItem; vm.runScript(56, false, true, none); v[kItem] = v[kItem - 1] = kMaxItem; samSet(vm, kMaxPicture, kThings); break;
            default: return true;
        }
        int no[NUM_SCRIPT_LOCAL] = {}; vm.runScript(v[kHover], false, false, no); return true;
    }
    // One of the game's pictures, taken by letting the engine make a pointer of it.
    static rds::UiPiece pointerNow(ScummEngine &vm) {
        rds::UiPiece p; p.x = vm._cursor.hotspotX; p.y = vm._cursor.hotspotY; p.w = vm._cursor.width; p.h = vm._cursor.height; const std::size_t n = (std::size_t)p.w * p.h;
        if (n > sizeof vm._grabbedCursor) return {};
        p.pixels.assign(vm._grabbedCursor, vm._grabbedCursor + n); p.alpha.resize(n); for (std::size_t i = 0; i < n; ++i) p.alpha[i] = p.pixels[i] == 0xFF ? 0 : 255;
        return p;
    }
    static const rds::UiPiece &samPicture(ScummEngine &vm, int picture, int room, bool cut) {
        static std::map<int, rds::UiPiece> have; auto &k = have[picture]; if (k.w) return k;
        const auto was = vm._cursor; std::vector<byte> px(vm._grabbedCursor, vm._grabbedCursor + sizeof vm._grabbedCursor); auto &v6 = static_cast<ScummEngine_v6 &>(vm);
        v6.setCursorFromImg(picture, room, 1); if (cut) for (int c : {180, 176, 178, 0, 6}) v6.setCursorTransparency(c);
        k = pointerNow(vm); vm._cursor = was; std::copy(px.begin(), px.end(), vm._grabbedCursor); vm.updateCursor(); return k;
    }
    static void samState(ScummEngine &vm, rds::RoomSnapshot &s) {
        s.pointer = true; s.page = samPage(vm); if (vm._cursor.state > 0) s.cursor = pointerNow(vm);
        if (vm.VAR(vm.VAR_VERB_SCRIPT) != 48 || !s.inputOn) return;
        const auto *v = vm._scummVars; s.act = samAct(v[kMode]);
        auto put = [&](int a, int picture, int room, bool cut) { s.bar.push_back(samPicture(vm, picture, room, cut)); s.bar.back().id = a; };
        put(rds::ActWalk, 890, kHand, false); put(rds::ActLook, 875, kHand, false); put(rds::ActPick, 876, kHand, false); put(rds::ActTalk, 877, kHand, false); put(rds::ActUse, 878, kHand, false);
        if (v[kItem] == kMaxItem || samMaxHere(vm)) put(rds::ActMax, kMaxPicture, kThings, true);
        if (v[kItem] && v[kItem] != kMaxItem && s.act == rds::ActItem) { s.bar.push_back(s.cursor); s.bar.back().id = rds::ActItem; }
        else if (v[kItem] && v[kItem] != kMaxItem && v[kItemPicture] >= 995) put(rds::ActItem, v[kItemPicture], kThings, true);
        const Actor *box = vm._actors[1]; if (box->_room == vm._currentRoom && samIcon(*box) && box->getPos().y > 150) put(rds::ActBox, 888, kHand, false);
    }
    // The room without what lies over it, and those pictures one by one.
    void samUi(rds::RoomSnapshot &s) {
        std::vector<int> all; for (int i = 1; i < vm._numLocalObjects; ++i) if (samUi(vm._objs[i]) && vm._objs[i].state) all.push_back(i);
        if (all.empty()) return;
        const int strip = std::min((sVs.xstart + 7) / 8, s.w / 8 - strips); const int x0 = strip * 8, W = strips * 8;
        const byte *room = vm.getResourceAddress(rtRoom, vm._roomResource); std::vector<byte> state; for (int i : all) state.push_back(vm._objs[i].state);
        auto draw = [&](bool boxOnly, std::vector<byte> &out) {
            for (std::size_t k = 0; k < all.size(); ++k) vm._objs[all[k]].state = boxOnly && vm._objs[all[k]].obj_nr == 995 ? state[k] : 0;
            window(strip); vm._bgNeedsRedraw = true; gdi.drawBitmap(room + vm._IM00_offs, &vs, strip, 0, vm._roomWidth, vs.h, strip, strips, 0); vm.drawRoomObjects(0);
            out.resize((std::size_t)W * s.h); for (int y = 0; y < s.h; ++y) memcpy(&out[(std::size_t)y * W], back + (std::size_t)y * vs.pitch + x0, W);
            for (std::size_t k = 0; k < all.size(); ++k) vm._objs[all[k]].state = state[k];
        };
        std::vector<byte> bare, box; draw(false, bare); draw(true, box);
        auto now = [&](int x, int y) { return sBack[(std::size_t)y * vs.pitch + x0 + x]; };
        for (int turn = 0; turn < 2; ++turn) for (int i : all) {
            const ObjectData &o = vm._objs[i]; if ((o.obj_nr == 995) != !turn) continue;
            rds::UiPiece p; p.id = o.obj_nr; const int l = std::max(0, o.x_pos - x0), t = std::max(0, (int)o.y_pos), r = std::min(W, o.x_pos - x0 + o.width), b = std::min(s.h, o.y_pos + o.height); if (r <= l || b <= t) continue;
            p.x = l; p.y = t; p.w = r - l; p.h = b - t; p.pixels.resize((std::size_t)p.w * p.h); p.alpha.resize(p.pixels.size()); bool any = false;
            for (int y = 0; y < p.h; ++y) for (int x = 0; x < p.w; ++x) {
                const std::size_t k = (std::size_t)y * p.w + x, d = (std::size_t)(y + t) * W + x + l;
                p.pixels[k] = turn ? now(x + l, y + t) : box[d]; p.alpha[k] = p.pixels[k] != (turn ? box : bare)[d] ? 255 : 0; any |= p.alpha[k] != 0;
            }
            if (any) s.ui.push_back(std::move(p));
        }
    }

    void background(rds::RoomSnapshot &s, bool withClean) {
        // Sam & Max: the room without the pictures over it.
        std::vector<std::pair<int, byte>> off; if (sam(vm)) for (int i = 1; i < vm._numLocalObjects; ++i) if (samUi(vm._objs[i]) && vm._objs[i].state) { off.push_back({i, vm._objs[i].state}); vm._objs[i].state = 0; }
        struct Back { ScummEngine &vm; std::vector<std::pair<int, byte>> &l; ~Back() { for (auto &k : l) vm._objs[k.first].state = k.second; } } restore{vm, off};
        const byte *room = vm.getResourceAddress(rtRoom, vm._roomResource);
        const int roomStrips = s.w / 8;
        for (int strip = 0;; strip = std::min(strip + strips, roomStrips - strips)) {
            window(strip);
            vm._bgNeedsRedraw = true;
            gdi.drawBitmap(room + vm._IM00_offs, &vs, strip, 0, vm._roomWidth, vs.h, strip, strips, 0);
            if (withClean) copyWindow(back, vs.pitch, strip * 8, strips * 8, s.h, s.clean, s.w);
            vm.drawRoomObjects(0);
            copyWindow(back, vs.pitch, strip * 8, strips * 8, s.h, s.picture, s.w);
            copyMasks(mask, strip, strips, s);
            if (strip + strips >= roomStrips) break;
        }
        // The visible part is taken from the engine itself: it also knows one-off drawings.
        const int first = (sVs.xstart + 7) / 8, n = std::min(strips - (sVs.xstart & 7 ? 1 : 0), roomStrips - first);
        if (n > 0 && off.empty()) {
            copyWindow(sBack.data(), vs.pitch, first * 8, n * 8, s.h, s.picture, s.w);
            if (!(sVs.xstart & 7)) copyMasks(sMask.data(), first, n, s);
        }
    }

    void actor(Actor &a, rds::RoomSnapshot &s) {
        const int roomStrips = s.w / 8;
        const int strip = std::clamp(a.getPos().x / 8 - strips / 2, 0, roomStrips - strips);
        const int x0 = strip * 8, w = strips * 8;
        const bool needRedraw = a._needRedraw, needBg = a._needBgReset, toBack = a._drawToBackBuf;
        const int top = a._top, bottom = a._bottom;
        a._drawToBackBuf = false;
        window(strip);
        memset(mask, 0, maskSize);
        std::vector<byte> pass[2];
        for (int p = 0; p < 2; ++p) {
            memset(front, p ? 255 : 0, frontSize);
            a.drawActorCostume(true);
            pass[p].resize((std::size_t)w * s.h);
            for (int y = 0; y < s.h; ++y) memcpy(&pass[p][(std::size_t)y * w], front + y * vs.pitch + x0, w);
        }
        a._needRedraw = needRedraw; a._needBgReset = needBg; a._drawToBackBuf = toBack; a._top = top; a._bottom = bottom;

        int l = w, r = -1, t = s.h, b = -1;
        for (int y = 0; y < s.h; ++y)
            for (int x = 0; x < w; ++x) {
                const std::size_t i = (std::size_t)y * w + x;
                if (pass[0][i] == 0 && pass[1][i] == 255) continue;
                l = std::min(l, x); r = std::max(r, x); t = std::min(t, y); b = std::max(b, y);
            }
        if (r < 0) return;

        rds::ActorSprite o;
        o.id = a._number; o.costume = a._costume;
        o.x = a.getPos().x; o.y = a.getPos().y; o.elevation = a.getElevation();
        o.scaleX = a._scalex; o.scaleY = a._scaley;
        o.box = a._walkbox; o.layer = a._layer; o.facing = a.getFacing();
        o.zplane = vm._costumeRenderer->_zbuf; // decided by prepareDrawActorCostume
        o.bx = x0 + l; o.by = t; o.bw = r - l + 1; o.bh = b - t + 1;
        o.pixels.resize((std::size_t)o.bw * o.bh); o.alpha.resize(o.pixels.size());
        for (int y = 0; y < o.bh; ++y)
            for (int x = 0; x < o.bw; ++x) {
                const std::size_t i = (std::size_t)(y + t) * w + x + l, d = (std::size_t)y * o.bw + x;
                o.pixels[d] = pass[0][i];
                o.alpha[d] = pass[0][i] == pass[1][i] ? 255 : (pass[0][i] == 0 && pass[1][i] == 255 ? 0 : 128);
            }
        s.actors.push_back(std::move(o));
    }

    void walkData(rds::RoomSnapshot &s) {
        const int n = vm.getNumBoxes();
        for (int i = 0; i < n; ++i) {
            const BoxCoords c = vm.getBoxCoordinates(i);
            rds::WalkBox b;
            b.ul = {c.ul.x, c.ul.y}; b.ur = {c.ur.x, c.ur.y}; b.lr = {c.lr.x, c.lr.y}; b.ll = {c.ll.x, c.ll.y};
            b.mask = vm.getMaskFromBox(i); b.flags = vm.getBoxFlags(i);
            const rds::Pt p[4] = {b.ul, b.ur, b.lr, b.ll};
            const int raw = vm.getBoxScale(i);
            bool ok = true;
            if (raw & 0x8000) {   // refers to a slot; an unset slot would stop the engine
                const int k = raw & 0x7fff;
                ok = k < ARRAYSIZE(vm._scaleSlots) && (vm._scaleSlots[k].y1 != vm._scaleSlots[k].y2 || vm._scaleSlots[k].x1 != vm._scaleSlots[k].x2);
            }
            for (int k = 0; k < 4; ++k) b.scale[k] = ok ? vm.getScale(i, p[k].x, p[k].y) : 255;
            s.boxes.push_back(b);
        }
        for (const auto &k : vm._scaleSlots)
            if (k.y1 != k.y2 || k.x1 != k.x2) s.slots.push_back({k.x1, k.y1, k.scale1, k.x2, k.y2, k.scale2});
        for (int i = 1; i < vm._numLocalObjects; ++i) {
            const ObjectData &o = vm._objs[i];
            if (o.obj_nr) s.objects.push_back({o.obj_nr, o.x_pos, o.y_pos, o.width, o.height, vm.getState(o.obj_nr)});
        }
    }

    // Sprites of the frame being drawn, in drawing order. Filled by onActor, handed over by take().
    static std::vector<rds::ActorSprite> &pending() { static std::vector<rds::ActorSprite> v; return v; }
    static void onActor(ScummEngine &vm, Actor &a) {
        const VirtScreen &v = vm._virtscr[kMainVirtScreen];
        if (!usable(vm) || !a._visible || !v.backBuf || vm._roomWidth < v.w || !vm.getResourceAddress(rtBuffer, 9)) return;
        rds::RoomSnapshot s;
        s.w = vm._roomWidth & ~7; s.h = v.h;
        RdsCapture(vm).actor(a, s);
        for (auto &o : s.actors) { o.room = vm._currentRoom; pending().push_back(std::move(o)); }
    }

    // Pictures thrown onto the screen for one frame, over everything (the road and the car of a driving game): like characters.
    static void onBlast(ScummEngine &vm, const BompDrawData &d, int id) {
        const VirtScreen &v = vm._virtscr[kMainVirtScreen]; const int W = v.w, H = v.h; if (!usable(vm) || W <= 0 || H <= 0 || vm._bytesPerPixel != 1) return;
        std::vector<byte> pass[2];
        for (int p = 0; p < 2; ++p) {
            pass[p].assign((std::size_t)W * H, p ? 255 : 0); BompDrawData k = d; Graphics::Surface g; g.init(W, H, W, pass[p].data(), Graphics::PixelFormat::createFormatCLUT8()); k.dst = g; drawBomp(k);
        }
        int l = W, r = -1, t = H, b = -1;
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) if (const std::size_t i = (std::size_t)y * W + x; pass[0][i] != 0 || pass[1][i] != 255) { l = std::min(l, x); r = std::max(r, x); t = std::min(t, y); b = std::max(b, y); }
        if (r < 0) return;
        rds::ActorSprite o; o.id = 1000 + id; o.room = vm._currentRoom; o.bx = v.xstart + l; o.by = t; o.bw = r - l + 1; o.bh = b - t + 1; o.x = o.bx + o.bw / 2; o.y = b;
        o.pixels.resize((std::size_t)o.bw * o.bh); o.alpha.resize(o.pixels.size());
        for (int y = 0; y < o.bh; ++y) for (int x = 0; x < o.bw; ++x) {
            const std::size_t i = (std::size_t)(y + t) * W + x + l, q = (std::size_t)y * o.bw + x;
            o.pixels[q] = pass[0][i]; o.alpha[q] = pass[0][i] == pass[1][i] ? 255 : pass[0][i] == 0 && pass[1][i] == 255 ? 0 : 128;
        }
        pending().push_back(std::move(o));
    }

    static bool usable(ScummEngine &vm) {
        return vm._game.version == 5 || vm._game.version == 6;
    }

    static std::shared_ptr<rds::RoomSnapshot> take(ScummEngine &vm, const rds::RoomSnapshot *prev) {
        const VirtScreen &v = vm._virtscr[kMainVirtScreen];
        if (!usable(vm) || !vm._currentRoom || !vm._roomResource || !v.backBuf || v.h <= 0 || vm._bytesPerPixel != 1 ||
            vm._roomWidth < v.w || !vm._res->isResourceLoaded(rtRoom, vm._roomResource) || !vm.getResourceAddress(rtBuffer, 9))
            return nullptr;
        auto out = std::make_shared<rds::RoomSnapshot>();
        rds::RoomSnapshot &s = *out;
        s.game = vm._game.gameid;
        s.room = vm._currentRoom;
        s.w = vm._roomWidth & ~7; s.h = v.h;
        const std::size_t n = (std::size_t)s.w * s.h;
        const bool same = prev && prev->room == s.room && prev->w == s.w && prev->h == s.h;
        if (same) { s.clean = prev->clean; s.roomHash = prev->roomHash; } else s.clean.resize(n);
        s.picture.resize(n);
        s.masks.assign(std::max(0, vm._gdi->_numZBuffer - 1), std::vector<uint8_t>(n));
        memcpy(s.palette.data(), vm._currentPalette, 768);
        if (sam(vm) && static_cast<ScummEngine_v6 &>(vm).readVar(0x8000)) for (int i = 0; i < 256; ++i) { auto *c = &s.palette[i * 3]; c[0] = c[1] = c[2] = (c[0] + c[1] + c[2]) / 3; }   // black and white
        s.camLeft = v.xstart; s.viewW = v.w; s.viewTop = v.topline - vm._screenTop;
        s.ego = vm.VAR_EGO != 0xFF ? vm.VAR(vm.VAR_EGO) : 0;
        s.talker = vm.VAR_TALK_ACTOR != 0xFF && vm.VAR(vm.VAR_TALK_ACTOR) < 0xFF ? vm.VAR(vm.VAR_TALK_ACTOR) : 0;
        s.lightsOn = vm.isLightOn();
        s.inputOn = vm._userPut > 0 && vm._cursor.state > 0;
        auto named = [&](int o) { const byte *p = o ? vm.getObjOrActorName(o) : nullptr; if (p) for (; *p; ++p) if (*p != '@' && *p != ' ') return true; return false; };   // '@' = filler
        if (s.inputOn) {
            const int x = vm._virtualMouse.x, y = vm._virtualMouse.y;
            const int who = vm.getActorFromPos(x, y), what = vm.findObject(x, y);
            if (who && who != s.ego && named(who)) s.onActor = who; else if (named(what)) s.onObject = what;
        }
        s.skippable = !s.inputOn && vm.vm.cutScenePtr[vm.vm.cutSceneStackPointer] != 0;
        for (int i = 1; i < vm._numVerbs; ++i) {
            const VerbSlot &b = vm._verbs[i];
            if (b.verbid && b.curmode == 1 && !b.saveid && b.curRect.right > b.curRect.left)
                s.verbs.push_back({b.verbid, b.center ? 2 * b.curRect.left - b.curRect.right : b.curRect.left, b.curRect.top, b.center ? 2 * (b.curRect.right - b.curRect.left) : b.curRect.width(), b.curRect.height(), b.type == kTextVerbType});
        }
        {   // Lines of dialogue instead of the actions: the game waits for an answer, the room does nothing.
            int lines = 0, acts = 0;
            for (auto &b : s.verbs) if (b.text && b.y >= s.viewTop + s.h) { ++lines; acts += b.w < 80 && b.x < 160; }
            if (sam(vm)) { s.asking = s.inputOn && samPage(vm) == rds::RoomSnapshot::Answers; if (samPage(vm)) s.onObject = s.onActor = 0; } else
            s.asking = s.inputOn && lines && acts < 6; if (s.asking) s.onObject = s.onActor = 0;
        }
        s.native.resize((std::size_t)v.w * v.h);
        for (int y = 0; y < v.h; ++y) memcpy(&s.native[(std::size_t)y * v.w], v.getPixels(0, y), v.w);
        if (vm._textSurface.getPixels() && vm._textSurface.w >= v.w) {
            s.text.resize((std::size_t)v.w * v.h, 0xFD);
            for (int y = 0; y < v.h && y + s.viewTop < vm._textSurface.h; ++y)
                memcpy(&s.text[(std::size_t)y * v.w], vm._textSurface.getBasePtr(0, y + s.viewTop), v.w);
        }
        {
            RdsCapture c(vm);
            c.background(s, !same); if (sam(vm)) c.samUi(s);
        }
        c_walk(vm, s); if (sam(vm)) samState(vm, s);
        for (auto &o : s.objects) o.usable = o.w > 0 && o.h > 0 && vm.findObject(o.x + o.w / 2, o.y + o.h / 2) == o.id && named(o.id);
        s.actors.swap(pending());
        pending().clear();
        s.actors.erase(std::remove_if(s.actors.begin(), s.actors.end(), [&](const rds::ActorSprite &a) { return a.room != s.room; }), s.actors.end());
        // Sam & Max: the box in the corner belongs to the screen, not to the room.
        if (sam(vm)) for (std::size_t i = 0; i < s.actors.size(); ++i) if (auto &a = s.actors[i]; a.id == 1 && a.costume == 1) {
            if (a.by > 150) { rds::UiPiece p; p.id = 1; p.x = a.bx - s.camLeft; p.y = a.by; p.w = a.bw; p.h = a.bh; p.pixels = a.pixels; p.alpha = a.alpha; s.ui.push_back(std::move(p)); }
            s.actors.erase(s.actors.begin() + i); break;
        }
        // See-through shadows darken whatever is behind them, by the engine's own table.
        bool dark = false; for (auto &a : s.actors) dark |= std::find(a.alpha.begin(), a.alpha.end(), 128) != a.alpha.end();
        if (dark) {
            auto seen = s.picture;                    // with the characters drawn so far
            for (auto &a : s.actors) for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) {
                const std::size_t i = (std::size_t)y * a.bw + x; const int c = a.bx + x, r = a.by + y; if (!a.alpha[i] || c < 0 || r < 0 || c >= s.w || r >= s.h) continue;
                const std::size_t d = (std::size_t)r * s.w + c; if (a.alpha[i] == 128) a.pixels[i] = vm._shadowPalette[seen[d]];
                if (!a.zplane || a.zplane > (int)s.masks.size() || !s.masks[a.zplane - 1][d]) seen[d] = a.pixels[i];
            }
        }
        // The engine takes its thrown pictures off its own screen again as soon as they are shown.
        for (auto &a : s.actors) if (a.id >= 1000) for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) if (const std::size_t i = (std::size_t)y * a.bw + x; a.alpha[i] && a.bx + x - s.camLeft < v.w) s.native[(std::size_t)(a.by + y) * v.w + a.bx + x - s.camLeft] = a.pixels[i];
        // Full-screen pages (Monkey Island 2: the choice of difficulty) have writing painted straight onto the screen,
        // in no layer at all: whatever neither the room nor a character explains is shown like speech.
        if (s.h >= 200) {
            std::vector<uint8_t> known((std::size_t)v.w * s.h);
            for (auto &a : s.actors) for (int y = std::max(0, a.by); y < std::min(s.h, a.by + a.bh); ++y) for (int x = std::max(a.bx, s.camLeft); x < std::min(a.bx + a.bw, s.camLeft + v.w); ++x)
                if (a.alpha[(std::size_t)(y - a.by) * a.bw + x - a.bx]) known[(std::size_t)y * v.w + x - s.camLeft] = 1;
            for (auto &a : s.ui) for (int y = std::max(0, a.y); y < std::min(s.h, a.y + a.h); ++y) for (int x = std::max(a.x, 0); x < std::min<int>(a.x + a.w, v.w); ++x) known[(std::size_t)y * v.w + x] = 1;
            for (std::size_t i = 0; i < known.size(); ++i) {
                const uint8_t p = s.native[i];
                if (known[i] || p == s.picture[i / v.w * s.w + s.camLeft + i % v.w]) continue;
                if (s.text.empty()) s.text.assign((std::size_t)v.w * v.h, 0xFD);
                if (s.text[i] == 0xFD) s.text[i] = p;
            }
        }
        if (!same) {
            uint64 h = 1469598103934665603ull;
            for (byte b : s.clean) h = (h ^ b) * 1099511628211ull;
            s.roomHash = h;
        }
        return out;
    }
    static void c_walk(ScummEngine &vm, rds::RoomSnapshot &s) { RdsCapture c(vm); c.walkData(s); }

    // Test tool only: drop whatever the game was doing and show a room.
    static void jump(ScummEngine &vm, int room) {
        for (auto &slot : vm.vm.slot) { slot.status = ssDead; slot.cutsceneOverride = 0; }
        vm.vm.cutSceneStackPointer = 0;
        vm._currentScript = 0xFF;
        vm._sound->stopAllSounds();
        if (vm.VAR_EGO != 0xFF) vm._actors[vm.VAR(vm.VAR_EGO)]->_room = room;
        if (sam(vm)) {                                 // what the way there would have set up
            if (room == 11 && !vm._scummVars[241]) vm._scummVars[241] = 1;
            if (room == 50) for (int a = 255; a < 270; ++a) if (!vm._scummVars[a]) static_cast<ScummEngine_v6 &>(vm).defineArray(a, ScummEngine_v6::kIntArray, 0, 20);
        }
        vm.startScene(room, nullptr, 0);
        if (getenv("RDS_CAM_RIGHT")) { // tools: also check the far side of wide rooms
            const int x = vm._roomWidth - vm._screenWidth / 2; vm.camera._cur.x = vm.camera._dest.x = vm.camera._last.x = x; vm.camera._mode = kNormalCameraMode;
            if (vm.VAR_CAMERA_POS_X != 0xFF) vm.VAR(vm.VAR_CAMERA_POS_X) = x; vm.setCameraAt(x, 0);
            if (vm.VAR_EGO != 0xFF) { Actor *a = vm._actors[vm.VAR(vm.VAR_EGO)]; a->putActor(x, vm._roomHeight * 3 / 4, room); }
        }
        vm._fullRedraw = true;
    }
    // Test tool only: the hero stands here, still, facing us.
    static void place(ScummEngine &vm, int x, int y) {
        if (vm.VAR_EGO == 0xFF) return;
        Actor *a = vm._actors[vm.VAR(vm.VAR_EGO)]; a->stopActorMoving(); a->putActor(x, y, vm._currentRoom); a->setDirection(180);
    }
    // Developer tool only.
    static void vars(ScummEngine &vm) {
        static std::vector<int> old; std::vector<int> now(vm._scummVars, vm._scummVars + vm._numVariables);
        if (old.size() == now.size()) { printf("VARS"); for (std::size_t i = 0; i < now.size(); ++i) if (old[i] != now[i]) printf(" %d:%d>%d", (int)i, old[i], now[i]); puts(""); }
        old = now; fflush(stdout);
    }
    static int roomCount(ScummEngine &vm) { return vm._numRooms; }
    static bool roomExists(ScummEngine &vm, int r) {
        return r > 0 && r < vm._numRooms && vm._res->_types[rtRoom][r]._roomoffs != 0xFFFFFFFF;
    }
};

} // namespace Scumm

namespace rds {
void captureActor(Scumm::ScummEngine &e, Scumm::Actor &a) { Scumm::RdsCapture::onActor(e, a); }
void captureBlast(Scumm::ScummEngine &e, const Scumm::BompDrawData &d, int id) { Scumm::RdsCapture::onBlast(e, d, id); }
std::shared_ptr<RoomSnapshot> captureRoom(Scumm::ScummEngine &e, const RoomSnapshot *prev) { return Scumm::RdsCapture::take(e, prev); }
bool chooseAct(Scumm::ScummEngine &e, int a) { return Scumm::RdsCapture::act(e, a); }
void jumpToRoom(Scumm::ScummEngine &e, int room) { Scumm::RdsCapture::jump(e, room); }
void placeHero(Scumm::ScummEngine &e, int x, int y) { Scumm::RdsCapture::place(e, x, y); }
void saveGame(Scumm::ScummEngine &e, int slot) { e.saveGameState(slot, "rdscumm"); }
void printVars(Scumm::ScummEngine &e) { Scumm::RdsCapture::vars(e); }
int roomCount(Scumm::ScummEngine &e) { return Scumm::RdsCapture::roomCount(e); }
}
