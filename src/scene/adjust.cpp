// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/adjust.h"
#include "version.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

namespace rds {
namespace fs = std::filesystem;
using Moves = std::vector<DepthMove>; using Key = std::pair<std::string, int>;
static std::mutex g_m; static std::string g_dir = "my-rooms"; static std::map<Key, Moves> g_mine; static std::vector<std::pair<Key, Moves>> g_undo; static std::set<Key> g_dirty; static std::atomic<unsigned> g_rev{1};
static constexpr float kNear = .35f, kFar = 6;

static std::string number(int room, const char *end) { char b[32]; std::snprintf(b, sizeof b, "/%03d.%s", room, end); return b; }
static Moves read(const std::string &path) {
    Moves r; std::ifstream in(fs::u8path(path)); std::string line;
    while (std::getline(in, line)) {
        if (const auto c = line.find('#'); c != std::string::npos) line.resize(c); std::istringstream i(line); std::string k, p; DepthMove m; if (!(i >> k)) continue;
        bool ok = false; if (k == "layer") { m.kind = DepthMove::Layer; ok = bool(i >> m.name >> m.n >> m.t); } else if (k == "mask") { m.kind = DepthMove::Mask; ok = bool(i >> m.n >> p >> m.t) && std::sscanf(p.c_str(), "%d,%d", &m.x, &m.y) == 2; } else if (k == "wall") { m.kind = DepthMove::Wall; ok = bool(i >> m.t); }
        if (ok && m.t > 0 && m.t < 100) { m.t = std::clamp(m.t, kNear, kFar); r.push_back(m); } else std::fprintf(stderr, "%s: cannot read '%s'\n", path.c_str(), line.c_str());
    }
    return r;
}
static Moves &mine(const Key &k) { auto i = g_mine.find(k); if (i == g_mine.end()) i = g_mine.emplace(k, read(g_dir + "/" + k.first + number(k.second, "depth"))).first; return i->second; }

void depthFolder(const std::string &saves) {
    std::lock_guard<std::mutex> l(g_m); fs::path p = fs::u8path(saves); if (!p.has_filename()) p = p.parent_path(); const auto u = (p.parent_path() / "my-rooms").u8string(); g_dir.assign(u.begin(), u.end()); g_mine.clear(); g_undo.clear(); g_dirty.clear(); ++g_rev;
}
unsigned depthRevision() { return g_rev; }
std::vector<DepthMove> depthMoves(const std::string &game, int room, const std::string &roomDir) {
    Moves r = read(roomDir + number(room, "depth")); std::lock_guard<std::mutex> l(g_m); const Moves &m = mine({game, room}); r.insert(r.end(), m.begin(), m.end()); return r;
}
std::string ownRoomFile(const std::string &game, int room) { std::lock_guard<std::mutex> l(g_m); const std::string p = g_dir + "/" + game + number(room, "room"); std::error_code e; return fs::exists(fs::u8path(p), e) ? p : ""; }

std::string DepthThing::name() const { return move.kind == DepthMove::Wall ? "walls" : move.kind == DepthMove::Mask ? "part " + std::to_string(move.n) : move.name; }

DepthThing depthThing(const RoomScene &s, const std::string &game, const Mesh *k, float col, float row) {
    DepthThing r; r.game = game; r.room = s.room; r.width = s.w; const std::size_t n = (std::size_t)s.w * s.h; if (s.deep || !k || !n) return r;
    const int x = std::clamp((int)col, 0, s.w - 1), y = std::clamp((int)row, 0, s.h - 1);
    if (k->kind == Mesh::Prop && k->mask.size() == n) {
        r.ok = true; r.t = k->t; r.stuck = k->want > k->t + .004f;
        if (k->layer >= 0 && k->layer < (int)s.file.layers.size()) {
            r.move.kind = DepthMove::Layer; r.move.name = s.file.layers[k->layer].name; for (int i = 0; i <= k->layer; ++i) r.move.n += s.file.layers[i].name == r.move.name;
            r.mask.assign(n, 0); r.stuck = true; for (auto &m : s.fixed) if (m.kind == Mesh::Prop && m.layer == k->layer && m.mask.size() == n) { for (std::size_t i = 0; i < n; ++i) r.mask[i] |= m.mask[i]; r.stuck = r.stuck && m.want > m.t + .004f; }      // it may be in several pieces
        } else {
            r.move.kind = DepthMove::Mask; r.move.n = k->id; r.mask = k->mask; std::size_t at = (std::size_t)y * s.w + x; if (!k->mask[at]) at = std::find_if(k->mask.begin(), k->mask.end(), [](auto v) { return v != 0; }) - k->mask.begin(); if (at >= n) { r.ok = false; return r; } r.move.x = int(at % s.w); r.move.y = int(at / s.w);
        }
    } else if (k->kind == Mesh::Background && s.file.wall > 0 && !s.file.tunnel && !s.flat && (s.file.base.empty() || y < s.base[x])) {
        r.ok = r.wall = true; r.move.kind = DepthMove::Wall; r.t = s.file.wall; r.mask.assign(n, 0);
        for (int b = 0; b < s.h; ++b) for (int a = 0; a < s.w; ++a) { const std::size_t i = (std::size_t)b * s.w + a; r.mask[i] = (s.file.base.empty() || b < s.base[a]) && !(s.hole.size() == n && s.hole[i]) && !(s.sky.size() == n && s.sky[i]); }
    }
    return r;
}
Glow depthGlow(const RoomScene &s, const DepthThing &k) {
    Glow g; if (!k.ok || k.mask.size() != (std::size_t)s.w * s.h) return g; g.w = s.w; g.h = s.h; g.px.assign(k.mask.size(), 0);
    auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < s.w && y < s.h && k.mask[(std::size_t)y * s.w + x]; };
    for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) if (in(x, y) && !(in(x - 1, y) && in(x + 1, y) && in(x, y - 1) && in(x, y + 1))) g.px[(std::size_t)y * s.w + x] = k.wall ? Glow::Back : Glow::Near;
    return g;
}

static bool about(const DepthThing &k, const DepthMove &m) { const int w = k.width; return m.kind == k.move.kind && (m.kind == DepthMove::Wall || (m.kind == DepthMove::Layer ? m.name == k.move.name && m.n == k.move.n : m.n == k.move.n && m.x >= 0 && m.x < w && m.y >= 0 && (std::size_t)(m.y * w + m.x) < k.mask.size() && k.mask[(std::size_t)m.y * w + m.x])); }
void depthBegin(const DepthThing &k) { if (!k.ok) return; std::lock_guard<std::mutex> l(g_m); const Key q{k.game, k.room}; g_undo.push_back({q, mine(q)}); if (g_undo.size() > 200) g_undo.erase(g_undo.begin()); }
bool depthSet(const DepthThing &k, float t) {
    if (!k.ok) return false; if (k.stuck && t > k.t) return false; const float to = std::clamp(t, k.wall ? 1.f : kNear, kFar);
    std::lock_guard<std::mutex> l(g_m); const Key q{k.game, k.room}; Moves &m = mine(q); m.erase(std::remove_if(m.begin(), m.end(), [&](auto &i) { return about(k, i); }), m.end());
    m.push_back(k.move); m.back().t = std::round(to * 1000) / 1000; g_dirty.insert(q); ++g_rev; return to == t;
}
void depthReset(const DepthThing &k) { if (!k.ok) return; depthBegin(k); { std::lock_guard<std::mutex> l(g_m); const Key q{k.game, k.room}; Moves &m = mine(q); m.erase(std::remove_if(m.begin(), m.end(), [&](auto &i) { return about(k, i); }), m.end()); g_dirty.insert(q); ++g_rev; } depthSave(); }
bool depthUndo(std::string &game, int &room) { { std::lock_guard<std::mutex> l(g_m); if (g_undo.empty()) return false; auto [q, m] = g_undo.back(); g_undo.pop_back(); game = q.first; room = q.second; g_mine[q] = m; g_dirty.insert(q); ++g_rev; } depthSave(); return true; }

static std::string lines(const Moves &m) {
    std::string r; char b[256];
    for (auto &i : m) { if (i.kind == DepthMove::Layer) std::snprintf(b, sizeof b, "layer %s %d %.3f\n", i.name.c_str(), i.n, i.t); else if (i.kind == DepthMove::Mask) std::snprintf(b, sizeof b, "mask %d %d,%d %.3f\n", i.n, i.x, i.y, i.t); else std::snprintf(b, sizeof b, "wall %.3f\n", i.t); r += b; }
    return r;
}
void depthSave() {
    std::lock_guard<std::mutex> l(g_m);
    for (auto &q : g_dirty) {
        const Moves &m = g_mine[q]; const fs::path p = fs::u8path(g_dir + "/" + q.first + number(q.second, "depth")); std::error_code e;
        if (m.empty()) { fs::remove(p, e); continue; }
        fs::create_directories(p.parent_path(), e); fs::path n = p; n += ".new"; { std::ofstream o(n, std::ios::binary); o << "# Depths changed in the game (RetroDepth Adventures " RDS_VERSION "). See docs/ROOM_FILES.md\n" << lines(m); if (!o.flush()) { std::fprintf(stderr, "cannot write %s\n", p.string().c_str()); continue; } } fs::rename(n, p, e);
    }
    g_dirty.clear();
}

DepthPack depthShare() {
    depthSave(); DepthPack r; std::lock_guard<std::mutex> l(g_m); std::error_code e; std::map<std::string, std::string> all;
    for (fs::directory_iterator g(fs::u8path(g_dir), e), end; !e && g != end; g.increment(e)) {
        if (!g->is_directory() || g->path().filename() == "share") continue; std::error_code e2;
        for (fs::directory_iterator f(g->path(), e2); !e2 && f != end; f.increment(e2)) {
            const std::string x = f->path().extension().string(), stem = f->path().stem().string(); if ((x != ".depth" && x != ".room") || stem.size() < 3 || stem.find_first_not_of("0123456789") != std::string::npos) continue;
            std::ifstream in(f->path()); std::string t, line; while (std::getline(in, line)) { if (!line.empty() && line.back() == '\r') line.pop_back(); if (!line.empty() && line[0] != '#') t += line + "\n"; } if (!t.empty()) { all[g->path().filename().string() + "/" + stem + x] = t; ++r.rooms; }      // no comments: only what counts
        }
    }
    if (all.empty()) return r;
    r.text = "RetroDepth depths, version " RDS_VERSION "\n"; for (auto &[name, t] : all) r.text += "== " + name + "\n" + t;
    char when[32]; const std::time_t now = std::time(nullptr); std::strftime(when, sizeof when, "%Y%m%d-%H%M%S", std::localtime(&now)); const fs::path p = fs::u8path(g_dir) / "share" / (std::string("depths-") + when + ".txt"); fs::create_directories(p.parent_path(), e);
    { std::ofstream o(p, std::ios::binary); o << r.text; if (!o.flush()) { r.rooms = 0; return r; } } const auto u = fs::absolute(p, e).generic_u8string(); r.file.assign(u.begin(), u.end()); return r;
}
std::string depthPage(const DepthPack &p) {
    auto code = [](const std::string &s) { std::string r; char b[8]; for (unsigned char c : s) if (std::isalnum(c) || std::strchr("-_.~", c)) r += (char)c; else { std::snprintf(b, sizeof b, "%%%02X", c); r += b; } return r; };
    const std::string head = RDS_HOME "/issues/new?title=" + code("Better depths for " + std::to_string(p.rooms) + (p.rooms == 1 ? " scene" : " scenes")) + "&body="; const std::string all = head + code("What I changed:\n\n\n```\n" + p.text + "```\n");
    return all.size() < 7000 ? all : head + code("What I changed:\n\n\n(Please drag the file from my-rooms/share into this box.)\n");
}
} // namespace rds
