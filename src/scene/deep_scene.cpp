// SPDX-License-Identifier: GPL-3.0-or-later
// Blade Runner: rooms whose every dot has its real distance.
//
// Front layer: all dots, torn apart where the distance jumps. Back layer: what the nearer things hide, continued from beside them (mirrored
// at the tear, the surface going on as it was), and everything else a little farther away, so that no gap is ever black.
#include "deep_scene.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace rds {
struct DeepWork { std::vector<int> from; std::vector<float> made, hand; std::vector<std::uint8_t> wall; };
namespace {
#ifdef __ANDROID__
constexpr float kFit = .008f;
#else
constexpr float kFit = .003f;
#endif
struct Grid {
    int w, h; const std::vector<float> &n; float tear;           // 1 / t per dot
    std::vector<std::uint8_t> cut;                               // 1: torn from the dot to the right; 2: from the one below
    std::vector<float> corner; std::vector<std::uint8_t> clean;  // where four dots meet: the middle of them; is nothing torn there
    float at(int x, int y) const { return n[(std::size_t)y * w + x]; }
    static bool torn(float before, float a, float b, float after, float tear) {
        const float d = std::fabs(a - b); if (d < tear * std::max(a, b)) return false;
        const float s = b > a ? 1.f : -1.f; return d > 2.6f * std::max({0.f, s * (a - before), s * (after - b)});      // (a thin wire goes up and down again) // a steep surface changes evenly, 1/t even in equal steps
    }
    Grid(const std::vector<float> &v, int W, int H, float k) : w(W), h(H), n(v), tear(k), cut((std::size_t)W * H), corner((std::size_t)(W + 1) * (H + 1)), clean(corner.size(), 1) {
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const float a = at(x, y); std::uint8_t c = 0;
            if (x + 1 < w) c |= torn(x ? at(x - 1, y) : a, a, at(x + 1, y), x + 2 < w ? at(x + 2, y) : at(x + 1, y), tear);
            if (y + 1 < h) c |= torn(y ? at(x, y - 1) : a, a, at(x, y + 1), y + 2 < h ? at(x, y + 2) : at(x, y + 1), tear) << 1;
            if (c) { cut[(std::size_t)y * w + x] = c; const std::size_t q = (std::size_t)y * (w + 1) + x; if (c & 1) clean[q + 1] = clean[q + w + 2] = 0; if (c & 2) clean[q + w + 1] = clean[q + w + 2] = 0; }
        }
        for (int y = 0; y <= h; ++y) for (int x = 0; x <= w; ++x) { const int l = std::max(0, x - 1), r = std::min(w - 1, x), t = std::max(0, y - 1), b = std::min(h - 1, y); corner[(std::size_t)y * (w + 1) + x] = (at(l, t) + at(r, t) + at(l, b) + at(r, b)) * .25f; }
    }
    // A corner as the dot x, y sees it (cx, cy: 0 or 1): only the dots it hangs together with count.
    float seen(int x, int y, int cx, int cy) const {
        const std::size_t q = (std::size_t)(y + cy) * (w + 1) + x + cx; if (clean[q]) return corner[q];
        const int X = x + (cx ? 1 : -1), Y = y + (cy ? 1 : -1); const bool ix = X >= 0 && X < w, iy = Y >= 0 && Y < h; const int l = std::min(x, X), t = std::min(y, Y);
        const bool a = ix && !(cut[(std::size_t)y * w + l] & 1), b = iy && !(cut[(std::size_t)t * w + x] & 2); float s = at(x, y); int k = 1;
        if (a) { s += at(X, y); ++k; } if (b) { s += at(x, Y); ++k; }
        if (ix && iy && ((a && !(cut[(std::size_t)t * w + X] & 2)) || (b && !(cut[(std::size_t)Y * w + l] & 1)))) { s += at(X, Y); ++k; }
        return s / k;
    }
};
void mesh(Mesh &m, const Perspective &p, const Grid &g, float fit) {
    auto put = [&](int x, int y, int s, const float c[4]) {
        const int X = std::min(x + s, g.w), Y = std::min(y + s, g.h); Vtx v[4]; const int q[4][2] = {{x, y}, {X, y}, {X, Y}, {x, Y}};
        for (int i = 0; i < 4; ++i) { const float t = deep(1 / std::max(c[i], 1e-3f)); v[i] = {p.eyeX + t * (q[i][0] - p.eyeX), -p.horizon + t * (p.horizon - q[i][1]), p.dist - t * p.dist, (float)q[i][0], (float)q[i][1], 1}; }
        m.v.insert(m.v.end(), {v[0], v[1], v[2], v[0], v[2], v[3]});
    };
    auto even = [&](int x, int y, int s, float c[4]) {
        const int X = std::min(x + s, g.w), Y = std::min(y + s, g.h);
        c[0] = g.seen(x, y, 0, 0); c[1] = g.seen(X - 1, y, 1, 0); c[2] = g.seen(X - 1, Y - 1, 1, 1); c[3] = g.seen(x, Y - 1, 0, 1); if (s == 1) return true;
        for (int b = y; b < Y; ++b) for (int a = x; a < X; ++a) if (const std::uint8_t k = g.cut[(std::size_t)b * g.w + a]; k && ((k & 1 && a + 1 < X) || (k & 2 && b + 1 < Y))) return false;
        const float iw = 1.f / (X - x), ih = 1.f / (Y - y);
        for (int b = y; b < Y; ++b) { const float v = (b + .5f - y) * ih, l = c[0] + (c[3] - c[0]) * v, r = c[1] + (c[2] - c[1]) * v; for (int a = x; a < X; ++a) { const float want = l + (r - l) * (a + .5f - x) * iw, is = g.at(a, b); if (std::fabs(want - is) > fit * is) return false; } }
        return true;
    };
    auto go = [&](auto &self, int x, int y, int s) -> void { if (x >= g.w || y >= g.h) return; float c[4]; if (even(x, y, s, c)) { put(x, y, s, c); return; } s /= 2; self(self, x, y, s); self(self, x + s, y, s); self(self, x, y + s, s); self(self, x + s, y + s, s); };
    for (int y = 0; y < g.h; y += 32) for (int x = 0; x < g.w; x += 32) go(go, x, y, 32);
}
// The layer behind: coarse, every corner as far away as the farthest dot around it, so that it never comes through the front.
void sheet(Mesh &m, const Perspective &p, const std::vector<float> &n, int w, int h) {
    constexpr int S = 4; const int W = w / S, H = h / S; std::vector<float> c((std::size_t)(W + 1) * (H + 1)), low((std::size_t)W * H);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { float k = 1e9f; for (int b = 0; b < S; ++b) for (int a = 0; a < S; ++a) k = std::min(k, n[(std::size_t)(y * S + b) * w + x * S + a]); low[(std::size_t)y * W + x] = k; }
    for (int y = 0; y <= H; ++y) for (int x = 0; x <= W; ++x) { float k = 1e9f; for (int b = std::max(0, y - 1); b <= std::min(H - 1, y); ++b) for (int a = std::max(0, x - 1); a <= std::min(W - 1, x); ++a) k = std::min(k, low[(std::size_t)b * W + a]); c[(std::size_t)y * (W + 1) + x] = k; }
    auto C = [&](int x, int y) { return c[(std::size_t)y * (W + 1) + x]; };
    auto at = [&](int x, int y) { const float t = deep(1 / std::max(C(x, y), 1e-3f)); return Vtx{p.eyeX + t * (x * S - p.eyeX), -p.horizon + t * (p.horizon - y * S), p.dist - t * p.dist, (float)x * S, (float)y * S, 1}; };
    for (int y = 0; y < H; y += 8) for (int x = 0; x < W; x += 8) {
        auto go = [&](auto &self, int x, int y, int s) -> void {
            const int X = std::min(x + s, W), Y = std::min(y + s, H); if (x >= W || y >= H) return;
            if (s > 1) for (int b = y; b <= Y; ++b) for (int a = x; a <= X; ++a) { const float u = (a - x) / (float)(X - x), v = (b - y) / (float)(Y - y), k = (C(x, y) * (1 - u) + C(X, y) * u) * (1 - v) + (C(x, Y) * (1 - u) + C(X, Y) * u) * v; if (std::fabs(k - C(a, b)) > .012f * C(a, b)) { const int q = s / 2; self(self, x, y, q); self(self, x + q, y, q); self(self, x, y + q, q); self(self, x + q, y + q, q); return; } }
            const Vtx a = at(x, y), b = at(X, y), d = at(X, Y), e = at(x, Y); m.v.insert(m.v.end(), {a, b, d, a, d, e});
        }; go(go, x, y, 8);
    }
}
// Past the edges of the picture: every surface goes on as it was, with the colours mirrored. Only seen through a frame, by somebody who leans.
void margin(Mesh &m, const Perspective &p, const std::vector<float> &n, int w, int h, float from) {
    constexpr int S = 8, P = 160, In = 16; const std::size_t had = m.v.size();
    auto at = [&](int x, int y) {
        const int cx = std::clamp(x, 0, w - 1), cy = std::clamp(y, 0, h - 1); const float v = n[(std::size_t)cy * w + cx]; float s = v;
        auto on = [&](int ix, int iy, int out) { const float in = n[(std::size_t)iy * w + ix]; if (std::fabs(in - v) < .25f * v) s += (v - in) / In * out; };
        if (x < 0) on(In, cy, -x); else if (x > w) on(w - 1 - In, cy, x - w); if (y < 0) on(cx, In, -y); else if (y > h) on(cx, h - 1 - In, y - h);
        const float t = deep(1 / std::max(std::clamp(s, v * .55f, v * 1.8f), 1 / 18.f));
        return Vtx{p.eyeX + t * (x - p.eyeX), -p.horizon + t * (p.horizon - y), p.dist - t * p.dist, (float)(x < 0 ? -x : x > w ? 2 * w - x : x), (float)(y < 0 ? -y : y > h ? 2 * h - y : y), 1};
    };
    for (int y = -P; y < h + P; y += S) for (int x = -P; x < w + P; x += S) { if (x >= 0 && y >= 0 && x < w && y < h) continue; const Vtx a = at(x, y), b = at(x + S, y), c = at(x + S, y + S), d = at(x, y + S);
        if (p.dist - std::min({a.z, b.z, c.z, d.z}) < from * p.dist) continue;      // before the frame: a pillar must not grow across the view
        m.v.insert(m.v.end(), {a, b, c, a, c, d}); }
    m.extra = m.v.size() - had;
}
// Where the frame stands: about as far away as the nearer part of what touches the edges.
float frameAt(const std::vector<float> &n, int w, int h) {
    std::vector<float> e; for (int x = 0; x < w; ++x) { e.push_back(n[x]); e.push_back(n[(std::size_t)(h - 1) * w + x]); } for (int y = 0; y < h; ++y) { e.push_back(n[(std::size_t)y * w]); e.push_back(n[(std::size_t)y * w + w - 1]); }
    const std::size_t k = e.size() * 65 / 100; std::nth_element(e.begin(), e.begin() + k, e.end()); return std::clamp(deep(1 / std::max(e[k], 1e-3f)), .5f, 2.5f);
}
// Dots without a distance. A part that touches the edge of the picture is something right before the camera: flat, nearer than all around
// it. Others, and those inside a `plain` outline of the room file (walls and roofs the makers cut off with a straight line), go on from what
// is around them. `layer name t N` with outlines in a room file sets a distance by hand.
bool within(const std::vector<Pt> &q, float x, float y) { bool in = false; for (std::size_t i = 0, j = q.size() - 1; i < q.size(); j = i++) if ((q[i].y > y) != (q[j].y > y) && x < (q[j].x - q[i].x) * (y - q[i].y) / (float)(q[j].y - q[i].y) + q[i].x) in = !in; return in; }
void complete(DeepWork &k_, const RoomFile &file, std::vector<float> &n, int w, int h) {
    const std::size_t N = n.size(); std::size_t open = 0;
    // "Behind everybody": sky, unless it is inside a `plain` outline.
    if (k_.wall.size() != N) { k_.wall.assign(N, 0); for (auto &q : file.plain) { const std::uint8_t all = within(q, 1, 1) && within(q, w - 1.f, h - 1.f) && within(q, 1, h - 1.f) && within(q, w - 1.f, 1) ? 2 : 1; for (std::size_t i = 0; i < N; ++i) if (!k_.wall[i] && within(q, i % w + .5f, i / w + .5f)) k_.wall[i] = all; } }      // 2, the whole picture: not for what stands before the camera
    for (std::size_t i = 0; i < N; ++i) if (n[i] <= 0) n[i] = k_.wall[i] ? 98.f : 1 / 18.f; bool known = k_.made.size() == N; for (std::size_t i = 0; i < N; ++i) if (n[i] > 50) { ++open; if (known && k_.made[i] <= 0) known = false; }
    if (!open) return; if (known) { for (std::size_t i = 0; i < N; ++i) if (n[i] > 50) n[i] = k_.made[i]; return; }
    std::vector<float> r(N, 0.f); std::vector<std::uint8_t> kind(N, 0); std::vector<int> part, edge;      // kind: 1 has a value now, 2 goes on from around
    for (std::size_t i = 0; i < N; ++i) if (n[i] > 50 && (k_.wall[i] == 1 || n[i] < 98.5f)) kind[i] = 2;
    for (std::size_t s = 0; s < N; ++s) if (n[s] > 50 && !kind[s]) {
        part.assign(1, (int)s); edge.clear(); kind[s] = 3; int rim = 0;
        for (std::size_t k = 0; k < part.size(); ++k) { const int i = part[k], x = i % w, y = i / w; const int nb[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}}; for (auto &q : nb) { if (q[0] < 0 || q[1] < 0 || q[0] >= w || q[1] >= h) { ++rim; continue; } const int j = q[1] * w + q[0]; if (n[j] > 50) { if (!kind[j]) { kind[j] = 3; part.push_back(j); } } else edge.push_back(j); } }
        if (rim < 12 || edge.empty()) { for (int i : part) kind[i] = 2; continue; }
        std::vector<float> e; for (int i : edge) e.push_back(n[i]); const std::size_t k = e.size() * 93 / 100; std::nth_element(e.begin(), e.begin() + k, e.end()); const float v = std::min(5.f, e[k] * 1.12f); for (int i : part) { r[i] = v; kind[i] = 1; }
    }
    // Goes on from around: first the nearest value, coarse to fine, then evened out.
    std::vector<float> v(N); std::vector<std::uint8_t> ok(N); for (std::size_t i = 0; i < N; ++i) { v[i] = n[i] > 50 ? r[i] : n[i]; ok[i] = kind[i] != 2; }
    auto level = [&](auto &self, std::vector<float> &v, std::vector<std::uint8_t> &ok, int w, int h) -> void {
        if (w > 4 && h > 4) {
            const int W = (w + 1) / 2, H = (h + 1) / 2; std::vector<float> V((std::size_t)W * H); std::vector<std::uint8_t> K(V.size());
            for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { float s = 0; int k = 0; for (int b = y * 2; b < std::min(h, y * 2 + 2); ++b) for (int a = x * 2; a < std::min(w, x * 2 + 2); ++a) if (ok[(std::size_t)b * w + a]) { s += v[(std::size_t)b * w + a]; ++k; } if (k) { V[(std::size_t)y * W + x] = s / k; K[(std::size_t)y * W + x] = 1; } }
            self(self, V, K, W, H); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (const std::size_t i = (std::size_t)y * w + x; !ok[i]) v[i] = V[(std::size_t)(y / 2) * W + x / 2];
        }
        for (int pass = 0; pass < 24; ++pass) for (int y = 0; y < h; ++y) for (int x = (y + pass) & 1; x < w; x += 2) if (const std::size_t i = (std::size_t)y * w + x; !ok[i]) { float s = 0; int k = 0; if (x) { s += v[i - 1]; ++k; } if (x + 1 < w) { s += v[i + 1]; ++k; } if (y) { s += v[i - w]; ++k; } if (y + 1 < h) { s += v[i + w]; ++k; } v[i] = s / k; }
    };
    // What stands before the camera must not pull the walls towards it.
    for (std::size_t i = 0; i < N; ++i) if (kind[i] == 1) ok[i] = 0;
    {   // nor things that only stand in front of them: of the values around, the farther ones count
        auto left = [&](int i) { return n[i] > 97.5f && n[i] < 98.5f; }; std::vector<float> e; std::vector<int> at; for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (const int i = y * w + x; ok[i] && ((x && left(i - 1)) || (x + 1 < w && left(i + 1)) || (y && left(i - w)) || (y + 1 < h && left(i + w)))) { e.push_back(v[i]); at.push_back(i); }
        if (e.size() > 20) {
            std::nth_element(e.begin(), e.begin() + e.size() * 2 / 5, e.end()); const float m = e[e.size() * 2 / 5] * 1.2f; std::vector<int> go; for (int i : at) if (v[i] > m) { ok[i] = 0; go.push_back(i); }
            for (std::size_t k = 0; k < go.size(); ++k) { const int i = go[k], x = i % w, y = i / w; const int nb[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}}; for (auto &q : nb) if (q[0] >= 0 && q[1] >= 0 && q[0] < w && q[1] < h) if (const int j = q[1] * w + q[0]; ok[j] && v[j] > m) { ok[j] = 0; go.push_back(j); } }
        }
    }
    level(level, v, ok, w, h);
    k_.made.assign(N, 0.f); for (std::size_t i = 0; i < N; ++i) if (n[i] > 50) n[i] = k_.made[i] = kind[i] == 1 ? r[i] : std::clamp(v[i], 1 / 18.f, 6.f);
}
// Behind the tears: for every dot the one whose colour shows there, and the distance.
void behind(const Grid &g, std::vector<int> &from, std::vector<float> &far_) {
    const int w = g.w, h = g.h; const std::size_t n = g.n.size(); from.resize(n); far_.resize(n); for (std::size_t i = 0; i < n; ++i) { from[i] = (int)i; far_[i] = g.n[i] * .97f; }
    struct Go { int i, seed; }; std::vector<Go> now, next; std::vector<int> seed(n, -1);
    auto start = [&](int f, int b) { if (seed[f] < 0 || g.n[b] < g.n[seed[f]]) { if (seed[f] < 0) now.push_back({f, b}); seed[f] = b; } };      // the farther of two neighbours goes on behind the nearer
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (const int i = y * w + x; const std::uint8_t c = g.cut[i]) for (int k = 1; k < 3; ++k) if (c & k) { const int j = i + (k == 1 ? 1 : w); if (g.n[i] > g.n[j]) start(i, j); else start(j, i); }
    // Two dots away from the tear: the dots right beside it have a little of the other's colour.
    for (auto &k : now) { int s = seed[k.i]; const int dx = s % w - k.i % w, dy = s / w - k.i / w; for (int step = 0; step < 2; ++step) { const int x = s % w + dx, y = s / w + dy; if (x < 0 || y < 0 || x >= w || y >= h) break; const int q = y * w + x; if (std::fabs(g.n[q] - g.n[s]) > .06f * g.n[s]) break; s = q; } k.seed = s; }
    for (auto &k : now) seed[k.i] = k.seed;
    for (int ring = 0; !now.empty() && ring < 260; ++ring) {
        next.clear();
        for (auto &k : now) {
            const int x = k.i % w, y = k.i / w, sx = k.seed % w, sy = k.seed / w; int src = k.seed; const float base = g.n[k.seed]; float d = base;
            for (float r : {1.f, .5f, .25f}) { const int mx = sx + (int)std::lround((sx - x) * r), my = sy + (int)std::lround((sy - y) * r); if (mx < 0 || my < 0 || mx >= w || my >= h) continue; const int q = my * w + mx; if (g.n[q] > base * 1.25f || g.n[q] < base * .75f) continue; src = q; d = base + (base - g.n[q]) / r; break; }
            d = std::clamp(d, base * .6f, std::min(base * 1.2f, g.n[k.i] * .97f)); from[k.i] = src; far_[k.i] = d;
            const int nb[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}}; for (auto &q : nb) if (q[0] >= 0 && q[1] >= 0 && q[0] < w && q[1] < h) if (const int j = q[1] * w + q[0]; seed[j] < 0 && g.n[j] > base * 1.04f) { seed[j] = k.seed; next.push_back({j, k.seed}); }
        }
        now.swap(next);
    }
    // Two sides meet somewhere in the middle: even out the distances there.
    std::vector<float> t(far_); for (int pass = 0; pass < 2; ++pass) { for (int y = 1; y + 1 < h; ++y) for (int x = 1; x + 1 < w; ++x) if (const int i = y * w + x; from[i] != i) { const float a = far_[i]; float s = a; int k = 1; for (int j : {i - 1, i + 1, i - w, i + w}) if (std::fabs(far_[j] - a) < .15f * a) { s += far_[j]; ++k; } t[i] = s / k; } far_.swap(t); }
}
}

void updateDeep(RoomScene &o, const RoomSnapshot &s, const std::string &roomDir) {
    const Deep &d = *s.deep; const std::size_t n = (std::size_t)d.w * d.h; if (d.rgb.size() != n || !d.near_ || d.near_->size() != n) return;
    const bool fresh = o.room != s.room || o.fixed.size() != 2 || !o.deep || o.shape != d.shape || o.p.dist != d.dist || (o.window > 0) != (flatCards || movieCards);
    if (!o.work) o.work = std::make_shared<DeepWork>(); DeepWork &k_ = *o.work;
    if (o.room != s.room || !o.deep) { char name[32]; std::snprintf(name, sizeof name, "/%03d.room", s.room % 1000); o.file = loadRoomFile(roomDir + name); for (auto &e : o.file.errors) std::fprintf(stderr, "room %d: %s\n", s.room, e.c_str()); k_.made.clear(); k_.hand.clear(); k_.wall.clear();
        for (auto &l : o.file.layers) if (l.t > 0) { k_.hand.resize(n, 0.f); for (auto &q : l.polys) for (std::size_t i = 0; i < n; ++i) if (!k_.hand[i] && within(q.q, i % d.w + .5f, i / d.w + .5f)) k_.hand[i] = 1 / l.t; } }
    o.deep = true; o.room = s.room; o.w = d.w; o.h = d.h; o.flat = o.floor = false; o.title.clear(); o.sky.clear(); o.hole.clear(); o.bare.clear();
    if (fresh) {
        o.shape = d.shape; o.file.indoors = true; o.p = {}; o.p.eyeX = d.w * .5f; o.p.horizon = o.p.vanish = d.h * .5f; o.p.dist = d.dist; o.p.scale = 2; o.p.frontRow = (float)d.h; o.wallT = 2; o.tilt = d.tilt;
        std::vector<float> n1 = *d.near_; for (std::size_t i = 0; i < k_.hand.size(); ++i) if (k_.hand[i] > 0) n1[i] = k_.hand[i]; complete(k_, o.file, n1, d.w, d.h); const Grid g(n1, d.w, d.h, .03f); std::vector<float> far_; behind(g, k_.from, far_); 
        o.fixed.clear(); o.fixed.resize(2); auto l = std::make_shared<std::vector<Mesh>>(2); auto &front = (*l)[0], &back = (*l)[1]; for (auto *k : {&o.fixed, l.get()}) { (*k)[0].kind = Mesh::Background; (*k)[1].kind = Mesh::Sky; for (auto &m : *k) { m.texW = d.w; m.texH = d.h; m.rich.resize(n); } }
        mesh(front, o.p, g, kFit); sheet(back, o.p, far_, d.w, d.h); o.window = 0; if (flatCards || movieCards) { o.window = frameAt(n1, d.w, d.h); margin(front, o.p, n1, d.w, d.h, o.window * .9f); margin(back, o.p, far_, d.w, d.h, 0); } ++o.geometry; bounds(*l); o.solid = std::move(l);
    }
    if (fresh || o.fixed[0].rich != d.rgb) { o.fixed[0].rich = d.rgb; auto &r = o.fixed[1].rich; r.resize(n); for (std::size_t i = 0; i < n; ++i) r[i] = d.rgb[k_.from[i]]; ++o.texture; }
    o.actors.clear(); o.veils.clear();
    for (std::size_t i = 0; i < s.solids.size() && i < s.actors.size(); ++i) {
        const Solid &k = s.solids[i]; Mesh m; m.kind = Mesh::Actor; m.id = s.actors[i].id; m.t = k.t; m.texW = k.texW; m.texH = k.texH; m.rich = k.tex; m.skin = k.skin; m.tint = k.tint; m.v.resize(k.v.size() / 5);
        for (std::size_t j = 0; j < m.v.size(); ++j) { const float *q = &k.v[j * 5]; float x = q[0], y = q[1], t = q[2]; if (const float e = deep(t); e != t) { x *= e / t; y *= e / t; t = e; } m.v[j] = {o.p.eyeX + x, y - o.p.horizon, o.p.dist - t * o.p.dist, q[3], q[4], 1}; }
        o.actors.push_back(std::move(m));
    }
    bounds(o.actors);
}
} // namespace rds
