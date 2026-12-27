// SPDX-License-Identifier: GPL-3.0-or-later
// Wintermute Engine: scenes made of layers, scenery cut out by the makers, regions to walk in, people, text and the game's own windows.
//
// A scene is a list of layers, a layer a list of nodes drawn one after the other: pictures ("entities") and regions. At each open region the engine
// draws the people who stand in it. So a picture that comes after a region stands in front of everybody there, and the lower end of that region is
// about the row where it stands. Everything the engine draws passes one place; small hooks tell who is drawing. We put the pictures together
// ourselves, the whole scene at once and not only the part on screen:
//   what comes before the first region = the empty room; pictures after it = things cut out of it, one plane for each region;
//   what moves or is half-transparent = a sprite of its own; layers before the main one, where that has holes = the far background.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "common/scummsys.h"
#include "common/system.h"
#include "common/config-manager.h"
#include "engines/engine.h"
#include "engines/wintermute/ad/ad_actor.h"
#include "engines/wintermute/ad/ad_entity.h"
#include "engines/wintermute/ad/ad_game.h"
#include "engines/wintermute/ad/ad_item.h"
#include "engines/wintermute/ad/ad_layer.h"
#include "engines/wintermute/ad/ad_region.h"
#include "engines/wintermute/ad/ad_response_box.h"
#include "engines/wintermute/ad/ad_inventory_box.h"
#include "engines/wintermute/ad/ad_scale_level.h"
#include "engines/wintermute/ad/ad_scene.h"
#include "engines/wintermute/ad/ad_scene_node.h"
#include "engines/wintermute/ad/ad_sentence.h"
#include "engines/wintermute/base/base_engine.h"
#include "engines/wintermute/base/base_file_manager.h"
#include "engines/wintermute/base/base_frame.h"
#include "engines/wintermute/base/base_point.h"
#include "engines/wintermute/base/base_sprite.h"
#include "engines/wintermute/base/scriptables/script.h"
#include "engines/wintermute/base/gfx/base_renderer.h"
#include "engines/wintermute/base/gfx/osystem/base_render_osystem.h"
#include "engines/wintermute/base/gfx/osystem/base_surface_osystem.h"
#include "engines/wintermute/ui/ui_window.h"
#include "engines/wintermute/video/video_theora_player.h"
#include "graphics/surface.h"
#include "graphics/transform_struct.h"
#include "capture_wme.h"
#include "true_colours.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>

namespace Wintermute {
extern bool g_rdsWmeWide;

struct RdsWmeCapture {
    using Dots = ::std::vector<uint32_t>; using Bytes = ::std::vector<uint8_t>;      // Dots: 0xAARRGGBB, colours multiplied by A
    static constexpr int kGone = 0xFD, kScenery = 2000, kWindows = 3000;
    struct Pic { int w = 0, h = 0; bool full = true; Dots px; };
    using PicP = ::std::shared_ptr<const Pic>;
    struct Draw { PicP pic; int x = 0, y = 0; bool operator==(const Draw &o) const { return pic == o.pic && x == o.x && y == o.y; } };
    struct Item { int what; void *who; int number, layer, offX, offY; ::std::vector<Draw> d; };

    inline static void (*tell)() = nullptr; inline static bool busy = false, drawing = false;
    inline static ::std::vector<Item> items, done; inline static int layer = -1; inline static float dark[4] = {1, 0, 0, 0}, darkDone[4] = {1, 0, 0, 0};      // dark: what is left of the picture, and the colour laid over it
    inline static const Graphics::Surface *screen = nullptr;
    inline static BaseGame *game() { return BaseEngine::instance().getGameRef(); }

    // --- what the engine draws
    struct Key { const void *owner; int v[14]; bool operator<(const Key &o) const { return owner != o.owner ? owner < o.owner : memcmp(v, o.v, sizeof v) < 0; } };
    struct Kept { PicP pic; int used; }; inline static ::std::map<Key, Kept> pics; inline static int clock_ = 0;
    static void gone(BaseSurfaceOSystem *s) { Key k{s, {}}; ::std::fill(::std::begin(k.v), ::std::end(k.v), INT_MIN); for (auto i = pics.lower_bound(Key{s, {}}); i != pics.begin();) { --i; if (i->first.owner != s) break; i = pics.erase(i); } for (auto i = pics.lower_bound(Key{s, {}}); i != pics.end() && i->first.owner == s;) i = pics.erase(i); }

    static PicP cut(const Graphics::Surface &surf, const Common::Rect &src, const Common::Rect &dst, const Graphics::TransformStruct &t, bool opaque) {
        auto p = ::std::make_shared<Pic>(); Common::Rect r = src; r.clip(Common::Rect(surf.w, surf.h)); if (r.isEmpty() || dst.isEmpty()) return p;
        Graphics::Surface view = const_cast<Graphics::Surface &>(surf).getSubArea(r), *made = nullptr; const int nx = ::std::max(1, (int)t._numTimesX), ny = ::std::max(1, (int)t._numTimesY); const bool even = true;      // people who are drawn larger or smaller: the colours between the dots evened out
        if (t._angle != Graphics::kDefaultAngle) made = view.rotoscale(t, even); else if ((dst.width() != src.width() || dst.height() != src.height()) && nx * ny == 1) made = view.scale(dst.width(), dst.height(), even);
        const Graphics::Surface &q = made ? *made : view; p->w = q.w * nx; p->h = q.h * ny; p->px.resize((::std::size_t)p->w * p->h); const auto f = q.format; const uint32 m = t._rgbaMod; const int mr = m >> 24 & 255, mg = m >> 16 & 255, mb = m >> 8 & 255, ma = m & 255;      // MS_ARGB
        const bool fx = t._flip & 1, fy = t._flip & 2, add = t._blendMode == Graphics::BLEND_ADDITIVE, sub = t._blendMode == Graphics::BLEND_SUBTRACTIVE;
        for (int y = 0; y < p->h; ++y) {
            const uint32 *l = (const uint32 *)q.getBasePtr(0, fy ? q.h - 1 - y % q.h : y % q.h); uint32_t *o = &p->px[(::std::size_t)y * p->w];
            for (int x = 0; x < p->w; ++x) {
                uint8 a, cr, cg, cb; f.colorToARGB(l[fx ? q.w - 1 - x % q.w : x % q.w], a, cr, cg, cb); int k = opaque ? 255 : a, R = cr, G = cg, B = cb; if (m != 0xFFFFFFFF) { k = k * ma / 255; R = R * mr / 255; G = G * mg / 255; B = B * mb / 255; }
                if (add) { const int s = ::std::max({R, G, B}); if (!s) k = 0; else { R = R * 255 / s; G = G * 255 / s; B = B * 255 / s; k = k * s / 255; } } else if (sub) { k = k * (R + G + B) / 765; R = G = B = 0; }      // light and shadow, near enough
                if (k != 255) p->full = false; o[x] = (uint32_t)k << 24 | (uint32_t)(R * k / 255) << 16 | (uint32_t)(G * k / 255) << 8 | (uint32_t)(B * k / 255);
            }
        }
        if (made) { made->free(); delete made; } return p;
    }
    static void onTag(int what, void *who, int number) {
        if (what == kRdsScene) { items.clear(); layer = -1; dark[0] = 1; dark[1] = dark[2] = dark[3] = 0; drawing = true; }
        if (what == kRdsVideo) { items.clear(); drawing = false; }
        if (what == kRdsLayer) layer = number; if (!drawing) return;
        const BaseGame *g = game(); items.push_back({what, who, number, what <= kRdsObject && what >= kRdsScene ? layer : -1, g ? (int)g->_offsetX : 0, g ? (int)g->_offsetY : 0, {}});
    }
    static void onDraw(BaseSurfaceOSystem *owner, const Graphics::Surface *surf, const Common::Rect &src, const Common::Rect &dst, const Graphics::TransformStruct &t) {
        if (!drawing || items.empty()) return;
        if (!owner || !surf) { const uint32 m = t._rgbaMod; const float a = (m & 255) / 255.f; if (dst.width() < game()->_renderer->getWidth() * 3 / 4) return; dark[0] *= 1 - a; const float c[3] = {(float)(m >> 24 & 255), (float)(m >> 16 & 255), (float)(m >> 8 & 255)}; for (int i = 0; i < 3; ++i) dark[i + 1] = dark[i + 1] * (1 - a) + c[i] * a; return; }      // the whole view fading
        const Key k{owner, {src.left, src.top, src.right, src.bottom, dst.width(), dst.height(), t._angle, t._flip, (int)t._rgbaMod, (int)t._blendMode, t._zoom.x, t._zoom.y, t._numTimesX, t._numTimesY}}; auto &p = pics[k];
        if (!p.pic) p.pic = cut(*surf, src, dst, t, t._alphaDisable || (!t._angle && owner->getAlphaType() == Graphics::ALPHA_OPAQUE)); p.used = clock_; if (p.pic->w) items.back().d.push_back({p.pic, dst.left, dst.top});
    }
    static void onFrame(const Graphics::Surface *s) {
        if (busy) return; busy = true; screen = s; done.swap(items); items.clear(); ::std::copy(dark, dark + 4, darkDone); const bool was = drawing; drawing = false; if (!was) done.clear();
        if (++clock_ % 64 == 0) for (auto i = pics.begin(); i != pics.end();) if (clock_ - i->second.used > 240) i = pics.erase(i); else ++i;
        if (tell) tell(); busy = false;
    }

    // --- putting pictures together
    struct Sheet { int w = 0, h = 0; Dots px; void clear(int W, int H) { w = W; h = H; px.assign((::std::size_t)W * H, 0); } };
    static uint32_t over(uint32_t d, uint32_t s) { const uint32_t k = 255 - (s >> 24); if (!k) return s; if (k == 255) return d; const uint32_t a = ((d & 0xFF00FF) * k + 0x800080) >> 8 & 0xFF00FF, b = ((d >> 8 & 0xFF00FF) * k + 0x800080) & 0xFF00FF00; return s + (a | b); }
    static void lay(Sheet &o, const Draw &d, int dx, int dy, int fromW = 0) {      // fromW: a far layer of this width, stretched to that of the room
        const Pic &p = *d.pic; if (fromW > 0 && fromW != o.w) { const int x0 = d.x + dx; for (int x = ::std::max(0, x0 * o.w / fromW); x < o.w; ++x) { const int X = x * fromW / o.w - x0; if (X < 0) continue; if (X >= p.w) break; for (int y = ::std::max(0, -d.y - dy); y < p.h && y + d.y + dy < o.h; ++y) { auto &q = o.px[(::std::size_t)(y + d.y + dy) * o.w + x]; q = over(q, p.px[(::std::size_t)y * p.w + X]); } } return; }
        const int X = d.x + dx, Y = d.y + dy, a = ::std::max(0, -X), b = ::std::min(p.w, o.w - X); for (int y = ::std::max(0, -Y); y < p.h && y + Y < o.h; ++y) { uint32_t *q = &o.px[(::std::size_t)(y + Y) * o.w + X]; const uint32_t *s = &p.px[(::std::size_t)y * p.w]; for (int x = a; x < b; ++x) q[x] = over(q[x], s[x]); }
    }
    static uint32_t plain(uint32_t c) { const uint32_t k = c >> 24; if (!k || k == 255) return c; auto f = [&](int s) { return ::std::min<uint32_t>(255, (c >> s & 255) * 255 / k) << s; }; return k << 24 | f(16) | f(8) | f(0); }      // colours no longer multiplied

    inline static rds::Colours col; inline static rds::VeilStore veils;
    // One thing of several pictures as one sprite. Made anew only when something about it changes.
    struct Made { ::std::vector<Draw> d; int x = 0, y = 0, colours = 0, used = 0; bool any = false; rds::ActorSprite a; }; inline static ::std::map<void *, Made> made; inline static int colours = 0;
    static bool sprite(rds::ActorSprite &a, const Item &i) {
        if (i.d.empty()) return false; int x0 = 1 << 30, y0 = x0, x1 = -x0, y1 = -x0; for (auto &d : i.d) { x0 = ::std::min(x0, d.x); y0 = ::std::min(y0, d.y); x1 = ::std::max(x1, d.x + d.pic->w); y1 = ::std::max(y1, d.y + d.pic->h); } if (x1 - x0 > 8000 || y1 - y0 > 8000) return false;
        auto rel = i.d; for (auto &d : rel) { d.x -= x0; d.y -= y0; } Made &m = made[i.who]; m.used = clock_;
        if (m.d != rel || m.colours != colours) { m.d = rel; m.colours = colours; Sheet s; s.clear(x1 - x0, y1 - y0); for (auto &d : rel) lay(s, d, 0, 0); for (auto &c : s.px) c = plain(c) >> 24 < 6 ? 0 : plain(c); m.a = {}; m.a.bw = s.w; m.a.bh = s.h; m.any = rds::cutSprite(m.a, s.px, col, true); }
        if (!m.any) return false; a.bw = m.a.bw; a.bh = m.a.bh; a.pixels = m.a.pixels; a.alpha = m.a.alpha; a.rich = m.a.rich; a.veil = m.a.veil; a.bx = x0; a.by = y0; return true;
    }

    // --- the scene
    struct Look { ::std::vector<Draw> d; int changes = 0, since = 0; bool moves = false; }; inline static ::std::map<void *, Look> looks;      // a picture that keeps changing is no part of the room any more
    static bool moves(const Item &i) {
        Look &l = looks[i.who]; auto d = i.d; for (auto &q : d) { q.x += i.offX; q.y += i.offY; } const auto *e = (const AdEntity *)i.who;
        if (!l.since) { l.since = clock_; l.moves = (e->_currentSprite && e->_currentSprite->_frames.getSize() > 1) || e->_theora || e->_partEmitter; } else if (d != l.d && ++l.changes >= 3) l.moves = true; l.d = ::std::move(d); return l.moves;
    }
    struct Static {
        ::std::vector<Draw> sign; ::std::vector<int> marks; int w, h; uint64_t hash; Bytes clean, picture, known, far_, farPicture; ::std::vector<Bytes> masks; ::std::vector<int> stand;
        rds::Rich richClean, richPicture, richFar; ::std::vector<rds::ActorSprite> soft;      // soft: the blurred parts of the planes, .layer = which
        ::std::vector<rds::WalkBox> boxes; ::std::vector<rds::RoomObject> spots;
    }; inline static Static st{}; inline static ::std::string sceneFile; inline static void *sceneWas = nullptr;
    inline static bool checks = false;

    static int number(const char *file) { uint32 k = 2166136261u; for (const char *c = file; c && *c; ++c) { const char l = *c == '/' ? '\\' : (char)tolower((unsigned char)*c); k = (k ^ (uint8)l) * 16777619u; } return 1000 + (int)(k % 89000); }
    static bool open(AdScene *sc, int x, int y) { return sc->_mainLayer && !sc->isBlockedAt(x, y, false, nullptr, true); }
    static void walk(AdScene *sc, int w, int h) {
        st.boxes.clear(); if (!sc->_mainLayer) return; const int step = ::std::max(8, w / 80), row = ::std::max(2, h / 150); float most = 1; ::std::vector<::std::array<float, 4>> z;
        for (int x = 0; x < w; x += step) { int from = -1; for (int y = 0; y <= h; y += row) {
            const bool on = y < h && open(sc, x + step / 2, y); if (on) { if (from < 0) from = y; continue; } if (from >= 0 && y - from >= row) {
                rds::WalkBox b; const int q = ::std::min(w, x + step), e = ::std::min(h - 1, y - 1); b.ul = {x, from}; b.ur = {q, from}; b.lr = {q, e}; b.ll = {x, e}; const float s = sc->getZoomAt(x + step / 2, from), t = sc->getZoomAt(x + step / 2, e - row / 2); z.push_back({s, s, t, t}); most = ::std::max({most, s, t}); st.boxes.push_back(b); } from = -1; } }
        for (::std::size_t i = 0; i < z.size(); ++i) for (int k = 0; k < 4; ++k) st.boxes[i].scale[k] = ::std::clamp((int)(z[i][k] * 250 / most), 1, 250);
    }
    static bool named(BaseObject *o) { return o->_registrable && o->_caption[0] && *o->_caption[0]; }

    static void build(AdScene *sc, const ::std::vector<const Item *> &fix, int w, int h, int mainLayer, bool fresh, int at) {
        const ::std::size_t n = (::std::size_t)w * h; Sheet far_, base; far_.clear(w, h); base.clear(w, h); int region = 0, stand = 0; bool main = false, before = true; struct Plane { int stand; Sheet s; }; ::std::vector<Plane> planes; ::std::vector<const Item *> late;
        auto reach = [&](AdRegion *r) { Common::Rect32 q; int e = 0; for (int i = 0; i < r->_points.getSize(); ++i) e = ::std::max(e, (int)r->_points[i]->y); return ::std::clamp(e, 0, h); };
        for (auto *i : fix) {
            if (i->what == kRdsRegion) { ++region; if (i->who) stand = ::std::max(stand, reach((AdRegion *)i->who)); else stand = h; before = false; continue; }
            AdLayer *l = sc->_layers[i->layer]; if (i->layer == mainLayer) main = true; else if (main) { before = false; stand = h + 1; } int bottom = 0; for (auto &d : i->d) bottom = ::std::max(bottom, d.y + i->offY + d.pic->h);
            if (i->layer < mainLayer) { for (auto &d : i->d) lay(far_, d, i->offX, i->offY, sc->_paralaxScrolling ? l->_width : 0); continue; }
            if (before) { for (auto &d : i->d) lay(base, d, i->offX, i->offY); continue; }
            const int own = ::std::max(stand, ::std::min(bottom, h)); if (planes.empty() || (own > planes.back().stand + h / 40 && planes.size() < 14)) { planes.push_back({planes.empty() ? own : ::std::max(own, planes.back().stand + 1), {}}); planes.back().s.clear(w, h); }
            for (auto &d : i->d) lay(planes.back().s, d, i->offX, i->offY, sc->_paralaxScrolling && i->layer > mainLayer ? l->_width : 0);
        }
        // The far background: where the main layer has holes. If that is nearly everywhere, the first layers are the room itself.
        long holes = 0, all = 0; for (::std::size_t i = 0; i < n; ++i) { holes += base.px[i] >> 24 < 110; all += far_.px[i] >> 24 > 110; } const bool sky = all > (long)n / 50 && holes > (long)n / 200 && holes < (long)n * 3 / 5;
        ::std::vector<uint32_t> clean(n), pic; for (::std::size_t i = 0; i < n; ++i) clean[i] = over(over(0xFF000000u, far_.px[i]), base.px[i]) | 0xFF000000u;
        // A picture laid one or two dots beside its place leaves a black rim.
        { auto bare = [&](int x, int y) { const ::std::size_t i = (::std::size_t)y * w + x; return !(base.px[i] >> 24) && !(far_.px[i] >> 24); }; const int m = 6; for (int side = 0; side < 2; ++side) {
            int gap = 0; while (gap < m) { bool all_ = true; for (int y = 0; y < h && all_; ++y) all_ = bare(side ? w - 1 - gap : gap, y); if (!all_) break; ++gap; } if (gap < m) for (int k = 0; k < gap; ++k) for (int y = 0; y < h; ++y) clean[(::std::size_t)y * w + (side ? w - 1 - k : k)] = clean[(::std::size_t)y * w + (side ? w - 1 - gap : gap)];
            gap = 0; while (gap < m) { bool all_ = true; for (int x = 0; x < w && all_; ++x) all_ = bare(x, side ? h - 1 - gap : gap); if (!all_) break; ++gap; } if (gap < m) for (int k = 0; k < gap; ++k) ::std::copy_n(&clean[(::std::size_t)(side ? h - 1 - gap : gap) * w], w, &clean[(::std::size_t)(side ? h - 1 - k : k) * w]); } }
        pic = clean;
        // Blurred things (too near for the camera) have half-transparent parts: those hang in the air as a veil, or their outline would stay on the wall.
        if (fresh) { auto all_ = clean; for (auto &p : planes) for (::std::size_t i = 0; i < n; ++i) if (p.s.px[i]) all_[i] = over(all_[i], p.s.px[i]) | 0xFF000000u; col.reset(at); col.learn(all_); } st.soft.clear(); ::std::vector<Bytes> solid;
        for (auto &p : planes) {
            int x0 = w, y0 = h, x1 = 0, y1 = 0; for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (p.s.px[(::std::size_t)y * w + x] >> 24 > 5) { x0 = ::std::min(x0, x); x1 = ::std::max(x1, x + 1); y0 = ::std::min(y0, y); y1 = ::std::max(y1, y + 1); } Bytes on(n);
            if (x1 > x0) {
                // Each piece is either solid, with its edge there or not, or blurred: then all of it is a veil.
                Bytes blur(n); for (const auto &c : pieces(p.s, w, h, 6)) { long k = 0, thin = 0; for (int i : c) thin += p.s.px[i] >> 24 < 200; auto half = [&](int i) { const uint32_t v = p.s.px[i] >> 24; return v < 236; }; for (int i : c) k += half(i) && (i % w == 0 || half(i - 1)) && (i % w == w - 1 || half(i + 1)) && (i < w || half(i - w)) && (i + w >= (int)n || half(i + w)); if ((k > 12 && k * 8 > (long)c.size()) || (c.size() > 400 && thin * 5 > (long)c.size() * 2)) for (int i : c) blur[i] = 1; }
                for (::std::size_t i = 0; i < n; ++i) if (!blur[i] && p.s.px[i] >> 24 >= 110) { on[i] = 1; pic[i] = over(pic[i], p.s.px[i]) | 0xFF000000u; }
                rds::ActorSprite a; a.bx = x0; a.by = y0; a.bw = x1 - x0; a.bh = y1 - y0; ::std::vector<uint32_t> px; for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) { const uint32_t c = p.s.px[(::std::size_t)y * w + x]; px.push_back(blur[(::std::size_t)y * w + x] ? c : 0); }
                if (::std::any_of(px.begin(), px.end(), [](uint32_t c) { return c != 0; })) { for (auto &c : px) c = (c & 0xFF00FF00) | (c >> 16 & 255) | (c & 255) << 16; a.veil = ::std::make_shared<const ::std::vector<uint32_t>>(::std::move(px)); a.pixels.assign(a.veil->size(), 0); a.alpha = a.pixels;  a.layer = (int)solid.size() + 1; a.id = 860 + a.layer; a.room = at; a.x = x0 + a.bw / 2; a.y = p.stand; st.soft.push_back(::std::move(a)); } }
            solid.push_back(::std::move(on));
        } ++colours; auto flat = [&](const ::std::vector<uint32_t> &v, Bytes &o) { o.resize(n); for (::std::size_t i = 0; i < n; ++i) o[i] = col.index(v[i]); };
        flat(clean, st.clean); flat(pic, st.picture); st.far_.clear(); st.farPicture.clear(); st.masks.clear(); st.stand.clear(); st.richFar = nullptr; st.richClean = rich(clean, w); st.richPicture = rich(pic, w); st.known.assign(n, 0);
        for (::std::size_t i = 0; i < n; ++i) st.known[i] = base.px[i] >> 24 > 200 || (far_.px[i] >> 24 > 200);
        // Some makers leave the thing in the picture of the room and only draw it again in front of the people. Behind it there is nothing then.
        for (auto &p : planes) for (const auto &c : pieces(p.s, w, h)) { long same = 0; for (int i : c) { const uint32_t a = clean[i], b = p.s.px[i]; const int d = abs((int)(a >> 16 & 255) - (int)(b >> 16 & 255)) + abs((int)(a >> 8 & 255) - (int)(b >> 8 & 255)) + abs((int)(a & 255) - (int)(b & 255)); same += d < 50; } if (same * 10 > (long)c.size() * 7) for (int i : c) st.known[i] = 0; }
        for (::std::size_t k = 0; k < planes.size(); ++k) { Bytes m(n); for (::std::size_t j = k; j < planes.size(); ++j) for (::std::size_t i = 0; i < n; ++i) m[i] |= solid[j][i]; st.masks.push_back(::std::move(m)); st.stand.push_back(planes[k].stand); }
        if (sky) { st.far_.assign(n, 0); st.farPicture.assign(n, 0); for (::std::size_t i = 0; i < n; ++i) if (far_.px[i] >> 24 >= 110) { const bool hole = base.px[i] >> 24 < 110; st.far_[i] = hole ? (!st.masks.empty() && st.masks[0][i]) ? 2 : 1 : 2; st.farPicture[i] = col.index(far_.px[i] | 0xFF000000u); } st.richFar = rich(far_.px, w); }
        st.w = w; st.h = h; if (fresh) { st.hash = 1469598103934665603ull; for (uint8_t c : st.clean) st.hash = (st.hash ^ c) * 1099511628211ull; }
    }
    // 5:6:5, with the dots spread so that soft gradients get no steps.
    static rds::Rich rich(const ::std::vector<uint32_t> &v, int w) {
        static const int grid[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5}; auto o = ::std::make_shared<::std::vector<uint16_t>>(v.size());
        for (::std::size_t i = 0; i < v.size(); ++i) { const int k = grid[(i / w & 3) * 4 + (i % w & 3)] * 2 + 1; const uint32_t c = v[i]; auto f = [&](int s, int m) { return ((int)(c >> s & 255) * m * 32 + 255 * k) / (255 * 32); }; (*o)[i] = (uint16_t)(f(16, 31) << 11 | f(8, 63) << 5 | f(0, 31)); } return o;
    }
    static ::std::vector<::std::vector<int>> pieces(const Sheet &s, int w, int h, uint32_t least = 110) {
        ::std::vector<::std::vector<int>> r; Bytes seen(s.px.size()); ::std::vector<int> todo; for (int i = 0; i < (int)s.px.size(); ++i) { if (seen[i] || s.px[i] >> 24 < least) continue; ::std::vector<int> c; todo.push_back(i); seen[i] = 1; while (!todo.empty()) { const int k = todo.back(); todo.pop_back(); c.push_back(k); const int x = k % w, y = k / w; auto go = [&](int j) { if (!seen[j] && s.px[j] >> 24 >= least) { seen[j] = 1; todo.push_back(j); } }; if (x) go(k - 1); if (x + 1 < w) go(k + 1); if (y) go(k - w); if (y + 1 < h) go(k + w); } r.push_back(::std::move(c)); } return r;
    }

    // Places and things that answer to the pointer, with their exact shape.
    static void spots(AdScene *sc, int w, int h) {
        st.spots.clear(); for (int j = 0; j < sc->_layers.getSize(); ++j) { AdLayer *l = sc->_layers[j]; if (!l->_active) continue; for (int k = 0; k < l->_nodes.getSize(); ++k) {
            AdSceneNode *q = l->_nodes[k]; if (q->_type != OBJECT_ENTITY || !q->_entity->_active || !named(q->_entity)) continue; AdEntity *e = q->_entity; rds::RoomObject o; o.id = kScenery + (j * 200 + k) % 990; o.usable = true;
            if (e->_region) { int a = 1 << 30, b = a, c = -1, d = -1; for (int i = 0; i < e->_region->_points.getSize(); ++i) { const auto *p = e->_region->_points[i]; a = ::std::min(a, (int)p->x); b = ::std::min(b, (int)p->y); c = ::std::max(c, (int)p->x); d = ::std::max(d, (int)p->y); } a = ::std::max(a, 0); b = ::std::max(b, 0); c = ::std::min(c, w - 1); d = ::std::min(d, h - 1); if (c <= a || d <= b) continue; o.x = a; o.y = b; o.w = c - a + 1; o.h = d - b + 1; o.area.resize((::std::size_t)o.w * o.h); for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x) o.area[(::std::size_t)y * o.w + x] = e->_region->pointInRegion(a + x, b + y); }
            else { const Item *i = nullptr; for (auto &v : done) if (v.what == kRdsEntity && v.who == e) i = &v; if (!i || i->d.empty()) continue; int x0 = 1 << 30, y0 = x0, x1 = -x0, y1 = -x0; for (auto &d : i->d) { x0 = ::std::min(x0, d.x); y0 = ::std::min(y0, d.y); x1 = ::std::max(x1, d.x + d.pic->w); y1 = ::std::max(y1, d.y + d.pic->h); } x0 = ::std::max(0, x0 + i->offX); y0 = ::std::max(0, y0 + i->offY); x1 = ::std::min(w, x1 + i->offX); y1 = ::std::min(h, y1 + i->offY); if (x1 <= x0 || y1 <= y0) continue;
                o.x = x0; o.y = y0; o.w = x1 - x0; o.h = y1 - y0; o.area.assign((::std::size_t)o.w * o.h, 0); for (auto &d : i->d) for (int y = 0; y < d.pic->h; ++y) for (int x = 0; x < d.pic->w; ++x) { const int X = x + d.x + i->offX - x0, Y = y + d.y + i->offY - y0; if (X >= 0 && Y >= 0 && X < o.w && Y < o.h && d.pic->px[(::std::size_t)y * d.pic->w + x] >> 24 > 40) o.area[(::std::size_t)Y * o.w + X] = 1; } }
            st.spots.push_back(::std::move(o)); } }
    }
    inline static float spent = 0; inline static ::std::map<void *, int> ids;
    static int idOf(void *p) { auto &i = ids[p]; if (!i) i = (int)ids.size(); return i; }

    static ::std::shared_ptr<rds::RoomSnapshot> take(bool c) { checks = c; veils.begin(); const auto t0 = ::std::chrono::steady_clock::now(); auto s = see(); const float ms = ::std::chrono::duration<float, ::std::milli>(::std::chrono::steady_clock::now() - t0).count(); spent += (ms - spent) * .02f; if (getenv("RDS_TIMES") && clock_ % 240 == 0) printf("WME time %.2f ms a frame\n", spent); veils.end(); g_rdsWmeWide = s && (s->w > s->viewW || s->h > s->viewH); for (auto i = made.begin(); i != made.end();) if (clock_ - i->second.used > 300) i = made.erase(i); else ++i; return s; }
    static ::std::shared_ptr<rds::RoomSnapshot> see() {
        AdGame *g = (AdGame *)game(); AdScene *sc = g ? g->_scene : nullptr; if (!sc || done.empty() || !sc->_filename) return nullptr;
        int mainLayer = -1; for (int i = 0; i < sc->_layers.getSize(); ++i) if (sc->_layers[i] == sc->_mainLayer) mainLayer = i; if (mainLayer < 0 || sc->_width < 160 || sc->_height < 100 || (long)sc->_width * sc->_height > 12000000) return nullptr;
        const int W = g->_renderer->getWidth(), H = g->_renderer->getHeight(), w = sc->_width, h = sc->_height; int32 vx, vy, vw, vh; sc->getViewportOffset(&vx, &vy); sc->getViewportSize(&vw, &vh); if (vw < W / 2 || vh < H / 3) return nullptr;
        const int at = number(sc->_filename); const bool fresh = sceneFile != sc->_filename || sceneWas != sc || st.w != w || st.h != h; if (fresh) { sceneFile = sc->_filename; sceneWas = sc; looks.clear(); st = Static{}; ids.clear(); }

        // Sorted into what stays and what moves.
        ::std::vector<const Item *> fix; struct Free { const Item *i; int place, stand; }; ::std::vector<Free> loose; ::std::vector<int> marks{w, h, mainLayer}; ::std::vector<Draw> sign; int stand = 0; bool passed = false; const Item *close = nullptr; (void)close;
        auto reach = [&](AdRegion *r) { int e = 0; for (int i = 0; i < r->_points.getSize(); ++i) e = ::std::max(e, (int)r->_points[i]->y); return ::std::clamp(e, 0, h); };
        for (auto &i : done) {
            if (i.what == kRdsRegion) { fix.push_back(&i); marks.push_back(-1); passed = true; stand = i.who ? ::std::max(stand, reach((AdRegion *)i.who)) : h; marks.push_back(stand); continue; }
            if (i.what == kRdsObject) { loose.push_back({&i, (int)fix.size(), 0}); continue; } if (i.what != kRdsEntity || i.d.empty() || sc->_layers[i.layer]->_closeUp) continue;
            if (moves(i)) { loose.push_back({&i, (int)fix.size(), i.layer > mainLayer ? h : i.layer < mainLayer || !passed ? -1 : stand}); continue; }
            fix.push_back(&i); marks.push_back(i.layer); for (auto &d : i.d) sign.push_back({d.pic, sc->_paralaxScrolling && i.layer != mainLayer ? 0 : d.x + i.offX, d.y + i.offY});
        }
        if (fix.empty() && loose.empty()) return nullptr; if (fresh || sign != st.sign || marks != st.marks) { build(sc, fix, w, h, mainLayer, fresh, at); st.sign = sign; st.marks = marks; } if (fresh) walk(sc, w, h); if (fresh || clock_ % 15 == 0) spots(sc, w, h);
        int offX = sc->getOffsetLeft() - vx, offY = sc->getOffsetTop() - vy;

        auto out = ::std::make_shared<rds::RoomSnapshot>(); auto &s = *out; s.game = "wme-" + ::std::string(ConfMan.get("gameid").c_str()); s.room = at; s.w = w; s.h = h; s.viewW = ::std::min(w, (int)vw); s.viewH = H; s.camLeft = ::std::clamp(sc->getOffsetLeft(), 0, w - s.viewW); s.viewTop = -offY; s.windows = true; s.pointer = true; s.roomHash = st.hash;
        s.clean = st.clean; s.picture = st.picture; s.known = st.known; s.masks = st.masks; s.maskStand = st.stand; s.boxes = st.boxes; s.objects = st.spots; s.far_ = st.far_; s.farPicture = st.farPicture; s.richClean = st.richClean; s.richPicture = st.richPicture; s.richFar = st.richFar;
        // Which planes come after a thing: the first one whose pictures are drawn later.
        ::std::vector<int> plane(fix.size() + 1, 0); { int p = 0, z = 0, top = 0; bool before = true, main = false; for (::std::size_t k = 0; k < fix.size(); ++k) { plane[k] = p + 1; const Item &i = *fix[k]; if (i.what == kRdsRegion) { z = i.who ? ::std::max(z, reach((AdRegion *)i.who)) : h; before = false; continue; } if (i.layer == mainLayer) main = true; else if (main) { before = false; z = h + 1; } if (i.layer < mainLayer || before) continue; int b = 0; for (auto &d : i.d) b = ::std::max(b, d.y + i.offY + d.pic->h); const int own = ::std::max(z, ::std::min(b, h)); if (!p || (own > top + h / 40 && p < 14)) { ++p; top = p == 1 ? own : ::std::max(own, top + 1); } } plane[fix.size()] = p + 1; }
        int order = 0; ::std::size_t softs = 0; auto soften = [&](int upTo) { for (; softs < st.soft.size() && st.soft[softs].layer < upTo; ++softs) { auto a = st.soft[softs]; if (a.layer < (int)st.masks.size()) a.zplane = a.layer + 1; a.layer = ++order; veils.keep(a.id, a.veil); s.actors.push_back(::std::move(a)); } };
        for (auto &l : loose) {
            soften(l.place < (int)plane.size() ? plane[l.place] : 0);
            const Item &i = *l.i; rds::ActorSprite a; if (!sprite(a, i)) continue; a.bx += i.offX; a.by += i.offY; a.room = at; a.layer = ++order; const int p = l.place < (int)plane.size() ? plane[l.place] : 0; if (p >= 1 && p <= (int)st.masks.size()) a.zplane = p;
            if (i.what == kRdsObject) { auto *o = (AdObject *)i.who; a.id = 1 + idOf(o) % 390; a.x = o->_posX; a.y = o->_posY; const float z = sc->getZoomAt(o->_posX, o->_posY); a.scaleX = a.scaleY = ::std::clamp((int)(z * 2.55f), 1, 255); if (o->_state == STATE_TALKING) s.talker = a.id; if (o == g->_mainObject) s.ego = a.id; if (o == g->_activeObject && named(o)) s.onActor = a.id; a.y = ::std::clamp(a.y, a.by + a.bh / 2, a.by + a.bh + h / 8); }
            else { a.id = 400 + idOf(i.who) % 440; a.x = a.bx + a.bw / 2; a.y = l.stand < 0 ? a.by + a.bh : ::std::max(l.stand, a.by + a.bh); if (l.stand < 0) a.box = -1; if (i.who == g->_activeObject && named((BaseObject *)i.who)) s.onActor = a.id; }
            if (!rds::clipSprite(a, w, h)) continue; veils.keep(a.id, a.veil); s.actors.push_back(::std::move(a));
        }

        soften(1 << 30);

        // Over the room: windows, text, the pointer.
        s.text.assign((::std::size_t)s.viewW * h, kGone); int nr = 0; for (auto &i : done) {
            if (i.what == kRdsTalk) for (auto &d : i.d) for (int y = 0; y < d.pic->h; ++y) for (int x = 0; x < d.pic->w; ++x) { const uint32_t c = d.pic->px[(::std::size_t)y * d.pic->w + x]; const int X = x + d.x - vx, Y = y + d.y + offY; if (c >> 24 >= 100 && X >= 0 && Y >= 0 && X < s.viewW && Y < h) s.text[(::std::size_t)Y * s.viewW + X] = col.index(plain(c)); }
            const bool closeUp = i.what == kRdsEntity && sc->_layers[i.layer]->_closeUp; if ((i.what != kRdsWindow && !closeUp) || i.d.empty()) continue; rds::ActorSprite a; if (!sprite(a, i)) continue; a.id = kWindows + nr++; if (!rds::clipSprite(a, W, H)) continue; veils.keep(a.id, a.veil);
            rds::UiPiece p; p.id = a.id; p.x = a.bx; p.y = a.by; p.w = a.bw; p.h = a.bh; p.veil = a.veil; p.pixels = ::std::move(a.pixels); p.alpha = ::std::move(a.alpha); p.rich = ::std::move(a.rich); if (i.what == kRdsWindow && i.who != g->_inventoryBox && i.who != g->_responseBox) p.idle = ((UIWindow *)i.who)->_disable; s.ui.push_back(::std::move(p));
        }
        for (auto &i : done) if (i.what == kRdsCursor && !i.d.empty()) { rds::ActorSprite c; if (sprite(c, i)) { if (c.veil) for (::std::size_t k = 0; k < c.alpha.size(); ++k) if (const uint32_t v = (*c.veil)[k]; v >> 24 > 110) { const uint32_t q = v >> 24; c.pixels[k] = col.index((v & 255) * 255 / q << 16 | (v >> 8 & 255) * 255 / q << 8 | (v >> 16 & 255) * 255 / q); c.alpha[k] = 255; } s.cursor.x = g->_mousePos.x - c.bx; s.cursor.y = g->_mousePos.y - c.by; s.cursor.w = c.bw; s.cursor.h = c.bh; s.cursor.pixels = ::std::move(c.pixels); s.cursor.alpha = ::std::move(c.alpha); s.label = !g->_selectedItem; } }
        if (g->_activeObject && !s.onActor) for (int j = 0; j < sc->_layers.getSize(); ++j) for (int k = 0; k < sc->_layers[j]->_nodes.getSize(); ++k) if (auto *q = sc->_layers[j]->_nodes[k]; q->_type == OBJECT_ENTITY && q->_entity == g->_activeObject && named(q->_entity)) s.onObject = kScenery + (j * 200 + k) % 990;
        s.inputOn = g->_interactive && g->_state != GAME_FROZEN; s.skippable = !g->_interactive && darkDone[0] > .99f;
        if (checks && screen) { s.native.assign(s.text.size(), 0); s.nativeTrue.assign(s.text.size(), 0xFF000000u); for (int y = 0; y < h; ++y) for (int x = 0; x < s.viewW; ++x) if (const int X = x + vx, Y = y - offY; X < screen->w && Y >= 0 && Y < screen->h) { uint8 r, gr, b; screen->format.colorToRGB(screen->getPixel(X, Y), r, gr, b); s.native[(::std::size_t)y * s.viewW + x] = col.index((uint32)r << 16 | gr << 8 | b); s.nativeTrue[(::std::size_t)y * s.viewW + x] = 0xFF000000u | r | gr << 8 | b << 16; } }
        s.palette = col.pal; s.fade = {darkDone[0], darkDone[1] / 255, darkDone[2] / 255, darkDone[3] / 255}; if (darkDone[0] < .996f) for (int i = 0; i < 768; ++i) s.palette[i] = (uint8_t)::std::clamp(s.palette[i] * darkDone[0] + darkDone[1 + i % 3], 0.f, 255.f); return out;
    }

    static ::std::vector<::std::string> scenes() { ::std::vector<::std::string> r; Common::ArchiveMemberList l; BaseFileManager::getEngineInstance()->listMatchingPackageMembers(l, "*.scene"); for (auto &m : l) r.push_back(m->getPathInArchive().toString('\\').c_str()); ::std::sort(r.begin(), r.end()); r.erase(::std::unique(r.begin(), r.end()), r.end()); return r; }
    static void vars() {
        AdGame *g = (AdGame *)game(); if (!g) return; AdScene *sc = g->_scene; for (auto &f : scenes()) printf("WME scene %d %s\n", number(f.c_str()), f.c_str());
        if (sc && sc->_filename) { int32 vx, vy, vw, vh; sc->getViewportOffset(&vx, &vy); sc->getViewportSize(&vw, &vh); printf("WME now %d %s %dx%d parallax %d view %d,%d %dx%d offset %d,%d colours %d far off %d boxes %d planes", number(sc->_filename), sc->_filename, (int)sc->_width, (int)sc->_height, sc->_paralaxScrolling, (int)vx, (int)vy, (int)vw, (int)vh, sc->getOffsetLeft(), sc->getOffsetTop(), col.used, col.missed, (int)st.boxes.size()); for (int r : st.stand) printf(" %d", r); printf(" control %d state %d %d fade %.2f sky %d scales", g->_interactive, (int)g->_state, (int)g->_stateEx, darkDone[0], !st.far_.empty()); for (int i = 0; i < sc->_scaleLevels.getSize(); ++i) printf(" %d:%.0f", (int)sc->_scaleLevels[i]->_posY, sc->_scaleLevels[i]->_scale); printf("\n"); }
        for (auto &i : done) { static const char *t[] = {"other", "scene", "layer", "entity", "region", "object", "window", "talk", "cursor", "fade", "video"}; const char *n = ""; bool mv = false; if (i.what == kRdsEntity || i.what == kRdsObject || i.what == kRdsRegion || i.what == kRdsWindow) { auto *o = (BaseObject *)i.who; if (o) n = o->_name ? o->_name : ""; if (i.what == kRdsEntity) mv = looks[i.who].moves; } if (i.what == kRdsLayer) { auto *l = (AdLayer *)i.who; printf("WME  layer %d %dx%d main %d close %d\n", i.number, (int)l->_width, (int)l->_height, l->_main, l->_closeUp); continue; } printf("WME  %s %s%s", t[i.what], n, mv ? " (moves)" : ""); if (i.what == kRdsEntity || i.what == kRdsObject) { auto *o = (BaseObject *)i.who; printf(" caption '%s' reg %d item %d", o->_caption[0] ? o->_caption[0] : "", o->_registrable, i.what == kRdsEntity && ((AdEntity *)o)->_region != nullptr); for (const char *e : {"LeftClick", "RightClick", "LeftRelease", "MouseEntry", "Use", "LookAt", "Talk", "Take"}) if (o->canHandleEvent(e)) printf(" %s", e); for (int k = 0; k < o->_scripts.getSize(); ++k) printf(" <%s>", o->_scripts[k]->_filename); } for (auto &d : i.d) printf(" [%d,%d %dx%d%s]", d.x + i.offX, d.y + i.offY, d.pic->w, d.pic->h, d.pic->full ? "" : " holes"); printf("\n"); }
        fflush(stdout);
    }
};
} // namespace Wintermute

namespace rds {
using WCap = Wintermute::RdsWmeCapture;
void wmeStart(void (*what)()) {
    WCap::tell = what; WCap::pics.clear(); WCap::made.clear(); WCap::items.clear(); WCap::done.clear(); WCap::looks.clear(); WCap::st = WCap::Static{}; WCap::sceneFile.clear(); WCap::sceneWas = nullptr; WCap::veils = {}; WCap::ids.clear(); WCap::drawing = false; Wintermute::g_rdsWmeWide = false;
    Wintermute::g_rdsWmeTag = what ? WCap::onTag : nullptr; Wintermute::g_rdsWmeDraw = what ? WCap::onDraw : nullptr; Wintermute::g_rdsWmeGone = what ? WCap::gone : nullptr; Wintermute::g_rdsWmeFrame = what ? WCap::onFrame : nullptr;
}
::std::shared_ptr<RoomSnapshot> wmeCapture(bool checks) { return WCap::take(checks); }
bool wmeRuns() { return g_engine && Common::String(ConfMan.get("engineid")) == "wintermute"; }
// Asked for again until the scene is there: a game that is just starting forgets it.
static int g_want = 0, g_since = 0;
void wmeJump(int room) { g_want = room; g_since = 0; }
bool wmeWaits() {
    if (!g_want) return false; auto *g = (Wintermute::AdGame *)WCap::game(); if (!g || !g->_scene) return true; if (g->_scene->_filename && WCap::number(g->_scene->_filename) == g_want) { g_want = 0; return false; }
    if (g->_theoraPlayer && g->_theoraPlayer->isPlaying()) g->_theoraPlayer->stop();
    if (g_since++ % 60 == 0) for (auto &f : WCap::scenes()) if (WCap::number(f.c_str()) == g_want) { g->scheduleChangeScene(f.c_str(), false); return true; } return true;
}
void wmeVars() { WCap::vars(); }
void wmeSave(int slot) { if (g_engine) g_engine->saveGameState(slot, "rds"); }
}
