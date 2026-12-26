// SPDX-License-Identifier: GPL-3.0-or-later
// Westwood's Blade Runner: the room with the distance of every dot, characters as solid bodies, pointer, answers.
//
// Its rooms are films of 640 x 480 dots that carry a depth picture and the place of the camera with them; the depth is the true distance
// along the line of sight, 25.5 steps per unit. Characters are stacks of thin slices, each a few outlines with colours, 3 bytes a corner:
// the engine draws one slice per row of the screen, we build the whole stack.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "common/scummsys.h"
#include "common/system.h"
#include "common/events.h"
#include "common/endian.h"
#include "engines/engine.h"
#include "graphics/surface.h"
#include "bladerunner/bladerunner.h"
#include "bladerunner/actor.h"
#include "bladerunner/boundingbox.h"
#include "bladerunner/chapters.h"
#include "bladerunner/dialogue_menu.h"
#include "bladerunner/game_constants.h"
#include "bladerunner/game_info.h"
#include "bladerunner/items.h"
#include "bladerunner/item_pickup.h"
#include "bladerunner/lights.h"
#include "bladerunner/mouse.h"
#include "bladerunner/regions.h"
#include "bladerunner/scene.h"
#include "bladerunner/scene_objects.h"
#include "bladerunner/screen_effects.h"
#include "bladerunner/settings.h"
#include "bladerunner/shape.h"
#include "bladerunner/slice_animations.h"
#include "bladerunner/slice_renderer.h"
#include "bladerunner/view.h"
#include "bladerunner/zbuffer.h"
#include "bladerunner/ui/kia.h"
#include "bladerunner/ui/esper.h"
#include "bladerunner/ui/scores.h"
#include "capture_blade.h"
namespace BladeRunner { extern int g_rdsAnswerTop, g_rdsAnswerLine; }
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace BladeRunner {
extern void (*g_rdsBladeHook)(BladeRunnerEngine *, int);
extern void (*g_rdsSliceHook)(SliceRenderer *, int, float, int);
extern int g_rdsWho;
bool rdsSceneSet(int scene, int &chapter, int &set);

struct RdsBladeCapture {
#ifdef __ANDROID__
    static constexpr int kMoves = 4000; static constexpr float kFine = .5f;                        // slices per dot of the screen
#else
    static constexpr int kMoves = 500; static constexpr float kFine = 1.6f;
#endif
    static constexpr int W = 640, H = 480; static constexpr uint8 kGone = 0xFD;
    using Words = std::vector<uint16_t>;
    inline static BladeRunnerEngine *vm = nullptr;
    inline static void (*tell)(rds::BladeEvent) = nullptr;
    inline static bool on = false, ready = false;              // on: this picture is wanted; ready: a room was drawn since the last time the screen was shown
    inline static uint32 last = 0, moved = 0, began = 0;
    inline static Words room, front;                           // the room with shadows, without characters; the screen with everything
    inline static std::shared_ptr<rds::RoomSnapshot> snap;
    // The camera
    inline static float zref = 0, seen[13] = {}; inline static int views = 0, sceneNow = -1; inline static bool blind = false;
    inline static Words zWas; inline static std::shared_ptr<const std::vector<float>> near_; inline static uint64_t shape = 0;

    // ---- colours
    static uint16 c565(int r, int g, int b) { r = CLIP(r, 0, 31); g = CLIP(g, 0, 31); b = CLIP(b, 0, 31); return (uint16)(r << 11 | (g << 1 | g >> 4) << 5 | b); }
    static uint8 cube(uint16 c, int add = 0) {                 // for what needs a palette: 6 x 7 x 6 colours; add: 0..63, to spread them
        const int r = (c >> 11) * 255 / 31, g = (c >> 5 & 63) * 255 / 63, b = (c & 31) * 255 / 31; auto k = [&](int v, int n) { return std::min(n - 1, (v * (n - 1) * 64 + add * 255) / (255 * 64)); };
        return (uint8)(k(r, 6) * 42 + k(g, 7) * 6 + k(b, 6));
    }
    static uint8 plain(uint16 c) { return cube(c, 32); }
    static void palette(std::array<uint8_t, 768> &p) { p.fill(0); for (int i = 0; i < 252; ++i) { p[i * 3] = (uint8)(i / 42 * 255 / 5); p[i * 3 + 1] = (uint8)(i / 6 % 7 * 255 / 6); p[i * 3 + 2] = (uint8)(i % 6 * 255 / 5); } }
    static void copy(Words &o, const Graphics::Surface &s) { o.resize((std::size_t)W * H); for (int y = 0; y < H; ++y) memcpy(&o[(std::size_t)y * W], s.getBasePtr(0, y), W * 2); }

    // ---- the frame, part by part
    static void hook(BladeRunnerEngine *e, int part) {
        vm = e; const uint32 now = g_system->getMillis();
        if (e->_surfaceFront.format.bytesPerPixel != 2) return;
        switch (part) {
        case 0: ready = true; on = now - last >= 28 || !snap; if (!on) return; last = now; begin(); break;
        case 1: break;
        case 2: if (on && near_) finish(); break;
        case 3: if (on) copy(front, e->_surfaceFront); break;
        case 4: if (on && near_) words(); break;
        case 5: {
            const bool r = ready; ready = false;
            if (!r) { tell(e->_vqaIsPlaying ? rds::BladeEvent::Film : rds::BladeEvent::Page); snap = nullptr; break; }
            tell(blind || (now - moved < 350 && moved) ? rds::BladeEvent::Film : on ? rds::BladeEvent::Frame : rds::BladeEvent::Same); break; }
        }
    }
    static void begin() {
        snap = std::make_shared<rds::RoomSnapshot>(); auto &s = *snap; copy(room, vm->_surfaceFront); camera();
        s.game = "bladerunner"; s.room = vm->_scene->getSceneId() + 1 + views % 9 * 1000; s.w = s.viewW = W; s.h = s.viewH = H; s.pointer = true; s.act = rds::ActNone; palette(s.palette);
    }
    static void camera() {
        const View &v = *vm->_view; float is[13]; memcpy(is, v._frameViewMatrix._m, 48); is[12] = v._fovX; const int scene = vm->_scene->getSceneId() * 1000 + vm->_scene->getSetId(); bool other = scene != sceneNow;
        if (!other) { float d = 0; for (int i = 0; i < 13; ++i) d = std::max(d, std::fabs(is[i] - seen[i]) / (i % 4 == 3 && i < 12 ? 40.f : 1.f)); if (d > .0015f) { moved = g_system->getMillis(); other = true; } }
        if (other) { if (scene == sceneNow) ++views; else views = 0; sceneNow = scene; memcpy(seen, is, sizeof seen); zref = 0; }
        const uint16 *z = vm->_zbuffer->_zbuf1; const std::size_t n = (std::size_t)W * H;
        static int turn = 0; if (const char *to = getenv("RDS_ZOUT"); to && (other || ++turn % 60 == 0)) if (FILE *o = fopen((std::string(to) + std::to_string(vm->_scene->getSceneId() + 1) + ".z").c_str(), "wb")) { fwrite(z, 2, n, o); fclose(o); }      // tools
        // Before a room's opening shot is over there is no depth picture yet, only the farthest value nearly everywhere.
        int none = 0; for (std::size_t i = 0; i < n; i += 3) none += z[i] >= 65000 || z[i] < 30; { const int k = scene / 1000 + 1; blind = none > (int)n / 3 * (k == 43 || k == 52 || k == 102 || k == 106 ? 99 : 80) / 100; }      // these rooms have little of it even then: the rest is made by hand
        if (blind) { zref = 0; near_ = nullptr; zWas.clear(); return; }
        if (zref > 0 && zWas.size() == n && near_) {      // small things moving about: not worth a new shape every time
            int d = 0; for (std::size_t i = 0; i < n && d <= kMoves; ++i) d += std::abs(z[i] - zWas[i]) * 25 > zWas[i]; if (!other && d <= kMoves) return;
        }
        zWas.assign(z, z + n);
        if (zref <= 0) {                                       // the picture plane: where the nearer third of the lower part is
            Words k; for (int y = H / 3; y < H; y += 4) for (int x = 0; x < W; x += 4) if (const uint16 q = z[y * W + x]; q > 200 && q < 65000) k.push_back(q);
            if (k.empty()) zref = 4000; else { std::nth_element(k.begin(), k.begin() + k.size() / 3, k.end()); zref = k[k.size() / 3]; }
        }
        auto o = std::make_shared<std::vector<float>>(n); for (std::size_t i = 0; i < n; ++i) (*o)[i] = z[i] < 30 ? 99.f : z[i] >= 65000 ? 0.f : std::clamp(zref / z[i], 1 / 18.f, 6.f); near_ = std::move(o); ++shape;
    }
    static float dist() { return vm->_view->_viewportPosition.z; }
    static float tilt() { const auto &m = vm->_view->_sliceViewMatrix; return std::atan2(-m(2, 2), std::hypot(m(2, 0), m(2, 1))); }      // the direction of view, seen from the ground

    // ---- a stack of slices
    struct Light { Color a, b; bool is; }; inline static std::vector<Light> lit;
    static void slice(SliceRenderer *r, int part, float line, int) {
        if (!on || !snap || !near_ || !vm || r->_view != vm->_view) return;
        if (part == 0) {
            lit.assign(r->_frameSliceCount + 1, {}); if (!r->_animationsShadowEnabled[r->_animation]) return;
            const Color &c = r->_setEffectColor; const float k = 1 / (31.f * 65536); Graphics::Surface s; s.init(W, H, W * 2, room.data(), vm->_surfaceFront.format);
            r->drawShadowPolygon((int)(32 * k * std::sqrt(c.r * c.r + c.g * c.g + c.b * c.b)), s, vm->_zbuffer->_zbuf1); return;
        }
        if (part == 1) { if (line >= 0 && line < lit.size()) lit[(int)line] = {r->_lightsColor, r->_setEffectColor, true}; return; }
        build(*r);
    }
    // Triangles inside an outline. `p`: x, y; `o`: corners by number.
    static void ears(const std::vector<Vector2> &p, std::vector<int> &o) {
        const int n = (int)p.size(); std::vector<int> l(n); float area = 0; for (int i = 0; i < n; ++i) { l[i] = i; const auto &a = p[i], &b = p[(i + 1) % n]; area += a.x * b.y - b.x * a.y; } if (area < 0) std::reverse(l.begin(), l.end());
        auto cr = [&](int a, int b, int c) { return (p[b].x - p[a].x) * (p[c].y - p[a].y) - (p[b].y - p[a].y) * (p[c].x - p[a].x); };
        for (int guard = 0; l.size() > 2 && guard < n * 2; ++guard) {
            bool cut = false; const int m = (int)l.size();
            for (int i = 0; i < m && !cut; ++i) {
                const int a = l[(i + m - 1) % m], b = l[i], c = l[(i + 1) % m]; if (cr(a, b, c) < 0) continue;
                bool in = false; for (int k : l) if (k != a && k != b && k != c && cr(a, b, k) > 0 && cr(b, c, k) > 0 && cr(c, a, k) > 0) { in = true; break; } if (in) continue;
                o.insert(o.end(), {a, b, c}); l.erase(l.begin() + i); cut = true;
            }
            if (!cut) l.erase(l.begin());                       // crossed itself: leave a corner out
        }
    }
    static void build(SliceRenderer &r) {
        const int count = (int)r._frameSliceCount; const byte *f = (const byte *)r._sliceFramePtr; if (count < 1 || !f) return;
        for (int i = 1; i < (int)lit.size(); ++i) if (!lit[i].is) lit[i] = lit[i - 1]; for (int i = (int)lit.size() - 2; i >= 0; --i) if (!lit[i].is) lit[i] = lit[i + 1]; if (!lit[0].is) return;
        int most = 1; for (int k = 0; k < count; ++k) { const byte *p = f + READ_LE_UINT32(f + 0x20 + 4 * k); int all = 0; for (uint32 n = READ_LE_UINT32(p), q = (p += 4, 0); q < n && q < 64; ++q) { const uint32 c = READ_LE_UINT32(p); all += c; p += 4 + 3 * c; } most = std::max(most, all); }
        rds::Solid o; o.texW = std::min(most, 1024); o.texH = count; o.tex.assign((std::size_t)o.texW * o.texH, 0);
        const auto &colours = vm->_sliceAnimations->getPalette(r._framePaletteIndex); const Matrix4x3 &m = r._view->_sliceViewMatrix; const float c = std::cos(r._facing), s = std::sin(r._facing), D = dist(), Z = zref / 25.5f;
        auto place = [&](float a, float b, float h) {            // a corner of a slice at a height: x, y, t
            const float x = r._framePos.x + r._frameScale.x * a, y = r._framePos.y + r._frameScale.y * b; const Vector3 v = m * Vector3(r._position.x + c * x - s * y, r._position.y + s * x + c * y, r._position.z + h);
            return Vector3(v.x * D / Z, -v.y * D / Z, v.z / Z);
        };
        // Small on the screen: not every slice and corner.
        const float tall = r._scale * count * r._frameSliceHeight; const Vector3 low = place(128, 128, r._frameBottomZ), top = place(128, 128, r._frameBottomZ + tall); if (low.z < .02f || top.z < .02f) return;
        const float px = std::max(std::fabs(low.y / low.z - top.y / top.z), .6f * tall * D / (Z * std::max(low.z, top.z))); const int step = std::clamp((int)(count / std::max(1.f, px * kFine)), 1, 12);
        // The outline of the next slice: where this one's skin leads to.
        std::vector<std::array<float, 2>> above; const float sx = r._frameScale.x, sy = r._frameScale.y, reach = std::pow(5 * step * r._frameSliceHeight + 1.5f, 2.f);
        auto outline = [&](int k) { above.clear(); if (k >= count) return; const byte *p = f + READ_LE_UINT32(f + 0x20 + 4 * k); uint32 polys = READ_LE_UINT32(p); p += 4; for (; polys--; ) { const int n = (int)READ_LE_UINT32(p); p += 4; for (int i = 0; i < n; ++i) above.push_back({p[i * 3] * sx, p[i * 3 + 1] * sy}); p += 3 * n; } };
        float l = 1e9f, rr = -1e9f, t = 1e9f, b = -1e9f; std::vector<Vector2> p2; std::vector<const byte *> at; std::vector<Vector3> lo, hi; std::vector<int> cap; bool behind = false;
        o.v.reserve((std::size_t)count * most * 9 * 5 / 2);
        auto put = [&](const Vector3 &q, int u, int v) { o.v.insert(o.v.end(), {q.x, q.y, q.z, u + .5f, v + .5f}); };
        for (int k = 0; k < count; k += step) {
            outline(k + step); const float h0 = r._frameBottomZ + r._scale * k * r._frameSliceHeight, h1 = h0 + r._scale * r._frameSliceHeight * std::min(step, count - k); const Light &g = lit[k]; int u = 0;
            const byte *p = f + READ_LE_UINT32(f + 0x20 + 4 * k); uint32 polys = READ_LE_UINT32(p); p += 4;
            for (; polys--; ) {
                const int all = (int)READ_LE_UINT32(p); p += 4; if (all <= 0) continue; if (u + all > o.texW) break;
                p2.clear(); lo.clear(); hi.clear(); at.clear(); const int vs = all / step >= 6 ? step : std::max(1, all / 6); for (int i = 0; i < all; i += vs) at.push_back(p + 3 * std::min(all - 1, i + vs / 2)); const int n = (int)at.size();
                for (int i = 0; i < n; ++i) {
                    const float X = at[i][0] * sx, Y = at[i][1] * sy; float best = reach, hx = X, hy = Y; for (auto &q : above) if (const float e = (q[0] - X) * (q[0] - X) + (q[1] - Y) * (q[1] - Y); e < best) { best = e; hx = q[0]; hy = q[1]; }
                    p2.push_back(Vector2(at[i][0], at[i][1])); lo.push_back(place(at[i][0], at[i][1], h0)); hi.push_back(place(hx / sx, hy / sy, h1)); if (lo.back().z < .02f || hi.back().z < .02f) behind = true; }
                if (behind) return;                              // partly beside or behind the camera
                for (int i = 0; i < n; ++i) {
                    const int w = (i + n - 1) % n; const Vector3 &e = lo[i]; const float X = W / 2 + e.x / e.z, Y = H / 2 - e.y / e.z; l = std::min(l, X); rr = std::max(rr, X); t = std::min(t, Y); b = std::max(b, Y);
                    Color256 a = {0, 0, 0}; if (X >= 0 && Y >= 0 && X < W && Y < H) vm->_screenEffects->getColor(&a, (uint16)X, (uint16)Y, (uint16)std::clamp(e.z * zref, 0.f, 65535.f));
                    const Color256 q = colours.color[at[i][2]]; o.tex[(std::size_t)k * o.texW + u + i] = c565((int)(g.b.r + g.a.r * q.r) / 65536 + a.r, (int)(g.b.g + g.a.g * q.g) / 65536 + a.g, (int)(g.b.b + g.a.b * q.b) / 65536 + a.b);
                    if (n > 1) { put(lo[w], u + i, k); put(lo[i], u + i, k); put(hi[i], u + i, k); put(lo[w], u + i, k); put(hi[i], u + i, k); put(hi[w], u + i, k); }
                }
                if (n > 2) { cap.clear(); ears(p2, cap); for (std::size_t i = 0; i + 2 < cap.size(); i += 3) for (int j = 0; j < 3; ++j) put(hi[cap[i + j]], u + cap[i], k); }
                u += n; p += 3 * all;
            }
        }
        if (o.v.empty() || rr < -40 || l > W + 40 || b < -40 || t > H + 40) return;
        const Vector3 feet = m * r._position; o.t = std::max(.05f, feet.z / Z);
        rds::ActorSprite a; a.id = g_rdsWho + 1; a.costume = r._animation; a.room = snap->room; a.bx = (int)l; a.by = (int)t; a.bw = std::max(1, (int)(rr - l) + 1); a.bh = std::max(1, (int)(b - t) + 1); a.x = (int)(l + rr) / 2; a.y = (int)b;
        snap->actors.push_back(std::move(a)); snap->solids.push_back(std::move(o));
    }

    // ---- everything else
    static Vector3 project(float x, float y, float z) { return vm->_view->calculateScreenPosition(Vector3(x, y, z)); }
    static bool boxRect(const BoundingBox &k, Common::Rect &r) {
        float q[6]; k.getXYZ(&q[0], &q[1], &q[2], &q[3], &q[4], &q[5]); float l = 1e9f, rr = -1e9f, t = 1e9f, b = -1e9f; int front_ = 0;
        for (int i = 0; i < 8; ++i) { const Vector3 v = project(q[i & 1 ? 3 : 0], q[i & 2 ? 4 : 1], q[i & 4 ? 5 : 2]); if (v.z >= 0) continue; ++front_; l = std::min(l, v.x); rr = std::max(rr, v.x); t = std::min(t, v.y); b = std::max(b, v.y); }
        if (front_ < 8) return false; l = std::clamp(l, 0.f, (float)W); rr = std::clamp(rr, 0.f, (float)W); t = std::clamp(t, 0.f, (float)H); b = std::clamp(b, 0.f, (float)H); if (rr - l < 3 || b - t < 3) return false; r = Common::Rect((int)l, (int)t, (int)rr, (int)b); return true;
    }
    static void things() {
        auto &s = *snap; const Common::Point p = vm->getMousePos(); bool click = false, obst = false, target = false; const Vector3 at = vm->_mouse->getXYZ(p.x, p.y); Vector3 q = at;
        const int id = s.inputOn ? vm->_sceneObjects->findByXYZ(&click, &obst, &target, q, true, false, true) : -1; const auto &so = *vm->_sceneObjects;
        auto add = [&](int n, const Common::Rect &r) { rds::RoomObject o; o.id = n; o.x = r.left; o.y = r.top; o.w = r.width(); o.h = r.height(); o.usable = true; s.objects.push_back(std::move(o)); };
        for (int i = 0; i < so._count; ++i) if (const auto &k = so._sceneObjects[so._sceneObjectsSortedByDistance[i]]; k.type == kSceneObjectTypeObject && (k.isClickable || k.isTarget)) { Common::Rect r; if (!boxRect(k.boundingBox, r)) continue; add(5000 + k.id, r); if (k.id == id) { shapeOf(k.boundingBox, s.objects.back()); s.onObject = 5000 + k.id; } }
        if (id >= kSceneObjectOffsetActors && id < kSceneObjectOffsetItems) s.onActor = id - kSceneObjectOffsetActors + 1; else if (id >= kSceneObjectOffsetItems && id < kSceneObjectOffsetObjects) s.onActor = id - kSceneObjectOffsetItems + 1001;
        if (s.onActor && !std::any_of(s.actors.begin(), s.actors.end(), [&](auto &a) { return a.id == s.onActor; })) s.onActor = 0;
        int n = 0; for (auto *l : {vm->_scene->_exits, vm->_scene->_regions}) { n += 1000; for (uint i = 0; i < l->_regions.size(); ++i) if (const auto &k = l->_regions[i]; l->_enabled && k.present) { Common::Rect r = k.rectangle; r.clip(Common::Rect(0, 0, W, H)); if (r.width() < 2 || r.height() < 2) continue; add(5000 + n + i, r); if (s.inputOn && !s.onActor && k.rectangle.contains(p)) s.onObject = 5000 + n + i; } }
    }
    // The dots of the room inside a box of the game: the thing's own shape.
    static void shapeOf(BoundingBox k, rds::RoomObject &o) {
        k.expand(-1, -1, -1, 1, 1, 1); o.area.assign((std::size_t)o.w * o.h, 0); int on_ = 0; const uint16 *z = vm->_zbuffer->_zbuf1; Matrix4x3 m = vm->_view->_frameViewMatrix; m.unknown(); const float f = std::tan(vm->_view->_fovX / 2);
        for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x) { const float d = z[(std::size_t)(y + o.y) * W + x + o.x] / 25.5f; Vector3 v(d * f * (2.f / W * (W - x - o.x) - 1), d * f * (2.f / H * (H - y - o.y) - 1) * .75f, d); v = m * v; if (k.inside(v)) { o.area[(std::size_t)y * o.w + x] = 1; ++on_; } }
        if (on_ < 12) o.area.clear();
    }
    static rds::UiPiece piece(int id, const Words &p, int x, int y, int w, int h, uint16 none, bool full) {
        rds::UiPiece u; u.id = id; u.x = x; u.y = y; u.w = w; u.h = h; u.pixels.resize((std::size_t)w * h); u.alpha.resize(u.pixels.size());
        for (int b = 0; b < h; ++b) for (int a = 0; a < w; ++a) { const uint16 c = p[(std::size_t)(y + b) * W + x + a]; const std::size_t i = (std::size_t)b * w + a; u.pixels[i] = plain(c == none ? 0 : c); u.alpha[i] = full || c != none ? 255 : 0; } return u;
    }
    static void answers() {
        auto &d = *vm->_dialogueMenu; auto &s = *snap; if (!d._isVisible || !d._listSize) return; s.page = rds::RoomSnapshot::Answers; s.asking = true;
        const int h = d._listSize * d.kLineHeight + 2 * d.kBorderSize; d._screenY = H - h - 6; d._screenX = std::clamp(d._screenX, 0, W - d._maxItemWidth - 2 * d.kBorderSize);      // at the lower edge, where the player's panel is
        static Words black; black.assign((std::size_t)W * H, 0); Graphics::Surface o; o.init(W, H, W * 2, black.data(), vm->_surfaceFront.format); const int f = d._fadeInItemIndex; int c[DialogueMenu::kMaxItems]; for (int i = 0; i < d._listSize; ++i) c[i] = d._items[i].colorIntensity; d.draw(o); d._fadeInItemIndex = f; for (int i = 0; i < d._listSize; ++i) d._items[i].colorIntensity = c[i];
        // The game's letters are small: the answers are shown larger, and the engine is told where its lines are.
        const int x = d._screenX + d.kBorderSize, w = std::min(W - x, d._maxItemWidth), y0 = d._screenY + d.kBorderSize; if (w < 4) return;
        int k = 4; while (k > 1 && ((w + 4) * k > W - 20 || d._listSize * d.kLineHeight * k > 220)) --k; const int line = d.kLineHeight * k, left = (W - w * k) / 2, top = H - 8 - d._listSize * line; BladeRunner::g_rdsAnswerTop = top; BladeRunner::g_rdsAnswerLine = line;
        for (int i = 0; i < d._listSize; ++i) {
            const int y = y0 + i * d.kLineHeight; if (y < 0 || y + d.kLineHeight > H) continue; const auto p = piece(1000 + i, black, x, y, w, d.kLineHeight, 0, true);
            rds::UiPiece u; u.id = p.id; u.x = left; u.y = top + i * line; u.w = w * k; u.h = line; u.pixels.resize((std::size_t)u.w * u.h); u.alpha.resize(u.pixels.size()); for (int b = 0; b < u.h; ++b) for (int a = 0; a < u.w; ++a) { const std::size_t t = (std::size_t)b * u.w + a, q = (std::size_t)(b / k) * w + a / k; u.pixels[t] = p.pixels[q]; u.alpha[t] = p.alpha[q]; }
            s.verbs.push_back({u.id, u.x, u.y, u.w, u.h, true}); s.ui.push_back(std::move(u));
        }
    }
    static rds::UiPiece kia() {                                 // a button for the game's own computer
        static const char *art[] = {"..##########..", ".############.", ".##oooooooo##.", ".##o##o##oo##.", ".##oooooooo##.", ".##o####ooo##.", ".##oooooooo##.", ".############.", ".##+##+##+###.", ".############.", ".##+##+##+###.", ".############.", ".############.", "..##########.."};
        rds::UiPiece p; p.id = rds::ActBox; p.w = 28; p.h = 28; for (int y = 0; y < 28; ++y) for (int x = 0; x < 28; ++x) { const char c = art[y / 2][x / 2]; p.pixels.push_back(c == '#' ? 1 * 42 + 2 * 6 + 2 : c == 'o' ? 1 * 42 + 5 * 6 + 5 : 4 * 42 + 5 * 6 + 5); p.alpha.push_back(c == '.' ? 0 : 255); } return p;
    }
    static void finish() {
        if (!snap) return; auto &s = *snap; Mouse &mouse = *vm->_mouse;
        auto d = std::make_shared<rds::Deep>(); d->dist = dist(); d->tilt = tilt(); d->shape = shape; d->near_ = near_; d->rgb = room;
        static const uint8 spread[16] = {0, 32, 8, 40, 48, 16, 56, 24, 12, 44, 4, 36, 60, 28, 52, 20}; s.picture.resize(room.size()); for (std::size_t i = 0; i < room.size(); ++i) s.picture[i] = cube(room[i], spread[(i / W & 3) * 4 + (i % W & 3)]);
        s.deep = std::move(d); s.ego = kActorMcCoy + 1; s.inputOn = vm->playerHasControl() && !mouse.isDisabled(); s.text.assign((std::size_t)W * H, kGone);
        answers(); if (!s.page) things();
        if (vm->_actorIsSpeaking) for (int i = 0; i < (int)vm->_gameInfo->getActorCount() && !s.talker; ++i) if (vm->_actors[i]->isSpeeching()) s.talker = i + 1;
        if (vm->_itemPickup->_timeLeft) {      // a thing just taken turns in the air before the player
            static Words o; const uint16 none = 0x0821; o.assign((std::size_t)W * H, none); Graphics::Surface f; f.init(W, H, W * 2, o.data(), vm->_surfaceFront.format); { const auto &k = *vm->_itemPickup; vm->_sliceRenderer->drawOnScreen(k._animationId, k._animationFrame, k._screenX, k._screenY, k._facing, k._scale, f); } for (std::size_t i = 0; i < o.size(); ++i) if (o[i] != none) s.text[i] = plain(o[i]);
        }
        if (s.inputOn && !s.page) s.bar.push_back(kia());
        if (!mouse._disabledCounter && !s.page) {               // the pointer's own shape
            static Words o; const uint16 none = 0x0821; o.assign((std::size_t)W * H, none); Graphics::Surface f; f.init(W, H, W * 2, o.data(), vm->_surfaceFront.format); vm->_shapes->get(mouse._frame)->draw(f, 200, 200, mouse._drawModeBitFlags);
            int x0 = W, y0 = H, x1 = 0, y1 = 0; for (int y = 150; y < 330; ++y) for (int x = 150; x < 330; ++x) if (o[(std::size_t)y * W + x] != none) { x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = std::max(y1, y + 1); }
            if (x1 > x0) { s.cursor = piece(1, o, x0, y0, x1 - x0, y1 - y0, none, false); s.cursor.x = 200 + mouse._hotspotX - x0; s.cursor.y = 200 + mouse._hotspotY - y0; s.label = true; }
        }
        uint64 x = 1469598103934665603ull; for (std::size_t i = 0; i < zWas.size(); i += 7) x = (x ^ zWas[i]) * 1099511628211ull; s.roomHash = x;
    }
    static void words() {                                       // subtitles, if the player has them
        if (!snap) return; auto &s = *snap; for (int y = 0; y < H; ++y) { const uint16 *a = (const uint16 *)vm->_surfaceFront.getBasePtr(0, y), *b = &front[(std::size_t)y * W]; if (memcmp(a, b, W * 2)) for (int x = 0; x < W; ++x) if (a[x] != b[x]) s.text[(std::size_t)y * W + x] = plain(a[x]); }
    }
};
} // namespace BladeRunner

namespace rds {
using Cap = BladeRunner::RdsBladeCapture; using Eng = BladeRunner::BladeRunnerEngine;
void bladeStart(void (*what)(BladeEvent)) { Cap::vm = nullptr; Cap::snap = nullptr; Cap::sceneNow = -1; Cap::near_ = nullptr; Cap::zWas.clear(); Cap::moved = Cap::last = 0; Cap::ready = Cap::on = false; Cap::tell = what; BladeRunner::g_rdsBladeHook = what ? Cap::hook : nullptr; BladeRunner::g_rdsSliceHook = what ? Cap::slice : nullptr; }
std::shared_ptr<RoomSnapshot> bladeTake() { return Cap::snap; }
bool bladeRuns() { return Cap::vm != nullptr; }
bool bladeCanSave() { return Cap::vm && Cap::vm->canSaveGameStateCurrently() && !Cap::vm->_dialogueMenu->isVisible() && !Cap::vm->_scores->isOpen() && !Cap::vm->_esper->isOpen(); }
bool bladeChooseAct(int a) { if (a != ActBox || !Cap::vm || !bladeCanSave()) return false; Cap::vm->_kia->openLastOpened(); return true; }
void bladeKey(int k) {
    auto *v = Cap::vm; if (!v || (k == 1 && !v->_vqaIsPlaying)) return; Common::Event e; e.type = Common::EVENT_CUSTOM_ENGINE_ACTION_START; e.customType = v->_vqaIsPlaying ? Eng::kMpActionCutsceneSkip : k == 2 ? Eng::kMpActionDialogueSkip : Eng::kMpActionToggleKiaOptions;
    v->handleCustomEventStart(e); if (!v->_vqaIsPlaying) { e.type = Common::EVENT_CUSTOM_ENGINE_ACTION_END; v->handleCustomEventStop(e); }
}
void bladeSave(int slot, const char *name) { if (Cap::vm) Cap::vm->saveGameState(slot, name); }
void bladePlace(int x, int y) { if (Cap::vm) { const auto p = Cap::vm->_mouse->getXYZ(x, y); Cap::vm->_playerActor->setAtXYZ(p, Cap::vm->_playerActor->getFacing(), true, false, false); } }
void bladeVars() { auto *v = Cap::vm; if (!v) return; printf("BLADE set %d scene %d chapter %d control %d speaking %d actors", v->_scene->getSetId(), v->_scene->getSceneId(), v->_chapters->currentResourceId(), v->playerHasControl(), v->_actorIsSpeaking); if (Cap::snap) for (std::size_t i = 0; i < Cap::snap->actors.size(); ++i) printf(" %d:%zu", Cap::snap->actors[i].id, Cap::snap->solids[i].v.size() / 15); { const uint16 *z = Cap::zWas.data(); if (Cap::zWas.empty()) return; long long a = 0; int lo = 65535, hi = 0, big = 0; for (int i = 0; i < 640 * 480; ++i) { a += z[i]; lo = std::min<int>(lo, z[i]); hi = std::max<int>(hi, z[i]); big += z[i] == 65535; } printf(" z %d..%d middle %lld, far %d,", lo, hi, a / 307200, big); } printf(" tilt %.1f dist %.0f zref %.0f shape %llu\n", Cap::tilt() * 57.3, Cap::dist(), Cap::zref, (unsigned long long)Cap::shape); fflush(stdout); }
void bladeJump(int scene) {
    auto *v = Cap::vm; if (!v) return; if (getenv("RDS_TALK")) v->_settings->setPlayerAgenda(BladeRunner::kPlayerAgendaUserChoice);      // tests: otherwise the game chooses the answers by itself
    int chapter = v->_settings->getChapter(), set = 0; const int now = chapter; if (!BladeRunner::rdsSceneSet(scene - 1, chapter, set)) return;
    if (chapter != now) v->_settings->setChapter(chapter); v->_settings->setNewSetAndScene(set, scene - 1);
}
}
