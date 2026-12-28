// SPDX-License-Identifier: GPL-3.0-or-later
// The Dreamers Guild's SAGA as I Have No Mouth, and I Must Scream uses it: room picture, mask, people and things, marked places, verbs, answers.
//
// The mask has one byte for every dot of the room. Its upper half says where one can walk (16 kinds of ground, each may be closed like a door).
// Its lower half is a distance from 0 to 15: a dot covers whoever stands at that distance or farther away. Distances are counted from the lower
// edge to the horizon in 14 steps, and the horizon is known: it is the row where people would have no size at all.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "common/scummsys.h"
#include "common/system.h"
#include "common/config-manager.h"
#include "graphics/paletteman.h"
#include "engines/engine.h"
#include "saga/saga.h"
#include "saga/actor.h"
#include "saga/animation.h"
#include "saga/displayinfo.h"
#include "saga/events.h"
#include "saga/gfx.h"
#include "saga/interface.h"
#include "saga/objectmap.h"
#include "saga/render.h"
#include "saga/scene.h"
#include "saga/script.h"
#include "saga/sprite.h"
#include "capture_saga.h"
#include "capture_sci.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Saga {
extern void (*g_rdsSagaHook)(SagaEngine *, int);

struct RdsSagaCapture {
    using Bytes = std::vector<uint8_t>;
    static constexpr int kGone = 0xFD;
    inline static SagaEngine *vm = nullptr; inline static void (*tell)(rds::SagaEvent) = nullptr; inline static bool busy = false;
    inline static Bytes bare, said; inline static bool haveBare = false, haveSaid = false;      // the room with people, before and after the engine writes over it
    static const byte *screen() { return vm->_gfx->getBackBufferPixels(); }
    static int W() { return vm->getDisplayInfo().width; }
    static int H() { return vm->_scene->getHeight(); }
    static void hook(SagaEngine *v, int part) {
        if (busy || !tell || v->getGameId() != GID_IHNM) return; vm = v; const std::size_t n = (std::size_t)W() * H();
        if (part == 1) { bare.assign(screen(), screen() + n); haveBare = true; return; } if (part == 2) { if (haveBare) { said.assign(screen(), screen() + n); haveSaid = true; } return; }
        if (static const bool trace = getenv("RDS_TRACE"); trace) { static int k = 0; if (k++ % 50 == 0) { printf("SAGA %d part %d intro %d loaded %d scene %d chapter %d mode %d cut %d want %d stage %d wait %d flat %d\n", k, part, v->_scene->isInIntro(), v->_scene->isSceneLoaded(), v->_scene->currentSceneNumber(), v->_scene->currentChapterNumber(), mode(), v->_anim->hasCutaway(), want, stage, wait, flat()); fflush(stdout); } }
        busy = true; tell(part == 3 ? rds::SagaEvent::Film : rds::SagaEvent::Frame); busy = false; haveBare = haveSaid = false;
    }
    static int mode() { return vm->_interface->getMode(); }
    // Pages of the game's own, films and the choice of the five: flat pictures.
    static bool flat() {
        const int m = mode(); if (!vm->_scene->isSceneLoaded() || !vm->_scene->_bg.loaded || vm->_scene->isInIntro() || vm->_anim->hasCutaway() || vm->_scene->currentChapterNumber() == 8 || (vm->_render->getFlags() & (RF_DEMO_SUBST | RF_MAP | RF_DISABLE_ACTORS)) || vm->_scene->currentSceneNumber() <= 0 || vm->_scene->_entryList.empty()) return true;
        return m != kPanelMain && m != kPanelConverse && m != kPanelNull;
    }

    // --- what stays the same in a room
    struct Fixed { int room; const byte *art; int doors[SCENE_DOORS_MAX]; Bytes clean; std::vector<Bytes> masks; std::vector<int> stand, level; std::vector<rds::WalkBox> boxes; uint64_t hash; };
    inline static Fixed fx{};
    static void rows(int &full, int &none) { int a, b; vm->_scene->getSlopes(a, b); full = H() - a; none = H() - b; }      // where people have their full size, and none
    static void build() {
        Scene &sc = *vm->_scene; const int w = W(), h = H(); const std::size_t n = (std::size_t)w * h; BGInfo bg; sc.getBGInfo(bg);
        fx.clean.assign(n, 0); for (int y = 0; y < sc._bg.h; ++y) for (int x = 0; x < sc._bg.w; ++x) { const int X = x + bg.bounds.left, Y = y + bg.bounds.top; if (X >= 0 && Y >= 0 && X < w && Y < h) fx.clean[(std::size_t)Y * w + X] = sc._bg.buffer[(std::size_t)y * sc._bg.w + x]; }
        fx.hash = 1469598103934665603ull; for (uint8 c : fx.clean) fx.hash = (fx.hash ^ c) * 1099511628211ull;
        fx.masks.clear(); fx.stand.clear(); fx.level.clear(); if (!sc._bgMask.loaded) return;
        const int mw = sc._bgMask.w, mh = std::min(sc._bgMask.h, h); const byte *m = sc._bgMask.buffer.getBuffer(); long count[16] = {}; for (int y = 0; y < mh; ++y) for (int x = 0; x < std::min(mw, w); ++x) ++count[m[(std::size_t)y * mw + x] & SPRITE_ZMASK];
        int full, none; rows(full, none); const int deep = std::max(1, h - none);
        for (int z = 14; z >= 0; --z) if (count[z] > 12) {      // 15: behind everybody
            Bytes k(n); for (int y = 0; y < mh; ++y) for (int x = 0; x < std::min(mw, w); ++x) k[(std::size_t)y * w + x] = (m[(std::size_t)y * mw + x] & SPRITE_ZMASK) <= z;
            fx.masks.push_back(std::move(k)); fx.level.push_back(z); fx.stand.push_back(h - (z - 1) * deep / 14);
        }
    }
    static void walk() {
        Scene &sc = *vm->_scene; fx.boxes.clear(); if (!sc._bgMask.loaded) return; const int w = W(), h = H(), D = 4, step = 8; int full, none; rows(full, none); const bool slope = full > none + 8;
        // Larger than life below the row of the full size: the floor goes on there.
        auto size = [&](int y) { return slope ? std::clamp((y - none) * 250 / std::max(1, h - none), 1, 250) : 255; };
        for (int x = 0; x < w; x += step) { int from = -1; for (int y = 0; y <= h; y += D) {
            const bool on = y < h && sc.validBGMaskPoint(Point(x + step / 2, y)) && sc.canWalk(Point(x + step / 2, y)); if (on) { if (from < 0) from = y; continue; } if (from >= 0) { rds::WalkBox q; const int e = std::min(h - 1, y - 1), X = std::min(w, x + step); q.ul = {x, from}; q.ur = {X, from}; q.lr = {X, e}; q.ll = {x, e}; const int s = size(from), t = size(e); q.scale = {s, s, t, t}; fx.boxes.push_back(q); } from = -1; } }
    }

    // One person or thing as the engine draws it, in dots of the room.
    static bool sprite(CommonObjectData &c, rds::ActorSprite &a) {
        int frame = 0; SpriteList *list = nullptr; if (!vm->_actor->getSpriteParams(&c, frame, list) || c._screenScale <= 0) return false; int w = 0, h = 0, dx = 0, dy = 0; const byte *p = nullptr; vm->_sprite->getScaledSpriteBuffer(*list, frame, c._screenScale, w, h, dx, dy, p);
        if (!p || w <= 0 || h <= 0) return false; const Rect &k = vm->_scene->getSceneClip(); const int x = c._screenPosition.x + dx, y = c._screenPosition.y + dy, x0 = std::max<int>(x, std::max<int>(0, k.left)), y0 = std::max<int>(y, std::max<int>(0, k.top)), x1 = std::min({x + w, W(), (int)k.right}), y1 = std::min({y + h, H(), (int)k.bottom}); if (x0 >= x1 || y0 >= y1) return false;
        a.id = c._id; a.costume = c._spriteListResourceId; a.room = room(); a.bx = x0; a.by = y0; a.bw = x1 - x0; a.bh = y1 - y0; a.scaleX = a.scaleY = std::clamp(c._screenScale * 255 / 256, 1, 255); a.x = std::clamp((int)c._screenPosition.x, x0, x1); a.y = c._location.y / ACTOR_LMULT; a.elevation = c._location.z; a.layer = a.y;
        a.pixels.resize((std::size_t)a.bw * a.bh); a.alpha.resize(a.pixels.size()); bool any = false; for (int r = y0; r < y1; ++r) for (int q = x0; q < x1; ++q) if (const byte v = p[(std::size_t)(r - y) * w + q - x]) { const std::size_t i = (std::size_t)(r - y0) * a.bw + q - x0; a.pixels[i] = v; a.alpha[i] = 255; any = true; }
        return any;
    }
    static int room() { return vm->_scene->currentSceneNumber(); }

    static std::shared_ptr<rds::RoomSnapshot> take(bool checks) {
        if (!vm || flat()) return nullptr; Scene &sc = *vm->_scene; Interface &ui = *vm->_interface; Script &script = *vm->_script; const int w = W(), h = H(); const std::size_t n = (std::size_t)w * h;
        if (fx.room != room() || fx.art != sc._bg.buffer.getBuffer()) { fx.room = room(); fx.art = sc._bg.buffer.getBuffer(); build(); walk(); std::copy_n(sc._sceneDoors, SCENE_DOORS_MAX, fx.doors); }
        else if (!std::equal(fx.doors, fx.doors + SCENE_DOORS_MAX, sc._sceneDoors)) { std::copy_n(sc._sceneDoors, SCENE_DOORS_MAX, fx.doors); walk(); }
        auto out = std::make_shared<rds::RoomSnapshot>(); auto &s = *out; s.game = "ihnm"; s.room = room(); s.w = w; s.h = h; s.viewW = w; s.viewH = vm->getDisplayInfo().height; s.roomHash = fx.hash; s.clean = fx.clean; s.masks = fx.masks; s.maskStand = fx.stand; s.boxes = fx.boxes;
        const byte *back = (const byte *)vm->_render->getBackGroundSurface()->getPixels(); s.picture.assign(back, back + n); g_system->getPaletteManager()->grabPalette(s.palette.data(), 0, 256);
        if (haveBare) s.native = bare; else s.native.assign(screen(), screen() + n); s.text.assign(n, kGone); if (haveBare && haveSaid) for (std::size_t i = 0; i < n; ++i) if (said[i] != bare[i]) s.text[i] = said[i] == kGone ? 0xFC : said[i];
        for (auto *c : vm->_actor->_drawOrderList) {
            rds::ActorSprite a; if (!sprite(*c, a)) continue; for (std::size_t k = 0; k < fx.level.size(); ++k) if (fx.level[k] <= c->_screenDepth) { a.zplane = (int)k + 1; break; }
            if (objectTypeId(c->_id) == kGameObjectObject) a.box = -1; s.actors.push_back(std::move(a));
        }
        const auto &sp = vm->_actor->_activeSpeech; if (vm->_actor->isSpeaking() && sp.playing && sp.actorsCount == 1) for (auto &a : s.actors) if (a.id == sp.actorIds[0]) s.talker = a.id;
        if (vm->_actor->_protagonist) s.ego = vm->_actor->_protagonist->_id;
        panel(s); things(s); return out;
    }
    // The verbs and the things carried, or the answers in a conversation: the lower third of the screen.
    static void panel(rds::RoomSnapshot &s) {
        Interface &ui = *vm->_interface; const int m = mode(); const bool on = ui.isActive() && !ui._statusTextInput; auto add = [&](InterfacePanel &p, PanelButton &b, int id, bool text) { Rect r; p.calcPanelButtonRect(&b, r); s.verbs.push_back({id, r.left, r.top, r.width(), r.height(), text}); };
        if (m == kPanelMain) for (int i = 0; i < ui._mainPanel.buttonsCount; ++i) { auto &b = ui._mainPanel.buttons[i]; if (b.type == kPanelButtonVerb) add(ui._mainPanel, b, 1 + b.id, true); else if (b.type == kPanelButtonInventory && ui.getInventoryContentByPanelButton(&b)) add(ui._mainPanel, b, 101 + b.id, false); else if (b.type == kPanelButtonArrow && ui._inventoryCount > 8) add(ui._mainPanel, b, b.id < 0 ? 121 : 122, false); }
        if (m == kPanelConverse) { int lines = 0; for (int i = 0; i < ui._conversePanel.buttonsCount; ++i) { auto &b = ui._conversePanel.buttons[i]; if (b.type == kPanelButtonConverseText && b.id >= 0 && ui._converseStartPos + b.id < ui._converseTextCount) { add(ui._conversePanel, b, 200 + b.id, true); ++lines; } else if (b.type == kPanelButtonArrow && ui._converseTextCount > vm->getDisplayInfo().converseTextLines) add(ui._conversePanel, b, b.id < 0 ? 121 : 122, false); } s.asking = on && lines > 0; }
        s.inputOn = on && (m == kPanelMain || s.asking) && ui.getFadeMode() != kFadeOut; s.skippable = m == kPanelNull && !vm->_actor->isSpeaking();
    }
    // What the pointer can be on: marked places, people and things. The engine says which.
    static void things(rds::RoomSnapshot &s) {
        Scene &sc = *vm->_scene; if (!sc._objectMap || mode() != kPanelMain) return; const int on = vm->_script->_pointerObject;
        static std::vector<rds::RoomObject> had; static int hadRoom = -1; static std::vector<int> flags; std::vector<int> now; for (auto &z : sc._objectMap->_hitZoneList) now.push_back(z._flags * 512 + z._nameIndex); now.push_back(fx.room);
        if (now != flags || hadRoom != fx.room) {
            flags = now; hadRoom = fx.room; had.clear(); std::vector<uint8_t> taken((std::size_t)s.w * s.h);      // the first one in the list answers
            for (auto &z : sc._objectMap->_hitZoneList) {
                if (!(z._flags & kHitZoneEnabled)) continue; int x0 = 9999, y0 = 9999, x1 = -1, y1 = -1; for (auto &q : z._clickAreas) for (auto &p : q) { x0 = std::min<int>(x0, p.x); y0 = std::min<int>(y0, p.y); x1 = std::max<int>(x1, p.x + 1); y1 = std::max<int>(y1, p.y + 1); }
                x0 = std::max(0, x0); y0 = std::max(0, y0); x1 = std::min(s.w, x1); y1 = std::min(s.h, y1); if (x1 - x0 < 3 || y1 - y0 < 3) continue; rds::RoomObject o; o.id = z.getHitZoneId(); o.x = x0; o.y = y0; o.w = x1 - x0; o.h = y1 - y0; o.area.resize((std::size_t)o.w * o.h); long n = 0;
                for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) if (auto &t = taken[(std::size_t)y * s.w + x]; !t && z.hitTest(Point(x, y))) { t = 1; o.area[(std::size_t)(y - y0) * o.w + x - x0] = 1; ++n; }
                o.usable = n > 30; if (n) had.push_back(std::move(o));
            }
        }
        s.objects = had; if (!on || !s.inputOn) return; for (auto &o : s.objects) if (o.id == on) s.onObject = on; if (!s.onObject) for (auto &a : s.actors) if (a.id == on) s.onActor = on;
    }
    static int key(int k, char letter) {
        if (!vm) return 0; const int m = mode(); if (vm->_interface->_statusTextInput || vm->_interface->_textInput) return 0;
        if (k == 2) { vm->_actor->abortSpeech(); return 1; } if (k != 1) return 0; vm->_interface->processAscii(Common::KeyState(Common::KEYCODE_ESCAPE, Common::ASCII_ESCAPE), kActionEscape); if (m == kPanelOption || m == kPanelQuit || m == kPanelLoad || m == kPanelSave) vm->_interface->setMode(kPanelMain); return 1;
    }

    static void vars() {
        Scene &sc = *vm->_scene; int full, none; rows(full, none); printf("SAGA scene %d chapter %d mode %d active %d fade %d flags %x %dx%d mask %d %dx%d full size at row %d none at %d boxes %d places %d entries %d", sc.currentSceneNumber(), sc.currentChapterNumber(), mode(), vm->_interface->isActive(), vm->_interface->getFadeMode(), vm->_render->getFlags(), sc._bg.w, sc._bg.h, sc._bgMask.loaded, sc._bgMask.w, sc._bgMask.h, full, none, (int)fx.boxes.size(), sc._objectMap ? (int)sc._objectMap->_hitZoneList.size() : 0, (int)sc._entryList.size());
        printf(" planes"); for (std::size_t i = 0; i < fx.level.size(); ++i) printf(" %d:%d", fx.level[i], fx.stand[i]); printf("\n");
        for (auto *c : vm->_actor->_drawOrderList) { rds::ActorSprite a; const bool on = sprite(*c, a); printf("  piece %d at %d,%d foot %d,%d z %d depth %d scale %d %dx%d%s %s\n", c->_id, a.bx, a.by, c->_screenPosition.x, c->_location.y / ACTOR_LMULT, c->_location.z, c->_screenDepth, c->_screenScale, a.bw, a.bh, on ? "" : " (nothing)", vm->getObjectName(c->_id)); }
        if (sc._objectMap) for (auto &z : sc._objectMap->_hitZoneList) printf("  place %d flags %x verb %x %s\n", z.getHitZoneId(), z._flags, z._rightButtonVerb, sc._sceneStrings.getString(z._nameIndex));
        if (getenv("RDS_CHAPTER")) { printf("SAGA chapter %d people in", sc.currentChapterNumber()); for (auto &a : vm->_actor->_actors) printf(" %d", a._sceneNumber); printf(" things in"); for (auto &o : vm->_actor->_objs) printf(" %d", o._sceneNumber); printf(" scenes %d\n", (int)sc._sceneLUT.size()); }
        fflush(stdout);
    }
    // Tools: into any room. A chapter brings its own hero, people and things: chapter * 1000 + room, or the room alone.
    inline static int want = 0, stage = 0, wait = 0, part = 0;
    static int chapterOf(int r) { return r <= 25 ? 1 : r <= 49 ? 2 : r <= 66 ? 3 : r <= 91 ? 4 : r <= 115 ? 5 : 6; }
    static void go(int r) { if (vm && !vm->_scene->isInIntro() && r % 1000 == room() && !flat()) return; part = r >= 1000 ? r / 1000 : chapterOf(r); want = r % 1000; stage = 0; wait = 0; }
    static void going() {
        if (!want) return; ++wait; Scene &sc = *vm->_scene; if (stage == 0) { if (sc.isInIntro() || !sc.isSceneLoaded()) { if (wait < 400) return; } if (wait < 5 || vm->_anim->hasCutaway()) { if (vm->_anim->hasCutaway()) sc.cutawaySkip(); if (wait < 600) return; }
            sc.clearSceneQueue(); vm->_script->setNoPendingVerb(); if (part && part != sc.currentChapterNumber()) sc.changeScene(want == 999 ? -1 : want, 0, kTransitionFade, part); else sc.changeScene(want, 0, kTransitionFade); vm->_interface->activate(); vm->_interface->setMode(kPanelMain); stage = 1; wait = 0; return; }
        if (((sc.currentSceneNumber() == want || want == 999) && vm->_interface->getFadeMode() != kFadeOut && wait > 60) || wait > 300) want = 0;
    }
    static void place(int x, int y) { if (vm && vm->_actor->_protagonist) { auto &p = *vm->_actor->_protagonist; p._location.fromScreenPoint(Point(x, y)); p._currentAction = kActionWait; } }
};
} // namespace Saga

namespace rds {
using SgCap = Saga::RdsSagaCapture;
void sagaStart(void (*what)(SagaEvent)) { SgCap::vm = nullptr; SgCap::want = 0; SgCap::fx = SgCap::Fixed{}; SgCap::haveBare = SgCap::haveSaid = false; SgCap::tell = what; Saga::g_rdsSagaHook = what ? SgCap::hook : nullptr; }
std::shared_ptr<RoomSnapshot> sagaCapture(bool checks) { return SgCap::take(checks); }
bool sagaRuns() { return g_engine && SgCap::vm; }
bool sagaScene() { return SgCap::vm && (SgCap::vm->_scene->isInIntro() || SgCap::vm->_anim->hasCutaway()); }
int sagaKey(int k, char c) { return SgCap::key(k, c); }
void sagaJump(int room) { SgCap::go(room); }
bool sagaWaits() { SgCap::going(); return SgCap::want != 0; }
void sagaPlace(int x, int y) { SgCap::place(x, y); }
void sagaVars() { if (SgCap::vm) SgCap::vars(); }
void sagaSave(int slot) { if (g_engine) g_engine->saveGameState(slot, "rds"); }
}
