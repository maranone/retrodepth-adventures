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
static bool points(std::istringstream &i, std::vector<Pt> &q) { std::string w; while (i >> w) { Pt p; char over; if (std::sscanf(w.c_str(), "%d,%d%c", &p.x, &p.y, &over) != 2) return false; q.push_back(p); } return q.size() >= 3 && q.size() <= 2000; }
static Moves read(const std::string &path) {
    Moves r; std::ifstream in(fs::u8path(path)); std::string line;
    while (std::getline(in, line)) {
        if (const auto c = line.find('#'); c != std::string::npos) line.resize(c); std::istringstream i(line); std::string k, p; DepthMove m; if (!(i >> k)) continue;
        if (k == "cut" || k == "add" || k == "rub") {      // drawn
            std::string what = "cut"; bool good = true; if (k != "cut") { m.op = k == "add" ? DepthMove::Add : DepthMove::Rub; good = bool(i >> what); }
            if (what == "cut") { m.kind = DepthMove::Cut; good = good && i >> m.name && (m.op != DepthMove::Move || i >> m.t); } else if (what == "layer") { m.kind = DepthMove::Layer; good = good && i >> m.name >> m.n; } else if (what == "mask") { m.kind = DepthMove::Mask; good = good && i >> m.n >> p && std::sscanf(p.c_str(), "%d,%d", &m.x, &m.y) == 2; } else good = false;
            if (good && m.t > 0 && m.t < 100 && points(i, m.q)) { m.t = std::clamp(m.t, kNear, kFar); r.push_back(m); } else std::fprintf(stderr, "%s: cannot read '%.60s'\n", path.c_str(), line.c_str()); continue;
        }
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
    Moves r = read(roomDir + number(room, "depth")); std::lock_guard<std::mutex> l(g_m); 
    for (auto &m : mine({game, room})) { if (m.kind == DepthMove::Cut && m.op == DepthMove::Move) if (auto i = std::find_if(r.begin(), r.end(), [&](auto &q) { return q.op == DepthMove::Move && q.same(m); }); i != r.end()) { i->t = m.t; continue; } r.push_back(m); }      // a cut-out that came with the game, moved: it keeps its place
    return r;
}
std::string ownRoomFile(const std::string &game, int room) { std::lock_guard<std::mutex> l(g_m); const std::string p = g_dir + "/" + game + number(room, "room"); std::error_code e; return fs::exists(fs::u8path(p), e) ? p : ""; }

std::string DepthThing::name() const { return move.kind == DepthMove::Wall ? "walls" : move.kind == DepthMove::Mask ? "part " + std::to_string(move.n) : move.kind == DepthMove::Cut ? "cut-out" : move.name; }

static DepthMove known(const RoomScene &s, const Mesh &k) {      // what a prop is called in the files
    DepthMove m; if (k.layer < 0 || k.layer >= (int)s.file.layers.size()) { m.kind = DepthMove::Mask; m.n = k.id; m.x = k.at.x; m.y = k.at.y; return m; }
    const auto &l = s.file.layers[k.layer]; if (!l.cut.empty()) { m.kind = DepthMove::Cut; m.name = l.cut; return m; }
    m.kind = DepthMove::Layer; m.name = l.name; for (int i = 0; i <= k.layer; ++i) m.n += s.file.layers[i].name == m.name; return m;
}
DepthThing depthFind(const RoomScene &s, const std::string &game, const DepthMove &m) {
    for (auto &k : s.fixed) if (k.kind == Mesh::Prop && !k.mask.empty() && known(s, k).same(m)) return depthThing(s, game, &k, 0, 0); return {};
}

DepthThing depthThing(const RoomScene &s, const std::string &game, const Mesh *k, float col, float row) {
    DepthThing r; r.game = game; r.room = s.room; r.width = s.w; const std::size_t n = (std::size_t)s.w * s.h; if (s.deep || !k || !n) return r;
    const int x = std::clamp((int)col, 0, s.w - 1), y = std::clamp((int)row, 0, s.h - 1);
    if (k->kind == Mesh::Prop && k->mask.size() == n) {
        r.ok = true; r.t = k->t; r.move = known(s, *k); if (k->core) r.core = *k->core;
        if (r.move.kind == DepthMove::Cut) for (auto &m : s.moves) if (m.op == DepthMove::Move && m.same(r.move)) r.move.q = m.q;
        {
            r.mask.assign(n, 0); r.stuck = true; for (auto &m : s.fixed) if (m.kind == Mesh::Prop && m.layer == k->layer && m.id == k->id && m.at.x == k->at.x && m.at.y == k->at.y && m.mask.size() == n) { for (std::size_t i = 0; i < n; ++i) r.mask[i] |= m.mask[i]; r.stuck = r.stuck && m.want > m.t + .004f; }      // it may be in several pieces
        }
    } else if (k->kind == Mesh::Background && s.file.wall > 0 && !s.file.tunnel && !s.flat && (s.file.base.empty() || y < s.base[x])) {
        r.ok = r.wall = true; r.move.kind = DepthMove::Wall; r.t = s.file.wall; r.mask.assign(n, 0);
        for (int b = 0; b < s.h; ++b) for (int a = 0; a < s.w; ++a) { const std::size_t i = (std::size_t)b * s.w + a; r.mask[i] = (s.file.base.empty() || b < s.base[a]) && !(s.hole.size() == n && s.hole[i]) && !(s.sky.size() == n && s.sky[i]); }
    }
    return r;
}
DepthThing depthUnder(const RoomScene &s, const std::string &game, float col, float row, const DepthMove *last) {
    const Mesh *best = nullptr; const std::size_t at = (std::size_t)std::clamp((int)row, 0, std::max(0, s.h - 1)) * s.w + std::clamp((int)col, 0, std::max(0, s.w - 1));
    for (auto &k : s.fixed) if (k.kind == Mesh::Prop && at < k.mask.size() && k.mask[at] && (!best || k.t < best->t)) best = &k;
    return best ? depthThing(s, game, best, col, row) : last ? depthFind(s, game, *last) : DepthThing{};
}
Glow depthGlow(const RoomScene &s, const DepthThing &k) {
    Glow g; if (!k.ok || k.mask.size() != (std::size_t)s.w * s.h) return g; g.w = s.w; g.h = s.h; g.px.assign(k.mask.size(), 0);
    auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < s.w && y < s.h && k.mask[(std::size_t)y * s.w + x]; };
    for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) if (in(x, y) && !(in(x - 1, y) && in(x + 1, y) && in(x, y - 1) && in(x, y + 1))) g.px[(std::size_t)y * s.w + x] = k.wall ? Glow::Back : Glow::Near;
    return g;
}

static bool about(const DepthThing &k, const DepthMove &m) { const int w = k.width; const auto &own = k.core.empty() ? k.mask : k.core; return m.kind == k.move.kind && (m.kind == DepthMove::Wall || (m.kind == DepthMove::Layer ? m.name == k.move.name && m.n == k.move.n : m.kind == DepthMove::Cut ? m.name == k.move.name : m.n == k.move.n && m.x >= 0 && m.x < w && m.y >= 0 && (std::size_t)(m.y * w + m.x) < own.size() && own[(std::size_t)m.y * w + m.x])); }
void depthBegin(const DepthThing &k) { if (!k.ok) return; std::lock_guard<std::mutex> l(g_m); const Key q{k.game, k.room}; g_undo.push_back({q, mine(q)}); if (g_undo.size() > 200) g_undo.erase(g_undo.begin()); }
bool depthSet(const DepthThing &k, float t) {
    if (!k.ok) return false; if (k.stuck && t > k.t) return false; const float to = std::clamp(t, k.wall ? 1.f : kNear, kFar);
    std::lock_guard<std::mutex> l(g_m); const Key q{k.game, k.room}; Moves &m = mine(q); const float t3 = std::round(to * 1000) / 1000;
    if (auto i = std::find_if(m.begin(), m.end(), [&](auto &i) { return k.move.kind == DepthMove::Cut && i.op == DepthMove::Move && about(k, i); }); i != m.end()) i->t = t3;      // the order of drawings counts
    else { m.erase(std::remove_if(m.begin(), m.end(), [&](auto &i) { return i.op == DepthMove::Move && about(k, i); }), m.end()); m.push_back(k.move); m.back().t = t3; } g_dirty.insert(q); ++g_rev; return to == t;
}
void depthReset(const DepthThing &k) { if (!k.ok) return; depthBegin(k); { std::lock_guard<std::mutex> l(g_m); const Key q{k.game, k.room}; Moves &m = mine(q); m.erase(std::remove_if(m.begin(), m.end(), [&](auto &i) { return about(k, i); }), m.end()); g_dirty.insert(q); ++g_rev; } depthSave(); }
bool depthUndo(std::string &game, int &room) { { std::lock_guard<std::mutex> l(g_m); if (g_undo.empty()) return false; auto [q, m] = g_undo.back(); g_undo.pop_back(); game = q.first; room = q.second; g_mine[q] = m; g_dirty.insert(q); ++g_rev; } depthSave(); return true; }

bool Line::add(float col, float row, const RoomScene &s) {
    const Pt p{std::clamp((int)std::lround(col), 0, s.w), std::clamp((int)std::lround(row), 0, s.h)}; if (!q.empty() && q.back().x == p.x && q.back().y == p.y) return false; if (q.size() < 20000) q.push_back(p); return true;
}
Glow Line::glow(const RoomScene &s) const {
    Glow g; g.w = s.w; g.h = s.h; g.px.assign((std::size_t)s.w * s.h, 0); const int r = std::max(0, (s.w - 200) / 700); if (q.empty()) return g;
    auto dot = [&](int x, int y) { for (int b = y; b <= y + r; ++b) for (int a = x; a <= x + r; ++a) if (a >= 0 && b >= 0 && a < s.w && b < s.h) g.px[(std::size_t)b * s.w + a] = Glow::Near | Glow::Back | Glow::Far; };
    for (std::size_t i = 0; i < q.size(); ++i) { const Pt a = q[i ? i - 1 : 0], b = q[i]; const int n = std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), 1}); for (int k = 0; k <= n; ++k) dot(a.x + (b.x - a.x) * k / n, a.y + (b.y - a.y) * k / n); }
    const Pt a = q.back(), b = q[0]; const int n = std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), 1}); for (int k = 0; k <= n; ++k) if (k / (3 * (r + 1)) % 2) dot(a.x + (b.x - a.x) * k / n, a.y + (b.y - a.y) * k / n);      // how it will be closed
    return g;
}
// Only the corners that matter: a hand draws hundreds of points.
static std::vector<Pt> corners(const std::vector<Pt> &q, float tol) {
    std::vector<char> keep(q.size()); if (q.size() < 4) return q; std::size_t far_ = 0; long best = -1; for (std::size_t i = 0; i < q.size(); ++i) if (const long dx = q[i].x - q[0].x, dy = q[i].y - q[0].y; dx * dx + dy * dy > best) { best = dx * dx + dy * dy; far_ = i; }
    keep[0] = keep[far_] = keep.back() = 1; std::vector<std::pair<std::size_t, std::size_t>> st{{0, far_}, {far_, q.size() - 1}};
    while (!st.empty()) {
        auto [a, b] = st.back(); st.pop_back(); if (b < a + 2) continue; const float dx = float(q[b].x - q[a].x), dy = float(q[b].y - q[a].y), l = dx * dx + dy * dy; float most = tol; std::size_t at = 0;
        for (std::size_t i = a + 1; i < b; ++i) { const float px = float(q[i].x - q[a].x), py = float(q[i].y - q[a].y), k = l > 0 ? std::clamp((px * dx + py * dy) / l, 0.f, 1.f) : 0, d = std::hypot(px - k * dx, py - k * dy); if (d > most) { most = d; at = i; } }
        if (at) { keep[at] = 1; st.push_back({a, at}); st.push_back({at, b}); }
    }
    std::vector<Pt> r; for (std::size_t i = 0; i < q.size(); ++i) if (keep[i]) r.push_back(q[i]); return r;
}
bool depthDraw(const RoomScene &s, const std::string &game, const Line &line, Draw how, const DepthThing &k, DepthMove &made, std::string &why) {
    if (s.deep) { why = "This game brings its own depth"; return false; } if (how != Draw::New && (!k.ok || k.wall)) { why = "Start the line on the cut-out you want to change"; return false; }
    float tol = .7f * std::max(1.f, s.w / 640.f); DepthMove m; m.q = corners(line.q, tol); while (m.q.size() > 160) m.q = corners(line.q, tol *= 1.3f);
    std::vector<std::uint8_t> on; lasso(m.q, s.w, s.h, on); const long many = std::count(on.begin(), on.end(), 1); if (many < 12) { why = "Too small: draw a line all around it"; return false; }
    if (how == Draw::New) {
        unsigned long long h = 1469598103934665603ull; auto mix = [&](int v) { h = (h ^ (unsigned)v) * 1099511628211ull; }; mix(s.room); for (Pt p : m.q) { mix(p.x); mix(p.y); } char b[16]; std::snprintf(b, sizeof b, "%08x", unsigned(h ^ h >> 32));      // the same drawing has the same name everywhere
        m.kind = DepthMove::Cut; m.name = b; m.t = std::round(cutDepth(s, on) * 1000) / 1000;
    } else {
        long hits = 0; for (std::size_t i = 0; i < on.size() && i < k.mask.size(); ++i) hits += on[i] && k.mask[i]; if (how == Draw::Add && hits == many) { why = "That already belongs to it"; return false; } if (how == Draw::Rub && !hits) { why = "That does not belong to it"; return false; }
        const auto q = m.q; m = k.move; m.q = q; m.t = 1; m.op = how == Draw::Add ? DepthMove::Add : DepthMove::Rub;
    }
    DepthThing w; w.ok = true; w.game = game; w.room = s.room; depthBegin(w);
    { std::lock_guard<std::mutex> l(g_m); const Key q{game, s.room}; Moves &all = mine(q); if (how == Draw::New) all.erase(std::remove_if(all.begin(), all.end(), [&](auto &i) { return i.same(m); }), all.end()); all.push_back(m); g_dirty.insert(q); ++g_rev; }
    depthSave(); made = m; made.op = DepthMove::Move; return true;
}

static std::string lines(const Moves &m) {
    std::string r; char b[256];
    for (auto &i : m) {
        if (!i.q.empty() && (i.kind == DepthMove::Cut || i.op != DepthMove::Move)) {
            r += i.op == DepthMove::Move ? "cut " + i.name : std::string(i.op == DepthMove::Add ? "add " : "rub ") + (i.kind == DepthMove::Cut ? "cut " + i.name : i.kind == DepthMove::Layer ? "layer " + i.name + " " + std::to_string(i.n) : "mask " + std::to_string(i.n) + " " + std::to_string(i.x) + "," + std::to_string(i.y));
            if (i.op == DepthMove::Move) { std::snprintf(b, sizeof b, " %.3f", i.t); r += b; } for (Pt p : i.q) r += " " + std::to_string(p.x) + "," + std::to_string(p.y); r += "\n"; continue;
        }
        if (i.kind == DepthMove::Layer) std::snprintf(b, sizeof b, "layer %s %d %.3f\n", i.name.c_str(), i.n, i.t); else if (i.kind == DepthMove::Mask) std::snprintf(b, sizeof b, "mask %d %d,%d %.3f\n", i.n, i.x, i.y, i.t); else std::snprintf(b, sizeof b, "wall %.3f\n", i.t); r += b; }
    return r;
}
void depthSave() {
    std::lock_guard<std::mutex> l(g_m);
    for (auto &q : g_dirty) {
        const Moves &m = g_mine[q]; const fs::path p = fs::u8path(g_dir + "/" + q.first + number(q.second, "depth")); std::error_code e;
        if (m.empty()) { fs::remove(p, e); continue; }
        fs::create_directories(p.parent_path(), e); fs::path n = p; n += ".new"; { std::ofstream o(n, std::ios::binary); o << "# Depths and cut-outs changed in the game (RetroDepth Adventures " RDS_VERSION "). See docs/ROOM_FILES.md\n" << lines(m); if (!o.flush()) { std::fprintf(stderr, "cannot write %s\n", p.string().c_str()); continue; } } fs::rename(n, p, e);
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
