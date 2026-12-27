// SPDX-License-Identifier: GPL-3.0-or-later
// Jumps to rooms and writes what the bridge sees, plus a check: our layers put back together must equal the
// engine's own picture.
//   rds_roomdump <gameDir> <outDir> <room> [frames] [--play]     --play: do not jump, just run that many frames
// Prints one line: ROOM n WxH ... wrong=<pixels>
#include <cmath>
#include "bridge/host.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace rds;
using Rgba = std::vector<std::uint32_t>;

static std::uint32_t color(const RoomSnapshot &s, int i) { return 0xFF000000u | s.palette[i * 3] | s.palette[i * 3 + 1] << 8 | s.palette[i * 3 + 2] << 16; }
static Rgba toRgba(const RoomSnapshot &s, const std::vector<std::uint8_t> &p) { Rgba r(p.size()); for (std::size_t i = 0; i < p.size(); ++i) r[i] = color(s, p[i]); return r; }
static void save(const std::string &f, const Rgba &p, int w, int h) { stbi_write_png(f.c_str(), w, h, 4, p.data(), w * 4); }
static void line(Rgba &p, int w, int h, Pt a, Pt b, std::uint32_t c) {
    const int n = std::max({std::abs(b.x - a.x), std::abs(b.y - a.y), 1});
    for (int i = 0; i <= n; ++i) { const int x = a.x + (b.x - a.x) * i / n, y = a.y + (b.y - a.y) * i / n; if (x >= 0 && y >= 0 && x < w && y < h) p[(std::size_t)y * w + x] = c; }
}

int main(int argc, char **argv) {
    if (argc < 4) { std::puts("usage: rds_roomdump <gameDir> <outDir> <room> [frames] [--play]"); return 2; }
    const std::string out = argv[2]; const int room = std::atoi(argv[3]);
    const int frames = argc > 4 ? std::atoi(argv[4]) : 12;
    const bool play = argc > 5 && !std::strcmp(argv[5], "--play");
    char tag[32]; std::snprintf(tag, sizeof tag, "%s%03d", play ? "play" : "room", room);
    const std::string base = out + "/" + tag;
    HostOptions o; o.gameDir = argv[1]; o.dataDir = out + "/data_" + tag; o.fast = true;
    if (const char *k = std::getenv("RDS_SLOT")) o.saveSlot = std::atoi(k);   // start from a save: many games cannot jump before their start-up has run
    std::filesystem::create_directories(o.dataDir);
    ScummHost host(o); host.start();
    const auto t0 = std::chrono::steady_clock::now();
    auto late = [&] { return std::chrono::steady_clock::now() - t0 > std::chrono::seconds(40); };
    std::shared_ptr<const RoomSnapshot> s;
    std::uint64_t from = 0; bool jumped = play;
    while (host.running() && !late()) {
        auto n = host.room();
        if (n && !jumped && n->frame >= (o.saveSlot >= 0 ? 3u : 1u)) { host.jumpToRoom(room); jumped = true; }
        else if (n && (play || n->in(room))) { if (!from) from = n->frame; s = n; if (n->frame >= from + frames) break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (const char *k = std::getenv("RDS_SAVE"); s && k) { host.save(std::atoi(k)); std::this_thread::sleep_for(std::chrono::milliseconds(1500)); }
    if (s && std::getenv("RDS_NEEDS")) { host.debugVars(); std::this_thread::sleep_for(std::chrono::milliseconds(500)); }
    const char *why = !s ? (host.running() ? "timeout" : "engine-stopped") : "ok";
    if (!s) { std::printf("ROOM %d FAIL %s\n", room, why); std::fflush(stdout); std::_Exit(1); }

    // Put the layers back together, exactly as a renderer would, and compare inside the original view.
    std::vector<std::uint8_t> comp = s->picture, shadow(comp.size());
    for (auto &a : s->actors)
        for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) {
            const int k = y * a.bw + x; const std::size_t d = (std::size_t)(a.by + y) * s->w + a.bx + x;
            if (!a.alpha[k] || (a.zplane && a.zplane <= (int)s->masks.size() && s->masks[a.zplane - 1][d])) continue;
            if (a.alpha[k] == 128) shadow[d] = 1; else { comp[d] = a.pixels[k]; shadow[d] = 0; }
        }
    {   // half-transparent dots: blended as we do now, and as solid ones, against the engine's picture
        std::vector<float> now(comp.size() * 3), was(comp.size() * 3); std::vector<char> veiled(comp.size()); for (std::size_t i = 0; i < comp.size(); ++i) for (int k = 0; k < 3; ++k) now[i * 3 + k] = was[i * 3 + k] = s->palette[s->picture[i] * 3 + k];
        for (auto &a : s->actors) for (int y = 0; y < a.bh; ++y) for (int x = 0; x < a.bw; ++x) { const int X = a.bx + x, Y = a.by + y; if (X < 0 || Y < 0 || X >= s->w || Y >= s->h) continue; const std::size_t j = (std::size_t)y * a.bw + x, d = (std::size_t)Y * s->w + X; if (a.zplane && s->masks[a.zplane - 1][d]) continue;
            if (a.alpha[j] == 255) { veiled[d] = 0; for (int k = 0; k < 3; ++k) now[d * 3 + k] = was[d * 3 + k] = s->palette[a.pixels[j] * 3 + k]; } else if (a.veil && (*a.veil)[j]) { const std::uint32_t c = (*a.veil)[j], q = c >> 24; veiled[d] = 1; for (int k = 0; k < 3; ++k) { const float v = (float)(c >> (8 * k) & 255); now[d * 3 + k] = v + now[d * 3 + k] * (255 - q) / 255; if (q >= 40) was[d * 3 + k] = v * 255 / q; } } }
        long n = 0, bad = 0, before = 0; double off = 0, offWas = 0; for (int y = 0; y < s->h; ++y) for (int x = 0; x < s->viewW; ++x) { const std::size_t d = (std::size_t)y * s->w + x + s->camLeft, v = (std::size_t)y * s->viewW + x; if (!veiled[d] || covered(*s, x, y + s->viewTop) || s->text[v] != 0xFD) continue; ++n; float e = 0, f = 0; for (int k = 0; k < 3; ++k) { const float t = s->palette[s->native[v] * 3 + k]; e = std::max(e, std::fabs(now[d * 3 + k] - t)); f = std::max(f, std::fabs(was[d * 3 + k] - t)); } off += e; offWas += f; bad += e > 24; before += f > 24; }
        if (n) std::printf("SOFT %d: %ld dots; wrong %.1f %% (mean %.1f), as solid %.1f %% (mean %.1f)\n", room, n, bad * 100. / n, off / n, before * 100. / n, offWas / n);
    }
    int wrong = 0, text = 0, bg = 0; Rgba diff((std::size_t)s->viewW * s->h);
    for (int y = 0; y < s->h; ++y) for (int x = 0; x < s->viewW; ++x) {
        const std::size_t v = (std::size_t)y * s->viewW + x, d = (std::size_t)y * s->w + x + s->camLeft;
        diff[v] = 0xFF000000u;
        if (!s->text.empty() && s->text[v] != 0xFD) { ++text; continue; }
        if (shadow[d] || covered(*s, x, y + s->viewTop)) continue;
        if (comp[d] != s->native[v]) { ++wrong; diff[v] = 0xFF0000FFu; if (comp[d] == s->picture[d]) ++bg; }
    }
    int smin = 255, smax = 0; for (auto &b : s->boxes) if (!(b.flags & 0x80)) for (int k : b.scale) { smin = std::min(smin, k); smax = std::max(smax, k); }
    if (!s->maskStand.empty()) std::printf("PICTURE %d stands %s\n", s->room, [&] { std::string t; for (int r : s->maskStand) t += std::to_string(r) + " "; return t; }().c_str());
    std::printf("ROOM %d %dx%d hash=%016llx boxes=%zu slots=%zu scale=%d..%d planes=%zu objects=%zu actors=%zu light=%d cam=%d shadow=%d text=%d wrong=%d\n",
        room, s->w, s->h, (unsigned long long)s->roomHash, s->boxes.size(), s->slots.size(), smin, smax, s->masks.size(), s->objects.size(), s->actors.size(), s->lightsOn, s->camLeft,
        (int)std::count(shadow.begin(), shadow.end(), 1), text, wrong);
    std::fflush(stdout);

    save(base + "_clean.png", toRgba(*s, s->clean), s->w, s->h);
    save(base + "_picture.png", toRgba(*s, comp), s->w, s->h);
    save(base + "_native.png", toRgba(*s, s->native), s->viewW, s->h);
    if (wrong) save(base + "_wrong.png", diff, s->viewW, s->h);
    if (!s->maskStand.empty()) { std::vector<std::uint8_t> z(s->picture.size()); for (std::size_t k = 0; k < s->masks.size(); ++k) for (std::size_t i = 0; i < z.size(); ++i) if (s->masks[k][i]) z[i] = (std::uint8_t)std::clamp(s->maskStand[k], 1, 255); stbi_write_png((base + "_prio.png").c_str(), s->w, s->h, 1, z.data(), s->w); }    // where the things stand, by the game's own priorities
    Rgba ov = toRgba(*s, comp);
    static const std::uint32_t tint[4] = {0xFF4040FF, 0xFF40FF40, 0xFFFF8040, 0xFF40FFFF};
    for (std::size_t z = 0; z < s->masks.size(); ++z) for (std::size_t i = 0; i < ov.size(); ++i)
        if (s->masks[z][i]) { std::uint32_t c = 0xFF000000u; for (int k = 0; k < 24; k += 8) c |= ((((ov[i] >> k) & 255) + ((tint[z & 3] >> k) & 255)) / 2) << k; ov[i] = c; }
    for (auto &b : s->boxes) { const std::uint32_t c = b.flags & 0x80 ? 0xFF808080 : 0xFFFFFFFF; line(ov, s->w, s->h, b.ul, b.ur, c); line(ov, s->w, s->h, b.ur, b.lr, c); line(ov, s->w, s->h, b.lr, b.ll, c); line(ov, s->w, s->h, b.ll, b.ul, c); }
    save(base + "_layers.png", ov, s->w, s->h);
    std::ofstream j(base + ".txt");
    for (auto &b : s->boxes) j << "box mask " << b.mask << " flags " << b.flags << " pts " << b.ul.x << ',' << b.ul.y << ' ' << b.ur.x << ',' << b.ur.y << ' ' << b.lr.x << ',' << b.lr.y << ' ' << b.ll.x << ',' << b.ll.y << " scale " << b.scale[0] << ' ' << b.scale[1] << ' ' << b.scale[2] << ' ' << b.scale[3] << '\n';
    for (auto &k : s->slots) j << "slot " << k.x1 << ',' << k.y1 << ' ' << k.scale1 << " -> " << k.x2 << ',' << k.y2 << ' ' << k.scale2 << '\n';
    for (auto &b : s->objects) j << "object " << b.id << ' ' << b.x << ',' << b.y << ' ' << b.w << 'x' << b.h << " state " << b.state << '\n';
    for (auto &a : s->actors) j << "actor " << a.id << (a.id == s->ego ? " (ego)" : "") << " at " << a.x << ',' << a.y << " elev " << a.elevation << " scale " << a.scaleX << " box " << a.box << " zplane " << a.zplane << " rect " << a.bx << ',' << a.by << ' ' << a.bw << 'x' << a.bh << '\n';
    j.close();
    if (auto f = host.screen()) save(base + "_screen.png", f->rgba, f->w, f->h);
    std::_Exit(wrong ? 3 : 0); // the game need not shut down cleanly here
}
