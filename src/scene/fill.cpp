// RetroDepth Adventures: the picture behind things that were cut out of it. GPLv3.
// "PatchMatch" (Barnes et al. 2009) used for completion: every missing pixel takes the pixel whose surroundings look most alike.
#include "fill.h"
#include <algorithm>
#include <cmath>
#include <queue>

namespace rds {
namespace {
constexpr int R = 3;                       // pieces are 7 x 7
struct Level { int w = 0, h = 0; std::vector<float> c; std::vector<std::uint8_t> hole; };   // c: 3 per pixel

Level half(const Level &a) {
    Level b; b.w = (a.w + 1) / 2; b.h = (a.h + 1) / 2; b.c.assign((std::size_t)b.w * b.h * 3, 0); b.hole.assign((std::size_t)b.w * b.h, 1);
    for (int y = 0; y < b.h; ++y) for (int x = 0; x < b.w; ++x) {
        float s[3] = {}; int n = 0, all = 0;
        for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx) { const int X = 2 * x + dx, Y = 2 * y + dy; if (X >= a.w || Y >= a.h) continue; ++all; const std::size_t i = (std::size_t)Y * a.w + X; if (a.hole[i]) continue; for (int k = 0; k < 3; ++k) s[k] += a.c[i * 3 + k]; ++n; }
        const std::size_t j = (std::size_t)y * b.w + x; if (n * 2 >= all && n) { b.hole[j] = 0; for (int k = 0; k < 3; ++k) b.c[j * 3 + k] = s[k] / n; }
    }
    return b;
}
struct Rng { std::uint32_t s = 2463534242u; std::uint32_t operator()() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; } int upTo(int n) { return n > 0 ? int((*this)() % (std::uint32_t)n) : 0; } };
}

std::vector<int> matchFill(const std::vector<std::uint8_t> &pic, const std::vector<std::uint8_t> &pal, const std::vector<std::uint8_t> &cut, int w, int h) {
    const std::size_t n = (std::size_t)w * h; std::vector<int> r(n); for (std::size_t i = 0; i < n; ++i) r[i] = (int)i;
    if (pic.size() != n || cut.size() != n || pal.size() < 768) return r;
    std::vector<Level> L(1); L[0].w = w; L[0].h = h; L[0].c.resize(n * 3); L[0].hole = cut;
    // The pixels right beside a hole are often the last bits of what was cut out: not copied, not compared with.
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (cut[(std::size_t)y * w + x]) for (int Y = std::max(0, y - 2); Y <= std::min(h - 1, y + 2); ++Y) for (int X = std::max(0, x - 2); X <= std::min(w - 1, x + 2); ++X) L[0].hole[(std::size_t)Y * w + X] = 1;
    for (std::size_t i = 0; i < n; ++i) for (int k = 0; k < 3; ++k) L[0].c[i * 3 + k] = pal[pic[i] * 3 + k];
    while (L.size() < 6 && L.back().w > 60 && L.back().h > 40) L.push_back(half(L.back()));

    std::vector<int> map; int mw = 0;       // of the level before
    Rng rnd;
    for (int l = (int)L.size() - 1; l >= 0; --l) {
        Level &a = L[l]; const std::size_t m = (std::size_t)a.w * a.h; const int W = a.w, H = a.h;
        // Pieces that may be copied: nothing missing in them. Sum table of the holes.
        std::vector<int> sum((std::size_t)(W + 1) * (H + 1)); for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) sum[(std::size_t)(y + 1) * (W + 1) + x + 1] = a.hole[(std::size_t)y * W + x] + sum[(std::size_t)y * (W + 1) + x + 1] + sum[(std::size_t)(y + 1) * (W + 1) + x] - sum[(std::size_t)y * (W + 1) + x];
        std::vector<std::uint8_t> good(m); std::vector<int> pool;
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const int x0 = std::max(0, x - R), x1 = std::min(W, x + R + 1), y0 = std::max(0, y - R), y1 = std::min(H, y + R + 1);
            if (sum[(std::size_t)y1 * (W + 1) + x1] - sum[(std::size_t)y0 * (W + 1) + x1] - sum[(std::size_t)y1 * (W + 1) + x0] + sum[(std::size_t)y0 * (W + 1) + x0] == 0) { good[(std::size_t)y * W + x] = 1; pool.push_back(y * W + x); } }
        if (pool.size() < 50) { map.clear(); continue; }
        // Start: from the coarser level, or the nearest good pixel (rows before columns).
        std::vector<int> at(m, -1);
        if (!map.empty()) for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) if (const std::size_t i = (std::size_t)y * W + x; a.hole[i]) { const int s = map[(std::size_t)(y / 2) * mw + x / 2]; if (s >= 0) { const int X = std::min(W - 1, s % mw * 2 + (x & 1)), Y = std::min(H - 1, s / mw * 2 + (y & 1)); if (good[(std::size_t)Y * W + X]) at[i] = Y * W + X; } }
        { std::vector<int> cost(m, 1 << 30), from(m, -1); using N = std::pair<int, int>; std::priority_queue<N, std::vector<N>, std::greater<N>> q;
          for (int i : pool) { cost[i] = 0; from[i] = i; } auto push = [&](int i) { const int x = i % W, y = i / W; for (auto &k : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) { const int X = x + k.first, Y = y + k.second; if (X < 0 || Y < 0 || X >= W || Y >= H) continue; const int j = Y * W + X, c = cost[i] + (k.second ? 3 : 2); if (c < cost[j]) { cost[j] = c; from[j] = from[i]; q.push({c, j}); } } };
          for (int i : pool) push(i); while (!q.empty()) { auto [c, i] = q.top(); q.pop(); if (c == cost[i]) push(i); }
          for (std::size_t i = 0; i < m; ++i) if (a.hole[i] && at[i] < 0) at[i] = from[i]; }
        std::vector<int> todo; for (std::size_t i = 0; i < m; ++i) if (a.hole[i]) { todo.push_back((int)i); for (int k = 0; k < 3; ++k) a.c[i * 3 + k] = a.c[(std::size_t)at[i] * 3 + k]; }
        if (todo.empty()) { map.assign(m, -1); mw = W; continue; }
        // How unlike two pieces are. Shades change across a room, so far-away pieces cost more, most of all other rows. Known pixels weigh more.
        const float far_ = 12000.f / (W * W), row = 40000.f / (H * H);
        auto cost = [&](int i, int s, float limit) {
            const int x = i % W, y = i / W, X = s % W, Y = s / W; float d = float((X - x) * (X - x)) * far_ + float((Y - y) * (Y - y)) * row; float c = 0, u = 0;
            for (int dy = -R; dy <= R; ++dy) { const int y1 = y + dy, y2 = Y + dy; if (y1 < 0 || y1 >= H || y2 < 0 || y2 >= H) continue;
                for (int dx = -R; dx <= R; ++dx) { const int x1 = x + dx, x2 = X + dx; if (x1 < 0 || x1 >= W || x2 < 0 || x2 >= W) continue;
                    const std::size_t p = (std::size_t)y1 * W + x1, q = (std::size_t)y2 * W + x2; const float *f = &a.c[p * 3], *g = &a.c[q * 3], k = a.hole[p] ? 1.f : 3.f;
                    c += k * ((f[0] - g[0]) * (f[0] - g[0]) + (f[1] - g[1]) * (f[1] - g[1]) + (f[2] - g[2]) * (f[2] - g[2])); u += k; }
                if (c / 147 + d > limit) return 1e30f; }
            return u > 0 ? c / u * 1.f + d : 1e30f; };
        const int rounds = l ? 6 : 3;
        for (int it = 0; it < rounds; ++it) {
            std::vector<float> best(m, 1e30f); for (int i : todo) best[i] = cost(i, at[i], 1e30f);
            const int passes = 2;
            for (int pass = 0; pass < passes; ++pass) for (std::size_t z = 0; z < todo.size(); ++z) {
                const bool back = pass & 1; const int i = todo[back ? todo.size() - 1 - z : z], x = i % W, y = i / W, st = back ? 1 : -1;
                auto test = [&](int X, int Y) { if (X < 0 || Y < 0 || X >= W || Y >= H) return; const int s = Y * W + X; if (!good[s] || s == at[i]) return; const float c = cost(i, s, best[i]); if (c < best[i]) { best[i] = c; at[i] = s; } };
                if (x + st >= 0 && x + st < W) { const int j = i + st, s = a.hole[j] ? at[j] : good[j] ? j : -1; if (s >= 0) test(s % W - st, s / W); }
                if (y + st >= 0 && y + st < H) { const int j = i + st * W, s = a.hole[j] ? at[j] : good[j] ? j : -1; if (s >= 0) test(s % W, s / W - st); }
                for (int r2 = std::max(W / 3, 8); r2 >= 1; r2 /= 3) test(at[i] % W + rnd.upTo(2 * r2 + 1) - r2, at[i] / W + rnd.upTo(r2 + 1) - r2 / 2);
            }
            // The missing pixels anew: at coarse levels what all pieces over them say, in the end the one in the middle.
            if (l && it + 1 < rounds) {
                std::vector<float> v(m * 3), u(m);
                for (int i : todo) { const int x = i % W, y = i / W, X = at[i] % W, Y = at[i] / W; const float k = 1 / (30 + best[i]);
                    for (int dy = -R; dy <= R; ++dy) for (int dx = -R; dx <= R; ++dx) { const int x1 = x + dx, y1 = y + dy, x2 = X + dx, y2 = Y + dy; if (x1 < 0 || y1 < 0 || x1 >= W || y1 >= H || x2 < 0 || y2 < 0 || x2 >= W || y2 >= H) continue; const std::size_t p = (std::size_t)y1 * W + x1, q = (std::size_t)y2 * W + x2; if (!a.hole[p]) continue; for (int c = 0; c < 3; ++c) v[p * 3 + c] += k * a.c[q * 3 + c]; u[p] += k; } }
                for (int i : todo) if (u[i] > 0) for (int c = 0; c < 3; ++c) a.c[(std::size_t)i * 3 + c] = v[(std::size_t)i * 3 + c] / u[i];
            } else for (int i : todo) for (int c = 0; c < 3; ++c) a.c[(std::size_t)i * 3 + c] = a.c[(std::size_t)at[i] * 3 + c];
        }
        map = std::move(at); mw = W;
    }
    if (map.size() == n) for (std::size_t i = 0; i < n; ++i) if (cut[i] && map[i] >= 0) r[i] = map[i];
    return r;
}
} // namespace rds
