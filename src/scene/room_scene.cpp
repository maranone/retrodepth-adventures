// SPDX-License-Identifier: GPL-3.0-or-later
#include "room_scene.h"
#include "scene/adjust.h"
#include "deep_scene.h"
#include "fill.h"
#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <thread>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <queue>

namespace rds {
bool fillAtOnce = false;
std::atomic<bool> noFrame{false}, movieCards{false}; std::atomic<bool> smoothEdges{false}; std::atomic<bool> flatCards{[] { const char *e = std::getenv("RDS_THINGS"); return e && std::string(e) == "flat"; }()};
struct FillJob { std::size_t key = 0; int w = 0, h = 0; std::vector<std::uint8_t> picture, cut, palette; bool started = false; std::atomic<bool> done{false}; std::shared_ptr<const std::vector<int>> map; };
namespace {

constexpr float kMaxT = 6.0f, kSkyT = 20.0f, kActorRound = 9, kSwell = .5f;   // kSwell: 1 = half circles, less = flatter

} // namespace
float deep(float t) {
    static const float k = [] { const char *e = std::getenv("RDS_ROOM_DEPTH"); const float v = e ? (float)std::atof(e) / 100 : 1; return v >= .2f && v <= 1 ? v : 1.f; }();
    return k == 1 || t >= kSkyT ? t : 1 / (1 + (1 / t - 1) * k);
}
namespace {
Vtx at(const Perspective &p, float col, float row, float t, float u, float v, float shade = 1) {
    // home eye + t * (picture point - home eye)
    float d[3]; p.ray(col, row, d); t = deep(t);
    return {p.eyeX + t * d[0], -p.horizon + t * d[1], p.dist + t * d[2], u, v, shade};
}
void quad(std::vector<Vtx> &o, const Vtx &a, const Vtx &b, const Vtx &c, const Vtx &d) {
    o.insert(o.end(), {a, b, c, a, c, d});
}

// Brightness of an object's sides: one sun at the upper right, so the left side and the underside lie
// in shadow, and every side gets darker towards the back.
constexpr float kLeft = .28f, kRight = .50f, kTop = .44f, kUnder = .32f, kFade = .62f;

float backT(const RoomScene &o, float x, float y);
void closeHoles(std::vector<std::uint8_t> &on, int w, int h);

int colourGap(const RoomSnapshot &s, int i, int j) {
    const std::uint8_t *p = &s.palette[s.picture[i] * 3], *q = &s.palette[s.picture[j] * 3];
    return std::abs(p[0] - q[0]) + std::abs(p[1] - q[1]) + std::abs(p[2] - q[2]);
}

// Rounded front of a cut-out: height in pixels at every pixel corner, 0 at the outline, at most `radius`. Laplace's equation with a
// constant load gives half circles across limbs and trunks, half balls on heads, and hardly anything on ropes.
// Where the thing goes on beyond the cut (end of the picture, or a cut through one colour in `art`) it does not curve down.
std::vector<float> swell(const std::vector<std::uint8_t> &on, int w, int h, int x0, int y0, float radius, const RoomSnapshot *art, int scale = 1) {
    if (scale > 1) {   // many dots: solved for blocks of them, then spread smoothly; the outline itself stays exact
        const int B = scale, w2 = (w + B - 1) / B, h2 = (h + B - 1) / B; std::vector<std::uint8_t> less((std::size_t)w2 * h2);
        for (int y = 0; y < h2; ++y) for (int x = 0; x < w2; ++x) { int n = 0, all = 0; for (int b = y * B; b < std::min(h, y * B + B); ++b) for (int a = x * B; a < std::min(w, x * B + B); ++a) { ++all; n += on[(std::size_t)b * w + a]; } less[(std::size_t)y * w2 + x] = 2 * n >= all; }
        const auto low = swell(less, w2, h2, 0, 0, radius / B, nullptr); if (low.empty()) return {};
        std::vector<float> r((std::size_t)(w + 1) * (h + 1)); auto is = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h ? (int)on[(std::size_t)y * w + x] : -1; };
        // Where the thing goes on beyond the cut it must not curve down: those edges keep the height next to them.
        auto goes = [&](int x, int y, int X, int Y) { if (!art) return false; const int a = x0 + x, b = y0 + y, c = x0 + X, e = y0 + Y; return c < 0 || e < 0 || c >= art->w || e >= art->h || (a >= 0 && b >= 0 && a < art->w && b < art->h && colourGap(*art, b * art->w + a, e * art->w + c) < 36); };
        for (int y = 0; y <= h; ++y) for (int x = 0; x <= w; ++x) {
            int in = 0; bool edge = false; const int q[4][2] = {{x - 1, y - 1}, {x, y - 1}, {x - 1, y}, {x, y}}; int ix = 0, iy = 0;
            for (auto &k : q) if (is(k[0], k[1]) == 1) { ++in; ix = k[0]; iy = k[1]; } if (!in) continue;
            for (auto &k : q) if (is(k[0], k[1]) != 1 && !goes(ix, iy, k[0], k[1])) edge = true; if (edge) continue;
            const float fx = std::min((float)x / B, (float)w2), fy = std::min((float)y / B, (float)h2); const int X = std::min((int)fx, w2 - 1), Y = std::min((int)fy, h2 - 1); const float p = fx - X, t = fy - Y; auto L = [&](int a, int b) { return low[(std::size_t)b * (w2 + 1) + a]; };
            r[(std::size_t)y * (w + 1) + x] = std::round(B * ((1 - t) * ((1 - p) * L(X, Y) + p * L(X + 1, Y)) + t * ((1 - p) * L(X, Y + 1) + p * L(X + 1, Y + 1))) * 8) / 8;
        }
        return r;
    }
    static const float kStrength = [] { const char *e = std::getenv("RDS_ROUND"); return e ? (float)std::atof(e) : 1.f; }();   // for comparisons
    const float high = kSwell * kStrength; if (radius < .5f || high <= 0) return {};
    enum : std::uint8_t { Out, In, GoesOn };
    const int W = w + 2; std::vector<std::uint8_t> kind((std::size_t)W * (h + 2));
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (on[(std::size_t)y * w + x]) kind[(std::size_t)(y + 1) * W + x + 1] = In;
    std::vector<int> cells; for (int i = 0; i < (int)kind.size(); ++i) if (kind[i] == In) cells.push_back(i);
    const int step[4] = {-1, 1, -W, W};
    if (art) for (int i : cells) for (int d : step) if (const int j = i + d; kind[j] == Out) {
        const int a = x0 + i % W - 1, b = y0 + i / W - 1, c = x0 + j % W - 1, e = y0 + j / W - 1;
        if (c < 0 || e < 0 || c >= art->w || e >= art->h || (a >= 0 && b >= 0 && a < art->w && b < art->h && colourGap(*art, b * art->w + a, e * art->w + c) < 36)) kind[j] = GoesOn;
    }
    std::vector<float> u(kind.size()), v(kind.size());
    std::vector<std::array<int, 4>> next(cells.size());
    for (std::size_t k = 0; k < cells.size(); ++k) for (int d = 0; d < 4; ++d) { const int j = cells[k] + step[d]; next[k][d] = kind[j] == GoesOn ? cells[k] : j; }
    for (int pass = (int)std::lround(2 * radius * radius); pass > 0; --pass) {
        for (std::size_t k = 0; k < cells.size(); ++k) { const auto &q = next[k]; v[cells[k]] = .25f * (u[q[0]] + u[q[1]] + u[q[2]] + u[q[3]]) + .5f; }
        u.swap(v);
    }
    std::vector<float> r((std::size_t)(w + 1) * (h + 1));
    for (int y = 0; y <= h; ++y) for (int x = 0; x <= w; ++x) {
        float sum = 0; int n = 0; bool edge = false;
        for (int j : {y * W + x, y * W + x + 1, (y + 1) * W + x, (y + 1) * W + x + 1}) { if (kind[j] == In) { sum += u[j]; ++n; } else edge |= kind[j] == Out; }
        if (n && !edge) r[(std::size_t)y * (w + 1) + x] = std::round(high * std::sqrt(sum / n) * 16) / 16;      // rounded off, so level parts stay one piece
    }
    return r;
}

// A cut-out standing at depth t: front face plus its rim, `thick` deep (in t).
// `tilt`: a sloping plane instead, 1/t = tilt[0] + tilt[1] * col + tilt[2] * row (that is a true plane in space).
// Smooth outlines: every corner of the pixel grid that lies on the outline moves towards the middle of its two neighbours along it, a few
// times, never farther than half a pixel. Steps become slopes, straight lines stay. Corners where two outlines meet stay.
// Beside a thing its picture goes on with its own colours: smoothing looks at the neighbours of a pixel.
template <class T> void widen(std::vector<T> &tex, std::vector<std::uint8_t> on, int w, int h, const std::vector<std::pair<int, int>> *leave = nullptr) {
    if (!smoothEdges) return; if (leave) for (auto &[i, e] : *leave) on[i] = 1;
    for (int pass = 0; pass < 2; ++pass) { auto was = on; for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (const int i = y * w + x; !was[i]) for (auto [a, b] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}}) if (const int X = x + a, Y = y + b; X >= 0 && Y >= 0 && X < w && Y < h && was[Y * w + X]) { tex[i] = tex[Y * w + X]; on[i] = 1; break; } }
}
std::vector<std::array<float, 2>> curve(const std::vector<std::uint8_t> &on, int w, int h) {
    const int W = w + 1; std::vector<std::array<float, 2>> d((std::size_t)W * (h + 1), {0.f, 0.f}); auto is = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && on[(std::size_t)y * w + x]; };
    struct Knot { int i, a, b; }; std::vector<Knot> k;
    for (int y = 0; y <= h; ++y) for (int x = 0; x <= w; ++x) {
        const bool a = is(x - 1, y - 1), b = is(x, y - 1), c = is(x - 1, y), e = is(x, y); int n = 0, to[4];
        if (a != b) to[n++] = (y - 1) * W + x; if (c != e) to[n++] = (y + 1) * W + x; if (a != c) to[n++] = y * W + x - 1; if (b != e) to[n++] = y * W + x + 1;
        if (n == 2) k.push_back({y * W + x, to[0], to[1]});
    }
    std::vector<std::array<float, 2>> now(k.size());
    for (int pass = 0; pass < 10; ++pass) {
        for (std::size_t j = 0; j < k.size(); ++j) { auto at_ = [&](int i, int c) { return (c ? i / W : i % W) + d[i][c]; }; for (int c = 0; c < 2; ++c) now[j][c] = std::clamp(.5f * at_(k[j].i, c) + .25f * (at_(k[j].a, c) + at_(k[j].b, c)) - (c ? k[j].i / W : k[j].i % W), -.5f, .5f); }
        for (std::size_t j = 0; j < k.size(); ++j) d[k[j].i] = now[j];
    }
    return d;
}

thread_local bool asDrawn = false;             // text and the games' own menus keep their pixels
thread_local bool noSides = false;             // while a room is built with `flatCards`; buttons and the games' own boxes keep their sides
struct NoSides { NoSides(bool on) { noSides = on; } ~NoSides() { noSides = false; } };
struct AsDrawn { AsDrawn() { asDrawn = true; } ~AsDrawn() { asDrawn = false; } };
void cutout(Mesh &m, const Perspective &p, const std::vector<std::uint8_t> &on, int w, int h, int x0, int y0, float t0, float thick, int u0, int v0, const float *tilt = nullptr, const RoomSnapshot *art = nullptr, float radius = 0, float most = 9, const RoomScene *room = nullptr) {
    if (noSides) thick = radius = 0;
    // `art`: cut from the room picture. Where the cut runs through one colour (a mask that ends on a bare wall) there is no edge to shade.
    auto shade = [&](int x, int y, int X, int Y, float dark) {
        if (!art) return dark; const int a = x0 + x, b = y0 + y, c = x0 + X, d = y0 + Y; if (a < 0 || b < 0 || c < 0 || d < 0 || a >= art->w || c >= art->w || b >= art->h || d >= art->h) return 1.f; // the picture ends here, not the thing
        return colourGap(*art, b * art->w + a, d * art->w + c) < 36 ? 1.f : dark;
    };
    auto T = [&](float c, float r) { if (!tilt) return t0; const float t = 1 / std::clamp(tilt[0] + tilt[1] * c + tilt[2] * r, 1 / kMaxT, 2.5f); return room ? std::min(t, backT(*room, c, r) - .03f) : t; };   // never through the floor
    // The front: `most` (in t) limits how far it may come out.
    const auto high = radius > 0 ? swell(on, w, h, x0, y0, radius * p.scale, art, p.scale) : std::vector<float>{};
    float top = 0; for (float q : high) top = std::max(top, q);
    const float unit = top > 0 ? std::min(t0 / p.dist, std::max(0.f, most) / top) : 0; m.bulge = std::max(m.bulge, unit * top);
    auto H = [&](int x, int y) { return high.empty() ? 0.f : high[(std::size_t)y * (w + 1) + x]; };
    auto F = [&](int x, int y) { return T(float(x0 + x), float(y0 + y)) - unit * H(x, y); };
    auto is = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && on[(std::size_t)y * w + x]; };
    const auto bent = smoothEdges && !asDrawn ? curve(on, w, h) : std::vector<std::array<float, 2>>{};
    auto moved = [&](int x, int y) { const auto &q = bent[(std::size_t)y * (w + 1) + x]; return q[0] != 0 || q[1] != 0; };
    auto still = [&](int x, int y) { return bent.empty() || !(moved(x, y) || moved(x + 1, y) || moved(x, y + 1) || moved(x + 1, y + 1)); };
    auto at = [&](const Perspective &p, float c, float r, float t, float u, float v, float s = 1) { if (!bent.empty()) { const auto &q = bent[(std::size_t)std::clamp((int)std::lround(r) - y0, 0, h) * (w + 1) + std::clamp((int)std::lround(c) - x0, 0, w)]; c += q[0]; r += q[1]; } return rds::at(p, c, r, t, u, v, s); };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w;) {
            if (!is(x, y)) { ++x; continue; }
            int e = x; while (is(e, y) && (e == x || (still(e, y) && still(x, y))) && (!tilt || e < x + 2) && (p.bend <= 0 || e < x + 6 * p.scale) && (e == x || high.empty() || (H(x, y) == H(x + 1, y) && H(x, y + 1) == H(x + 1, y + 1) && H(e + 1, y) == H(x, y) && H(e + 1, y + 1) == H(x, y + 1)))) ++e;   // sloping: short pieces, or the texture would bend
            const float X0 = x0 + x, X1 = x0 + e, Y0 = y0 + y, Y1 = Y0 + 1;
            const float U0 = u0 + x, U1 = u0 + e, V0 = v0 + y, V1 = V0 + 1;
            quad(m.v, at(p, X0, Y0, F(x, y), U0, V0), at(p, X1, Y0, F(e, y), U1, V0), at(p, X1, Y1, F(e, y + 1), U1, V1), at(p, X0, Y1, F(x, y + 1), U0, V1));
            if (thick > 0) {
                // The rim runs along the line of sight, so it is exactly edge-on from home.
                auto back = [&](float c, float r, float u, float v, float s) { return at(p, c, r, T(c, r) + thick, u, v, s); };
                auto rim = [&](float ca, float ra, float cb, float rb, float u, float v, float s) {
                    quad(m.v, at(p, ca, ra, F(int(ca) - x0, int(ra) - y0), u, v, s), at(p, cb, rb, F(int(cb) - x0, int(rb) - y0), u, v, s), back(cb, rb, u, v, s < 1 ? s * kFade : 1), back(ca, ra, u, v, s < 1 ? s * kFade : 1));
                };
                if (!is(x - 1, y)) rim(X0, Y0, X0, Y1, U0 + .5f, V0 + .5f, shade(x, y, x - 1, y, kLeft));
                if (!is(e, y)) rim(X1, Y0, X1, Y1, U1 - .5f, V0 + .5f, shade(e - 1, y, e, y, kRight));
                for (int k = x; k < e; ++k) {
                    if (!is(k, y - 1)) rim(x0 + k, Y0, x0 + k + 1, Y0, u0 + k + .5f, V0 + .5f, shade(k, y, k, y - 1, kTop));
                    if (!is(k, y + 1)) rim(x0 + k, Y1, x0 + k + 1, Y1, u0 + k + .5f, V0 + .5f, shade(k, y, k, y + 1, kUnder));
                }
            }
            x = e;
        }
}

// Lettering: the bright part stands out by `thick`, its dark outline is the plate behind it. From home nothing changes.
void letters(Mesh &m, const Perspective &p, const std::vector<std::uint8_t> &on, int w, int h, int x0, int y0, float t, float thick, const std::uint8_t *pal) {
    if (noSides) { cutout(m, p, on, w, h, x0, y0, t, 0, 0, 0); return; }
    std::vector<std::uint8_t> face(on.size()), plate(on.size());
    for (std::size_t i = 0; i < on.size(); ++i) if (on[i]) { const std::uint8_t *c = pal + 3 * m.tex[i]; (std::max({c[0], c[1], c[2]}) >= 70 ? face : plate)[i] = 1; }
    cutout(m, p, face, w, h, x0, y0, t, thick, 0, 0); cutout(m, p, plate, w, h, x0, y0, t + thick, 0, 0, 0);
}

std::vector<const WalkBox *> floorBoxes(const RoomSnapshot &s) {
    std::vector<const WalkBox *> r;
    for (auto &b : s.boxes) {
        if (b.flags & 0x80) continue;
        const Pt q[4] = {b.ul, b.ur, b.lr, b.ll};
        bool ok = true; int lo = 9999, hi = -9999, l = 9999, rr = -9999;
        for (auto &k : q) { ok &= k.x > -200 && k.x < s.w + 200 && k.y > -50 && k.y < s.h + 100; lo = std::min(lo, k.y); hi = std::max(hi, k.y); l = std::min(l, k.x); rr = std::max(rr, k.x); }
        if (ok && rr - l >= 4) r.push_back(&b);
    }
    return r;
}

// Rows covered by a box at a column. False if it does not reach the column.
bool span(const WalkBox &b, float x, float &lo, float &hi) {
    const Pt q[4] = {b.ul, b.ur, b.lr, b.ll}; lo = 1e9f; hi = -1e9f;
    for (int i = 0; i < 4; ++i) {
        const Pt a = q[i], c = q[(i + 1) & 3];
        const float l = std::min(a.x, c.x), r = std::max(a.x, c.x);
        if (x < l || x > r) continue;
        if (a.x == c.x) { lo = std::min({lo, (float)a.y, (float)c.y}); hi = std::max({hi, (float)a.y, (float)c.y}); continue; }
        const float y = a.y + (c.y - a.y) * (x - a.x) / (c.x - a.x);
        lo = std::min(lo, y); hi = std::max(hi, y);
    }
    return hi >= lo;
}

bool layout(RoomScene &o, const RoomSnapshot &s) {
    const auto fb = floorBoxes(s);
    o.p = {}; o.p.scale = s.scale(); o.p.eyeX = s.w * .5f; o.p.dist = 230.f * o.p.scale; o.p.bend = o.surround ? std::min(1 / o.p.dist, 5.2f / s.w) : 0; o.p.frontRow = s.h - 1.f; o.p.horizon = s.h * .4f;
    o.base.assign(s.w + 1, s.h); o.floor = false;
    const RoomFile &f = o.file;
    if (f.hasHorizon) o.p.horizon = f.horizon; o.p.vanish = o.p.horizon; if (f.hasEye) o.p.horizon = f.eye; else if (!s.maskStand.empty() && f.hasHorizon) o.p.horizon = std::max(o.p.horizon, s.h * .25f);      // else the picture would hang far below the eyes
    if (f.hasFront) o.p.frontRow = f.front;
    if (f.base.size() >= 2) {
        for (int x = 0; x <= s.w; ++x) {
            float y = x < f.base.front().x ? f.base.front().y : f.base.back().y;
            for (std::size_t i = 1; i < f.base.size(); ++i) { const Pt a = f.base[i - 1], b = f.base[i]; if (x >= a.x && x <= b.x) { y = b.x == a.x ? b.y : a.y + (b.y - a.y) * float(x - a.x) / (b.x - a.x); break; } }
            o.base[x] = y;
        }
        return o.floor = true;
    }
    if (f.present && (f.wall > 0 || f.tunnel)) return true;    // no floor: a plain backdrop
    if (fb.empty() || (s.h > 160 && s.game != "samnmax" && s.game != "ft" && s.game != "dig" && s.game != "comi" && !byItself(s.game))) return false;

    // Scale is proportional to 1 / distance, and linear in the row: it reaches 0 at the horizon. Least squares.
    double n = 0, sy = 0, sk = 0, syy = 0, syk = 0;
    for (auto *b : fb) { const Pt q[4] = {b->ul, b->ur, b->lr, b->ll}; for (int i = 0; i < 4; ++i) if (b->scale[i] > 1 && b->scale[i] < 255) { n++; sy += q[i].y; sk += b->scale[i]; syy += q[i].y * (double)q[i].y; syk += q[i].y * (double)b->scale[i]; } }
    const double den = n * syy - sy * sy;
    if (n >= 3 && den > 1) {
        const double k = (n * syk - sy * sk) / den, c = (sk - k * sy) / n;
        if (k > (s.game == "sword1" ? .04 : .2) && !f.hasHorizon) { const double hz = -c / k; if (hz > -s.h * .3 && hz < s.h * .75) { o.p.horizon = o.p.vanish = (float)hz; o.p.fromScale = true; } }
    }

    // Where the floor ends, per column; walls stand there.
    std::vector<float> top(s.w + 1, 1e9f);
    for (int x = 0; x <= s.w; ++x) for (auto *b : fb) { float lo, hi; if (span(*b, x, lo, hi)) top[x] = std::min(top[x], lo); }
    const float limit = o.p.vanish + (o.p.frontRow - o.p.vanish) / kMaxT;
    int first = -1, last = -1;
    for (int x = 0; x <= s.w; ++x) if (top[x] < 1e8f) { if (first < 0) first = x; last = x; }
    if (first < 0) return false;
    for (int x = first; x <= last; ++x) if (top[x] > 1e8f) top[x] = top[x - 1];
    // Beyond the walkable floor the side walls come towards the viewer.
    for (int x = first - 1; x >= 0; --x) top[x] = std::min<float>(s.h, top[x + 1] + .5f);
    for (int x = last + 1; x <= s.w; ++x) top[x] = std::min<float>(s.h, top[x - 1] + .5f);
    // The wall is behind everything that stands in the room, also outside the area for walking.
    for (auto &l : f.layers) if (l.stand > 0) {
        int a = s.w, b = 0; for (auto &q : l.polys) for (Pt k : q.q) { a = std::min(a, k.x); b = std::max(b, k.x); }
        for (int x = 0; x <= s.w; ++x) top[x] = std::min(top[x], l.stand - 5 + .8f * std::max({0, a - x, x - b}));
    }
    if (s.game.rfind("wme-", 0) == 0 || s.game == "sword1") {      // Wintermute, Broken Sword: the way through a door is no part of the floor's edge, the wall would bend there
        const int R = s.w / 16; std::vector<float> q(top.size()); for (int pass = 0; pass < 2; ++pass) { for (int x = 0; x <= s.w; ++x) { float v = pass ? 1e9f : -1e9f; for (int k = std::max(0, x - R); k <= std::min(s.w, x + R); ++k) v = pass ? std::min(v, top[k]) : std::max(v, top[k]); q[x] = v; } top = q; }
    }
    for (auto &v : top) v = std::clamp<float>(v - 2, limit, s.h);
    for (int pass = 0; pass < 3; ++pass) {   // soften corners: a jump in depth would tear the picture
        std::vector<float> q = top;
        for (int x = 0; x <= s.w; ++x) { float a = 0; int c = 0; for (int k = -8; k <= 8; ++k) if (x + k >= 0 && x + k <= s.w) { a += q[x + k]; ++c; } top[x] = a / c; }
    }
    o.base = top;
    return o.floor = true;
}

// Fill `hole` pixels from around them, nearest first, preferring the same row (walls and floors run sideways).
// The pixels right beside a hole are often the last bits of the object that was cut out: they stay, but are not copied.
template <class T> void fill(std::vector<T> &p, const std::vector<std::uint8_t> &cut, int w, int h) {
    const std::vector<T> orig = p; std::vector<std::uint8_t> hole = cut;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (cut[(std::size_t)y * w + x])
        for (int Y = std::max(0, y - 2); Y <= std::min(h - 1, y + 2); ++Y) for (int X = std::max(0, x - 3); X <= std::min(w - 1, x + 3); ++X) hole[(std::size_t)Y * w + X] = 1;
    if (std::find(hole.begin(), hole.end(), 0) == hole.end()) hole = cut;
    std::vector<int> cost(p.size(), 1 << 30);
    using N = std::pair<int, int>; std::priority_queue<N, std::vector<N>, std::greater<N>> q;
    for (int i = 0; i < (int)p.size(); ++i) if (!hole[i]) cost[i] = 0;
    auto push = [&](int i) { const int x = i % w, y = i / w; const int nb[4][3] = {{-1, 0, 2}, {1, 0, 2}, {0, -1, 3}, {0, 1, 3}};
        for (auto &k : nb) { const int X = x + k[0], Y = y + k[1]; if (X < 0 || Y < 0 || X >= w || Y >= h) continue; const int j = Y * w + X;
            if (cost[i] + k[2] < cost[j]) { cost[j] = cost[i] + k[2]; p[j] = p[i]; q.push({cost[j], j}); } } };
    for (int i = 0; i < (int)p.size(); ++i) if (!hole[i]) push(i);
    while (!q.empty()) { auto [c, i] = q.top(); q.pop(); if (c == cost[i]) push(i); }
    for (std::size_t i = 0; i < p.size(); ++i) if (!cut[i]) p[i] = orig[i];
}

struct Part { int x0, y0, x1, y1; std::vector<std::uint8_t> on; int count = 0; };
std::vector<Part> components(const std::vector<std::uint8_t> &m, int w, int h) {
    std::vector<Part> r; std::vector<std::uint8_t> seen(m.size());
    for (int i = 0; i < (int)m.size(); ++i) {
        if (!m[i] || seen[i]) continue;
        std::vector<int> st{i}, all; seen[i] = 1;
        int l = w, rr = 0, t = h, b = 0;
        while (!st.empty()) {
            const int k = st.back(); st.pop_back(); all.push_back(k);
            const int x = k % w, y = k / w; l = std::min(l, x); rr = std::max(rr, x); t = std::min(t, y); b = std::max(b, y);
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) { const int X = x + dx, Y = y + dy; if (X < 0 || Y < 0 || X >= w || Y >= h) continue; const int j = Y * w + X; if (m[j] && !seen[j]) { seen[j] = 1; st.push_back(j); } }
        }
        Part p{l, t, rr + 1, b + 1, {}, (int)all.size()}; p.on.resize((std::size_t)(p.x1 - l) * (p.y1 - t));
        for (int k : all) p.on[(std::size_t)(k / w - t) * (p.x1 - l) + k % w - l] = 1;
        r.push_back(std::move(p));
    }
    return r;
}

float propDepth(const RoomScene &o, const RoomSnapshot &s, const Part &c, int plane) {
    const Perspective &p = o.p;
    if (plane >= 1 && plane <= (int)s.maskStand.size()) { float wall = kMaxT; for (int x = c.x0; x < c.x1; ++x) wall = std::min(wall, p.floorT(o.base[x])); return std::clamp(p.floorT((float)s.maskStand[plane - 1]), .8f, std::max(.8f, wall - .01f)); }      // SCI: the game's own word
    // Standing on the floor where it ends; anything reaching the bottom edge stands in front of the room.
    float t = c.y1 >= s.h - 1 ? .92f : p.floorT((float)c.y1);
    // The game's own word: whoever stands in a box with this mask is behind the prop, the others are in front.
    float nearest = 1e9f, farthest = -1e9f;
    for (auto *b : floorBoxes(s))
        for (int x = std::max(c.x0, 0); x <= std::min(c.x1, s.w); x += 2) {
            float lo, hi; if (!span(*b, x, lo, hi)) continue;
            if (b->mask >= plane && b->mask) nearest = std::min(nearest, p.floorT(std::min<float>(hi, s.h - 1)));
            else farthest = std::max(farthest, p.floorT(std::max(lo, o.base[x])));
        }
    if (farthest > 0 && nearest > 1e8f) t = std::max(t, farthest); // nobody is ever behind it
    if (nearest < 1e8f) t = std::min(t, nearest - .03f);
    float wall = kMaxT; for (int x = c.x0; x < c.x1; ++x) wall = std::min(wall, p.floorT(o.base[x]));
    return std::clamp(t, .8f, std::max(.8f, wall - .01f));
}

bool inside(const std::vector<Pt> &q, float x, float y) {
    bool in = false;
    for (std::size_t i = 0, j = q.size() - 1; i < q.size(); j = i++)
        if ((q[i].y > y) != (q[j].y > y) && x < (q[j].x - q[i].x) * (y - q[i].y) / float(q[j].y - q[i].y) + q[i].x) in = !in;
    return in;
}

// Lettering painted into the picture, found by its hue, with the dark outline right around it.
void findTitle(RoomScene &o, const RoomSnapshot &s) {
    o.title.clear(); if (o.file.title.size() < 3) return;
    bool face[256], dark[256]; const int w = s.w, h = s.h; int n = 0;
    for (int i = 0; i < 256; ++i) {
        const float r = s.palette[i * 3], g = s.palette[i * 3 + 1], b = s.palette[i * 3 + 2], hi = std::max({r, g, b}), lo = std::min({r, g, b}), d = std::max(hi - lo, 1.f);
        const float hue = 60 * (hi == r ? std::fmod((g - b) / d + 6, 6.f) : hi == g ? (b - r) / d + 2 : (r - g) / d + 4);
        face[i] = hi >= 70 && d > .5f * hi && std::fabs(std::remainder(hue - o.file.titleHue, 360.f)) < 20; dark[i] = hi < 40;
    }
    std::vector<std::uint8_t> m((std::size_t)w * h);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (face[s.picture[(std::size_t)y * w + x]] && inside(o.file.title, x + .5f, y + .5f)) { m[(std::size_t)y * w + x] = 1; ++n; }
    if (n < 40) return;
    o.title = m;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (m[(std::size_t)y * w + x])
        for (int Y = std::max(0, y - 2); Y <= std::min(h - 1, y + 2); ++Y) for (int X = std::max(0, x - 2); X <= std::min(w - 1, x + 2); ++X) if (dark[s.picture[(std::size_t)Y * w + X]]) o.title[(std::size_t)Y * w + X] = 1;
}

// The missing pixels of `tex`: from the search if it is done for this shape, until then the nearest ones.
template <class T> void behind(RoomScene::Behind &b, std::vector<T> &tex, const std::vector<std::uint8_t> &cut, const RoomSnapshot &s, bool search) {
    std::size_t key = 1469598103934665603ull + s.room; for (auto c : cut) key = (key ^ (c != 0)) * 1099511628211ull;
    if (b.map && b.key == key && b.map->size() == tex.size()) { for (std::size_t i = 0; i < tex.size(); ++i) if (cut[i]) tex[i] = tex[(*b.map)[i]]; return; }
    if constexpr (sizeof(T) == 1) if (search && !(b.job && b.job->key == key) && !(b.job && b.job->started)) {      // one at a time; the next is asked for by the next paint()
        b.job = std::make_shared<FillJob>(); b.job->key = key; b.job->w = s.w; b.job->h = s.h; b.job->picture = tex; b.job->cut = cut;
    }
    fill(tex, cut, s.w, s.h);
}

// Texture of the fixed meshes from the current picture; the shapes stay.
void paint(RoomScene &o, const RoomSnapshot &s) {
    findTitle(o, s);
    for (auto &m : o.fixed) {
        m.texW = s.w; m.texH = s.h;
        std::vector<std::uint8_t> cut = o.hole;
        if (!o.title.empty()) for (std::size_t i = 0; i < cut.size(); ++i) cut[i] |= o.title[i];
        if (m.kind == Mesh::Sky) for (std::size_t i = 0; i < cut.size(); ++i) cut[i] |= !o.sky[i];          // the sky goes on behind roofs and trees
        else if (m.kind == Mesh::Background && !o.sky.empty()) for (std::size_t i = 0; i < cut.size(); ++i) if (o.sky[i]) cut[i] = 1;
        auto put = [&](auto &tex, const auto &picture, const auto &clean, const auto &farPicture, std::vector<std::uint8_t> cut) {      // once with the palette's numbers, once in true colours if there are any
            tex = picture; for (auto [to, own] : m.under) tex[to] = picture[own];
            if (m.kind == Mesh::Prop) { widen(tex, m.mask, s.w, s.h, &m.under); return; }
            if (o.bare.size() == cut.size() && clean.size() == cut.size()) for (std::size_t i = 0; i < cut.size(); ++i) if (o.bare[i]) { tex[i] = clean[i]; if (m.kind == Mesh::Sky ? o.sky[i] : o.sky.empty() || !o.sky[i]) cut[i] = 0; }
            if (m.kind == Mesh::Sky && s.far_.size() == cut.size() && farPicture.size() == cut.size()) for (std::size_t i = 0; i < cut.size(); ++i) if (s.far_[i]) { tex[i] = farPicture[i]; cut[i] = 0; }
            if ((m.kind == Mesh::Background || m.kind == Mesh::Sky) && std::find(cut.begin(), cut.end(), 0) != cut.end()) behind(o.behind[m.kind == Mesh::Sky], tex, cut, s, o.title.empty());
        };
        put(m.tex, s.picture, s.clean, s.farPicture, cut); m.rich.clear(); static const std::vector<std::uint16_t> none; if (s.richPicture && s.richPicture->size() == s.picture.size()) put(m.rich, *s.richPicture, s.richClean ? *s.richClean : none, s.richFar ? *s.richFar : none, cut);
    }
    ++o.texture;
}

// Starts the searches asked for, and shows what they found.
void refill(RoomScene &o, const RoomSnapshot &s) {
    int light = 0; if (o.lastPalette.size() == s.palette.size()) { int d = 0; for (std::size_t i = 0; i < s.palette.size(); ++i) { d += std::abs(s.palette[i] - o.lastPalette[i]); light = std::max<int>(light, s.palette[i]); } o.steady = d < 600 && light > 90 ? o.steady + 1 : 0; } else o.steady = 0;
    if (o.steady == 0) o.lastPalette.assign(s.palette.begin(), s.palette.end());
    bool news = false;
    for (auto &b : o.behind) {
        if (!b.job) continue;
        if (!b.job->started && (fillAtOnce || o.steady >= 6)) {
            b.job->started = true; b.job->palette.assign(s.palette.begin(), s.palette.end());
            auto run = [j = b.job] { j->map = std::make_shared<std::vector<int>>(matchFill(j->picture, j->palette, j->cut, j->w, j->h)); j->done = true; };
            if (fillAtOnce) run(); else std::thread(run).detach();
        }
        if (b.job->done) { b.map = b.job->map; b.key = b.job->key; b.job.reset(); news = true; }
    }
    if (news) paint(o, s);
}

float backT(const RoomScene &o, float x, float y) {
    const RoomFile &f = o.file;
    if (f.tunnel) { const float r = std::hypot(x - f.centre.x, (y - f.centre.y) * 1.2f); return std::clamp(f.radius / std::max(r, 1.f), 1.f, kMaxT); }
    if (o.flat) return 1;
    const float b = o.base[std::clamp((int)x, 0, o.w)];
    if (f.wall > 0) return y < b || f.base.empty() ? f.wall : std::min(f.wall, o.p.floorT(y));
    return o.p.floorT(std::max(y, b));
}

// The far backdrop: the outlines of the room file, grown a little over the colours that are common inside them.
void findSky(RoomScene &o, const RoomSnapshot &s) {
    o.sky.clear(); if (s.far_.size() == s.picture.size()) { o.sky = s.far_; for (auto &k : o.sky) k = k == 1; fill(o.sky, o.hole, s.w, s.h); return; } if (o.file.sky.empty()) return;
    const int w = s.w, h = s.h; std::vector<std::uint8_t> m((std::size_t)w * h); double c[256] = {}, n = 0; std::vector<int> now, next;
    for (auto &q : o.file.sky) for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (const int i = y * w + x; !m[i] && inside(q, x + .5f, y + .5f)) { m[i] = 1; c[s.clean[i]]++; n++; now.push_back(i); }
    for (int pass = 0; pass < 7; ++pass, now.swap(next)) {
        next.clear();
        for (int i : now) { const int x = i % w, y = i / w; for (auto [X, Y] : {std::pair{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}}) if (X >= 0 && Y >= 0 && X < w && Y < h) { const int j = Y * w + X; if (!m[j] && c[s.clean[j]] > .01 * n) { m[j] = 1; next.push_back(j); } } }
    }
    if (n < 1) return;
    // Crumbs of wall between the sky and cut-out things belong to the sky: what is behind the things is painted after them.
    { std::vector<std::uint8_t> rest((std::size_t)w * h); for (std::size_t i = 0; i < rest.size(); ++i) rest[i] = !m[i] && !o.hole[i];
      for (auto &c : components(rest, w, h)) if (c.count < w * h / 150) for (int y = c.y0; y < c.y1; ++y) for (int x = c.x0; x < c.x1; ++x) if (c.on[(std::size_t)(y - c.y0) * (c.x1 - c.x0) + x - c.x0] && y < o.base[x] - 4) m[(std::size_t)y * w + x] = 1; }
    fill(m, o.hole, w, h);                                                          // behind props: like what is around them
    o.sky = std::move(m);
}

std::vector<int> objectStates(const RoomScene &o, const RoomSnapshot &s) {
    std::vector<int> r; for (auto &l : o.file.layers) if (l.object) { int st = 0; for (auto &k : s.objects) if (k.id == l.object && k.state) st = k.state | k.x << 8 | k.y << 20; r.push_back(st); }
    return r;
}

int nth(const RoomFile &f, int i) { int n = 0; for (int k = 0; k <= i; ++k) n += f.layers[k].name == f.layers[i].name; return n; }

void buildFixed(RoomScene &o, const RoomSnapshot &s) {
    o.fixed.clear();
    const Perspective &p = o.p;
    const std::size_t n = s.picture.size();
    o.hole.assign(n, 0); o.bare.assign(n, 0); o.shown = objectStates(o, s);
    std::vector<Mesh> props;
    std::vector<std::uint8_t> raw(n), used(n); std::vector<float> usedT(n, 1e9f);      // raw: taken before any player's drawing, used: after it
    // What players have drawn, in their order: whose a pixel has become (`claim`), and for every thing which pixels it won (1) or lost (2).
    struct Target { DepthMove m; std::vector<std::uint8_t> state; }; std::vector<Target> targets; std::vector<std::uint16_t> claim; std::vector<std::uint8_t> freed;
    for (auto &q : o.moves) {
        if (q.q.size() < 3 || q.kind == DepthMove::Wall || (q.op == DepthMove::Move && q.kind != DepthMove::Cut)) continue;
        std::size_t id = 0; while (id < targets.size() && !targets[id].m.same(q)) ++id;
        if (id == targets.size()) {
            if (q.kind == DepthMove::Cut && q.op != DepthMove::Move) continue;
            if (q.kind == DepthMove::Layer) { int have = 0; for (auto &l : o.file.layers) have += l.cut.empty() && l.name == q.name; if (q.n > have) continue; }
            targets.push_back({q, std::vector<std::uint8_t>(n)}); claim.resize(n); freed.resize(n);
        }
        std::vector<std::uint8_t> on; lasso(q.q, s.w, s.h, on); const auto me = std::uint16_t(id + 1);
        for (std::size_t i = 0; i < n; ++i) if (on[i]) {
            if (q.op != DepthMove::Rub) { claim[i] = me; targets[id].state[i] = 1; }
            else { if (claim[i] == me) claim[i] = 0; targets[id].state[i] = 2; if (q.kind != DepthMove::Cut) freed[i] = 1; }
        }
    }
    auto covers = [&](const Part &c, int x, int y) { return x >= c.x0 && x < c.x1 && y >= c.y0 && y < c.y1 && c.on[(std::size_t)(y - c.y0) * (c.x1 - c.x0) + x - c.x0] != 0; };
    // One connected piece: `t` where it stands by itself, `to` where a player wants it (0: nowhere else).
    auto place = [&](const Part &c, int plane, const RoomFile::Layer *l, float t, float to, Pt known, const std::shared_ptr<const std::vector<std::uint8_t>> &core) {
            for (int y = c.y0; y < c.y1; ++y) for (int x = c.x0; x < c.x1; ++x) if (covers(c, x, y)) used[(std::size_t)y * s.w + x] = 1;
            Mesh k; k.kind = Mesh::Prop; k.id = plane; k.t = t; k.layer = l ? int(l - o.file.layers.data()) : -1; k.at = known; k.core = core;
            if (to > 0 && !(l && l->slant)) k.t = to; k.want = k.t;
            float tilt[3];
            if (l && l->slant) {
                const float dx = l->b.x - l->a.x, dy = l->b.y - l->a.y, dd = std::max(1.f, dx * dx + dy * dy), g = 1 / l->tb - 1 / l->ta;
                tilt[1] = g * dx / dd; tilt[2] = g * dy / dd; tilt[0] = 1 / l->ta - tilt[1] * l->a.x - tilt[2] * l->a.y;
                k.t = 1e9f; for (int x : {c.x0, c.x1}) for (int y : {c.y0, c.y1}) k.t = std::min(k.t, 1 / std::clamp(tilt[0] + tilt[1] * x + tilt[2] * y, 1 / kMaxT, 2.5f));
                if (to > 0) { for (float &q : tilt) q *= k.t / to; k.t = to; } k.want = k.t;
            }
            else { // never behind the floor or the wall it is cut from
                for (int y = c.y0; y < c.y1; ++y) for (int x = c.x0; x < c.x1; ++x) if (c.on[(std::size_t)(y - c.y0) * (c.x1 - c.x0) + x - c.x0]) k.t = std::min(k.t, backT(o, x + .5f, y + 1.f) - .03f);
            }
            cutout(k, p, c.on, c.x1 - c.x0, c.y1 - c.y0, c.x0, c.y0, k.t, o.file.thick * k.t, c.x0, c.y0, l && l->slant ? tilt : nullptr, &s, l && l->round >= 0 ? l->round : o.file.round, 9, &o);
            k.mask.assign(n, 0);
            for (int y = c.y0; y < c.y1; ++y) for (int x = c.x0; x < c.x1; ++x) if (c.on[(std::size_t)(y - c.y0) * (c.x1 - c.x0) + x - c.x0]) o.hole[(std::size_t)y * s.w + x] = k.mask[(std::size_t)y * s.w + x] = 1;
            // It goes on a little behind what is in front of it, mirrored, or a gap would open there on leaning.
            const int reach = std::min(26 * p.scale, std::min(c.x1 - c.x0, c.y1 - c.y0) / 5); std::map<int, int> from; std::vector<int> now, next;
            for (int y = c.y0; y < c.y1; ++y) for (int x = c.x0; x < c.x1; ++x) if (const int i = y * s.w + x; k.mask[i]) now.push_back(i);
            for (int step = 0; step < reach && !now.empty(); ++step, now.swap(next)) {
                next.clear();
                for (int i : now) { const int x = i % s.w, y = i / s.w, e = step ? from[i] : i; for (auto [X, Y] : {std::pair{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}}) if (X >= 0 && Y >= 0 && X < s.w && Y < s.h) { const int j = Y * s.w + X; if (!k.mask[j] && used[j] && !(l && l->slant) && usedT[j] < k.t - .02f && k.t < backT(o, X + .5f, Y + 1.f) - .02f && from.emplace(j, e).second) next.push_back(j); } }
            }
            for (auto &[i, e] : from) { const int X = std::clamp(2 * (e % s.w) - i % s.w, 0, s.w - 1), Y = std::clamp(2 * (e / s.w) - i / s.w, 0, s.h - 1), j = Y * s.w + X; k.under.push_back({i, k.mask[j] ? j : e}); }
            for (std::size_t a = 0; a < k.under.size(); ) {      // sorted: runs along the rows
                std::size_t b = a + 1; const int i = k.under[a].first, y = i / s.w; while (b < k.under.size() && k.under[b].first == i + int(b - a) && k.under[b].first / s.w == y) ++b;
                const float x = float(i % s.w), X = x + float(b - a), t = k.t + .004f; quad(k.v, at(p, x, y, t, x, y), at(p, X, y, t, X, y), at(p, X, y + 1.f, t, X, y + 1.f), at(p, x, y + 1.f, t, x, y + 1.f)); a = b;
            }
            for (std::size_t i = 0; i < n; ++i) if (k.mask[i]) { const float x = i % s.w + .5f, y = i / s.w + .5f; usedT[i] = l && l->slant ? std::min(1 / std::clamp(tilt[0] + tilt[1] * x + tilt[2] * y, 1 / kMaxT, 2.5f), backT(o, x, y)) : k.t; }
            props.push_back(std::move(k));
    };
    auto add = [&](std::vector<std::uint8_t> m, int plane, const RoomFile::Layer *l) {
        if (s.far_.size() == n) for (std::size_t i = 0; i < n; ++i) if (s.far_[i] == 1) m[i] = 0;
        auto own = m; for (std::size_t i = 0; i < n; ++i) { if (raw[i]) own[i] = 0; raw[i] |= own[i]; }
        // The shape after the drawings: `who` are the targets that mean this thing.
        auto redraw = [&](std::vector<std::uint8_t> &e, const std::vector<std::size_t> &who) {
            for (std::size_t i = 0; i < n; ++i) {
                bool won = false, lost = used[i] || (s.far_.size() == n && s.far_[i] == 1), mine_ = !claim[i];
                for (auto w : who) { won |= targets[w].state[i] == 1 && claim[i] == w + 1; lost |= targets[w].state[i] == 2; mine_ |= claim[i] == w + 1; }
                e[i] = !(used[i] || (s.far_.size() == n && s.far_[i] == 1)) && (won || (e[i] && !lost && mine_));
            }
        };
        if (l) {
            const int at_ = int(l - o.file.layers.data()), nr = nth(o.file, at_); float to = 0; for (auto &q : o.moves) if (q.op == DepthMove::Move && q.kind == DepthMove::Layer && q.name == l->name && q.n == nr) to = q.t;
            if (!targets.empty()) {
                std::vector<std::size_t> who; for (std::size_t w = 0; w < targets.size(); ++w) if (const auto &q = targets[w].m; q.kind == DepthMove::Layer && q.name == l->name && q.n == nr) who.push_back(w);
                for (std::size_t i = 0; i < n; ++i) if (m[i] && freed[i]) own[i] = 1;      // what was taken off something in front of it
                redraw(own, who);
            }
            for (auto &c : components(own, s.w, s.h)) place(c, plane, l, l->stand >= 0 ? p.floorT(l->stand) : l->t, to, {}, nullptr);
            return;
        }
        for (auto &c : components(own, s.w, s.h)) {
            if (c.count < 6) continue;
            float to = 0; for (auto &q : o.moves) if (q.op == DepthMove::Move && q.kind == DepthMove::Mask && q.n == plane && covers(c, q.x, q.y)) to = q.t;
            Pt known{c.x0, c.y0}; { double best = 1e18; const float mx = (c.x0 + c.x1 - 1) * .5f, my = (c.y0 + c.y1 - 1) * .5f; for (int y = c.y0; y < c.y1; ++y) for (int x = c.x0; x < c.x1; ++x) if (covers(c, x, y)) if (const double d = (x - mx) * (x - mx) + (y - my) * (y - my); d < best) { best = d; known = {x, y}; } }
            const float t = propDepth(o, s, c, plane); std::vector<std::size_t> who; bool touched = false;
            if (!targets.empty()) {
                for (std::size_t w = 0; w < targets.size(); ++w) if (const auto &q = targets[w].m; q.kind == DepthMove::Mask && q.n == plane && covers(c, q.x, q.y)) who.push_back(w);
                touched = !who.empty(); for (int y = std::max(0, c.y0 - 1); y < std::min(s.h, c.y1 + 1) && !touched; ++y) for (int x = std::max(0, c.x0 - 1); x < std::min(s.w, c.x1 + 1) && !touched; ++x) touched = claim[(std::size_t)y * s.w + x] || freed[(std::size_t)y * s.w + x];
            }
            if (!touched) { place(c, plane, nullptr, t, to, known, nullptr); continue; }
            std::vector<std::uint8_t> e(n); std::vector<int> st; for (int y = c.y0; y < c.y1; ++y) for (int x = c.x0; x < c.x1; ++x) if (covers(c, x, y)) { e[(std::size_t)y * s.w + x] = 1; st.push_back(y * s.w + x); }
            const auto core = std::make_shared<const std::vector<std::uint8_t>>(e);
            while (!st.empty()) { const int i = st.back(); st.pop_back(); const int x = i % s.w, y = i / s.w; for (auto [X, Y] : {std::pair{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}}) if (X >= 0 && Y >= 0 && X < s.w && Y < s.h) if (const int j = Y * s.w + X; !e[j] && m[j] && freed[j] && !used[j]) { e[j] = 1; st.push_back(j); } }
            redraw(e, who); for (auto &d : components(e, s.w, s.h)) if (d.count >= 6 || !who.empty()) place(d, plane, nullptr, t, to, known, core);
        }
    };
    for (std::size_t w = targets.size(); w-- > 0;) if (targets[w].m.kind == DepthMove::Cut) for (auto &l : o.file.layers) if (l.cut == targets[w].m.name) {
        std::vector<std::uint8_t> m(n); for (std::size_t i = 0; i < n; ++i) m[i] = claim[i] == w + 1 && !(s.far_.size() == n && s.far_[i] == 1);
        for (auto &c : components(m, s.w, s.h)) place(c, 0, &l, l.t, 0, {}, nullptr);
    }
    for (auto &l : o.file.layers) if (l.cut.empty()) {
        bool want[256] = {}, any = !l.keep.empty(), not_[256] = {};
        auto look = [&](Pt q) { return s.clean[(std::size_t)std::clamp(q.y, 0, s.h - 1) * s.w + std::clamp(q.x, 0, s.w - 1)]; };
        for (Pt q : l.keep) want[look(q)] = true;
        for (Pt q : l.drop) not_[look(q)] = true;
        std::vector<std::uint8_t> m(n);
        if (l.object) for (auto &k : s.objects) if (k.id == l.object && k.state && s.clean.size() == n) {   // what the game drew over the empty room
            const int x0 = std::max(0, k.x), y0 = std::max(0, k.y), W = std::min(s.w, k.x + k.w) - x0, H = std::min(s.h, k.y + k.h) - y0; if (W < 2 || H < 2) continue;
            std::vector<std::uint8_t> on((std::size_t)W * H); for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const std::size_t i = (std::size_t)(y + y0) * s.w + x + x0; on[(std::size_t)y * W + x] = s.clean[i] != s.picture[i]; }
            if (W < 300) closeHoles(on, W, H); for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) if (const std::size_t i = (std::size_t)(y + y0) * s.w + x + x0; on[(std::size_t)y * W + x] && !raw[i]) m[i] = o.bare[i] = 1;
        }
        for (auto &pl : l.polys) if (pl.loose) {
            // Colours met along the outline (and those in `drop`) are background: peel them from the outside in.
            const auto &q = pl.q; bool out[256]; std::copy(not_, not_ + 256, out);
            for (std::size_t i = 0, j = q.size() - 1; i < q.size(); j = i++) {
                const int len = std::max({std::abs(q[i].x - q[j].x), std::abs(q[i].y - q[j].y), 1});
                for (int k = 0; k <= len; ++k) { const Pt a{q[j].x + (q[i].x - q[j].x) * k / len, q[j].y + (q[i].y - q[j].y) * k / len}; if (a.x >= 0 && a.y >= 0 && a.x < s.w && a.y < s.h) out[look(a)] = !want[look(a)]; }
            }
            std::vector<std::uint8_t> in(n); std::vector<int> st;
            for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) in[(std::size_t)y * s.w + x] = inside(q, x + .5f, y + .5f);
            // Where the outline cuts the object itself, its colours are met too: a colour that is commoner inside than around is kept.
            double ci[256] = {}, co[256] = {}, ni = 1, no = 1; constexpr int R = 8;
            for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) {
                const std::size_t i = (std::size_t)y * s.w + x; if (in[i]) { ci[s.clean[i]]++; ni++; continue; }
                bool near = false; for (int dy = -R; dy <= R && !near; dy += 4) for (int dx = -R; dx <= R && !near; dx += 4) { const int X = x + dx, Y = y + dy; near = X >= 0 && Y >= 0 && X < s.w && Y < s.h && in[(std::size_t)Y * s.w + X]; }
                if (near) { co[s.clean[i]]++; no++; }
            }
            for (int c = 0; c < 256; ++c) if (out[c] && !not_[c] && ci[c] / ni > 1.5 * co[c] / no) out[c] = false;
            auto peel = [&](int x, int y) { if (x < 0 || y < 0 || x >= s.w || y >= s.h) return; const int i = y * s.w + x; if (in[i] && out[s.clean[i]]) { in[i] = 0; st.push_back(i); } };
            const auto whole = in;
            for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) if (whole[(std::size_t)y * s.w + x])
                if ((x && !whole[(std::size_t)y * s.w + x - 1]) || (x + 1 < s.w && !whole[(std::size_t)y * s.w + x + 1]) || (y && !whole[(std::size_t)(y - 1) * s.w + x]) || (y + 1 < s.h && !whole[(std::size_t)(y + 1) * s.w + x])) peel(x, y);
            while (!st.empty()) { const int i = st.back(); st.pop_back(); const int x = i % s.w, y = i / s.w; peel(x - 1, y); peel(x + 1, y); peel(x, y - 1); peel(x, y + 1); }
            for (auto &c : components(in, s.w, s.h)) if (c.count >= 12)   // crumbs stay in the background
                for (int y = c.y0; y < c.y1; ++y) for (int x = c.x0; x < c.x1; ++x) if (c.on[(std::size_t)(y - c.y0) * (c.x1 - c.x0) + x - c.x0]) m[(std::size_t)y * s.w + x] = 1;
        }
        for (auto &pl : l.polys) if (const auto &q = pl.q; !pl.loose) for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) {
            const std::uint8_t c = s.clean[(std::size_t)y * s.w + x]; if (pl.masked && std::none_of(s.masks.begin(), s.masks.end(), [&](auto &g) { return g[(std::size_t)y * s.w + x] != 0; })) continue;
            if ((!any || want[c]) && !not_[c] && inside(q, x + .5f, y + .5f)) m[(std::size_t)y * s.w + x] = 1;
        }
        // Cartoons have a line around everything. It has the colours of other lines, so the peeling above may have taken it off; left on
        // the wall it would hang in the air. A pixel beside the layer that differs from the one beyond it is such a line.
        for (int pass = 0; pass < o.file.contour; ++pass) {
            std::vector<int> more; auto tell = [&](int i, int j) { const std::uint8_t *p = &s.palette[s.clean[i] * 3], *q = &s.palette[s.clean[j] * 3]; return std::abs(p[0] - q[0]) + std::abs(p[1] - q[1]) + std::abs(p[2] - q[2]); };
            for (int y = 2; y < s.h - 2; ++y) for (int x = 2; x < s.w - 2; ++x) { const int i = y * s.w + x; if (m[i] || raw[i]) continue;
                for (int d : {-1, 1, -s.w, s.w}) if (m[i - d] && !m[i + d] && (tell(i, i + d) > 70 || tell(i, i + 2 * d) > 70)) { more.push_back(i); break; } }
            for (int i : more) m[i] = 1;
        }
        add(std::move(m), 0, &l);
    }
    for (auto &q : o.file.plain) for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) if (inside(q, x + .5f, y + .5f)) raw[(std::size_t)y * s.w + x] = 1;
    // SCI: zones inside each other, some only rough: those the room file names.
    if (!s.maskStand.empty()) { if (!o.flat) for (int z = (int)s.masks.size(); z >= 1; --z) { const int row = s.maskStand[z - 1]; if (!o.file.allBands && !byItself(s.game) && std::none_of(o.file.bands.begin(), o.file.bands.end(), [&](int b) { return std::abs(b - row) <= 1; })) continue; auto m = s.masks[z - 1]; if (z < (int)s.masks.size()) for (std::size_t i = 0; i < m.size(); ++i) if (s.masks[z][i]) m[i] = 0; if (s.border.size() == m.size()) for (std::size_t i = 0; i < m.size(); ++i) if (s.border[i]) m[i] = 0; add(std::move(m), z, nullptr); } }
    else if (!o.flat && !o.file.tunnel) for (int z = (int)s.masks.size(); z >= 1; --z) add(s.masks[z - 1], z, nullptr); // the highest plane is the nearest

    if (s.known.size() == n) for (std::size_t i = 0; i < n; ++i) if (o.hole[i] && s.known[i]) o.bare[i] = 1;
    Mesh bg;
    findSky(o, s);
    const int step = (o.flat && !o.file.tunnel ? (p.bend > 0 ? 4 : 8) : 2) * p.scale;
    // Where the picture ends against the sky it is cut out too: along curves, if outlines are to be smooth.
    std::vector<std::array<float, 2>> bent; if (smoothEdges && !o.sky.empty()) { std::vector<std::uint8_t> on(o.sky.size()); for (std::size_t i = 0; i < on.size(); ++i) on[i] = !o.sky[i]; bent = curve(on, s.w, s.h); }
    auto off = [&](int x, int y) { return bent.empty() ? std::array<float, 2>{0.f, 0.f} : bent[(std::size_t)y * (s.w + 1) + x]; };
    auto put = [&](Mesh &m, int x, int y, int X, int Y) { auto c = [&](int a, int b) { const auto d = off(a, b); return at(p, a + d[0], b + d[1], backT(o, a, b), a, b); }; quad(m.v, c(x, y), c(X, y), c(X, Y), c(x, Y)); };
    for (int y = 0; y < s.h; y += step) for (int x = 0; x < s.w; x += step) {
        const int X = std::min(x + step, s.w), Y = std::min(y + step, s.h);
        int far_ = 0; if (!o.sky.empty()) for (int b = y; b < Y; ++b) for (int a = x; a < X; ++a) far_ += o.sky[(std::size_t)b * s.w + a];
        bool split = far_; if (!split && !bent.empty()) for (int b = y; b <= Y; ++b) for (int a = x; a <= X; ++a) { const auto d = off(a, b); split |= d[0] != 0 || d[1] != 0; }
        if (!split) put(bg, x, y, X, Y);
        else if (far_ < (X - x) * (Y - y)) for (int b = y; b < Y; ++b) for (int a = x; a < X; ++a) if (!o.sky[(std::size_t)b * s.w + a]) put(bg, a, b, a + 1, b + 1);
    }
    o.fixed.push_back(std::move(bg));
    if (!o.sky.empty()) {
        Mesh far_; far_.kind = Mesh::Sky; far_.t = kSkyT;
        // Lower than this the far plane is under the ground: only where the picture shows it (a sea), and a little around.
        // Through windows only: not beyond the ends of the room.
        const float under = o.file.indoors ? -1 : o.floor && !o.file.open ? p.vanish + (p.frontRow - p.vanish) / kSkyT : s.h;
        auto near_ = [&](int x, int y) { for (int b = y; b < std::min(s.h, y + 4 * p.scale); ++b) for (int a = x; a < std::min(s.w, x + 4 * p.scale); ++a) if (o.sky[(std::size_t)b * s.w + a] && !o.hole[(std::size_t)b * s.w + a]) return true; for (int b = std::max(0, y - 12); b < std::min(s.h, y + 16); b += 3) for (int a = std::max(0, x - 40); a < std::min(s.w, x + 44); a += 3) if (o.sky[(std::size_t)b * s.w + a] && !o.hole[(std::size_t)b * s.w + a]) return true; return false; };
        const int J = 4 * p.scale; for (int y = 0; y < s.h; y += J) for (int x = 0; x < s.w; x += J) if (const int X = std::min(x + J, s.w), Y = std::min(y + J, s.h); Y <= under || near_(x, y)) { quad(far_.v, at(p, x, y, kSkyT, x, y), at(p, X, y, kSkyT, X, y), at(p, X, Y, kSkyT, X, Y), at(p, x, Y, kSkyT, x, Y)); }
        o.fixed.push_back(std::move(far_));
    }
    if (o.floor) { std::vector<float> t; for (int x = 0; x < s.w; x += 4) t.push_back(backT(o, x, 0)); std::nth_element(t.begin(), t.begin() + t.size() / 2, t.end()); o.wallT = t[t.size() / 2]; }
    for (auto &k : props) o.fixed.push_back(std::move(k));
    ++o.geometry;
    paint(o, s);
}

void buildActors(RoomScene &o, const RoomSnapshot &s) {
    o.actors.clear(); o.veils.clear();
    int order = 0;
    Mesh title_;
    if (!o.title.empty()) {
        Mesh m; m.kind = Mesh::Prop; m.t = o.file.titleT; m.texW = s.w; m.texH = s.h; m.tex = s.picture;
        letters(m, o.p, o.title, s.w, s.h, 0, 0, m.t, .08f * m.t, s.palette.data()); title_ = std::move(m);
    }
    for (auto &a : s.actors) {
        ++order;
        Mesh m; m.kind = Mesh::Actor; m.id = a.id; m.texW = a.bw; m.texH = a.bh; m.tex = a.pixels; widen(m.tex, a.alpha, a.bw, a.bh); if (!a.rich.empty()) { m.rich = a.rich; widen(m.rich, a.alpha, a.bw, a.bh); }
        const auto *mask = a.zplane > 0 && a.zplane <= (int)s.masks.size() ? &s.masks[a.zplane - 1] : nullptr;     // the pixels that hide it
        const bool patch = a.box == -1 || s.game == "kyra1" && a.id > 5 && a.id < 17 && a.bw * a.bh > 40 && std::count(a.alpha.begin(), a.alpha.end(), 255) >= (std::ptrdiff_t)a.alpha.size() * 49 / 50;     // a full rectangle: a piece of the picture that changes (water, fire)
        if (patch || a.id != s.ego && std::any_of(o.file.painted.begin(), o.file.painted.end(), [&](auto &q) { return inside(q, a.bx + a.bw * .5f, a.by + a.bh * .5f); })) {
            m.t = kMaxT; const float lift = .012f + order * .0005f; Mesh soft; soft.kind = Mesh::Actor; soft.t = kMaxT; soft.texW = a.bw; soft.texH = a.bh; soft.veil = a.veil;
            auto under = [&](int x, int y) { const std::size_t i = (std::size_t)y * s.w + x; float b = !o.sky.empty() && o.sky[i] ? kSkyT : a.box == -1 ? std::min(backT(o, x + .5f, y + .5f), backT(o, x + .5f, y + 1.f)) : backT(o, x + .5f, y + .5f); for (auto &f : o.fixed) if (f.kind == Mesh::Prop && f.mask[i]) b = std::min(b, f.t - f.bulge); return b - lift; };
            for (Mesh *g : {&m, &soft}) if (g == &m || a.veil) for (int y = std::max(0, a.by); y < std::min(s.h, a.by + a.bh); ++y) for (int x = std::max(0, a.bx), e = std::min(s.w, a.bx + a.bw); x < e; ) {
                auto on = [&](int c) { const std::size_t j = (std::size_t)(y - a.by) * a.bw + c - a.bx; return (g == &m ? a.alpha[j] != 0 : (*a.veil)[j] != 0) && !(mask && (*mask)[(std::size_t)y * s.w + c]); };
                if (!on(x)) { ++x; continue; }
                const float b = under(x, y); int X = x + 1; while (X < e && X < x + 16 && on(X) && std::fabs(under(X, y) - b) < .004f) ++X;
                const float u = float(x - a.bx), v = float(y - a.by), U = float(X - a.bx); g->t = std::min(g->t, b);
                quad(g->v, at(o.p, x, y, b, u, v), at(o.p, X, y, b, U, v), at(o.p, X, y + 1, b, U, v + 1), at(o.p, x, y + 1, b, u, v + 1)); x = X;
            }
            if (!soft.v.empty()) { m.t = std::min(m.t, soft.t); o.veils.push_back(std::move(soft)); } o.actors.push_back(std::move(m)); continue;
        }
        std::vector<std::uint8_t> both; if (a.veil) { both = a.alpha; for (std::size_t i = 0; i < both.size(); ++i) both[i] |= (*a.veil)[i] >> 24 > 12; } const auto &there = a.veil ? both : a.alpha; const int step = a.veil ? 1 + (int)std::sqrt(a.bw * (float)a.bh / 40000) : 1;      // a veil may be as large as the room: a part of its dots will do
        float t = .93f, before = 0;            // `before`: the farthest thing in front of it
        if (!o.flat || o.file.present || !o.file.layers.empty()) {
            const int col = std::clamp(a.x, 0, s.w);
            t = o.file.cast > 0 ? o.file.cast : o.flat || o.file.tunnel ? .93f : backT(o, col, std::clamp<float>(a.y, 0, s.h - 1));
            // Must clear the wall and floor behind every pixel, and stay on the right side of every prop it meets.
            float lo = .5f, hi = kMaxT;
            for (int x = std::max(0, a.bx); x < std::min(s.w, a.bx + a.bw); ++x) hi = std::min(hi, backT(o, x, std::min(a.by + a.bh, s.h)) - .02f);
            for (auto &f : o.fixed) {
                if (f.kind != Mesh::Prop) continue;
                int hidden = 0, shown = 0;             // what the game does where they meet: a big thing (a boat) may hide a character here and carry another there
                for (int y = std::max(0, a.by); y < std::min(s.h, a.by + a.bh); y += step) for (int x = std::max(0, a.bx); x < std::min(s.w, a.bx + a.bw); x += step)
                    if (const std::size_t i = (std::size_t)y * s.w + x; f.mask[i] && there[(std::size_t)(y - a.by) * a.bw + x - a.bx]) ++(mask && (*mask)[i] ? hidden : shown);
                if (!hidden && !shown) continue;
                if (hidden && shown < 3 + hidden / 20) { lo = std::max(lo, f.t + .04f); before = std::max(before, f.t); } else hi = std::min(hi, f.t - f.bulge - .04f);
            }
            t = std::clamp(t, std::min(lo, hi), hi);
        }
        m.t = t - order * .0005f;   // the engine's drawing order decides ties
        // Drawn later over someone else: must be nearer.
        for (std::size_t j = 0; j < o.actors.size(); ++j) {
            const auto &q = s.actors[j]; bool meets = false;
            const int X0 = std::max(a.bx, q.bx), X1 = std::min(a.bx + a.bw, q.bx + q.bw), Y0 = std::max(a.by, q.by), Y1 = std::min(a.by + a.bh, q.by + q.bh);
            for (int y = Y0; y < Y1 && !meets; y += step) for (int x = X0; x < X1 && !meets; x += step) { const std::size_t k = (std::size_t)(y - q.by) * q.bw + x - q.bx; meets = there[(std::size_t)(y - a.by) * a.bw + x - a.bx] && (q.alpha[k] || (q.veil && (*q.veil)[k])); }
            if (meets) m.t = std::min(m.t, o.actors[j].t - o.actors[j].bulge - .02f);
        }
        if (a.veil) {                          // one flat card
            Mesh k; k.kind = Mesh::Actor; k.id = a.id; k.t = m.t - .004f; k.texW = a.bw; k.texH = a.bh; k.veil = a.veil;
            if (mask) {                        // what the game hides and nothing nearer does
                std::vector<std::uint8_t> cover((std::size_t)s.w * s.h); for (auto &f : o.fixed) if (f.kind == Mesh::Prop && f.t < m.t) for (std::size_t i = 0; i < cover.size(); ++i) cover[i] |= f.mask[i];
                std::vector<std::uint32_t> v(*a.veil); bool less = false; for (int y = std::max(0, a.by); y < std::min(s.h, a.by + a.bh); ++y) for (int x = std::max(0, a.bx); x < std::min(s.w, a.bx + a.bw); ++x) { const std::size_t i = (std::size_t)y * s.w + x; auto &c = v[(std::size_t)(y - a.by) * a.bw + x - a.bx]; if (c && (*mask)[i] && !cover[i]) { c = 0; less = true; } }
                if (less) k.veil = std::make_shared<const std::vector<std::uint32_t>>(std::move(v));
            }
            for (int x = 0, wide = 12 * std::max(1, o.p.scale); x < a.bw; x += wide) { const int X = std::min(a.bw, x + wide); const float l = (float)(a.bx + x), r_ = (float)(a.bx + X), y0 = (float)a.by, y1 = (float)(a.by + a.bh); quad(k.v, at(o.p, l, y0, k.t, (float)x, 0), at(o.p, r_, y0, k.t, (float)X, 0), at(o.p, r_, y1, k.t, (float)X, (float)a.bh), at(o.p, l, y1, k.t, (float)x, (float)a.bh)); }
            o.veils.push_back(std::move(k));
        }
        // Pixels the game hides, but nothing nearer does here (no room between two things, or a mask that is no thing at all): not drawn.
        std::vector<std::uint8_t> seen;
        if (mask) for (int y = std::max(0, a.by); y < std::min(s.h, a.by + a.bh); ++y) for (int x = std::max(0, a.bx); x < std::min(s.w, a.bx + a.bw); ++x) {
            const std::size_t i = (std::size_t)y * s.w + x, j = (std::size_t)(y - a.by) * a.bw + x - a.bx; if (!a.alpha[j] || !(*mask)[i]) continue;
            bool covered = false; for (auto &f : o.fixed) covered |= f.kind == Mesh::Prop && f.mask[i] && f.t < m.t;
            if (!covered) { if (seen.empty()) seen = a.alpha; seen[j] = 0; }
        }
        const auto &alpha = seen.empty() ? a.alpha : seen;
        if (o.file.thick > .058f) letters(m, o.p, alpha, a.bw, a.bh, a.bx, a.by, m.t - o.file.thick, o.file.thick, s.palette.data());    // a title scene
        else {
            std::vector<std::uint8_t> shadow; if (std::find(alpha.begin(), alpha.end(), 128) != alpha.end()) { shadow.resize(alpha.size()); for (std::size_t i = 0; i < alpha.size(); ++i) shadow[i] = alpha[i] == 128; }
            if (a.id >= 1000) cutout(m, o.p, alpha, a.bw, a.bh, a.bx, a.by, m.t, .015f, 0, 0);      // a picture thrown over the scene
            else if (shadow.empty()) cutout(m, o.p, alpha, a.bw, a.bh, a.bx, a.by, m.t, o.flat || o.file.tunnel ? .05f : .045f, 0, 0, nullptr, nullptr, kActorRound, m.t - before - .008f);
            else {                             // a shadow is flat
                std::vector<std::uint8_t> body(alpha); for (auto &v : body) if (v == 128) v = 0;
                cutout(m, o.p, body, a.bw, a.bh, a.bx, a.by, m.t, .045f, 0, 0, nullptr, nullptr, kActorRound, m.t - before - .008f);
                cutout(m, o.p, shadow, a.bw, a.bh, a.bx, a.by, m.t, 0, 0, 0);
            }
        }
        if (s.game == "gk1") for (auto &q : m.v) { const float dx = q.x - o.p.eyeX, dz = q.z - o.p.dist, d = (o.p.bend > 0 ? std::hypot(dx, dz) : -dz) / o.p.dist; m.bulge = std::max(m.bulge, m.t - d); }      // the lights on a car: in front of its roundness
        o.actors.push_back(std::move(m));
    }
    if (!title_.v.empty()) o.actors.push_back(std::move(title_));
    std::stable_sort(o.veils.begin(), o.veils.end(), [](auto &a, auto &b) { return a.t > b.t; });
}

void buildText(RoomScene &o, const RoomSnapshot &s) {
    const AsDrawn keep;
    o.text.clear();
    if (s.text.empty()) return;
    std::vector<std::uint8_t> on(s.text.size()); bool any = false;
    for (std::size_t i = 0; i < on.size(); ++i) { on[i] = s.text[i] != 0xFD; any |= on[i] != 0; }
    if (!any) return;
    Mesh m; m.kind = Mesh::Prop; m.t = .78f; for (auto *l : {&o.fixed, &o.actors}) for (auto &k : *l) if (k.kind == Mesh::Prop || k.kind == Mesh::Actor) m.t = std::min(m.t, k.t - k.bulge - .04f);
    m.t = std::max(m.t, .35f); m.texW = s.viewW; m.texH = s.h; m.tex = s.text;
    if (s.where) cutout(m, o.p, on, s.viewW, s.h, 0, 0, m.t, .035f * m.t, 0, 0);      // Sierra: windows, solid boards
    else letters(m, o.p, on, s.viewW, s.h, s.camLeft, 0, m.t, .05f * m.t, s.palette.data());
    o.text.push_back(std::move(m));
}

} // namespace

void lasso(const std::vector<Pt> &q, int w, int h, std::vector<std::uint8_t> &on) {
    on.assign((std::size_t)w * h, 0); if (q.size() < 3) return; std::vector<std::pair<float, int>> x;
    for (int y = 0; y < h; ++y) {
        const float Y = y + .5f; x.clear();
        for (std::size_t i = 0, j = q.size() - 1; i < q.size(); j = i++) if ((q[i].y > Y) != (q[j].y > Y)) x.push_back({q[j].x + (q[i].x - q[j].x) * (Y - q[j].y) / float(q[i].y - q[j].y), q[i].y > q[j].y ? 1 : -1});
        std::sort(x.begin(), x.end()); int turns = 0;
        for (std::size_t i = 0; i + 1 < x.size(); ++i) { turns += x[i].second; if (turns) for (int a = std::max(0, (int)std::ceil(x[i].first - .5f)), b = std::min(w, (int)std::ceil(x[i + 1].first - .5f)); a < b; ++a) on[(std::size_t)y * w + a] = 1; }
    }
}
float cutDepth(const RoomScene &s, const std::vector<std::uint8_t> &m) {
    float t = kMaxT; long all = 0; for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) if (m[(std::size_t)y * s.w + x]) { ++all; t = std::min(t, backT(s, x + .5f, y + 1.f) - .03f); }
    for (auto &k : s.fixed) if (k.kind == Mesh::Prop && k.mask.size() == m.size()) { long in = 0; for (std::size_t i = 0; i < m.size(); ++i) in += m[i] && k.mask[i]; if (in * 7 > all) t = std::min(t, k.t - k.bulge); }
    return std::max(.35f, t * .95f);
}

void roomPixel(const Perspective &p, const float q[3], float &col, float &row) {
    if (p.bend > 0) {
        const float x = q[0] - p.eyeX, z = p.dist - q[2], t = std::max(.01f, std::hypot(x, z) / p.dist);
        col = p.eyeX + std::atan2(x, z) / p.bend; row = p.horizon - (q[1] + p.horizon) / t; return;
    }
    const float t = std::max(.01f, (p.dist - q[2]) / p.dist);
    col = p.eyeX + (q[0] - p.eyeX) / t; row = p.horizon - (q[1] + p.horizon) / t;
}

bool besidePixel(const Perspective &p, const float o[3], const float d[3], float &col, float &row) {
    float k; if (p.bend > 0) { const float x = o[0] - p.eyeX, z = o[2] - p.dist, a = d[0] * d[0] + d[2] * d[2], b = x * d[0] + z * d[2], c = x * x + z * z - p.dist * p.dist, r = b * b - a * c; if (a < 1e-9f || r < 0) return false; k = (-b + std::sqrt(r)) / a; }
    else { if (d[2] > -1e-6f) return false; k = -o[2] / d[2]; } if (k <= 0) return false;
    const float q[3] = {o[0] + d[0] * k, o[1] + d[1] * k, o[2] + d[2] * k}; roomPixel(p, q, col, row); return true;
}
bool mouth(const RoomScene &scene, const RoomSnapshot &s, int actor, float q[3]) {
    if (!actor || s.actors.size() > scene.actors.size()) return false;
    for (std::size_t i = 0; i < s.actors.size(); ++i) if (const auto &a = s.actors[i]; a.id == actor && scene.actors[i].id == actor && a.bw > 0) {
        const Vtx v = at(scene.p, a.bx + a.bw * .5f, a.by + a.bh * .18f, scene.actors[i].t, 0, 0); q[0] = v.x; q[1] = v.y; q[2] = v.z; return true;
    }
    return false;
}
float loudness(const Perspective &p, const float m[3], const float e[3]) {
    const float d = std::hypot(m[0] - e[0], m[1] - e[1], m[2] - e[2]), home = std::hypot(m[0] - p.eyeX, m[1] + p.horizon, m[2] - p.dist);
    return std::clamp(std::pow(home / std::max(d, 1.f), .8f), .3f, 1.8f);
}

bool pick(const RoomScene &s, const float o[3], const float d[3], float &col, float &row, float *dist, const Mesh **which) {
    float best = 1e30f; const Mesh *at_ = nullptr;
    if (const Perspective &p = s.p; s.window > 0 && !noFrame && o[2] > p.dist * (1 - s.window)) {      // outside the frame there is nothing to point at
        if (d[2] > -1e-6f) return false; const float k = (p.dist * (1 - s.window) - o[2]) / d[2], x = p.eyeX + (o[0] + d[0] * k - p.eyeX) / s.window, y = p.horizon - (o[1] + d[1] * k + p.horizon) / s.window;
        if (x < 0 || y < 0 || x > s.w || y > s.h) return false;
    }
    auto test = [&](const Vtx &a, const Vtx &b, const Vtx &c) {
        const float e1[3] = {b.x - a.x, b.y - a.y, b.z - a.z}, e2[3] = {c.x - a.x, c.y - a.y, c.z - a.z};
        const float h[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
        const float k = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2]; if (std::fabs(k) < 1e-9f) return;
        const float q[3] = {o[0] - a.x, o[1] - a.y, o[2] - a.z}, u = (q[0] * h[0] + q[1] * h[1] + q[2] * h[2]) / k; if (u < -1e-5f || u > 1.00001f) return;
        const float r[3] = {q[1] * e1[2] - q[2] * e1[1], q[2] * e1[0] - q[0] * e1[2], q[0] * e1[1] - q[1] * e1[0]};
        const float v = (d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) / k; if (v < -1e-5f || u + v > 1.00001f) return;
        const float t = (e2[0] * r[0] + e2[1] * r[1] + e2[2] * r[2]) / k; if (t > 1e-3f && t < best) best = t;
    };
    for (auto *l : {s.solid ? s.solid.get() : &s.fixed, &s.actors}) for (auto &m : *l) for (std::size_t a = 0; a < m.v.size(); a += Mesh::kBlock) {
        if (const std::size_t n = a / Mesh::kBlock; n < m.box.size()) {
            float in = 0, out = best;
            for (int k = 0; k < 3 && in <= out; ++k) {
                const float lo = m.box[n][k] - .01f, hi = m.box[n][k + 3] + .01f;
                if (std::fabs(d[k]) < 1e-9f) { if (o[k] < lo || o[k] > hi) out = -1; continue; }
                const float q = (lo - o[k]) / d[k], r = (hi - o[k]) / d[k]; in = std::max(in, std::min(q, r)); out = std::min(out, std::max(q, r));
            }
            if (in > out) continue;
        }
        for (std::size_t i = a, z = std::min(a + Mesh::kBlock, m.v.size() - m.extra); i + 2 < z; i += 3) { const float had = best; test(m.v[i], m.v[i + 1], m.v[i + 2]); if (best < had) at_ = &m; }
    }
    if (best > 1e29f) return false;
    if (dist) *dist = best; if (which) *which = at_;
    const float q[3] = {o[0] + d[0] * best, o[1] + d[1] * best, o[2] + d[2] * best};
    roomPixel(s.p, q, col, row); return true;
}

void Perspective::ray(float col, float row, float d[3]) const {
    d[1] = horizon - row;
    if (bend > 0) { const float a = (col - eyeX) * bend; d[0] = dist * std::sin(a); d[2] = -dist * std::cos(a); }
    else { d[0] = col - eyeX; d[2] = -dist; }
}

float Perspective::floorT(float row) const {
    const float d = row - vanish;
    return d <= 0 ? kMaxT : std::min(kMaxT, (frontRow - vanish) / d);
}

void bounds(std::vector<Mesh> &l) {
        for (auto &m : l) {
            m.box.assign((m.v.size() + Mesh::kBlock - 1) / Mesh::kBlock, {1e9f, 1e9f, 1e9f, -1e9f, -1e9f, -1e9f});
            for (std::size_t i = 0; i < m.v.size(); ++i) { auto &b = m.box[i / Mesh::kBlock]; const float q[3] = {m.v[i].x, m.v[i].y, m.v[i].z}; for (int k = 0; k < 3; ++k) { b[k] = std::min(b[k], q[k]); b[k + 3] = std::max(b[k + 3], q[k]); } }
        }
}

void updateScene(RoomScene &o, const RoomSnapshot &s, const RoomSnapshot *prev, const std::string &roomDir) {
    if (s.deep) { updateDeep(o, s, roomDir); o.curved = smoothEdges; buildText(o, s); return; } if (o.deep) { o.deep = false; o.window = 0; o.fixed.clear(); o.solid = nullptr; }
    const bool same = prev && prev->room == s.room && prev->w == s.w && prev->h == s.h && o.room == s.room && !o.fixed.empty() && (o.p.bend > 0) == o.surround && o.curved == smoothEdges && o.cards == flatCards; o.curved = smoothEdges; o.cards = flatCards; const NoSides sides(o.cards);
    if (!same) {
        char name[32]; std::snprintf(name, sizeof name, "/%03d.room", s.room);
        const std::string own = ownRoomFile(s.game, s.room); o.file = loadRoomFile(own.empty() ? roomDir + name : own); o.wallAs = o.file.wall;
        for (auto &e : o.file.errors) std::fprintf(stderr, "room %d: %s\n", s.room, e.c_str());
        o.room = s.room; o.w = s.w; o.h = s.h; o.flat = !layout(o, s);
    }
    const unsigned rev = depthRevision(); const bool moved = !same || o.moved != rev;
    if (moved) { o.moved = rev; o.moves = depthMoves(s.game, s.room, roomDir); o.file.wall = o.wallAs; if (o.wallAs > 0) for (auto &q : o.moves) if (q.kind == DepthMove::Wall) o.file.wall = q.t;
        auto &l = o.file.layers; l.erase(std::remove_if(l.begin(), l.end(), [](auto &i) { return !i.cut.empty(); }), l.end()); for (auto &q : o.moves) if (q.kind == DepthMove::Cut && q.op == DepthMove::Move) { RoomFile::Layer k; k.name = "cut-out"; k.cut = q.name; k.t = q.t; l.push_back(std::move(k)); } }
    if (moved || (!o.flat && prev->masks != s.masks) || objectStates(o, s) != o.shown) { buildFixed(o, s); bounds(o.fixed); }
    else if (prev->richPicture != s.richPicture || prev->picture != s.picture) paint(o, s);
    refill(o, s);
    buildActors(o, s); bounds(o.actors);
    buildText(o, s);
}

RoomFile loadRoomFile(const std::string &path) {
    RoomFile f; std::ifstream in(path); if (!in) return f;
    f.present = true; std::string line; int no = 0;
    auto points = [](std::istringstream &i) { std::vector<Pt> r; std::string w; while (i >> w) { Pt q; if (std::sscanf(w.c_str(), "%d,%d", &q.x, &q.y) != 2) { i.setstate(std::ios::badbit); break; } r.push_back(q); } return r; };
    while (std::getline(in, line)) {
        ++no; if (auto c = line.find('#'); c != std::string::npos) line.resize(c);
        std::istringstream i(line); std::string k; if (!(i >> k)) continue;
        auto bad = [&] { f.errors.push_back("line " + std::to_string(no) + ": cannot read '" + line + "'"); };
        if (k == "eye") { f.hasEye = bool(i >> f.eye); if (!f.hasEye) bad(); }
        else if (k == "horizon") { f.hasHorizon = bool(i >> f.horizon); if (!f.hasHorizon) bad(); }
        else if (k == "front") { f.hasFront = bool(i >> f.front); if (!f.hasFront) bad(); }
        else if (k == "wall") { if (!(i >> f.wall)) bad(); }
        else if (k == "base") { f.base = points(i); if (f.base.size() < 2) bad(); }
        else if (k == "title") { if (i >> f.titleHue >> f.titleT) f.title = points(i); if (f.title.size() < 3) bad(); }
        else if (k == "open") f.open = true;
        else if (k == "indoors") f.indoors = true;
        else if (k == "bands") { std::string w; while (i >> w) if (w == "all") f.allBands = true; else f.bands.push_back(std::atoi(w.c_str())); }
        else if (k == "contour") { if (!(i >> f.contour)) bad(); }
        else if (k == "cast") { if (!(i >> f.cast) || f.cast <= 0) { f.cast = 0; bad(); } }
        else if (k == "thick") { if (!(i >> f.thick)) bad(); }
        else if (k == "plain") { f.plain.push_back(points(i)); if (f.plain.back().size() < 3) { f.plain.pop_back(); bad(); } }
        else if (k == "local") { f.local.push_back(points(i)); if (f.local.back().size() < 3) { f.local.pop_back(); bad(); } }
        else if (k == "painted") { f.painted.push_back(points(i)); if (f.painted.back().size() < 3) { f.painted.pop_back(); bad(); } }
        else if (k == "round") { if (!(i >> (f.layers.empty() ? f.round : f.layers.back().round))) bad(); }
        else if (k == "sky") { f.sky.push_back(points(i)); if (f.sky.back().size() < 3) { f.sky.pop_back(); bad(); } }
        else if (k == "tunnel") { std::string c; f.tunnel = bool(i >> c >> f.radius) && std::sscanf(c.c_str(), "%d,%d", &f.centre.x, &f.centre.y) == 2; if (!f.tunnel) bad(); }
        else if (k == "layer") {
            RoomFile::Layer l; std::string how, a, b; bool ok = bool(i >> l.name >> how);
            if (ok && how == "slant") { ok = bool(i >> a >> l.ta >> b >> l.tb) && std::sscanf(a.c_str(), "%d,%d", &l.a.x, &l.a.y) == 2 && std::sscanf(b.c_str(), "%d,%d", &l.b.x, &l.b.y) == 2 && l.ta > 0 && l.tb > 0; l.slant = true; }
            else ok = ok && (how == "t" ? bool(i >> l.t) && l.t > 0 : how == "stand" && bool(i >> l.stand));
            if (ok) f.layers.push_back(l); else bad();
        }
        else if (k == "object" && !f.layers.empty()) { if (!(i >> f.layers.back().object)) bad(); }
        else if ((k == "poly" || k == "around" || k == "mask" || k == "keep" || k == "drop") && !f.layers.empty()) {
            auto q = points(i); auto &l = f.layers.back();
            const bool shape = k == "poly" || k == "around" || k == "mask"; if (q.empty() || (shape && q.size() < 3)) bad(); else if (shape) l.polys.push_back({q, k == "around", k == "mask"}); else { auto &d = k == "keep" ? l.keep : l.drop; d.insert(d.end(), q.begin(), q.end()); }
        } else bad();
    }
    return f;
}

std::vector<Mesh> pieces(const std::vector<UiPiece> &l, bool centred, int screenW, int screenH) {
    const AsDrawn keep; std::vector<Mesh> r; Perspective p; p.scale = std::max(1, screenW / 320); p.dist = 600.f * p.scale; p.eyeX = centred ? 0 : screenW / 2; p.horizon = centred ? 0 : screenH / 2;
    // Windows of the game (3000 and up) may lie on one another: each stands a little in front of those it covers.
    std::vector<int> level(l.size()); for (std::size_t i = 0; i < l.size(); ++i) if (!centred && l[i].id >= 3000) for (std::size_t k = 0; k < i; ++k) if (auto &a = l[i], &b = l[k]; b.id >= 3000 && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h) level[i] = std::max(level[i], level[k] + 1);
    for (auto &u : l) {
        const float T = 1 - 6 * std::min(level[&u - l.data()], 8) / p.dist;
        Mesh m; m.kind = Mesh::Prop; m.id = u.id; m.texW = u.w; m.texH = u.h; m.tex = u.pixels; m.rich = u.rich; const std::size_t n = u.pixels.size();
        int l = u.w, rr = 0, tt = u.h, bb = 0; for (std::size_t i = 0; i < n; ++i) if (u.alpha[i]) { const int a = (int)i % u.w, b = (int)i / u.w; l = std::min(l, a); rr = std::max(rr, a + 1); tt = std::min(tt, b); bb = std::max(bb, b + 1); }
        const int x = centred ? -(l + rr) / 2 : u.x, y = centred ? -(tt + bb) / 2 : u.y;
        const float unit = 1 / p.dist;                                        // one pixel of depth
        if (u.w > 100 * p.scale || u.veil) {
            m.t = T; cutout(m, p, u.alpha, u.w, u.h, x, y, T, 10 * unit, 0, 0, nullptr, nullptr, 3); r.push_back(std::move(m));
            if (u.veil) { Mesh k; k.kind = Mesh::Prop; k.id = u.id; k.t = T; k.texW = u.w; k.texH = u.h; k.veil = u.veil; const float X = (float)(x + u.w), Y = (float)(y + u.h); quad(k.v, at(p, (float)x, (float)y, T, 0, 0), at(p, X, (float)y, T, (float)u.w, 0), at(p, X, Y, T, (float)u.w, (float)u.h), at(p, (float)x, Y, T, 0, (float)u.h)); r.push_back(std::move(k)); }
            continue;
        }      // the big box
        // A tile with a symbol on it: the symbol is what has none of the colours along the tile's edge. No tile: all of it.
        bool edge[256] = {}; int on = 0; for (std::size_t i = 0; i < n; ++i) on += u.alpha[i] != 0;
        const bool tile = on > .72f * n; std::vector<std::uint8_t> top(n);
        if (tile) for (int b = 0; b < u.h; ++b) for (int a = 0; a < u.w; ++a) if ((a < 3 || b < 3 || a >= u.w - 5 || b >= u.h - 4) && u.alpha[(std::size_t)b * u.w + a]) edge[u.pixels[(std::size_t)b * u.w + a]] = true;
        for (std::size_t i = 0; i < n; ++i) top[i] = u.alpha[i] && !(tile && edge[u.pixels[i]]);
        const float lift = tile ? 5 : !centred && u.id >= 23 && u.id <= 28 ? 3 : 0; m.t = T - lift * unit;
        if (tile) cutout(m, p, u.alpha, u.w, u.h, x, y, T - 2 * unit, 2 * unit, 0, 0);
        cutout(m, p, top, u.w, u.h, x, y, T - lift * unit, 4 * unit, 0, 0, nullptr, nullptr, 7); r.push_back(std::move(m));
    }
    for (auto &m : r) for (auto &v : m.v) { v.x -= p.eyeX; v.y += p.horizon; }      // the middle of the screen is 0,0
    return r;
}

// The border of `on` (w * h), just inside it.
static void border(const std::vector<std::uint8_t> &on, int w, int h, std::vector<std::uint8_t> &out) {
    auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && on[(std::size_t)y * w + x]; };
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (in(x, y) && !(in(x - 1, y) && in(x + 1, y) && in(x, y - 1) && in(x, y + 1))) out[(std::size_t)y * w + x] = 1;
}
// Everything that cannot be reached from the edge without crossing `on`: closes the holes in a shape.
namespace {
void closeHoles(std::vector<std::uint8_t> &on, int w, int h) {
    std::vector<std::uint8_t> out(on.size()); std::vector<int> todo;
    auto go = [&](int x, int y) { if (x < 0 || y < 0 || x >= w || y >= h) return; const int i = y * w + x; if (!on[i] && !out[i]) { out[i] = 1; todo.push_back(i); } };
    for (int x = 0; x < w; ++x) { go(x, 0); go(x, h - 1); } for (int y = 0; y < h; ++y) { go(0, y); go(w - 1, y); }
    while (!todo.empty()) { const int i = todo.back(); todo.pop_back(); go(i % w - 1, i / w); go(i % w + 1, i / w); go(i % w, i / w - 1); go(i % w, i / w + 1); }
    for (std::size_t i = 0; i < on.size(); ++i) on[i] = !out[i];
}
}
Glow outline(const RoomScene &o, const RoomSnapshot &s, int object, int actor) {
    Glow g;
    if (actor && o.deep) { g.actor = actor; g.w = g.h = 1; g.px.assign(1, 1); return g; }      // a solid body: the renderer draws the line around it
    if (actor) {
        for (auto &a : s.actors) if (a.id == actor && a.bw > 0 && a.bh > 0) {
            std::vector<std::uint8_t> on((std::size_t)a.bw * a.bh); for (std::size_t i = 0; i < on.size(); ++i) on[i] = a.alpha[i] == 255;
            closeHoles(on, a.bw, a.bh); g.actor = actor; g.w = a.bw; g.h = a.bh; g.px.assign(on.size(), 0); border(on, g.w, g.h, g.px);
        }
        return g;
    }
    const RoomObject *k = nullptr; for (auto &i : s.objects) if (i.id == object) k = &i;
    if (!k || s.w != o.w || s.h != o.h) return g;
    const int x0 = std::max(0, k->x), y0 = std::max(0, k->y), x1 = std::min(s.w, k->x + k->w), y1 = std::min(s.h, k->y + k->h), W = x1 - x0, H = y1 - y0;
    if (W < 2 || H < 2) return g;
    const std::size_t n = (std::size_t)s.w * s.h; const float rect = (float)W * H;
    std::vector<std::uint8_t> shape; float best = .45f;
    if (k->area.size() == (std::size_t)k->w * k->h && W == k->w && H == k->h) { best = 2; shape.assign(n, 0); for (int y = 0; y < H; ++y) std::copy_n(&k->area[(std::size_t)y * W], W, &shape[(std::size_t)(y + y0) * s.w + x0]); }                            // how well a shape fills the object's rectangle and nothing else
    if (s.clean.size() == n && s.picture.size() == n) {                            // the game draws it over the empty room
        std::vector<std::uint8_t> on((std::size_t)W * H); for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const std::size_t i = (std::size_t)(y + y0) * s.w + x + x0; on[(std::size_t)y * W + x] = s.clean[i] != s.picture[i]; }
        closeHoles(on, W, H); const float q = std::count(on.begin(), on.end(), 1) / rect;
        if (q > best - .15f) { best = std::max(best, q); shape.assign(n, 0); for (int y = 0; y < H; ++y) std::copy_n(&on[(std::size_t)y * W], W, &shape[(std::size_t)(y + y0) * s.w + x0]); }
    }
    for (auto &m : o.fixed) if (m.kind == Mesh::Prop && m.mask.size() == n) {      // or a layer has just its shape
        int all = 0, in = 0; for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) if (m.mask[(std::size_t)y * s.w + x]) { ++all; in += x >= x0 && x < x1 && y >= y0 && y < y1; }
        const float q = in / (rect + all - in); if (q > best) { best = q; shape.resize(n); for (std::size_t i = 0; i < n; ++i) shape[i] = m.mask[i] != 0; }
    }
    if (shape.empty()) {                                                          // painted into the background: its rectangle
        if (rect > .5f * s.viewW * s.h) return g;                                  // a whole wall or the sky: a frame around everything says nothing
        shape.assign(n, 0); for (int y = y0; y < y1; ++y) std::fill_n(&shape[(std::size_t)y * s.w + x0], W, 1);
    }
    g.w = s.w; g.h = s.h; g.px.assign(n, 0); border(shape, s.w, s.h, g.px);
    for (std::size_t i = 0; i < n; ++i) if (g.px[i]) g.px[i] = Glow::Near | (o.hole.size() == n && o.hole[i] ? 0 : o.sky.size() == n && o.sky[i] ? Glow::Far : Glow::Back);   // not again behind what covers it
    return g;
}

std::vector<std::uint8_t> surroundings(const RoomScene &s, const std::vector<std::uint8_t> &picture) {
    auto r = picture; if (r.size() != (std::size_t)s.w * s.h) return r;
    for (auto &q : s.file.local) { const std::uint8_t c = picture[(std::size_t)std::clamp(q[0].y, 0, s.h - 1) * s.w + std::clamp(q[0].x, 0, s.w - 1)]; for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) if (inside(q, x + .5f, y + .5f)) r[(std::size_t)y * s.w + x] = c; }
    return r;
}

} // namespace rds
