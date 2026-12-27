// SPDX-License-Identifier: GPL-3.0-or-later
// Adventure Game Studio: room picture, walk-behinds, walkable areas, characters, objects, text and the game's own windows.
//
// A room is a picture with a map of "walk-behind" areas. Each area has a baseline: whoever stands above that row is hidden by it. So the
// baseline is the row where the scenery stands. Walkable areas may carry a scale for characters at their top and at their bottom row.
// The pictures have true colours; the rest of the program works with 256. Every room gets a palette of its own that grows as new colours
// appear; when it is full the nearest colour is taken.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "common/scummsys.h"
#include "common/system.h"
#include "common/config-manager.h"
#include "engines/engine.h"
#include "ags/engine/ac/character.h"
#include "ags/engine/ac/character_extras.h"
#include "ags/engine/ac/draw.h"
#include "ags/engine/ac/event.h"
#include "ags/engine/ac/game_state.h"
#include "ags/engine/ac/global_gui.h"
#include "ags/engine/ac/object.h"
#include "ags/engine/ac/overlay.h"
#include "ags/engine/ac/room_object.h"
#include "ags/engine/ac/room_status.h"
#include "ags/engine/ac/screen_overlay.h"
#include "ags/engine/gfx/graphics_driver.h"
#include "ags/shared/ac/common.h"
#include "ags/shared/core/asset_manager.h"
#include "ags/shared/ac/game_setup_struct.h"
#include "ags/shared/ac/sprite_cache.h"
#include "ags/shared/game/room_struct.h"
#include "ags/shared/gfx/bitmap.h"
#include "ags/shared/gui/gui_main.h"
#include "ags/globals.h"
#include "capture_ags.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace AGS3 {
extern void (*g_rdsAgsHook)(); extern int g_rdsAgsWide;
using AGS::Shared::Bitmap;

static constexpr int kFirst = 1, kLast = 0xFC;      // colours; 0xFD: "nothing"
// --- colours
struct Colours {
    ::std::array<uint8_t, 768> pal{}; ::std::vector<int16_t> to; int used = 0, room = -999, missed = 0;
    void reset(int r) { pal.fill(0); to.assign(65536, -1); used = kFirst; room = r; missed = 0; }
    int nearest(int r, int g, int b, int &far_) const { int best = kFirst; far_ = 1 << 30; for (int i = kFirst; i < used; ++i) { const int x = pal[i * 3] - r, y = pal[i * 3 + 1] - g, z = pal[i * 3 + 2] - b, d = 3 * x * x + 4 * y * y + 2 * z * z; if (d < far_) { far_ = d; best = i; } } return best; }
    static int key(uint32 c) { return (c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x1F); }
    void put(int r, int g, int b) { if (used > kLast) return; uint8_t *p = &pal[used++ * 3]; p[0] = (uint8_t)r; p[1] = (uint8_t)g; p[2] = (uint8_t)b; }
    uint8_t index(uint32 c) {
        int16_t &t = to[key(c)]; if (t >= 0) return (uint8_t)t; const int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255; int d; const int n = nearest(r, g, b, d);
        if (d > 60 && used <= kLast) { t = (int16_t)used; put(r, g, b); } else { t = (int16_t)n; if (d > 1500) ++missed; } return (uint8_t)t;
    }
    // The room's picture first: up to 190 colours, split where they differ most. The rest is for people and things.
    void learn(const ::std::vector<uint32> &px) {
        ::std::vector<int> count(65536); for (uint32 c : px) ++count[key(c)];
        struct Dot { uint8_t c[3]; int n; }; ::std::vector<Dot> d; for (int k = 0; k < 65536; ++k) if (count[k]) d.push_back({{(uint8_t)((k >> 11) * 255 / 31), (uint8_t)((k >> 5 & 63) * 255 / 63), (uint8_t)((k & 31) * 255 / 31)}, count[k]});
        struct Box { int a, b; }; ::std::vector<Box> box{{0, (int)d.size()}};
        while ((int)box.size() < 190) {
            double worst = 0; int at = -1, ax = 0;
            for (int i = 0; i < (int)box.size(); ++i) { if (box[i].b - box[i].a < 2) continue; double n = 0, s[3] = {}, q[3] = {}; for (int k = box[i].a; k < box[i].b; ++k) { n += d[k].n; for (int c = 0; c < 3; ++c) { s[c] += (double)d[k].n * d[k].c[c]; q[c] += (double)d[k].n * d[k].c[c] * d[k].c[c]; } } for (int c = 0; c < 3; ++c) if (const double v = q[c] - s[c] * s[c] / n; v > worst) { worst = v; at = i; ax = c; } }
            if (at < 0) break; Box &o = box[at]; double n = 0, s = 0; for (int k = o.a; k < o.b; ++k) { n += d[k].n; s += (double)d[k].n * d[k].c[ax]; } const double mean = s / n;
            const int m = (int)(::std::partition(d.begin() + o.a, d.begin() + o.b, [&](const Dot &q) { return q.c[ax] <= mean; }) - d.begin()); if (m == o.a || m == o.b) break; const Box more{m, o.b}; o.b = m; box.push_back(more);
        }
        for (auto &o : box) { double n = 0, s[3] = {}; for (int k = o.a; k < o.b; ++k) { n += d[k].n; for (int c = 0; c < 3; ++c) s[c] += (double)d[k].n * d[k].c[c]; } if (n) put((int)(s[0] / n + .5), (int)(s[1] / n + .5), (int)(s[2] / n + .5)); }
        for (uint32 c : px) { int16_t &t = to[key(c)]; if (t < 0) { int far_; t = (int16_t)nearest(c >> 16 & 255, c >> 8 & 255, c & 255, far_); } }
    }
};

struct RdsAgsCapture {
    using Bytes = ::std::vector<uint8_t>;
    static constexpr int kGone = 0xFD, kObjects = 400, kOverlays = 700, kWindows = 850;      // numbers of what is no character
    inline static void (*tell)() = nullptr;
    inline static bool busy = false;
    static void hook() { if (busy) return; busy = true; if (tell) tell(); busy = false; }

    inline static Colours col;

    // One dot as 0xAARRGGBB; the colour that means "nothing" gives 0.
    static uint32 dot(const Bitmap &b, int x, int y, bool alpha) {
        const uint8_t *l = b.GetScanLine(y);
        switch (b.GetColorDepth()) {
        case 32: { const uint32 c = ((const uint32 *)l)[x]; if ((c & 0xFFFFFF) == 0xFF00FF) return 0; return alpha ? c : c | 0xFF000000u; }
        case 16: { const uint16 c = ((const uint16 *)l)[x]; if (c == 0xF81F) return 0; return 0xFF000000u | ((c >> 11) * 255 / 31) << 16 | ((c >> 5 & 63) * 255 / 63) << 8 | (c & 31) * 255 / 31; }
        case 8: { const uint8_t c = l[x]; if (!c) return 0; const auto &p = _G(palette)[c]; return 0xFF000000u | (uint32)(p.r * 255 / 63) << 16 | (uint32)(p.g * 255 / 63) << 8 | (uint32)(p.b * 255 / 63); }
        }
        return 0;
    }
    static uint32 solid(const Bitmap &b, int x, int y) { if (b.GetColorDepth() == 32) return ((const uint32 *)b.GetScanLine(y))[x] | 0xFF000000u; const uint32 c = dot(b, x, y, false); return c ? c : b.GetColorDepth() == 16 ? 0xFFFF00FFu : 0xFF000000u; }

    // Half-transparent dots become a veil (glass, fog, light), but not if they only smooth an edge: then they are there or not. w, h: stretched to this size.
    static bool sprite(rds::ActorSprite &a, const Bitmap *b, bool alpha, int see, int w = 0, int h = 0) {
        if (!b || b->GetWidth() < 1 || b->GetHeight() < 1) return false; const int bw = b->GetWidth(), bh = b->GetHeight(); a.bw = w > 0 ? w : bw; a.bh = h > 0 ? h : bh; a.pixels.assign((::std::size_t)a.bw * a.bh, 0); a.alpha.assign(a.pixels.size(), 0); a.veil = nullptr;
        static ::std::vector<uint32> px; px.resize(a.pixels.size()); long soft = 0, all = 0;
        for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) { const uint32 c = dot(*b, a.bw == bw ? x : x * bw / a.bw, a.bh == bh ? y : y * bh / a.bh, alpha), k = (c >> 24) * see / 255; px[(::std::size_t)y * a.bw + x] = k < 6 ? 0 : (c & 0xFFFFFF) | k << 24; }
        auto half = [&](int x, int y) { const uint32 k = px[(::std::size_t)y * a.bw + x] >> 24; return k && k < 236; };
        for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) if (px[(::std::size_t)y * a.bw + x]) { ++all; soft += half(x, y) && (!x || half(x - 1, y)) && (x == a.bw - 1 || half(x + 1, y)) && (!y || half(x, y - 1)) && (y == a.bh - 1 || half(x, y + 1)); }
        if (!all) return false; const bool veiled = soft > 12 && soft * 40 > all; bool any = veiled; ::std::vector<uint32> v; if (veiled) v.resize(px.size());
        for (::std::size_t i = 0; i < px.size(); ++i) { const uint32 c = px[i], k = c >> 24; if (k >= (veiled ? 236u : 110u)) { a.pixels[i] = col.index(c); a.alpha[i] = 255; any = true; } else if (veiled && k) v[i] = k << 24 | (c & 255) * k / 255 << 16 | (c >> 8 & 255) * k / 255 << 8 | (c >> 16 & 255) * k / 255; }
        if (veiled) a.veil = ::std::make_shared<const ::std::vector<uint32_t>>(v.begin(), v.end()); return any;
    }
    // The same veil as in the last frame stays the same object: nothing has to be sent to the graphics chip again.
    inline static ::std::vector<::std::pair<int, rds::Veil>> kept, keeping;
    static void keep(int id, rds::Veil &v) { if (!v) return; for (auto &k : kept) if (k.first == id && *k.second == *v) { v = k.second; break; } keeping.push_back({id, v}); }
    // Only what lies inside the room.
    static bool clip(rds::ActorSprite &a, int w, int h) {
        const int x0 = ::std::max(0, a.bx), y0 = ::std::max(0, a.by), x1 = ::std::min(w, a.bx + a.bw), y1 = ::std::min(h, a.by + a.bh); if (x0 >= x1 || y0 >= y1) return false; if (x0 == a.bx && y0 == a.by && x1 - x0 == a.bw && y1 - y0 == a.bh) return true;
        if (a.veil) { ::std::vector<uint32_t> v; v.reserve((::std::size_t)(x1 - x0) * (y1 - y0)); for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) v.push_back((*a.veil)[(::std::size_t)(y - a.by) * a.bw + x - a.bx]); a.veil = ::std::make_shared<const ::std::vector<uint32_t>>(::std::move(v)); }
        Bytes p, q; for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) { const ::std::size_t i = (::std::size_t)(y - a.by) * a.bw + x - a.bx; p.push_back(a.pixels[i]); q.push_back(a.alpha[i]); }
        a.bx = x0; a.by = y0; a.bw = x1 - x0; a.bh = y1 - y0; a.pixels = ::std::move(p); a.alpha = ::std::move(q); return true;
    }

    // A bar or a curtain of one single dark colour over the whole width: cinema bars, or the game fading out. 2: hides the whole room.
    static int curtain(const rds::ActorSprite &a, int left, int viewW, int h) {
        if (a.veil || a.bx > left || a.bx + a.bw < left + viewW || a.bh < 6) return 0; const uint8_t c = a.pixels[0], *p = &col.pal[c * 3]; if (p[0] + p[1] + p[2] > 60) return 0;
        for (::std::size_t i = 0; i < a.pixels.size(); ++i) if (a.alpha[i] != 255 || a.pixels[i] != c) return 0; return a.bh >= h * 9 / 10 ? 2 : 1;
    }

    // --- what stays while the room stays
    inline static int room = -999, frame = -1; inline static Bytes clean; inline static ::std::vector<rds::WalkBox> boxes; inline static ::std::vector<rds::RoomObject> spots; inline static uint64_t hash = 0;
    static int areaScale(int a, int y) {
        const auto &k = _GP(thisroom).WalkAreas[a]; if (k.ScalingNear == NOT_VECTOR_SCALED) return k.ScalingFar + 100;
        const int r = _GP(thisroom).MaskResolution, t = k.Top * r, b = k.Bottom * r; if (b <= t) return k.ScalingNear + 100; return k.ScalingFar + 100 + (k.ScalingNear - k.ScalingFar) * (::std::clamp(y, t, b) - t) / (b - t);
    }
    static void walk(int w, int h) {
        boxes.clear(); const Bitmap *m = _GP(thisroom).WalkAreaMask.get(); if (!m) return; const int r = ::std::max(1, _GP(thisroom).MaskResolution), step = ::std::max(8, w / 80); int most = 1;
        for (int x = 0; x < w; x += step) {
            const int X = ::std::min((x + step / 2) / r, m->GetWidth() - 1); int from = -1, is = 0;
            for (int y = 0; y <= m->GetHeight(); ++y) {
                int v = y < m->GetHeight() ? m->GetScanLine(y)[X] : 0; if (v >= MAX_WALK_AREAS) v = 0; if (v == is) continue;
                if (is && y - from >= 1) { rds::WalkBox b; const int a = from * r, e = ::std::min(h - 1, y * r - 1), q = ::std::min(w, x + step); b.ul = {x, a}; b.ur = {q, a}; b.lr = {q, e}; b.ll = {x, e}; const int s = areaScale(is, a), t = areaScale(is, e); b.scale = {s, s, t, t}; most = ::std::max({most, s, t}); boxes.push_back(b); }
                from = y; is = v;
            }
        }
        for (auto &b : boxes) for (int &k : b.scale) k = ::std::clamp(k * 250 / most, 1, 250);
    }
    static void hotspots(int w, int h) {
        spots.clear(); const Bitmap *m = _GP(thisroom).HotspotMask.get(); if (!m) return; const int r = ::std::max(1, _GP(thisroom).MaskResolution); struct R { int a = 99999, b = 99999, c = -1, d = -1; }; ::std::vector<R> q(MAX_ROOM_HOTSPOTS);
        for (int y = 0; y < m->GetHeight(); ++y) for (int x = 0; x < m->GetWidth(); ++x) if (const int v = m->GetScanLine(y)[x]; v > 0 && v < MAX_ROOM_HOTSPOTS) { auto &k = q[v]; k.a = ::std::min(k.a, x); k.b = ::std::min(k.b, y); k.c = ::std::max(k.c, x); k.d = ::std::max(k.d, y); }
        for (int i = 1; i < MAX_ROOM_HOTSPOTS; ++i) if (auto &k = q[i]; k.c >= 0) {
            rds::RoomObject o; o.id = 2000 + i; o.x = k.a * r; o.y = k.b * r; o.w = ::std::min(w, (k.c + 1) * r) - o.x; o.h = ::std::min(h, (k.d + 1) * r) - o.y; if (o.w < 1 || o.h < 1) continue; o.usable = true; o.area.resize((::std::size_t)o.w * o.h);
            for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x) o.area[(::std::size_t)y * o.w + x] = m->GetScanLine(::std::min((o.y + y) / r, m->GetHeight() - 1))[::std::min((o.x + x) / r, m->GetWidth() - 1)] == i; spots.push_back(::std::move(o));
        }
    }

    inline static bool checks = false;      // tools compare with the picture the engine made
    // Windows at the upper edge. Some the engine opens itself when the pointer comes there, some the game's own script: known by a rim that looks out
    // of the edge, by a hidden window up there with a place for the things carried, or once it has been seen.
    inline static ::std::vector<int> shown; inline static bool opens = false;
    static bool carries(const AGS::Shared::GUIMain &g) { for (int k = 0; k < g.GetControlCount(); ++k) if (g.GetControlType(k) == AGS::Shared::kGUIInvWindow) return true; return false; }      // shows the things the player has
    static rds::Pt topEdge() {
        rds::Pt r{-1, -1}; bool open = false; const int H = _GP(play).GetMainViewport().GetHeight(), W = _GP(play).GetMainViewport().GetWidth(); shown.resize(_GP(game).numgui);
        for (int i = 0; i < _GP(game).numgui; ++i) {
            auto &g = _GP(guis)[i]; const int end = g.IsDisplayed() && g.Y < H / 4 ? g.Y + g.Height : 0, was = shown[i]; shown[i] = end; const bool things = carries(g); if (g.PopupStyle != AGS::Shared::kGUIPopupMouseY && ((!g.IsClickable() && !things) || g.Height > H * 2 / 3 || g.Width < W / 8)) continue;
            const int mid = ::std::clamp(g.X + g.Width / 2, 0, W - 1); if (g.PopupStyle == AGS::Shared::kGUIPopupMouseY) { if (g.IsVisible()) { if (g.IsDisplayed()) open = true; else r = {mid, 0}; } continue; }
            if (end > was + H / 30 && _G(mousey) >= 0 && _G(mousey) <= H / 20) opens = true; if (g.Y < 0 && end > 0 && end < g.Height / 3) r = {mid, 0}; else if (end > H / 30) open = true;
            else if (!end && r.x < 0 && g.Y < H / 8 && g.Width >= W / 3 && things) r = {mid, 0};
        }
        if (r.x < 0 && opens) r = {W / 2, 0}; return open ? rds::Pt{-1, -1} : r;
    }
    static uint64_t sum(const Bitmap &b) { uint64_t k = 1469598103934665603ull; const int n = b.GetWidth() * b.GetBPP() / 4; for (int y = 0; y < b.GetHeight(); ++y) { const uint32 *l = (const uint32 *)b.GetScanLine(y); for (int x = 0; x < n; ++x) k = (k ^ l[x]) * 1099511628211ull; } return k; }
    inline static uint64_t painted = 0;

    static ::std::shared_ptr<rds::RoomSnapshot> take() { g_rdsAgsWide = 0; keeping.clear(); pretend(); auto s = see(); kept.swap(keeping); return s; }
    static ::std::shared_ptr<rds::RoomSnapshot> see() {
        const int at = _G(displayed_room); if (at < 0 || !_G(croom) || !_G(gfxDriver) || _GP(play).screen_is_faded_out || _GP(play).complete_overlay_on) return nullptr;
        auto &R = _GP(thisroom); const Bitmap *bg = R.BgFrames[_GP(play).bg_frame].Graphic.get(); const Bitmap *screen = _G(gfxDriver)->GetMemoryBackBuffer(); if (!bg || !screen) return nullptr;
        const int w = bg->GetWidth(), h = bg->GetHeight(); const auto view = _GP(play).GetRoomViewport(0); const auto cam = view ? view->GetCamera() : nullptr; if (!cam || !view->IsVisible()) return nullptr; const Rect vr = view->GetRect(), cr = cam->GetRect();
        if (cr.GetWidth() != vr.GetWidth() || cr.GetHeight() != vr.GetHeight() || h > cr.GetHeight() * 3 || w < 160 || h < 100) return nullptr;     // zoomed: flat for now
        auto out = ::std::make_shared<rds::RoomSnapshot>(); auto &s = *out; const ::std::size_t n = (::std::size_t)w * h;
        const bool fresh = room != at || clean.size() != n; const uint64_t paint = _GP(play).raw_modified[_GP(play).bg_frame] ? sum(*bg) : 0;      // the game may paint on its background
        if (fresh || frame != _GP(play).bg_frame || paint != painted) { painted = paint;
            ::std::vector<uint32> px(n); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) px[(::std::size_t)y * w + x] = solid(*bg, x, y);
            // Left over behind things: patches in the engine's colour for "nothing". Whoever leans would see them. Filled from their edges.
            auto gone = [](uint32 c) { return (c >> 16 & 255) >= 248 && (c >> 8 & 255) <= 8 && (c & 255) >= 248; }; ::std::vector<int> holes; for (int i = 0; i < (int)n; ++i) if (gone(px[i])) holes.push_back(i);
            if (holes.size() < n / 10) while (!holes.empty()) {
                ::std::vector<int> rest; ::std::vector<::std::pair<int, uint32>> done; for (int i : holes) { const int x = i % w, y = i / w; uint32 c = 0xFFFF00FF; for (int d : {-1, 1, -w, w}) { if ((d == -1 && !x) || (d == 1 && x == w - 1) || (d == -w && !y) || (d == w && y == h - 1)) continue; if (!gone(px[i + d])) { c = px[i + d]; break; } } if (gone(c)) rest.push_back(i); else done.push_back({i, c}); }
                if (done.empty()) break; for (auto &q : done) px[q.first] = q.second; holes.swap(rest);
            }
            if (fresh) { col.reset(at); col.learn(px); walk(w, h); hotspots(w, h); } clean.resize(n); for (::std::size_t i = 0; i < n; ++i) clean[i] = col.index(px[i]);
            if (fresh) { hash = 1469598103934665603ull; for (uint8_t c : clean) hash = (hash ^ c) * 1099511628211ull; } room = at; frame = _GP(play).bg_frame;
        }
        s.game = "ags-" + ::std::string(ConfMan.get("gameid").c_str()); s.room = at ? at : 1000; s.w = w; s.h = h; s.viewW = ::std::min(w, cr.GetWidth()); s.viewH = screen->GetHeight(); s.camLeft = ::std::clamp(cr.Left, 0, w - s.viewW); s.viewTop = vr.Top - cr.Top; s.windows = true; g_rdsAgsWide = w > cr.GetWidth() || h > cr.GetHeight() ? getenv("RDS_AGSTEST") ? 2 : 1 : 0; s.clean = s.picture = clean; s.boxes = boxes; s.roomHash = hash; s.pointer = true;

        // Walk-behinds: one mask for every row somebody can stand behind; each holds the nearer ones too.
        if (const Bitmap *m = R.WalkBehindMask.get(); m && m->GetWidth() >= w && m->GetHeight() >= h) {
            // Made anew only when the picture or the baselines change.
            static ::std::vector<int> had; static Bytes border; static ::std::vector<Bytes> masks; static ::std::vector<int> stand; ::std::vector<int> now{at, frame, (int)n, (int)(hash & 0x7FFFFFFF)}; for (int i = 1; i < MAX_WALK_BEHINDS; ++i) now.push_back(_G(croom)->walkbehind_base[i]);
            if (now != had) { had = now;
            bool on[MAX_WALK_BEHINDS] = {}; for (int y = 0; y < h; ++y) { const uint8_t *l = m->GetScanLine(y); for (int x = 0; x < w; ++x) if (l[x] && l[x] < MAX_WALK_BEHINDS) on[l[x]] = true; }
            struct Area { int n = 0, dark = 0, l = 99999, r = -1; } area[MAX_WALK_BEHINDS]; for (int y = 0; y < h; ++y) { const uint8_t *l = m->GetScanLine(y); for (int x = 0; x < w; ++x) if (const int k = l[x]; k && k < MAX_WALK_BEHINDS) { auto &q = area[k]; const uint8_t *c = &col.pal[clean[(::std::size_t)y * w + x] * 3]; ++q.n; q.dark += c[0] + c[1] + c[2] < 40; q.l = ::std::min(q.l, x); q.r = ::std::max(q.r, x); } }
            bool any = false; for (int i = 1; i < MAX_WALK_BEHINDS; ++i) { auto &q = area[i]; q.dark = q.n > 0 && q.dark >= q.n * 24 / 25 && q.r - q.l >= w * 9 / 10; any |= q.dark != 0; }
            if (any) { s.border.resize(n); for (int y = 0; y < h; ++y) { const uint8_t *l = m->GetScanLine(y); for (int x = 0; x < w; ++x) s.border[(::std::size_t)y * w + x] = l[x] && l[x] < MAX_WALK_BEHINDS && area[l[x]].dark; } }
            for (int i = 1; i < MAX_WALK_BEHINDS; ++i) if (on[i] && _G(croom)->walkbehind_base[i] > 0) s.maskStand.push_back(_G(croom)->walkbehind_base[i]);
            ::std::sort(s.maskStand.begin(), s.maskStand.end()); s.maskStand.erase(::std::unique(s.maskStand.begin(), s.maskStand.end()), s.maskStand.end());
            for (int row : s.maskStand) { Bytes k(n); for (int y = 0; y < h; ++y) { const uint8_t *l = m->GetScanLine(y); for (int x = 0; x < w; ++x) k[(::std::size_t)y * w + x] = l[x] && l[x] < MAX_WALK_BEHINDS && _G(croom)->walkbehind_base[l[x]] >= row; } s.masks.push_back(::std::move(k)); }
                    border = s.border; masks = s.masks; stand = s.maskStand; } else { s.border = border; s.masks = masks; s.maskStand = stand; }
        }
        auto behind = [&](rds::ActorSprite &a, int base, bool never) { a.layer = base; if (!never) for (::std::size_t k = 0; k < s.maskStand.size(); ++k) if (s.maskStand[k] > base) { a.zplane = (int)k + 1; break; } };
        for (int i = 0; i < (int)_G(croom)->numobj; ++i) {
            const RoomObject &o = _G(objs)[i]; if (o.on != 1 || o.transparent == 255 || o.x >= w || o.y < 1) continue; const auto &k = _G(objcache)[i]; if (!k.image) continue;
            rds::ActorSprite a; a.id = kObjects + i; a.costume = o.num; a.room = at; if (!sprite(a, k.image.get(), (_GP(game).SpriteInfos[o.num].Flags & SPF_ALPHACHANNEL) != 0, GfxDef(o.transparent))) continue;
            a.bx = data_to_game_coord(o.x); a.by = data_to_game_coord(o.y) - o.last_height; a.x = a.bx + a.bw / 2; a.y = a.by + a.bh; const int base = o.get_baseline(); behind(a, base, (o.flags & OBJF_NOWALKBEHINDS) != 0); if (base <= a.by + a.bh / 2) a.box = -1; if (!clip(a, w, h)) continue; const int bar = curtain(a, s.camLeft, s.viewW, h); if (bar == 2) return nullptr; keep(a.id, a.veil); if (!bar) s.actors.push_back(::std::move(a));
        }
        for (int i = 0; i < _GP(game).numcharacters; ++i) {
            const CharacterInfo &c = _GP(game).chars[i]; if (!c.on || c.room != at || c.transparency == 255) continue; const auto &k = _GP(charcache)[i]; const auto &e = _GP(charextra)[i]; if (!k.image || c.view < 0) continue; const int pic = _GP(views)[c.view].loops[c.loop].frames[c.frame].pic;
            rds::ActorSprite a; a.id = 1 + i; a.costume = pic; a.room = at; if (!sprite(a, k.image.get(), (_GP(game).SpriteInfos[pic].Flags & SPF_ALPHACHANNEL) != 0, GfxDef(c.transparency))) continue;
            a.bx = c.actx + c.pic_xoffs * e.zoom_offs / 100; a.by = c.acty + c.pic_yoffs * e.zoom_offs / 100; a.x = data_to_game_coord(c.x); a.y = data_to_game_coord(c.y); a.elevation = c.z; a.scaleX = a.scaleY = ::std::clamp((int)e.zoom * 255 / 100, 1, 255); behind(a, c.get_baseline(), (c.flags & CHF_NOWALKBEHINDS) != 0); if (!clip(a, w, h)) continue; const int bar = curtain(a, s.camLeft, s.viewW, h); if (bar == 2) return nullptr; keep(a.id, a.veil); if (!bar) s.actors.push_back(::std::move(a));
        }
        auto lay = [&](const ScreenOverlay &o, rds::ActorSprite &a) { a.id = kOverlays + o.type % 150; a.room = at; return sprite(a, const_cast<ScreenOverlay &>(o).GetImage(), o.HasAlphaChannel(), GfxDef(o.transparency), o.scaleWidth, o.scaleHeight); };
        for (const auto &o : get_overlays()) if (o.type >= 0 && o.IsRoomLayer() && o.transparency != 255) {      // pictures the script puts between the things of the room
            rds::ActorSprite a; if (!lay(o, a)) continue; const Point p = get_overlay_position(o); a.bx = p.X; a.by = p.Y; a.x = a.bx + a.bw / 2; a.y = a.by + a.bh; behind(a, o.zorder, false); if (o.zorder <= a.by + a.bh / 2) a.box = -1; if (!clip(a, w, h)) continue; const int bar = curtain(a, s.camLeft, s.viewW, h); if (bar == 2) return nullptr; keep(a.id, a.veil); if (!bar) s.actors.push_back(::std::move(a));
        }
        ::std::stable_sort(s.actors.begin(), s.actors.end(), [](auto &a, auto &b) { return a.layer < b.layer; });

        // The picture as the player sees it, with everything over the room.
        s.text.assign((::std::size_t)s.viewW * h, kGone); if (checks) s.native.assign(s.text.size(), 0); if (checks) for (int y = 0; y < h; ++y) for (int x = 0; x < s.viewW; ++x) if (const int X = x + vr.Left, Y = y + s.viewTop; X < screen->GetWidth() && Y >= 0 && Y < screen->GetHeight()) s.native[(::std::size_t)y * s.viewW + x] = col.index(solid(*screen, X, Y));
        auto front = [&](rds::ActorSprite &a, int x, int y) { a.bx = x - vr.Left + s.camLeft; a.by = y - s.viewTop; a.x = a.bx + a.bw / 2; a.y = a.by + a.bh; a.layer = 1 << 30; if (clip(a, w, h)) { keep(a.id, a.veil); s.actors.push_back(::std::move(a)); } };      // light and fog in front of everything
        for (const auto &o : get_overlays()) {      // speech and messages
            if (o.type < 0 || o.IsRoomLayer() || o.transparency == 255) continue; rds::ActorSprite a; if (!lay(o, a)) continue; const Point p = get_overlay_position(o); if (o.bgSpeechForChar >= 0) s.talker = 1 + o.bgSpeechForChar;
            if (a.veil && o.bgSpeechForChar < 0) { front(a, p.X, p.Y); continue; }
            for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) { const int X = x + p.X - vr.Left, Y = y + p.Y - s.viewTop; if (X < 0 || Y < 0 || X >= s.viewW || Y >= h) continue; const ::std::size_t i = (::std::size_t)y * a.bw + x; if (a.alpha[i]) s.text[(::std::size_t)Y * s.viewW + X] = a.pixels[i]; else if (a.veil && (*a.veil)[i] >> 24 >= 100) { const uint32 v = (*a.veil)[i], k = v >> 24; s.text[(::std::size_t)Y * s.viewW + X] = col.index((v & 255) * 255 / k << 16 | (v >> 8 & 255) * 255 / k << 8 | (v >> 16 & 255) * 255 / k); } }
        }
        for (int i = 0; i < _GP(game).numgui; ++i) {      // the game's own windows
            auto &g = _GP(guis)[i]; if (!g.IsDisplayed() || g.Transparency == 255) continue; const Bitmap *b = i < (int)_GP(guibg).size() ? _GP(guibg)[i].Bmp.get() : nullptr; if (!b) continue;
            rds::ActorSprite a; if (!sprite(a, b, g.HasAlphaChannel(), GfxDef(g.Transparency))) continue; a.id = kWindows + i % 150; if (a.veil && !g.IsClickable() && a.bw * a.bh > s.viewW * s.viewH / 4) { front(a, g.X, g.Y); continue; }
            keep(a.id, a.veil); rds::UiPiece p; p.veil = a.veil; p.idle = !g.IsClickable() && !carries(g); p.id = 3000 + i; p.x = g.X; p.y = g.Y; p.w = a.bw; p.h = a.bh; p.pixels = ::std::move(a.pixels); p.alpha = ::std::move(a.alpha); s.ui.push_back(::std::move(p));
        }
        s.top = topEdge(); if (rds::agsButtons && s.top.x >= 0 && IsInterfaceEnabled()) s.bar.push_back(bag());
        s.objects = spots; s.objects.erase(::std::remove_if(s.objects.begin(), s.objects.end(), [](auto &o) { return !_G(croom)->hotspot[o.id - 2000].Enabled; }), s.objects.end());
        if (const Bitmap *b = _G(mousecurs)[0]; b && !_GP(play).mouse_cursor_hidden) {      // the pointer
            rds::ActorSprite c; if (sprite(c, b, _G(alpha_blend_cursor) != 0, 255)) { for (auto &v : c.alpha) if (v) v = 255; s.cursor.x = _G(hotx); s.cursor.y = _G(hoty); s.cursor.w = c.bw; s.cursor.h = c.bh; s.cursor.pixels = ::std::move(c.pixels); s.cursor.alpha = ::std::move(c.alpha); s.label = true; }
        }
        // What the pointer is on: a window hides it, then people and things from the front, then the marked places of the room.
        const int px = _G(mousex) - vr.Left + s.camLeft, py = _G(mousey) - s.viewTop; bool over = !IsInterfaceEnabled() || px < 0 || py < 0 || px >= w || py >= h; for (auto &p : s.ui) over |= !p.idle && _G(mousex) >= p.x && _G(mousey) >= p.y && _G(mousex) < p.x + p.w && _G(mousey) < p.y + p.h;
        for (::std::size_t i = s.actors.size(); i-- > 0 && !over;) {
            const auto &a = s.actors[i]; if (px < a.bx || py < a.by || px >= a.bx + a.bw || py >= a.by + a.bh || a.id >= kOverlays || !(a.alpha[(::std::size_t)(py - a.by) * a.bw + px - a.bx] || (a.veil && (*a.veil)[(::std::size_t)(py - a.by) * a.bw + px - a.bx])) || (a.zplane && s.masks[a.zplane - 1][(::std::size_t)py * w + px])) continue;
            if (a.id >= kObjects ? (_G(objs)[a.id - kObjects].flags & OBJF_NOINTERACT) != 0 : a.id == 1 + _GP(game).playercharacter || (_GP(game).chars[a.id - 1].flags & CHF_NOINTERACT) != 0) continue; s.onActor = a.id; over = true;
        }
        for (auto &o : s.objects) if (!over && px >= o.x && py >= o.y && px < o.x + o.w && py < o.y + o.h && o.area[(::std::size_t)(py - o.y) * o.w + px - o.x]) { s.onObject = o.id; over = true; }
        s.ego = 1 + _GP(game).playercharacter; s.inputOn = IsInterfaceEnabled() != 0; s.skippable = _GP(play).in_cutscene != 0; s.palette = col.pal; return out;
    }
    // A bag, for the button.
    static rds::UiPiece bag() {
        static const char *art[] = {"....######....", "...##....##...", "...#......#...", ".############.", "##oooooooooo##", "#oooooooooooo#", "#oooooooooooo#", "#ooooo##ooooo#", "######oo######", "#ooooo##ooooo#", "#oooooooooooo#", "#oooooooooooo#", "##oooooooooo##", ".############."}; const uint8_t line = col.index(0x40280C), fill = col.index(0xD8A048); const int k = ::std::max(1, _GP(play).GetMainViewport().GetWidth() / 320);
        rds::UiPiece p; p.id = rds::ActBox; p.w = p.h = 14 * k; for (int y = 0; y < p.h; ++y) for (int x = 0; x < p.w; ++x) { const char c = art[y / k][x / k]; p.pixels.push_back(c == '#' ? line : fill); p.alpha.push_back(c == '.' ? 0 : 255); } return p;
    }
    static int at() { return _G(displayed_room); }
    static int GfxDef(int t) { return t <= 0 ? 255 : t >= 255 ? 0 : 255 - t; }
    // Tools: what this room needs from the engine. Soft: dots that are neither there nor not.
    static int soft(const Bitmap *b, bool alpha) { if (!b || !alpha || b->GetColorDepth() != 32) return 0; long n = 0, all = 0; for (int y = 0; y < b->GetHeight(); y += 2) for (int x = 0; x < b->GetWidth(); x += 2) { const int k = (int)(dot(*b, x, y, true) >> 24); all += k > 4; n += k > 4 && k < 240; } return all ? (int)(n * 100 / all) : 0; }
    // Tools: what the free games do not have. "tall": the view is lower than the room; "top": window n opens at the upper edge.
    static void pretend() {
        static const char *what = getenv("RDS_AGSTEST"); if (!what || _G(displayed_room) < 0) return;
        if (!strncmp(what, "tall", 4)) { auto v = _GP(play).GetRoomViewport(0); auto c = v ? v->GetCamera() : nullptr; if (c && v->GetRect().GetHeight() > 180) { const int W = v->GetRect().GetWidth() * 5 / 8, H = v->GetRect().GetHeight() * 5 / 8; v->SetRect(RectWH(0, 0, W, H)); c->SetSize(Size(W, H)); } if (c) c->Release(); }
        if (!strncmp(what, "top", 3)) { const int n = atoi(what + 3); if (n < _GP(game).numgui && _GP(guis)[n].PopupStyle != AGS::Shared::kGUIPopupMouseY) { auto &g = _GP(guis)[n]; g.PopupStyle = AGS::Shared::kGUIPopupMouseY; g.PopupAtMouseY = 8; g.Y = 0; g.SetVisible(true); g.SetConceal(true); } }
    }
    static void needs() {
        if (!_G(croom)) return; const Bitmap *bg = _GP(thisroom).BgFrames[_GP(play).bg_frame].Graphic.get(); const auto view = _GP(play).GetRoomViewport(0); const auto cam = view ? view->GetCamera() : nullptr; if (!bg || !cam) return; const Rect v = view->GetRect(), c = cam->GetRect();
        printf("NEED room %d %dx%d view %d,%d %dx%d camera %d,%d %dx%d views %d painted %d depth %d\n", _G(displayed_room), bg->GetWidth(), bg->GetHeight(), v.Left, v.Top, v.GetWidth(), v.GetHeight(), c.Left, c.Top, c.GetWidth(), c.GetHeight(), _GP(play).GetRoomViewportCount(), _GP(play).raw_modified[_GP(play).bg_frame], bg->GetColorDepth());
        for (int i = 0; i < (int)_G(croom)->numobj; ++i) { const RoomObject &o = _G(objs)[i]; const auto &k = _G(objcache)[i]; if (o.on != 1 || !k.image) continue; const int q = soft(k.image.get(), (_GP(game).SpriteInfos[o.num].Flags & SPF_ALPHACHANNEL) != 0); if (q > 25 || o.transparent) printf("NEED  object %d %dx%d at %d,%d base %d soft %d%% transparent %d\n", i, k.image->GetWidth(), k.image->GetHeight(), o.x, o.y, o.get_baseline(), q, o.transparent); }
        for (int i = 0; i < _GP(game).numcharacters; ++i) { const CharacterInfo &o = _GP(game).chars[i]; const auto &k = _GP(charcache)[i]; if (!o.on || o.room != _G(displayed_room) || !k.image || o.view < 0) continue; const int q = soft(k.image.get(), (_GP(game).SpriteInfos[_GP(views)[o.view].loops[o.loop].frames[o.frame].pic].Flags & SPF_ALPHACHANNEL) != 0); if (q > 25 || o.transparency) printf("NEED  character %d %dx%d soft %d%% transparent %d\n", i, k.image->GetWidth(), k.image->GetHeight(), q, o.transparency); }
        for (const auto &o : get_overlays()) if (o.type >= 0) { const Bitmap *b = const_cast<ScreenOverlay &>(o).GetImage(); if (b) { const Point p = get_overlay_position(o); printf("NEED  overlay %d room %d at %d,%d %dx%d z %d speech %d soft %d%% transparent %d\n", o.type, o.IsRoomLayer(), p.X, p.Y, b->GetWidth(), b->GetHeight(), o.zorder, o.bgSpeechForChar, soft(b, o.HasAlphaChannel()), o.transparency); } }
        for (int i = 0; i < _GP(game).numgui; ++i) { auto &g = _GP(guis)[i]; if (!g.IsVisible()) { int inv = 0; for (int k = 0; k < g.GetControlCount(); ++k) inv += g.GetControlType(k) == AGS::Shared::kGUIInvWindow; printf("NEED  hidden window %d %s at %d,%d %dx%d style %d y %d clicks %d controls %d things %d\n", i, g.Name.GetCStr(), g.X, g.Y, g.Width, g.Height, g.PopupStyle, g.PopupAtMouseY, g.IsClickable(), g.GetControlCount(), inv); continue; } const Bitmap *b = i < (int)_GP(guibg).size() ? _GP(guibg)[i].Bmp.get() : nullptr; printf("NEED  window %d at %d,%d %dx%d shown %d style %d y %d clicks %d soft %d%% transparent %d\n", i, g.X, g.Y, g.Width, g.Height, g.IsDisplayed(), g.PopupStyle, g.PopupAtMouseY, g.IsClickable(), soft(b, g.HasAlphaChannel()), g.Transparency); }
        fflush(stdout);
    }
    static void vars() { needs();
        printf("AGS room %d colours %d far off %d boxes %d behinds", _G(displayed_room), col.used, col.missed, (int)boxes.size()); if (_G(croom)) for (int i = 1; i < MAX_WALK_BEHINDS; ++i) if (_G(croom)->walkbehind_base[i]) printf(" %d:%d", i, _G(croom)->walkbehind_base[i]);
        printf("\n  areas"); for (int i = 1; i < MAX_WALK_AREAS; ++i) { const auto &k = _GP(thisroom).WalkAreas[i]; if (k.Bottom) printf(" %d: rows %d..%d scale %d..%d", i, k.Top, k.Bottom, k.ScalingFar, k.ScalingNear); } printf("\n  rooms"); for (int i = 0; i < 1000; ++i) if (_GP(AssetMgr)->DoesAssetExist(AGS::Shared::String::FromFormat("room%d.crm", i))) printf(" %d", i); printf("\n"); fflush(stdout);
    }
};
} // namespace AGS3

namespace rds {
using Cap = AGS3::RdsAgsCapture; bool agsButtons = false;
void agsStart(void (*what)()) { Cap::tell = what; Cap::room = -999; Cap::frame = -1; Cap::shown.clear(); Cap::opens = false; Cap::kept.clear(); AGS3::g_rdsAgsWide = 0; AGS3::g_rdsAgsHook = what ? Cap::hook : nullptr; }
::std::shared_ptr<RoomSnapshot> agsCapture(bool checks) { Cap::checks = checks; return Cap::take(); }
// Asked for again until the room is there: a game that is just starting, or entering another room, forgets it.
static int g_want = -1, g_since = 0;
void agsJump(int room) { g_want = room == 1000 ? 0 : room; g_since = 0; }
bool agsWaits() { if (g_want < 0) return false; if (Cap::at() == g_want) { g_want = -1; return false; } if (g_since++ % 40 == 0) AGS3::setevent(EV_NEWROOM, g_want); return true; }
bool agsRuns() { return g_engine && Common::String(ConfMan.get("engineid")) == "ags"; }
void agsVars() { Cap::vars(); }
void agsSave(int slot) { if (g_engine) g_engine->saveGameState(slot, "rds"); }
}
