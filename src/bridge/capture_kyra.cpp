// SPDX-License-Identifier: GPL-3.0-or-later
// Westwood's Kyra engine, first part of The Legend of Kyrandia: room picture, scenery in front, characters and things.
//
// Page 2 holds the room with everything that moves painted into it, and each moving thing keeps what it covers. Putting those pieces
// back gives the empty room; painting one thing at a time into a page of our own, with the engine's own code, gives the thing alone.
// The mask page says for every dot which of seven layers it belongs to; the row where something stands says which of them hide it.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "common/scummsys.h"
#include "common/system.h"
#include "common/events.h"
#include "graphics/paletteman.h"
#include "kyra/engine/kyra_lok.h"
#include "kyra/engine/sprites.h"
#include "kyra/graphics/animator_lok.h"
#include "kyra/gui/gui_lok.h"
#include "kyra/graphics/screen_lok.h"
#include "kyra/script/script.h"
#include "kyra/text/text.h"
#include "capture_kyra.h"
#include "capture_sci.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace Kyra {
extern void (*g_rdsKyraHook)(KyraEngine_v1 *);
extern int g_rdsKyraJump, g_rdsKyraText;
extern void (*g_rdsKyraName)(char *);

struct RdsKyraCapture {
    using Bytes = std::vector<uint8_t>;
    static constexpr int W = 320, H = 128, T = 8, E = 8, P = 320 * 200;      // the room begins in row T; its frame covers E columns at either side
    inline static KyraEngine_LoK *vm = nullptr;
    inline static void (*tell)() = nullptr;
    inline static bool busy = false;
    static void hook(KyraEngine_v1 *e) { if (busy || e->game() != GI_KYRA1) return; vm = (KyraEngine_LoK *)e; busy = true; if (tell) tell(); busy = false; }
    static bool intro() { return vm && vm->_seqPlayerFlag; }

    static bool menu() { return vm && vm->_gui && vm->_gui->_displayMenu; }
    static void name(char *to) { const std::time_t now = std::time(nullptr); std::strftime(to, 31, "%d %b %Y  %H:%M", std::localtime(&now)); }

    using Thing = Animator_LoK::AnimObject;
    // One thing alone: painted on two different grounds; where both agree, it is there.
    static bool paint(Thing *o, Bytes &a, Bytes &b) {
        auto &an = *vm->_animator; auto &sc = *vm->_screen; static Bytes none(P); Thing *queue = an._objectQueue, *next = o->nextAnimObject; const uint32 flags = o->flags; const bool off = o->disable;
        uint8 *page = sc._pagePtrs[2], *mask = sc._shapePages[0]; o->nextAnimObject = nullptr; an._objectQueue = o; sc._shapePages[0] = none.data();
        for (int i = 0; i < 2; ++i) { Bytes &p = i ? b : a; std::fill(p.begin(), p.end(), i ? 255 : 0); sc._pagePtrs[2] = p.data(); an.prepDrawAllObjects(); o->flags = flags; }
        sc._pagePtrs[2] = page; sc._shapePages[0] = mask; an._objectQueue = queue; o->nextAnimObject = next; o->disable = off; return true;
    }
    static void empty(Bytes &out) {
        auto &an = *vm->_animator; auto &sc = *vm->_screen; out.assign(sc._pagePtrs[2], sc._pagePtrs[2] + P); uint8 *page = sc._pagePtrs[2]; const int cur = sc._curPage; sc._pagePtrs[2] = out.data(); sc._curPage = 2;
        for (Thing *o = an._objectQueue; o; o = o->nextAnimObject) if (o->active && !o->disable && o->background) an.preserveOrRestoreBackground(o, true);
        sc._pagePtrs[2] = page; sc._curPage = cur;
        if (const int y = vm->_text->_talkMessageY, h = vm->_text->_talkMessageH; g_rdsKyraText && y >= 0 && h > 0 && h <= 64 && y + h <= 136) for (int i = 0; i < h; ++i) memcpy(&out[(std::size_t)(y + i) * W + 8], page + (136 + i) * W + 8, 304);      // under the speech
    }
    static std::shared_ptr<rds::RoomSnapshot> take(const rds::RoomSnapshot *prev) {
        if (!vm || vm->_seqPlayerFlag || !vm->_animator || !vm->_animator->_objectQueue || !vm->_currentCharacter || vm->_currentRoom >= vm->_roomTableSize || !vm->_screen->_shapePages[0]) return nullptr;
        auto out = std::make_shared<rds::RoomSnapshot>(); auto &s = *out; const std::size_t n = (std::size_t)W * H; const int scene = vm->_currentRoom;
        s.game = "kyra1"; s.room = vm->_roomTable[scene].nameIndex + 1; s.where = scene ? scene : 999; s.w = W; s.h = H; s.viewW = W; s.viewH = 200; s.viewTop = T;
        Bytes bare; empty(bare); auto cut = [&](const uint8 *p) { return Bytes(p + T * W, p + T * W + n); }; s.clean = cut(bare.data());
        for (int y = 0; y < H; ++y) { uint8 *r = &s.clean[(std::size_t)y * W]; for (int x = 0; x < E; ++x) { r[x] = r[2 * E - 1 - x]; r[W - 1 - x] = r[W - 2 * E + x]; } }      // the room goes on where the frame was: mirrored
        s.picture = s.clean; s.native = cut(vm->_screen->_pagePtrs[0]);
        g_system->getPaletteManager()->grabPalette(s.palette.data(), 0, 256);
        if (getenv("RDS_LIGHT")) for (int i = 0; i < 256; ++i) for (int k = 0; k < 3; ++k) s.palette[i * 3 + k] = (uint8)((i % 16) * 14 + (i >> 4 & 7) * (k + 1));      // tools: a look at the dark caverns
        Bytes layer = cut(vm->_screen->_shapePages[0]); for (int y = 0; y < H; ++y) { uint8 *r = &layer[(std::size_t)y * W]; for (int x = 0; x < E; ++x) { r[x] = r[2 * E - 1 - x]; r[W - 1 - x] = r[W - 2 * E + x]; } }
        const uint8 *rows = vm->_sprites->_drawLayerTable; int last = 0; for (int i = 1; i < 8; ++i) if (rows[i]) last = i;
        for (int l = 1; l < 7; ++l) { Bytes m(n); for (std::size_t i = 0; i < n; ++i) m[i] = (layer[i] & 7) > l; int stand = 0; for (int k = l + 1; k < 8 && !stand; ++k) stand = rows[k]; s.masks.push_back(std::move(m)); s.maskStand.push_back(stand ? std::clamp(stand - T, 1, H) : H); }
        Bytes known(s.picture), a(P), b(P); const auto mouse = g_system->getEventManager()->getMousePos();
        for (Thing *o = vm->_animator->_objectQueue; o; o = o->nextAnimObject) {
            if (!o->active || !o->sceneAnimPtr) continue; paint(o, a, b); int x0 = W, y0 = H, x1 = -1, y1 = -1;
            for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) if (a[(std::size_t)(y + T) * W + x] == b[(std::size_t)(y + T) * W + x]) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
            if (x1 < x0) continue; rds::ActorSprite t; t.id = o->index + 1; t.costume = o->index < 5 ? vm->_characterList[o->index].currentAnimFrame : o->index; t.room = s.room; t.bx = x0; t.by = y0; t.bw = x1 - x0 + 1; t.bh = y1 - y0 + 1; t.layer = o->drawY;
            t.zplane = o->disable ? 1 : vm->_sprites->getDrawLayer(o->drawY); if (!(o->flags & Screen::kDRAWSHP_PRIORITY)) t.zplane = 0;
            t.x = o->index < 5 ? vm->_characterList[o->index].x1 : x0 + t.bw / 2; t.y = o->index < 5 ? o->drawY - T : std::max<int>(o->drawY - T, y1 + 1); if (t.y > H + 8) t.y = y1 + 1; t.elevation = 0; if (o->index < 5) t.scaleX = t.scaleY = std::clamp(vm->_scaleMode ? (int)vm->_scaleTable[std::clamp<int>(vm->_characterList[o->index].y1, 0, 144)] : 255, 1, 255);
            t.pixels.resize((std::size_t)t.bw * t.bh); t.alpha.resize(t.pixels.size()); const Bytes *mask = t.zplane >= 1 && t.zplane <= 6 ? &s.masks[t.zplane - 1] : nullptr;
            for (int y = 0; y < t.bh; ++y) for (int x = 0; x < t.bw; ++x) { const std::size_t d = (std::size_t)(y + y0) * W + x + x0, i = (std::size_t)y * t.bw + x; if (a[d + T * W] != b[d + T * W]) continue; t.pixels[i] = a[d + T * W]; t.alpha[i] = 255; if (!(mask && (*mask)[d])) known[d] = a[d + T * W]; }
            s.actors.push_back(std::move(t));
        }
        s.inputOn = vm->_screen->isMouseVisible() && vm->_talkingCharNum == -1; s.ego = 1; s.talker = vm->_talkingCharNum >= 0 && vm->_talkingCharNum < 5 ? vm->_talkingCharNum + 1 : 0;
        for (int y = 0; y < H; ++y) for (int x = 0; x < E; ++x) for (int k : {x, W - 1 - x}) s.native[(std::size_t)y * W + k] = known[(std::size_t)y * W + k];
        wrong[0] = wrong[1] = 999; wrong[2] = wrong[3] = -1; for (int i = 0; i < (int)n; ++i) if (known[i] != s.native[i]) { wrong[0] = std::min(wrong[0], i % W); wrong[1] = std::min(wrong[1], i / W); wrong[2] = std::max(wrong[2], i % W); wrong[3] = std::max(wrong[3], i / W); }
        s.text.assign(n, 0xFD); for (std::size_t i = 0; i < n; ++i) if (known[i] != s.native[i]) s.text[i] = s.native[i] == 0xFD ? 0xFC : s.native[i];
        things(s);
        uint64 x = 1469598103934665603ull; for (byte c : s.clean) x = (x ^ c) * 1099511628211ull; s.roomHash = x; rds::gamePointer(s.cursor); return out;
    }
    inline static int wrong[4] = {};
    // What a click does something with: people, things on the ground, and the places the room's script asks for.
    static void things(rds::RoomSnapshot &s) {
        const auto m = g_system->getEventManager()->getMousePos();
        for (auto &a : s.actors) if (a.id != 1 && (a.id <= 5 || a.id > 16)) { rds::RoomObject o; o.id = 100 + a.id; o.x = a.bx; o.y = a.by; o.w = a.bw; o.h = a.bh; o.usable = true; if (s.inputOn && m.x >= o.x && m.x < o.x + o.w && m.y - T >= o.y && m.y - T < o.y + o.h) s.onObject = o.id; s.objects.push_back(std::move(o)); }
        for (auto &p : places()) {
            rds::RoomObject o; o.id = p[4]; const int x0 = std::clamp(p[0], 0, W), y0 = std::clamp(p[1] - T, 0, H), x1 = std::clamp(p[0] + p[2], 0, W), y1 = std::clamp(p[1] + p[3] - T, 0, H); if (x1 - x0 < 4 || y1 - y0 < 4 || (x1 - x0) * (y1 - y0) > W * H / 8) continue;
            o.x = x0; o.y = y0; o.w = x1 - x0; o.h = y1 - y0; o.usable = true; if (s.inputOn && !s.onObject && m.x >= x0 && m.x < x1 && m.y - T >= y0 && m.y - T < y1) s.onObject = o.id; s.objects.push_back(std::move(o));
        }
    }
    // The script of a click asks "is it in this rectangle?" with four numbers on its stack and a call of its own routine: x, y, width, height.
    static std::vector<std::array<int, 5>> places() {
        std::vector<std::array<int, 5>> out; const EMCData &d = vm->_scriptClickData; if (!d.data || !d.ordr) return out; const int n = d.dataSize / 2, from = d.ordr[1]; int to = n; for (int i = 0; i < 7; ++i) if (d.ordr[i] != 0xFFFF && d.ordr[i] > from) to = std::min<int>(to, d.ordr[i]);
        std::vector<int> st; int before = -1; if (from >= n) return out;
        for (int i = from; i < to;) {
            const int at = i; const uint16 c = d.data[i++]; int p = 0, o = c >> 8 & 0x1F; if (c & 0x8000) { o = 0; p = c & 0x7FFF; } else if (c & 0x4000) p = (int8)(c & 0xFF); else if (c & 0x2000 && i < n) p = (int16)d.data[i++];
            const std::size_t k = st.size(); const int was = before; before = o == 2 && p == 1 ? 1 : 0;
            if (o == 3 || o == 4) st.push_back(p);
            else if (o == 17 && k >= 2 && (p == 8 || p == 9)) { const int v = st.back(); st.pop_back(); st.back() += p == 8 ? v : -v; }
            else if (before) continue;
            else { if (o == 0 && was == 1 && k >= 4 && p < n && (d.data[p] & 0xFF) == 1 && (d.data[p] >> 8 & 0x1F) == 5) { const std::array<int, 5> r{st[k - 1], st[k - 2], st[k - 3], st[k - 2 - 2], 1000 + at}; bool twice = false; for (auto &q : out) twice |= std::equal(q.begin(), q.begin() + 4, r.begin()); if (!twice) out.push_back(r); } st.clear(); }
        }
        return out;
    }
    static void script() {      // the room's script, for reading
        const EMCData &d = vm->_scriptClickData; if (!d.data) return; const int from = d.ordr[1], n = d.dataSize / 2; static const char *op[] = {"jmp", "ret=", "pushret", "push", "push", "pushreg", "pushbp-", "pushbp+", "popret", "popreg", "popbp-", "popbp+", "addsp", "subsp", "call", "ifnotjmp", "neg", "eval", "retjmp"};
        for (int i = 0; i < n;) { const uint16 c = d.data[i]; const int at = i++; int p = 0, o = c >> 8 & 0x1F; if (c & 0x8000) { o = 0; p = c & 0x7FFF; } else if (c & 0x4000) p = (int8)(c & 0xFF); else if (c & 0x2000) p = (int16)d.data[i++]; printf("%s%d: %s %d\n", at == from ? "CLICK " : "", at, o < 18 ? op[o] : "?", p); }
    }
    static void vars() {
        printf("KYRA scene %d %s layers", vm->_currentRoom, vm->_roomFilenameTable[vm->_roomTable[vm->_currentRoom].nameIndex]); for (int i = 0; i < 8; ++i) printf(" %d", vm->_sprites->_drawLayerTable[i]);
        printf(" scaled %d talk %d hand %d exits %d %d %d %d unexplained %d,%d-%d,%d\n", (int)vm->_scaleMode, vm->_talkingCharNum, vm->_itemInHand, (int16)vm->_walkBlockNorth, (int16)vm->_walkBlockEast, (int16)vm->_walkBlockSouth, (int16)vm->_walkBlockWest, wrong[0], wrong[1], wrong[2], wrong[3]);
        printf("scale"); for (int i = 0; i < 145; i += 8) printf(" %d:%d", i, vm->_scaleTable[i]); puts("");
        for (Thing *o = vm->_animator->_objectQueue; o; o = o->nextAnimObject) printf("  thing %d active %d off %d at %d,%d row %d flags %x\n", o->index, o->active, o->disable, o->x1, o->y1, o->drawY, o->flags);
        for (auto &p : places()) printf("  place %d,%d %dx%d\n", p[0], p[1], p[2], p[3]);
        if (getenv("RDS_SCRIPT")) script(); fflush(stdout);
    }
    static void scenes() { for (int i = 0; i < vm->_roomTableSize; ++i) printf("SCENE %d pic %d %s exits %d %d %d %d\n", i, vm->_roomTable[i].nameIndex + 1, vm->_roomFilenameTable[vm->_roomTable[i].nameIndex], (int16)vm->_roomTable[i].northExit, (int16)vm->_roomTable[i].eastExit, (int16)vm->_roomTable[i].southExit, (int16)vm->_roomTable[i].westExit); }
    static void place(int x, int y) { if (!vm || !vm->_currentCharacter || !vm->lineIsPassable(x, y + T)) return; vm->_currentCharacter->x1 = x & ~3; vm->_currentCharacter->y1 = (y + T) & ~1; vm->_animator->animRefreshNPC(0); }
    static void save(int slot) { if (vm) vm->saveGameStateIntern(slot, "rds", nullptr); }
};
} // namespace Kyra

namespace rds {
using Cap = Kyra::RdsKyraCapture;
void kyraStart(void (*what)()) { Cap::vm = nullptr; Cap::tell = what; Kyra::g_rdsKyraJump = -1; Kyra::g_rdsKyraHook = what ? Cap::hook : nullptr; Kyra::g_rdsKyraName = what ? Cap::name : nullptr; }
std::shared_ptr<RoomSnapshot> kyraCapture(const RoomSnapshot *prev) { return Cap::take(prev); }
bool kyraIntro() { return Cap::intro(); }
bool kyraMenu() { return Cap::menu(); }
bool kyraWaits() { return Kyra::g_rdsKyraJump >= 0; }
void kyraJump(int room) { Kyra::g_rdsKyraJump = room == 999 ? 0 : room; }
void kyraPlace(int x, int y) { Cap::place(x, y); }
void kyraVars() { if (Cap::vm) { Cap::vars(); if (getenv("RDS_SCENES")) Cap::scenes(); } }
void kyraSave(int slot) { Cap::save(slot); }
}
