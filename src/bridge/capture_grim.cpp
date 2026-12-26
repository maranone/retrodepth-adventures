// SPDX-License-Identifier: GPL-3.0-or-later
// LucasArts' Grim Fandango: the room with the distance of every dot, characters as solid bodies.
//
// Its rooms are pictures of 640 x 480 dots with a depth picture and a camera; its characters are true models. The engine draws with
// TinyGL, in software: we take the picture and the distances when the room and its shadows are there, and then every polygon of the
// characters as it comes, lit and in place.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "common/scummsys.h"
#include "common/system.h"
#include "common/events.h"
#include "engines/engine.h"
#include "graphics/surface.h"
#include "graphics/tinygl/zgl.h"
#include "grim/grim.h"
#include "grim/actor.h"
#include "grim/set.h"
#include "grim/sector.h"
#include "grim/bitmap.h"
#include "grim/lua.h"
#include "grim/lua/lua.h"
#include "grim/lua/lobject.h"
#include "grim/lua/lstate.h"
#include "grim/gfx_base.h"
#include "grim/movie/movie.h"
#include "grim/textobject.h"
#include "grim/font.h"
#include "capture_grim.h"
#undef X
#undef Y
#undef Z
#undef W
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <chrono>
#include <map>
#include <sstream>

namespace TinyGL { extern void (*g_rdsPolygon)(GLContext *); void presentBuffer(Common::List<Common::Rect> &); void getSurfaceRef(Graphics::Surface &); }
namespace Grim {
extern void (*g_rdsGrimHook)(int part, const Actor *who);
extern int g_rdsPass; extern bool (*g_rdsGrimEvent)(const Common::Event &); extern bool g_rdsMaySave;
TObject *luaA_Address(lua_Object o);
struct RdsGrimCapture {
    static constexpr int kW = 640, H = 480; static constexpr uint8 kGone = 0xFD; static constexpr uint16 kClear = 0x0821;
#ifdef __ANDROID__
    static constexpr int kMoves = 4000;
#else
    static constexpr int kMoves = 500;
#endif
    using Words = std::vector<uint16_t>;
    inline static void (*tell)(rds::GrimEvent) = nullptr;
    inline static bool on = false, drawn = false; inline static uint32 last = 0;
    inline static Words room, front; inline static std::shared_ptr<rds::RoomSnapshot> snap;
    inline static float zref = 0; inline static std::array<float, 8> seen{}; inline static uint64_t shape = 0; inline static bool blind = false;
    inline static std::vector<float> depth, zWas; inline static std::shared_ptr<const std::vector<float>> near_; inline static std::string setNow;

    // ---- colours, as for Blade Runner
    static uint16 c565(int r, int g, int b) { r = std::clamp(r, 0, 255); g = std::clamp(g, 0, 255); b = std::clamp(b, 0, 255); const uint16 c = (uint16)(r >> 3 << 11 | g >> 2 << 5 | b >> 3); return c == kClear ? 0x0841 : c; }
    static uint8 cube(uint16 c, int add = 32) { const int r = (c >> 11) * 255 / 31, g = (c >> 5 & 63) * 255 / 63, b = (c & 31) * 255 / 31; auto k = [&](int v, int n) { return std::min(n - 1, (v * (n - 1) * 64 + add * 255) / (255 * 64)); }; return (uint8)(k(r, 6) * 42 + k(g, 7) * 6 + k(b, 6)); }
    static void palette(std::array<uint8_t, 768> &p) { p.fill(0); for (int i = 0; i < 252; ++i) { p[i * 3] = (uint8)(i / 42 * 255 / 5); p[i * 3 + 1] = (uint8)(i / 6 % 7 * 255 / 6); p[i * 3 + 2] = (uint8)(i % 6 * 255 / 5); } }
    static void copy(Words &o) { Common::List<Common::Rect> l; TinyGL::presentBuffer(l); Graphics::Surface s; TinyGL::getSurfaceRef(s); if (s.w != kW || s.h != H || s.format.bytesPerPixel != 2) return; o.resize((std::size_t)kW * H); for (int y = 0; y < H; ++y) memcpy(&o[(std::size_t)y * kW], s.getBasePtr(0, y), kW * 2); }

    inline static double spent[8] = {}; inline static int counted = 0; inline static bool clock_ = false;      // tools: where the time of a picture goes, in ms
    static void hook(int part, const Actor *who) {
        if (!clock_) { hook_(part, who); return; } static auto was = std::chrono::steady_clock::now(); auto t = std::chrono::steady_clock::now(); auto ms = [&](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
        if (part < 6) spent[part == 1 ? 1 : part == 2 || part == 3 ? 2 : 3] += part == 1 ? 0 : ms(was, t); hook_(part, who); const auto e = std::chrono::steady_clock::now(); spent[part == 1 ? 4 : part == 2 || part == 3 ? 5 : 6] += ms(t, e); counted += part == 5; was = e;
    }
    static void hook_(int part, const Actor *who) {
        switch (part) {
        case 1: { ask(); drawn = true; const uint32 now = g_system->getMillis(); on = now - last >= 28 || !snap; if (!on) return; last = now; begin(); TinyGL::g_rdsPolygon = polygon; break; }
        case 2: if (on) body(who); break;
        case 6: leave(); break;
        case 3: TinyGL::g_rdsPolygon = nullptr; if (on) body(nullptr); break;
        case 4: if (on) copy(front); break;
        case 5: {
            const bool d = drawn; drawn = false; const auto m = g_grim->getMode();
            if (m == GrimEngine::SmushMode) { snap = nullptr; tell(rds::GrimEvent::Film); break; }
            if (!d) { if (m == GrimEngine::DrawMode) { snap = nullptr; tell(rds::GrimEvent::Page); } else tell(rds::GrimEvent::Same); break; }
            if (!on) { tell(rds::GrimEvent::Same); break; }
            finish(); tell(blind || mode == Bag ? rds::GrimEvent::Page : rds::GrimEvent::Frame); break; }
        }
    }
    static float lens() { return kW / 2 / std::tan(g_grim->getCurrSet()->getCurrSetup()->_fov / 2 * (float)M_PI / 180); }
    static void begin() {
        snap = std::make_shared<rds::RoomSnapshot>(); bodyT.clear(); auto &s = *snap; copy(room); camera();
        s.game = "grim"; s.w = s.viewW = kW; s.h = s.viewH = H; s.pointer = true; s.act = rds::ActNone; palette(s.palette);
        Set *c = g_grim->getCurrSet(); uint32 h = 5381; for (const char *p = c->getName().c_str(); *p; ++p) h = h * 33 + (uint8)*p; s.room = (number > 0 ? number : (int)(h % 700) + 200) + c->getSetup() * 1000;
    }
    static void camera() {
        Set *c = g_grim->getCurrSet(); const auto &u = *c->getCurrSetup(); const std::array<float, 8> is = {u._pos.x(), u._pos.y(), u._pos.z(), u._interest.x(), u._interest.y(), u._interest.z(), u._roll, u._fov}; bool other = setNow != c->getName().c_str(); setNow = c->getName().c_str();
        for (int i = 0; i < 8; ++i) other |= std::fabs(is[i] - seen[i]) > 1e-4f; seen = is; if (other) { zref = 0; pulled.clear(); ground.clear(); }
        const uint *z = TinyGL::gl_get_context()->fb->getZBuffer(); const std::size_t n = (std::size_t)kW * H; depth.resize(n); int none = 0;
        for (std::size_t i = 0; i < n; ++i) { depth[i] = z[i] < 75000 ? 1e6f : .01f * 1073741824.f / z[i]; none += z[i] < 75000; }      // the distance along the line of sight, in the game's units
        const bool bare = none > (int)n * 97 / 100; if (bare && !ground.empty()) { depth = ground; made = true; } else { made = bare && floors(); if (made) ground = depth; } blind = bare && !made; if (blind) { zref = 0; near_ = nullptr; zWas.clear(); return; }
        if (zref > 0 && zWas.size() == n && near_) { int d = 0; for (std::size_t i = 0; i < n && d <= kMoves; ++i) d += std::fabs(depth[i] - zWas[i]) > .04f * zWas[i]; if (!other && d <= kMoves) return; }
        zWas = depth;
        if (zref <= 0) { std::vector<float> k; for (int y = H / 3; y < H; y += 4) for (int x = 0; x < kW; x += 4) if (const float q = depth[(std::size_t)y * kW + x]; q < 1e5f) k.push_back(q); if (k.empty()) zref = 3; else { std::nth_element(k.begin(), k.begin() + k.size() / 3, k.end()); zref = k[k.size() / 3]; } }
        auto o = std::make_shared<std::vector<float>>(n); for (std::size_t i = 0; i < n; ++i) (*o)[i] = depth[i] > 1e5f ? 0.f : std::clamp(zref / depth[i], 1 / 18.f, 6.f); near_ = std::move(o); ++shape;
    }
    // A room without distances: the floor is where the game lets its characters walk, and walls stand at its far end.
    static bool floors() {
        Set *c = g_grim->getCurrSet(); std::vector<std::vector<Math::Vector3d>> l; for (int i = 0; i < c->getSectorCount(); ++i) { Sector *k = c->getSectorBase(i); const int t = k->getType(); if ((t & 0x1000) && k->getNumVertices() > 2) { l.emplace_back(); for (int j = 0; j < k->getNumVertices(); ++j) l.back().push_back(view(k->getVertices()[j])); } } if (l.empty()) return false;
        const float f = lens(); std::vector<std::uint8_t> on_((std::size_t)kW * H, 0); std::vector<float> d(on_.size(), 0.f); int hits = 0;
        for (auto &p : l) {
            Math::Vector3d m = Math::Vector3d::crossProduct(p[1] - p[0], p[2] - p[0]); if (m.getMagnitude() < 1e-9f) continue; m.normalize(); const float e = Math::Vector3d::dotProduct(m, p[0]); const int main_ = std::fabs(m.x()) > std::fabs(m.y()) ? std::fabs(m.x()) > std::fabs(m.z()) ? 0 : 2 : std::fabs(m.y()) > std::fabs(m.z()) ? 1 : 2, A = (main_ + 1) % 3, B = (main_ + 2) % 3;
            for (int y = 0; y < H; ++y) for (int x = 0; x < kW; ++x) { const Math::Vector3d r((x + .5f - kW / 2) / f, (H / 2 - y - .5f) / f, 1.f); const float q = Math::Vector3d::dotProduct(m, r); if (std::fabs(q) < 1e-5f) continue; const float t = e / q; if (t < .05f || t > 100) continue; const float a = r.getData()[A] * t, b = r.getData()[B] * t; bool in = false; for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) { const float *u = p[i].getData(), *v = p[j].getData(); if ((u[B] > b) != (v[B] > b) && a < (v[A] - u[A]) * (b - u[B]) / (v[B] - u[B]) + u[A]) in = !in; } const std::size_t i = (std::size_t)y * kW + x; if (in && (!on_[i] || t < d[i])) { hits += !on_[i]; on_[i] = 1; d[i] = t; } }
        }
        if (hits < 1500) return false; float far_ = 0; for (std::size_t i = 0; i < d.size(); ++i) if (on_[i]) far_ = std::max(far_, d[i]); far_ = std::min(far_, 60.f);
        for (int x = 0; x < kW; ++x) { float up = 0; int y = 0; while (y < H && !on_[(std::size_t)y * kW + x]) ++y; up = y < H ? d[(std::size_t)y * kW + x] : far_; float last_ = up; for (int k = 0; k < H; ++k) { const std::size_t i = (std::size_t)k * kW + x; if (on_[i]) last_ = d[i]; depth[i] = std::min(k < y ? up : last_, 100.f); } }
        return true;
    }
    static float tilt() { const auto &u = *g_grim->getCurrSet()->getCurrSetup(); const Math::Vector3d d = u._interest - u._pos; return std::atan2(-d.z(), std::hypot(d.x(), d.y())); }

    // ---- playing. The game knows no mouse: Manny is steered with keys and looks at what is near. We ask its scripts for the things in the
    // room and what they can do, and let the same scripts walk there, look, take and use. Its conversations are lists of lines.
    enum Mode { None, Walk, Talk, Bag, Keys };      // nobody in control; the hero; choosing a line; the inventory; something steered with keys (a lift, a car)
    struct Thing { int id; bool door; float range; Math::Vector3d at; bool seen = false; };
    struct Line { int x, y, w, h; };
    inline static int mode = None, number = 0, chosen = 0, verb = rds::ActWalk; inline static bool skip = false, held = false, ready = false; inline static std::vector<Thing> things; inline static std::vector<Line> lines; inline static int mx = 320, my = 240, lit = -1; inline static Common::KeyCode down = Common::KEYCODE_INVALID;
    inline static constexpr const char *kScript = R"(
rds_count = 0
rds_tick = function()
  local h, c = system.buttonHandler, 0
  local a = system.currentActor
  local s = system.currentSet
  if h == SampleButtonHandler then if cutSceneLevel <= 0 then c = 1 end
  elseif h == suitInventoryButtonHandler then c = 3
  elseif h == noButtonHandler then c = 0
  elseif type(h) == "table" then if rawgettable(h, "current_choices") or (h.parent == Dialog and h.current_choices) then c = 2 end
  elseif type(h) == "function" and cutSceneLevel <= 0 then c = 4 end
  local skip, held
  if system.override and system.override.is_active then skip = 1 end
  if a and rawgettable(a, "is_holding") then held = 1 end
  local line = 0
  if c == 2 then line = h.selected_line end
  rds_mode(c, s.number, skip, held, line)
  if c == 1 then
    if rds_set ~= s or rds_count > 20 then
      rds_set = s rds_count = 0 rds_list = {}
      local n, i = 0, nil
      local k, v = next(s, nil)
      while k do
        if type(v) == "table" and type(k) == "string" then
          i = rawgettable(v, "interest_actor")
          if i and rawgettable(v, "obj_x") then n = n + 1 rds_list[n] = v end
        end
        k, v = next(s, k)
      end
    end
    rds_count = rds_count + 1
    local n = 1
    while rds_list[n] do
      local o = rds_list[n]
      if o.touchable then rds_thing(n, o.interest_actor.hActor, o.walkOut, o.range) end
      n = n + 1
    end
  elseif c == 2 then
    local n = 1
    while h.current_choices[n] do rds_line(h.current_choices[n].hText) n = n + 1 end
  end
end
rds_stop = function()
  stop_script(Sentence) stop_script(system.currentActor.walkto) stop_script(system.currentActor.runto)
end
rds_walk = function(x, y, z, far)
  rds_stop()
  local a = system.currentActor
  if a.is_climbing then return end
  if far then start_script(a.runto, a, x, y, z) else start_script(a.walkto, a, x, y, z) end
end
rds_do = function(n, verb)
  local o = rds_list[n]
  if not o then return end
  rds_stop()
  local a = system.currentActor
  local h = rawgettable(a, "is_holding")
  if verb == 0 then
    if h or o.walkOut or o.use ~= Object.use then verb = 3
    elseif o.pickUp ~= Object.pickUp then verb = 2
    else verb = 1 end
  end
  if verb == 1 then start_script(Sentence, "lookAt", o)
  elseif verb == 2 then start_script(Sentence, "pickUp", o)
  elseif h then start_script(Sentence, "use", o, h)
  elseif o.walkOut then start_script(Sentence, "walkOut", o)
  else start_script(Sentence, "use", o) end
end
rds_hand = function(verb)
  local h = rawgettable(system.currentActor, "is_holding")
  if not h then return end
  rds_stop()
  if verb == 1 then start_script(Sentence, "lookAt", h) elseif verb == 2 then start_script(h.put_away, h) else start_script(Sentence, "use", h) end
end
rds_choose = function(n, now)
  local h = system.buttonHandler
  if type(h) ~= "table" or not h.current_choices or not h.current_choices[n] then return end
  if h.selected_line ~= n then h.selected_line = n h:update_colors() end
  if now then start_script(h.execute_line, h, n) end
end
)";
    static int param(int i) { lua_Object o = lua_getparam(i); return lua_isnumber(o) ? (int)lua_getnumber(o) : 0; }
    static void luaMode() { mode = param(1); number = param(2); skip = !lua_isnil(lua_getparam(3)); held = !lua_isnil(lua_getparam(4)); chosen = param(5); }
    static void luaThing() {
        lua_Object a = lua_getparam(2); if (!lua_isuserdata(a)) return; Actor *k = Actor::getPool().getObject(lua_getuserdata(a)); if (!k) return;
        lua_Object r = lua_getparam(4); things.push_back({param(1), !lua_isnil(lua_getparam(3)), lua_isnumber(r) ? lua_getnumber(r) : .5f, view(k->getWorldPos())});
    }
    static void luaLine() { lua_Object a = lua_getparam(1); TextObject *t = lua_isuserdata(a) ? TextObject::getPool().getObject(lua_getuserdata(a)) : nullptr; if (t) lines.push_back({t->getLineX(0), t->getLineY(0), t->getBitmapWidth(), t->getBitmapHeight()}); else lines.push_back({0, 0, 0, 0}); }
    static void call(const char *f, std::initializer_list<float> p) { lua_beginblock(); lua_Object o = lua_getglobal(f); if (lua_isfunction(o)) { for (float v : p) v == -999 ? lua_pushnil() : lua_pushnumber(v); lua_callfunction(o); } lua_endblock(); }
    static void ask() {
        things.clear(); lines.clear(); mode = None; if (!lua_isopen()) return;
        lua_beginblock(); ready = lua_isfunction(lua_rawgetglobal("rds_tick")); lua_endblock();      // not there at the start and after loading
        if (!ready) {
            lua_beginblock(); const bool there = lua_isfunction(lua_getglobal("Sentence")) && lua_istable(lua_getglobal("Object")); lua_endblock(); if (!there) return;
            const struct { const char *n; lua_CFunction f; } l[] = {{"rds_mode", luaMode}, {"rds_thing", luaThing}, {"rds_line", luaLine}}; lua_beginblock(); for (auto &k : l) { lua_pushcfunction(k.f); lua_setglobal(k.n); } lua_endblock(); lua_dostring(kScript); ready = true;
        }
        call("rds_tick", {}); g_rdsMaySave = mode == Walk && !skip;
    }
    // The game stores all its variables: ours must not be among them.
    static void leave() { lua_beginblock(); for (const char *n : {"rds_mode", "rds_thing", "rds_line", "rds_tick", "rds_stop", "rds_walk", "rds_do", "rds_hand", "rds_choose", "rds_list", "rds_set", "rds_count", "rds_say", "rds_code"}) { lua_pushnil(); lua_rawsetglobal(n); } lua_endblock(); lua_collectgarbage(0); ready = false; }
    static Math::Vector3d dot(int x, int y) { const float d = std::min(depth[(std::size_t)y * kW + x], 1000.f), k = d / lens(); return Math::Vector3d((x + .5f - kW / 2) * k, (H / 2 - y - .5f) * k, d); }
    static Math::Vector3d world(const Math::Vector3d &v) {      // the reverse of `view`
        const auto &u = *g_grim->getCurrSet()->getCurrSetup(); Math::Vector3d f = u._interest - u._pos; f.normalize(); Math::Vector3d up(0, 0, 1); if (f.x() == 0 && f.y() == 0) up = Math::Vector3d(0, 1, 0);
        Math::Vector3d r = Math::Vector3d::crossProduct(f, up); r.normalize(); const Math::Vector3d q = Math::Vector3d::crossProduct(r, f); const float a = u._roll * (float)M_PI / 180, x = v.x() * std::cos(a) - v.y() * std::sin(a), y = v.x() * std::sin(a) + v.y() * std::cos(a); return u._pos + r * x + q * y + f * v.z();
    }
    static constexpr float kNear = .17f;                         // so far around its point a thing reaches; Manny is about .55 tall
    static bool spot(const Thing &t, float &x, float &y) { if (t.at.z() < .05f) return false; const float k = lens() / t.at.z(); x = kW / 2 + t.at.x() * k; y = H / 2 - t.at.y() * k; return x > -20 && y > -20 && x < kW + 20 && y < H + 20; }
    static int bodyAt(int x, int y) { int b = -1; if (snap) for (int i = 0; i < (int)snap->actors.size(); ++i) { const auto &a = snap->actors[i]; if (x >= a.bx && x < a.bx + a.bw && y >= a.by && y < a.by + a.bh && a.id != snap->ego && (b < 0 || snap->solids[i].t < snap->solids[b].t)) b = i; } return b; }
    // The thing at a place of the picture: a character's own, or the nearest one in the room.
    static int thingAt(int x, int y) {
        if (depth.empty() || x < 0 || y < 0 || x >= kW || y >= H) return -1; int best = -1; float d = 1e9f;
        if (const int b = bodyAt(x, y); b >= 0) { const auto &a = snap->actors[b]; const float t = bodyT[b] * zref; for (int i = 0; i < (int)things.size(); ++i) { float X, Y; if (!spot(things[i], X, Y)) continue; const float side = (a.bx + a.bw * .5f - kW / 2) * t / lens() - things[i].at.x(), away = std::hypot(side, t - things[i].at.z()); const bool on_ = X >= a.bx - 12 && Y >= a.by - 12 && X <= a.bx + a.bw + 12 && Y <= a.by + a.bh + 12 && std::fabs(things[i].at.z() - t) < .5f; if (!on_ && away > .45f) continue; const float q = on_ ? std::hypot(X - x, Y - y) : 1000 + away; if (q < d) { d = q; best = i; } } if (best >= 0) return best; }
        const Math::Vector3d p = dot(x, y);
        for (int i = 0; i < (int)things.size(); ++i) { const auto &t = things[i]; float X, Y; if (!t.seen || !spot(t, X, Y)) continue; const float far_ = (p - t.at).getMagnitude(), flat = std::hypot(X - x, Y - y), q = std::min(far_ / (t.door ? kNear * 2 : kNear * 1.4f), flat / std::clamp(kNear * .7f * lens() / t.at.z(), 9.f, 60.f)); if (q < 1 && q < d) { d = q; best = i; } }
        return best;
    }
    static void press(Common::KeyCode k, bool on_) { Common::KeyState s(k, 0); g_grim->handleControls(on_ ? Common::EVENT_KEYDOWN : Common::EVENT_KEYUP, s); }
    static void tap(Common::KeyCode k) { press(k, true); press(k, false); }
    static int lineAt(int x, int y) { if (snap) for (auto &v : snap->verbs) if (x >= v.x && y >= v.y && x < v.x + v.w && y < v.y + v.h) return v.id - 999; return 0; }
    // Steering: which way a place of the picture means. 1 left, 2 right, 3 up, 4 down, 0 the middle.
    static int way() { const int x = mx - kW / 2, y = my - H / 2; return std::abs(x) > 110 && std::abs(x) * 3 > std::abs(y) * 4 ? x < 0 ? 1 : 2 : std::abs(y) > 90 && mode == Keys ? y < 0 ? 3 : 4 : 0; }
    static bool event(const Common::Event &e) {
        if (e.type == Common::EVENT_MOUSEMOVE) { mx = e.mouse.x; my = e.mouse.y; if (mode == Talk) if (const int n = lineAt(mx, my); n && n != chosen) call("rds_choose", {(float)n, -999}); return true; }
        const bool left = e.type == Common::EVENT_LBUTTONDOWN, right = e.type == Common::EVENT_RBUTTONDOWN;
        if (e.type == Common::EVENT_LBUTTONUP || e.type == Common::EVENT_RBUTTONUP) { if (down != Common::KEYCODE_INVALID) press(down, false); down = Common::KEYCODE_INVALID; return true; }
        if (!left && !right) return false; if (g_grim->getMode() != GrimEngine::NormalMode || !ready) return true;
        if (mode == Talk) { if (const int n = lineAt(mx, my); n && left) call("rds_choose", {(float)n, 1}); return true; }
        if (mode == Bag || mode == Keys) {      // beside the middle: that way, as long as the button is held
            const int w = way(); down = right ? Common::KEYCODE_e : w == 1 ? Common::KEYCODE_LEFT : w == 2 ? Common::KEYCODE_RIGHT : w == 3 ? Common::KEYCODE_UP : w == 4 ? Common::KEYCODE_DOWN : Common::KEYCODE_u;
            press(down, true); return true;
        }
        if (mode != Walk) return true;
        const int t = thingAt(mx, my), v = right || verb == rds::ActLook ? 1 : verb == rds::ActPick ? 2 : verb == rds::ActUse ? 3 : 0;
        if (t >= 0) { call("rds_do", {(float)things[t].id, (float)v}); return true; }
        if (held && snap) for (auto &a : snap->actors) if (a.id == snap->ego && mx >= a.bx && my >= a.by && mx < a.bx + a.bw && my < a.by + a.bh) { call("rds_hand", {(float)v}); return true; }      // the thing in his hand: by a click on Manny
        if (right || v || depth.empty() || mx < 0 || my < 0 || mx >= kW || my >= H) return true;
        const Math::Vector3d p = world(dot(mx, my)); Actor *m = g_grim->getSelectedActor(); const float way = m ? (p - m->getPos()).getMagnitude() : 0; call("rds_walk", {p.x(), p.y(), p.z(), way > 1.3f ? 1.f : -999.f}); return true;
    }
    static bool choose(int a) {
        if (a == rds::ActBox) { if (mode != Walk && mode != Bag && mode != Keys) return false; tap(Common::KEYCODE_i); return true; }
        if (mode == Keys) { const Common::KeyCode k = a == rds::ActLook ? Common::KEYCODE_e : a == rds::ActPick ? Common::KEYCODE_p : a == rds::ActUse ? Common::KEYCODE_u : Common::KEYCODE_INVALID; if (k == Common::KEYCODE_INVALID) return false; tap(k); return true; }
        if (mode != Walk) return false; verb = a; return true;
    }
    // Pictures of our own: the game has neither pointer nor buttons.
    static rds::UiPiece art(int id, const std::vector<const char *> &r, int k) {
        rds::UiPiece p; p.id = id; p.h = (int)r.size() * k; p.w = (int)strlen(r[0]) * k; auto c = [](int r_, int g, int b) { return (uint8)(r_ * 42 + g * 7 / 7 * 6 + b); };
        for (int y = 0; y < p.h; ++y) for (int x = 0; x < p.w; ++x) { const char q = r[y / k][x / k]; p.pixels.push_back(q == '#' ? c(0, 0, 0) : q == 'o' ? c(5, 6, 5) : q == '+' ? c(5, 4, 1) : q == 'r' ? c(4, 1, 1) : c(1, 2, 2)); p.alpha.push_back(q == '.' ? 0 : 255); } return p;
    }
    static void buttons() {
        static const rds::UiPiece look = art(rds::ActLook, {"..............", "....######....", "..##oooooo##..", ".#ooo####ooo#.", "#ooo##++##ooo#", "#ooo#++++#ooo#", "#ooo##++##ooo#", ".#ooo####ooo#.", "..##oooooo##..", "....######....", ".............."}, 2),
            pick = art(rds::ActPick, {"....##.##.....", "...#oo#oo##...", "...#oo#oo#o#..", ".#.#oo#oo#oo#.", "#o##oo#oo#oo#.", "#oo#oooooooo#.", ".#oooooooooo#.", "..#ooooooooo#.", "..#oooooooo#..", "...#ooooooo#..", "...#########..", "...#rrrrrrr#..", "...#########.."}, 2),
            use = art(rds::ActUse, {".....####.....", ".##.#++++#.##.", "#++##++++##++#", "#++++++++++++#", ".#+++####+++#.", "##++##..##++##", "#+++#....#+++#", "#+++#....#+++#", "##++##..##++##", ".#+++####+++#.", "#++++++++++++#", "#++##++++##++#", ".##.#++++#.##.", ".....####....."}, 2),
            bag = art(rds::ActBox, {".....####.....", "....#....#....", "....#....#....", ".############.", "#rrrrrrrrrrrr#", "#rrrrrrrrrrrr#", "#rrrr####rrrr#", "#####++++#####", "#rrrr#++#rrrr#", "#rrrrr##rrrrr#", "#rrrrrrrrrrrr#", "#rrrrrrrrrrrr#", ".############."}, 2);
        snap->bar = {look, pick, use, bag};
    }
    static void pointer(bool on_) {
        static const rds::UiPiece arrow = [] { auto p = art(1, {"##........", "#o#.......", "#oo#......", "#ooo#.....", "#oooo#....", "#ooooo#...", "#oooooo#..", "#ooooooo#.", "#oooo#####", "#o##oo#...", "##..#oo#..", "....#oo#..", ".....##..."}, 2); p.x = p.y = 1; return p; }(), hand = [] { auto p = art(2, {"..##......", ".#++#.....", ".#++#.....", ".#++###...", ".#++#++##.", "##++#++#+#", "#+#++++++#", "#++++++++#", "#++++++++#", ".#+++++++#", ".#++++++#.", "..######.."}, 2); p.x = 5; p.y = 1; return p; }();
        snap->cursor = on_ ? hand : arrow; snap->label = true;
    }
    static void arrow(int way) {
        static const std::array<rds::UiPiece, 4> all = [] {
            const std::vector<const char *> left = {"......##....", ".....#+#....", "....#++#....", "...#+++#....", "..#++++#####", ".#+++++++++#", "#++++++++++#", ".#+++++++++#", "..#++++#####", "...#+++#....", "....#++#....", ".....#+#....", "......##...."};
            const int W = 12, h = (int)left.size(); std::array<rds::UiPiece, 4> r; for (int k = 0; k < 4; ++k) {
                std::vector<std::string> t(k < 2 ? h : W, std::string(k < 2 ? W : h, '.')); for (int y = 0; y < h; ++y) for (int x = 0; x < W; ++x) (k == 0 ? t[y][x] : k == 1 ? t[y][W - 1 - x] : k == 2 ? t[x][y] : t[W - 1 - x][y]) = left[y][x];
                std::vector<const char *> p; for (auto &q : t) p.push_back(q.c_str()); r[k] = art(3 + k, p, 2); r[k].x = r[k].w / 2; r[k].y = r[k].h / 2;
            } return r; }();
        snap->cursor = all[way - 1]; snap->label = true;
    }
    static void play() {
        auto &s = *snap; s.inputOn = mode == Walk; s.skippable = skip && mode != Walk; s.act = verb;
        if (mode == Walk) {
            buttons(); const float R = kNear;
            for (auto &t : things) {
                float x, y; if (!spot(t, x, y)) continue; const float r = std::clamp(R * lens() / t.at.z(), 8.f, 160.f); int l = std::clamp((int)(x - r), 0, kW - 2), rr = std::clamp((int)(x + r), l + 1, kW - 1), a = std::clamp((int)(y - r), 0, H - 2), b = std::clamp((int)(y + r), a + 1, H - 1), n = 0;
                const int step = std::max(1, (rr - l) / 24); for (int q = a; q <= b; q += step) for (int p = l; p <= rr; p += step) n += (dot(p, q) - t.at).getMagnitude() < R * 1.5f;
                for (float k : bodyT) if (std::fabs(k * zref - t.at.z()) < .3f) n += 100; t.seen = n > 2; if (!t.seen) continue;
                rds::RoomObject o; o.id = 5000 + t.id; o.x = l; o.y = a; o.w = rr - l + 1; o.h = b - a + 1; o.usable = true; s.objects.push_back(std::move(o));
            }
            const int t = thingAt(mx, my); if (t >= 0) {
                const int b = bodyAt(mx, my); if (b >= 0) s.onActor = s.actors[b].id; else for (auto &o : s.objects) if (o.id == 5000 + things[t].id) { s.onObject = o.id; o.area.assign((std::size_t)o.w * o.h, 0); int n = 0; const float k = R * (things[t].door ? 1.6f : 1.f); for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x) if ((dot(o.x + x, o.y + y) - things[t].at).getMagnitude() < k) { o.area[(std::size_t)y * o.w + x] = 1; ++n; } if (n < 12) o.area.clear(); }
            }
            pointer(t >= 0);
        } else if (mode == Bag || mode == Keys) { s.inputOn = true; if (mode == Keys) { buttons(); s.act = rds::ActNone; } if (const int w = way()) arrow(w); else pointer(true); }
        else if (mode == Talk) pointer(true);
    }
    // The lines to choose from, larger than the game writes them.
    static void answers(const Words &end) {
        auto &s = *snap; s.page = rds::RoomSnapshot::Answers; s.asking = s.inputOn = true; int w = 40, h = 0, n = 0; for (auto &l : lines) if (l.w > 0) { w = std::max(w, l.w + 4); h += l.h + 3; ++n; } if (!n) return;
        int k = 3; while (k > 1 && (w * k > kW - 16 || h * k > 230)) --k; int y = H - 6 - h * k; const int x = (kW - std::min(w * k, kW)) / 2;
        for (int i = 0; i < (int)lines.size(); ++i) {
            const Line &l = lines[i]; if (l.w <= 0) continue; rds::UiPiece u; u.id = 1000 + i; u.x = std::max(0, x); u.y = y; u.w = std::min(w * k, kW); u.h = (l.h + 3) * k; u.pixels.assign((std::size_t)u.w * u.h, cube(0)); u.alpha.assign(u.pixels.size(), 255);
            for (int b = 0; b < u.h; ++b) for (int a = 0; a < u.w; ++a) { const int X = l.x - 2 + a / k, Y = l.y - 1 + b / k; if (X < 0 || Y < 0 || X >= kW || Y >= H) continue; const std::size_t q = (std::size_t)Y * kW + X; if (end[q] != front[q]) { u.pixels[(std::size_t)b * u.w + a] = cube(end[q]); s.text[q] = kGone; } }
            s.verbs.push_back({u.id, u.x, u.y, u.w, u.h, true}); y += u.h; s.ui.push_back(std::move(u));
        }
    }

    // ---- bodies
    struct Piece { uint handle; int w, h, x, y; const TinyGL::TexelBuffer *from; uint32 mark = 0; std::shared_ptr<Words> px; };
    struct Skin { std::vector<Piece> has; int w = 0, h = 0; std::shared_ptr<const Words> tex; }; inline static std::map<int, Skin> skins;
    static uint16 texel(const Piece &p, int a, int b) { uint8 A, R, G, B; const int un = TGL_TEXTURE_SIZE_; p.from->getARGBAt(TGL_REPEAT, TGL_REPEAT, (int)((a + .5) / p.w * un), (int)((b + .5) / p.h * un), A, R, G, B); return A < 128 ? kClear : c565(R, G, B); }
    static uint32 mark(const Piece &p) { uint32 x = 2166136261u; for (int b = 0; b < 6; ++b) for (int a = 0; a < 6; ++a) x = (x ^ texel(p, (a * 2 + 1) * p.w / 12, (b * 2 + 1) * p.h / 12)) * 16777619u; return x; }      // to notice another picture in the same place of the memory
    static void fill(Piece &p) { p.px = std::make_shared<Words>((std::size_t)p.w * p.h); for (int b = 0; b < p.h; ++b) for (int a = 0; a < p.w; ++a) (*p.px)[(std::size_t)b * p.w + a] = texel(p, a, b); }
    static void pack(Skin &k) {
        int w = 256, x = 0, y = 0, row = 0; for (auto &p : k.has) { w = std::max(w, p.w + 2); if (!p.px) fill(p); } std::vector<int> order(k.has.size()); for (int i = 0; i < (int)order.size(); ++i) order[i] = i; std::sort(order.begin(), order.end(), [&](int a, int b) { return k.has[a].h > k.has[b].h; }); long all = 0; for (auto &p : k.has) all += (p.w + 2) * (p.h + 2); while (w * w < all && w < 2048) w *= 2;
        for (int i : order) { auto &p = k.has[i]; if (x + p.w + 2 > w) { x = 0; y += row; row = 0; } p.x = x + 1; p.y = y + 1; x += p.w + 2; row = std::max(row, p.h + 2); } const int h = y + row + 3; auto t = std::make_shared<Words>((std::size_t)w * h, 0xFFFF);
        for (auto &p : k.has) for (int b = -1; b <= p.h; ++b) for (int a = -1; a <= p.w; ++a) (*t)[(std::size_t)(p.y + b) * w + p.x + a] = (*p.px)[(std::size_t)std::clamp(b, 0, p.h - 1) * p.w + std::clamp(a, 0, p.w - 1)];
        k.w = w; k.h = h; k.tex = std::move(t);
    }
    inline static const Actor *whose = nullptr; inline static rds::Solid solid; inline static std::vector<Piece> pieces; inline static std::vector<int> pieceOf; inline static float box[4];
    static void polygon(TinyGL::GLContext *c) {
        if (!whose || !zref) return; const int n = c->vertex_cnt; if (n < 3 || c->begin_type == TGL_LINES || c->begin_type == TGL_LINE_STRIP || c->begin_type == TGL_LINE_LOOP || c->begin_type == TGL_POINTS) return;
        int p = -1; if (c->texture_2d_enabled && c->current_texture) {
            const auto *t = c->current_texture; const auto &im = t->images[0];
            if (im.pixmap) { for (int i = 0; i < (int)pieces.size(); ++i) if (pieces[i].handle == t->handle) p = i; if (p < 0) { p = (int)pieces.size(); pieces.push_back({t->handle, std::min(im.xsize, 256), std::min(im.ysize, 256), 0, 0, im.pixmap}); } }
        }
        auto tri = [&](int a, int b, int d) {
            const TinyGL::GLVertex *v[3] = {&c->vertex[a], &c->vertex[b], &c->vertex[d]}; for (auto *q : v) if (q->pc._v[3] < .02f) return;
            float du = 0, dv = 0; if (p >= 0) { du = std::floor(std::min({v[0]->tex_coord._v[0], v[1]->tex_coord._v[0], v[2]->tex_coord._v[0]}) + .002f); dv = std::floor(std::min({v[0]->tex_coord._v[1], v[1]->tex_coord._v[1], v[2]->tex_coord._v[1]}) + .002f); }
            for (auto *q : v) {
                const float sx = q->pc._v[0] / q->pc._v[3] * kW / 2, sy = q->pc._v[1] / q->pc._v[3] * H / 2, t = q->pc._v[3] / zref; box[0] = std::min(box[0], kW / 2 + sx); box[1] = std::max(box[1], kW / 2 + sx); box[2] = std::min(box[2], H / 2 - sy); box[3] = std::max(box[3], H / 2 - sy);
                solid.v.insert(solid.v.end(), {sx * t, sy * t, t, q->tex_coord._v[0] - du, q->tex_coord._v[1] - dv}); auto k = [](float f) { return (uint32_t)std::clamp(f * 255.f + .5f, 0.f, 255.f); };
                solid.tint.push_back(k(q->color._v[0]) | k(q->color._v[1]) << 8 | k(q->color._v[2]) << 16 | 0xFF000000u); pieceOf.push_back(p);
            }
        };
        switch (c->begin_type) {
        case TGL_TRIANGLES: for (int i = 0; i + 2 < n; i += 3) tri(i, i + 1, i + 2); break;
        case TGL_TRIANGLE_STRIP: case TGL_QUAD_STRIP: for (int i = 0; i + 2 < n; ++i) i & 1 ? tri(i + 1, i, i + 2) : tri(i, i + 1, i + 2); break;
        case TGL_QUADS: for (int i = 0; i + 3 < n; i += 4) { tri(i, i + 1, i + 2); tri(i, i + 2, i + 3); } break;
        default: for (int i = 1; i + 1 < n; ++i) tri(0, i, i + 1);
        }
    }
    static void body(const Actor *next) {
        if (whose && !solid.v.empty() && box[1] > -40 && box[0] < kW + 40 && box[3] > -40 && box[2] < H + 40) {
            // All its pictures side by side in one, each with its own edge repeated around it. Kept as long as they stay the same.
            Skin &k = skins[whose->getId()]; std::vector<int> at(pieces.size()); bool more = !k.tex;
            for (std::size_t i = 0; i < pieces.size(); ++i) {
                auto &p = pieces[i]; p.mark = mark(p); int f = -1; for (int q = 0; q < (int)k.has.size(); ++q) if (k.has[q].from == p.from && k.has[q].handle == p.handle && k.has[q].w == p.w && k.has[q].h == p.h && k.has[q].mark == p.mark) f = q;
                if (f < 0) { more = true; if (k.has.size() > 40) { k.has.clear(); for (std::size_t q = 0; q < i; ++q) { at[q] = (int)q; k.has.push_back(pieces[q]); } } f = (int)k.has.size(); k.has.push_back(p); fill(k.has.back()); } at[i] = f;
            }
            if (more) pack(k); solid.texW = k.w; solid.texH = k.h; solid.skin = k.tex; const int w = k.w, white = (k.h - 2) * w + 1;
            for (std::size_t i = 0; i < pieceOf.size(); ++i) { float &u = solid.v[i * 5 + 3], &v = solid.v[i * 5 + 4]; if (pieceOf[i] < 0) { u = white % w + .5f; v = white / w + .5f; continue; } const auto &p = k.has[at[pieceOf[i]]]; u = p.x + std::clamp(u, 0.f, 1.f) * p.w; v = p.y + std::clamp(v, 0.f, 1.f) * p.h; }
            const Math::Vector3d e = view(whose->getWorldPos()); solid.t = std::max(.05f, e.z() / zref); const float real = solid.t;
            // In a room without distances the game paints its people over the picture: nothing we made up may hide them, so they come nearer along the line of sight.
            if (made && near_) {
                float k = 1; for (std::size_t i = 0; i < solid.v.size(); i += 5) { const float t = solid.v[i + 2]; const int px = (int)(kW / 2 + solid.v[i] / t), py = (int)(H / 2 - solid.v[i + 1] / t); if (px < 0 || py < 0 || px >= kW || py >= H) continue; if (const float q = (*near_)[(std::size_t)py * kW + px]; q > 0) k = std::min(k, .985f / (q * t)); }
                k = std::max(k, .4f); auto &was = pulled[whose->getId()]; if (was > 0 && k > was) k = std::min(k, was + .01f); was = k; for (std::size_t i = 0; i < solid.v.size(); i += 5) for (int j = 0; j < 3; ++j) solid.v[i + j] *= k; solid.t *= k;
            }
            rds::ActorSprite a; a.id = whose->getId() + 1; a.room = snap->room; a.bx = (int)box[0]; a.by = (int)box[2]; a.bw = std::max(1, (int)(box[1] - box[0]) + 1); a.bh = std::max(1, (int)(box[3] - box[2]) + 1); a.x = (int)(box[0] + box[1]) / 2; a.y = (int)box[3];
            if (whose->getName() == "Manny") snap->ego = a.id; if (const_cast<Actor *>(whose)->isTalking()) snap->talker = a.id; snap->actors.push_back(std::move(a)); snap->solids.push_back(std::move(solid)); bodyT.push_back(real);
        }
        whose = next; solid = {}; pieces.clear(); pieceOf.clear(); box[0] = box[2] = 1e9f; box[1] = box[3] = -1e9f;
    }
    // A place of the game as the camera sees it: right, up, distance.
    static Math::Vector3d view(const Math::Vector3d &p) {
        const auto &u = *g_grim->getCurrSet()->getCurrSetup(); Math::Vector3d f = u._interest - u._pos; f.normalize(); Math::Vector3d up(0, 0, 1); if (f.x() == 0 && f.y() == 0) up = Math::Vector3d(0, 1, 0);
        Math::Vector3d r = Math::Vector3d::crossProduct(f, up); r.normalize(); const Math::Vector3d q = Math::Vector3d::crossProduct(r, f), d = p - u._pos; const float a = u._roll * (float)M_PI / 180, x = Math::Vector3d::dotProduct(d, r), y = Math::Vector3d::dotProduct(d, q);
        return Math::Vector3d(x * std::cos(a) + y * std::sin(a), -x * std::sin(a) + y * std::cos(a), Math::Vector3d::dotProduct(d, f));
    }
    static void finish() {
        if (!snap) return; auto &s = *snap; if (!near_) return;
        auto d = std::make_shared<rds::Deep>(); d->dist = lens(); d->tilt = tilt(); d->shape = shape; d->near_ = near_; d->rgb = room;
        static const uint8 spread[16] = {0, 32, 8, 40, 48, 16, 56, 24, 12, 44, 4, 36, 60, 28, 52, 20}; s.picture.resize(room.size()); for (std::size_t i = 0; i < room.size(); ++i) s.picture[i] = cube(room[i], spread[(i / kW & 3) * 4 + (i % kW & 3)]);
        s.deep = std::move(d); s.text.assign((std::size_t)kW * H, kGone);
        play();
        static Words end; copy(end); if (front.size() == end.size()) for (std::size_t i = 0; i < end.size(); ++i) if (end[i] != front[i]) s.text[i] = cube(end[i]);
        if (mode == Talk && end.size() == front.size()) answers(end);
        uint64 x = 1469598103934665603ull; for (std::size_t i = 0; i < zWas.size(); i += 7) x = (x ^ (uint64)(zWas[i] * 1000)) * 1099511628211ull; s.roomHash = x;
    }
    inline static bool made = false; inline static std::vector<float> ground; inline static std::map<int, float> pulled; inline static std::vector<float> bodyT;      // distances of our own; how much nearer somebody came; how far away they really are
    static constexpr int TGL_TEXTURE_SIZE_ = 256 << 14;
    // Tools: a function of the game's scripts, for output/grim/dec.py
    static void proto(const TProtoFunc *p, const char *name) {
        printf("FN %s\n", name); for (const LocVar *l = p->locvars; l && l->line != -1; ++l) printf("L %d %s\n", l->line, l->varname ? l->varname->str : "-");
        std::vector<const TProtoFunc *> in; for (int i = 0; i < p->nconsts; ++i) { const TObject &k = p->consts[i]; if (k.ttype == LUA_T_NUMBER) printf("K %d %g\n", i, k.value.n); else if (k.ttype == LUA_T_STRING) printf("K %d \"%s\"\n", i, k.value.ts->str); else if (k.ttype == LUA_T_PROTO) { printf("K %d fn%d\n", i, (int)in.size()); in.push_back(k.value.tf); } else printf("K %d ?\n", i); }
        printf("C "); const byte *c = p->code; int end = 0; for (int i = 0; i < 6000; ++i) { printf("%02x", c[i]); if (!c[i] && !c[i + 1] && i > 1) ++end; if (end > 2) break; } puts("");
        for (std::size_t i = 0; i < in.size(); ++i) proto(in[i], (std::string(name) + ".fn" + std::to_string(i)).c_str());
    }
    static void code() { lua_Object o = lua_getparam(1), n = lua_getparam(2); if (!lua_isfunction(o) || lua_iscfunction(o)) return; const TObject *t = luaA_Address(o); const TProtoFunc *p = t->ttype == LUA_T_PROTO || t->ttype == LUA_T_PMARK ? t->value.tf : t->value.cl->consts[0].value.tf; proto(p, lua_getstring(n)); fflush(stdout); }
    static void say() { for (int i = 1;; ++i) { lua_Object o = lua_getparam(i); if (o == LUA_NOOBJECT) break; printf("%s ", lua_isstring(o) ? lua_getstring(o) : lua_isnil(o) ? "nil" : lua_istable(o) ? "{}" : lua_isfunction(o) ? "f()" : "?"); } puts(""); fflush(stdout); }
};
}

namespace rds {
using Cap = Grim::RdsGrimCapture;
void grimStart(void (*what)(GrimEvent)) { Cap::tell = what; Cap::snap = nullptr; Cap::near_ = nullptr; Cap::zWas.clear(); Cap::setNow.clear(); Cap::zref = 0; Cap::last = 0; Cap::on = Cap::drawn = false; Cap::whose = nullptr; Cap::ready = false; Cap::mode = 0; Cap::verb = ActWalk; Cap::things.clear(); Cap::skins.clear(); Cap::ground.clear(); Grim::g_rdsMaySave = false; Grim::g_rdsGrimEvent = what ? Cap::event : nullptr; Grim::g_rdsGrimHook = what ? Cap::hook : nullptr; TinyGL::g_rdsPolygon = nullptr; }
std::shared_ptr<RoomSnapshot> grimTake() { return Cap::snap; }
bool grimRuns() { return Grim::g_grim != nullptr; }
bool grimCanSave() { return Grim::g_grim && Grim::g_rdsMaySave; }
bool grimChooseAct(int a) { return Cap::choose(a); }
void grimJump(int set) { char b[400]; snprintf(b, sizeof b, "local k, v = next(system.setTable, nil) while k do if v.number == %d then v:switch_to_set() system.currentActor:put_in_set(v) system.currentActor:put_at_interest() return end k, v = next(system.setTable, k) end", set); Grim::lua_dostring(b); }
void grimVars() {
    using namespace Grim; if (!g_grim) return; printf("GRIM mode %d number %d things %zu lines %zu skip %d held %d pointer %d,%d thing %d\n", Cap::mode, Cap::number, Cap::things.size(), Cap::lines.size(), Cap::skip, Cap::held, Cap::mx, Cap::my, Cap::snap && !Cap::depth.empty() ? Cap::thingAt(Cap::mx, Cap::my) : -1); if (Cap::snap) for (auto &o : Cap::snap->objects) printf(" thing %d at %d,%d %dx%d\n", o.id, o.x, o.y, o.w, o.h); Set *c = g_grim->getCurrSet(); if (c && c->getCurrSetup()) printf("GRIM set %s setup %d (%s) tilt %.1f lens %.0f zref %.2f blind %d bodies %zu shape %llu\n", c->getName().c_str(), c->getSetup(), c->getCurrSetup()->_name.c_str(), Cap::tilt() * 57.3, Cap::lens(), Cap::zref, Cap::blind, Cap::snap ? Cap::snap->solids.size() : 0, (unsigned long long)Cap::shape);
    if (Cap::snap) for (std::size_t i = 0; i < Cap::snap->solids.size(); ++i) { const auto &k = Cap::snap->solids[i]; const auto &b = Cap::snap->actors[i]; float lo = 1e9f, hi = 0; for (std::size_t q = 2; q < k.v.size(); q += 5) { lo = std::min(lo, k.v[q]); hi = std::max(hi, k.v[q]); } long gone = 0, all = 0, light = 0; if (k.skin) for (auto w : *k.skin) { gone += w == Cap::kClear; ++all; } for (auto w : k.tint) light += (w & 255) + (w >> 8 & 255) + (w >> 16 & 255); const int px = std::clamp(b.x, 0, Cap::kW - 1), py = std::clamp(b.y - b.bh / 2, 0, Cap::H - 1);
        printf(" body %d at %d,%d corners %zu from %.3f to %.3f t %.3f, room there %.3f, holes %ld of %ld, light %.0f\n", b.id, b.x, b.y, k.v.size() / 5, lo, hi, k.t, Cap::depth[(std::size_t)py * Cap::kW + px] / Cap::zref, gone, all, k.tint.empty() ? 0. : light / 3. / k.tint.size()); }
    if (Cap::counted) { printf("GRIM time of %d pictures: bodies %.2f rest %.2f, ours: room %.2f bodies %.2f end %.2f ms\n", Cap::counted, Cap::spent[2] / Cap::counted, Cap::spent[3] / Cap::counted, Cap::spent[4] / Cap::counted, Cap::spent[5] / Cap::counted, Cap::spent[6] / Cap::counted); for (double &d : Cap::spent) d = 0; Cap::counted = 0; } Cap::clock_ = getenv("RDS_CLOCK") != nullptr;
    lua_beginblock(); lua_pushcfunction(Cap::say); lua_setglobal("rds_say"); lua_pushcfunction(Cap::code); lua_setglobal("rds_code"); lua_endblock();
    const char *n = getenv("RDS_LUA"); std::ifstream f(n ? n : "output/grim/q.lua"); std::stringstream t; t << f.rdbuf(); if (!t.str().empty()) { const int r = lua_dostring(t.str().c_str()); if (r) printf("GRIM lua error %d\n", r); } fflush(stdout);
}
}
