// SPDX-License-Identifier: GPL-3.0-or-later
// For games with true colours (Adventure Game Studio, Wintermute): the rest of the program works with 256.
#pragma once
#include "snapshot.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace rds {
inline constexpr int kFirst = 1, kLast = 0xFC;      // colours; 0xFD: "nothing"
// --- colours
struct Colours {
    std::array<std::uint8_t, 768> pal{}; std::vector<std::int16_t> to; int used = 0, room = -999, missed = 0;
    void reset(int r) { pal.fill(0); to.assign(65536, -1); used = kFirst; room = r; missed = 0; }
    int nearest(int r, int g, int b, int &far_) const { int best = kFirst; far_ = 1 << 30; for (int i = kFirst; i < used; ++i) { const int x = pal[i * 3] - r, y = pal[i * 3 + 1] - g, z = pal[i * 3 + 2] - b, d = 3 * x * x + 4 * y * y + 2 * z * z; if (d < far_) { far_ = d; best = i; } } return best; }
    static int key(std::uint32_t c) { return (c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x1F); }
    void put(int r, int g, int b) { if (used > kLast) return; std::uint8_t *p = &pal[used++ * 3]; p[0] = (std::uint8_t)r; p[1] = (std::uint8_t)g; p[2] = (std::uint8_t)b; }
    std::uint8_t index(std::uint32_t c) {
        std::int16_t &t = to[key(c)]; if (t >= 0) return (std::uint8_t)t; const int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255; int d; const int n = nearest(r, g, b, d);
        if (d > 60 && used <= kLast) { t = (std::int16_t)used; put(r, g, b); } else { t = (std::int16_t)n; if (d > 1500) ++missed; } return (std::uint8_t)t;
    }
    // The room's picture first: up to 190 colours, split where they differ most. The rest is for people and things.
    void learn(const std::vector<std::uint32_t> &px) {
        std::vector<int> count(65536); for (std::uint32_t c : px) ++count[key(c)];
        struct Dot { std::uint8_t c[3]; int n; }; std::vector<Dot> d; for (int k = 0; k < 65536; ++k) if (count[k]) d.push_back({{(std::uint8_t)((k >> 11) * 255 / 31), (std::uint8_t)((k >> 5 & 63) * 255 / 63), (std::uint8_t)((k & 31) * 255 / 31)}, count[k]});
        struct Box { int a, b; }; std::vector<Box> box{{0, (int)d.size()}};
        while ((int)box.size() < 190) {
            double worst = 0; int at = -1, ax = 0;
            for (int i = 0; i < (int)box.size(); ++i) { if (box[i].b - box[i].a < 2) continue; double n = 0, s[3] = {}, q[3] = {}; for (int k = box[i].a; k < box[i].b; ++k) { n += d[k].n; for (int c = 0; c < 3; ++c) { s[c] += (double)d[k].n * d[k].c[c]; q[c] += (double)d[k].n * d[k].c[c] * d[k].c[c]; } } for (int c = 0; c < 3; ++c) if (const double v = q[c] - s[c] * s[c] / n; v > worst) { worst = v; at = i; ax = c; } }
            if (at < 0) break; Box &o = box[at]; double n = 0, s = 0; for (int k = o.a; k < o.b; ++k) { n += d[k].n; s += (double)d[k].n * d[k].c[ax]; } const double mean = s / n;
            const int m = (int)(std::partition(d.begin() + o.a, d.begin() + o.b, [&](const Dot &q) { return q.c[ax] <= mean; }) - d.begin()); if (m == o.a || m == o.b) break; const Box more{m, o.b}; o.b = m; box.push_back(more);
        }
        for (auto &o : box) { double n = 0, s[3] = {}; for (int k = o.a; k < o.b; ++k) { n += d[k].n; for (int c = 0; c < 3; ++c) s[c] += (double)d[k].n * d[k].c[c]; } if (n) put((int)(s[0] / n + .5), (int)(s[1] / n + .5), (int)(s[2] / n + .5)); }
        for (std::uint32_t c : px) { std::int16_t &t = to[key(c)]; if (t < 0) { int far_; t = (std::int16_t)nearest(c >> 16 & 255, c >> 8 & 255, c & 255, far_); } }
    }
};

// a.bw x a.bh dots, 0xAARRGGBB. Half-transparent ones become a veil (glass, fog, light), but not if they only smooth an edge: then they are there or not.
// False: nothing to see.
inline std::uint16_t rich16(std::uint32_t c) { return std::uint16_t(((c >> 16 & 255) * 31 + 127) / 255 << 11 | ((c >> 8 & 255) * 63 + 127) / 255 << 5 | ((c & 255) * 31 + 127) / 255); }
inline bool cutSprite(ActorSprite &a, const std::vector<std::uint32_t> &px, Colours &col, bool rich = false) {
    a.rich.clear(); if (rich) { a.rich.resize(px.size()); for (std::size_t i = 0; i < px.size(); ++i) a.rich[i] = rich16(px[i]); }
    a.pixels.assign(px.size(), 0); a.alpha.assign(px.size(), 0); a.veil = nullptr; long soft = 0, all = 0;
    auto half = [&](int x, int y) { const std::uint32_t k = px[(std::size_t)y * a.bw + x] >> 24; return k && k < 236; };
    for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) if (px[(std::size_t)y * a.bw + x]) { ++all; soft += half(x, y) && (!x || half(x - 1, y)) && (x == a.bw - 1 || half(x + 1, y)) && (!y || half(x, y - 1)) && (y == a.bh - 1 || half(x, y + 1)); }
    if (!all) return false; const bool veiled = soft > 12 && soft * 40 > all; bool any = veiled; std::vector<std::uint32_t> v; if (veiled) v.resize(px.size());
    for (std::size_t i = 0; i < px.size(); ++i) { const std::uint32_t c = px[i], k = c >> 24; if (k >= (veiled ? 236u : 110u)) { a.pixels[i] = col.index(c); a.alpha[i] = 255; any = true; } else if (veiled && k) v[i] = k << 24 | (c & 255) * k / 255 << 16 | (c >> 8 & 255) * k / 255 << 8 | (c >> 16 & 255) * k / 255; }
    if (veiled) a.veil = std::make_shared<const std::vector<std::uint32_t>>(v.begin(), v.end()); return any;
}

// The same veil as in the last frame stays the same object: nothing has to be sent to the graphics chip again.
struct VeilStore {
    std::vector<std::pair<int, Veil>> kept, keeping;
    void begin() { keeping.clear(); }
    void end() { kept.swap(keeping); }
    void keep(int id, Veil &v) { if (!v) return; for (auto &k : kept) if (k.first == id && (k.second == v || *k.second == *v)) { v = k.second; break; } keeping.push_back({id, v}); }
};
// Only what lies inside the room.
inline bool clipSprite(ActorSprite &a, int w, int h) {
    const int x0 = std::max(0, a.bx), y0 = std::max(0, a.by), x1 = std::min(w, a.bx + a.bw), y1 = std::min(h, a.by + a.bh); if (x0 >= x1 || y0 >= y1) return false; if (x0 == a.bx && y0 == a.by && x1 - x0 == a.bw && y1 - y0 == a.bh) return true;
    if (a.veil) { std::vector<std::uint32_t> v; v.reserve((std::size_t)(x1 - x0) * (y1 - y0)); for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) v.push_back((*a.veil)[(std::size_t)(y - a.by) * a.bw + x - a.bx]); a.veil = std::make_shared<const std::vector<std::uint32_t>>(std::move(v)); }
    if (!a.rich.empty()) { std::vector<std::uint16_t> v; for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) v.push_back(a.rich[(std::size_t)(y - a.by) * a.bw + x - a.bx]); a.rich = std::move(v); }
    std::vector<std::uint8_t> p, q; for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) { const std::size_t i = (std::size_t)(y - a.by) * a.bw + x - a.bx; p.push_back(a.pixels[i]); q.push_back(a.alpha[i]); }
    a.bx = x0; a.by = y0; a.bw = x1 - x0; a.bh = y1 - y0; a.pixels = std::move(p); a.alpha = std::move(q); return true;
}
}
