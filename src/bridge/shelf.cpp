// SPDX-License-Identifier: GPL-3.0-or-later
#include "shelf.h"
#include "name.h"
#include "version.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
namespace fs = std::filesystem;
namespace rds {
namespace {

constexpr int W = 1280, H = 960, kCols = 3, kRows = 2, kPer = kCols * kRows, kTop = 150, kCw = 384, kCh = 352, kGap = 24, kLeft = (W - kCols * kCw - (kCols - 1) * kGap) / 2;
constexpr int kPlay = 0, kContinue = 100, kPrev = 200, kNext = 201, kAgain = 202, kClose = 203, kUpdate = 204;    // what a point of the menu does

struct Known { const char *file, *title; };
const Known kKnown[] = {{"tentacle", "Day of the Tentacle"}, {"monkey", "Monkey Island 1"}, {"monkey1", "Monkey Island 1"},
    {"monkey2", "Monkey Island 2"}, {"atlantis", "Fate of Atlantis"}, {"samnmax", "Sam & Max"}};
// Older games of the same engine run too, without depth. Their files do not tell which game it is: the folder's name does.
const Known kFolders[] = {{"maniac", "Maniac Mansion"}, {"zak", "Zak McKracken"}, {"loom", "Loom"}, {"indy3", "The Last Crusade"}};

std::string lower(std::string s) { for (auto &c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
std::string utf8(const fs::path &p) { auto u = p.u8string(); return {u.begin(), u.end()}; }
std::wstring wide(const std::string &s) { std::wstring r(MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), r.data(), (int)r.size()); return r; }

// The texts are stored plainly, each byte xor 0x69: count common words.
std::string language(const fs::path &data) {
    std::ifstream in(data, std::ios::binary); std::string d(12 << 20, 0); in.read(d.data(), (std::streamsize)d.size()); d.resize((std::size_t)in.gcount());
    for (auto &c : d) c ^= 0x69;
    const std::pair<const char *, std::vector<const char *>> L[] = {{"English", {" the ", " you "}}, {"French", {" les ", " vous "}}, {"German", {" und ", " nicht "}}, {"Italian", {" che ", " non "}}, {"Spanish", {" los ", " una "}}};
    const char *best = ""; int most = 40;
    for (auto &[name, words] : L) { int n = 1 << 30; for (auto *w : words) { int k = 0; for (std::size_t p = 0; (p = d.find(w, p)) != std::string::npos; ++p) ++k; n = std::min(n, k); } if (n > most) { most = n; best = name; } }
    return best;
}

// Newest saved position: <name>.sNN
int newest(const fs::path &dir) {
    int slot = -1; fs::file_time_type when{}; std::error_code e;
    for (auto &f : fs::directory_iterator(dir, e)) {
        const std::string x = lower(utf8(f.path().extension())); int n = 0;
        if (x.size() != 4 || std::sscanf(x.c_str(), ".s%2d", &n) != 1) continue;
        const auto t = f.last_write_time(e); if (slot < 0 || t > when) { slot = n; when = t; }
    }
    return slot;
}

struct Canvas {
    HDC dc = CreateCompatibleDC(nullptr); HBITMAP bmp; std::uint32_t *px = nullptr;
    Canvas() { BITMAPINFO b{}; b.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB, 0, 0, 0, 0, 0}; bmp = CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void **)&px, nullptr, 0); SelectObject(dc, bmp); SetBkMode(dc, TRANSPARENT); }
    ~Canvas() { DeleteDC(dc); DeleteObject(bmp); }
    void box(int x, int y, int w, int h, COLORREF c) { RECT r{x, y, x + w, y + h}; HBRUSH b = CreateSolidBrush(c); FillRect(dc, &r, b); DeleteObject(b); }
    void text(const std::string &s, int x, int y, int w, int h, int size, COLORREF c, UINT how = DT_LEFT, bool bold = false) {
        HFONT f = CreateFontW(-size, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI"); HGDIOBJ o = SelectObject(dc, f);
        SetTextColor(dc, c); RECT r{x, y, x + w, y + h}; const std::wstring t = wide(s); DrawTextW(dc, t.c_str(), (int)t.size(), &r, how | DT_NOPREFIX | DT_END_ELLIPSIS); SelectObject(dc, o); DeleteObject(f);
    }
    void take(ScreenFrame &f) { GdiFlush(); f.w = W; f.h = H; f.overlay = true; f.rgba.resize((std::size_t)W * H); for (std::size_t i = 0; i < f.rgba.size(); ++i) { const std::uint32_t p = px[i]; f.rgba[i] = 0xFF000000u | (p & 0xFF00) | (p >> 16 & 0xFF) | (p & 0xFF) << 16; } }
    void back() { for (int y = 0; y < H; ++y) { const int k = y * 26 / H; const std::uint32_t c = (14 + k / 2) << 16 | (14 + k / 2) << 8 | (28 + k); std::fill_n(px + (std::size_t)y * W, W, c); } }
};
const COLORREF kWhite = RGB(240, 240, 248), kGrey = RGB(160, 164, 188), kGold = RGB(255, 196, 80), kCard = RGB(38, 40, 62), kHot = RGB(62, 66, 104);

} // namespace

Shelf::Shelf(std::string r, std::string s) : roms(std::move(r)), root(std::move(s)) {}

void Shelf::scan() {
    games.clear(); zips = 0; update.start(root); std::error_code e; fs::create_directories(fs::u8path(roms), e);
    std::function<void(const fs::path &, int)> look = [&](const fs::path &dir, int depth) {
        const std::size_t before = games.size(); const int zipped = zips;
        std::map<std::string, fs::path> files; std::vector<fs::path> sub; std::error_code e;
        for (auto &f : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, e)) { if (f.is_directory(e)) sub.push_back(f.path()); else files[lower(utf8(f.path().filename()))] = f.path(); }
        bool found = false;
        // Its own folder of saves, named after the path inside the games folder: a save of one version does not fit another.
        auto place = [&](ShelfGame &g, const fs::path &dir, const std::string &n) { g.dir = utf8(dir); std::string id = utf8(fs::relative(dir, fs::u8path(roms), e)); for (auto &c : id) if (c == '/' || c == '\\' || c == ':') c = '_'; if (id == ".") id = n; g.saves = root + "/" + id; g.slot = newest(fs::u8path(g.saves)); };
        const std::string folder = utf8(dir.filename());
        for (auto &k : kKnown) {
            const std::string n = k.file; if (!files.count(n + ".000") || !files.count(n + ".001")) continue;
            ShelfGame g; g.title = k.title; place(g, dir, n);
            g.note = language(files[n + ".001"]); bool voices = false, cd = false;
            for (auto &[f, p] : files) { const auto x = f.substr(f.find_last_of('.') + 1); voices |= x == "sou" || x == "so3" || x == "sog" || x == "sof"; cd |= f.rfind("track", 0) == 0 && x != "txt"; }
            if (voices) g.note += ", with voices"; if (cd) g.note += ", CD music"; else if (files.count("mt32_control.rom") && files.count("mt32_pcm.rom")) g.note += ", MT-32 music";
            if (g.note.rfind(", ", 0) == 0) g.note.erase(0, 2);
            games.push_back(std::move(g)); found = true;
        }
        for (auto &[f, p] : files) if (f.size() > 4 && f.substr(f.size() - 4) == ".zip") ++zips;
        if (!found && (files.count("000.lfl") || files.count("00.lfl"))) {
            ShelfGame g; g.kind = ShelfGame::Basic; g.title = depth ? folder : "Older game"; for (auto &k : kFolders) if (lower(folder) == k.file) g.title = k.title; g.note = "Flat screen, no depth yet";
            place(g, dir, "older"); games.push_back(std::move(g)); found = true;
        }
        std::sort(sub.begin(), sub.end()); if (depth < 3) for (auto &d : sub) look(d, depth + 1);
        // A folder with something in it, but no game this version can play: say so, and what is missing if that is clear.
        if (depth == 1 && games.size() == before && zips == zipped) {
            ShelfGame g; g.kind = ShelfGame::No; g.title = folder; g.dir = utf8(dir); bool any = false; g.note = "Not a game this version can play";
            for (auto &f : fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, e)) if (f.is_regular_file(e)) { any = true; const std::string n = lower(utf8(f.path().filename())); for (auto &k : kKnown) for (int i = 0; i < 2; ++i) if (n == std::string(k.file) + (i ? ".001" : ".000")) { g.title = k.title; g.note = "File missing: " + std::string(k.file) + (i ? ".000" : ".001"); } }
            if (any) games.push_back(std::move(g));
        }
    };
    look(fs::u8path(roms), 0);
    std::stable_sort(games.begin(), games.end(), [](auto &a, auto &b) { return a.kind != b.kind ? a.kind < b.kind : lower(a.title) < lower(b.title); });
    page = std::clamp(page, 0, std::max(0, ((int)games.size() - 1) / kPer));
}

int Shelf::hit(int x, int y) const {
    if (release && y >= 100 && y < 144 && x >= W - kLeft - 200 && x < W - kLeft) return kUpdate;
    if (y >= H - 84 && y < H - 24) { if (x >= W - 224 && x < W - 40) return kClose; if (x >= W - 480 && x < W - 240) return kAgain; if (x >= 40 && x < 120 && page > 0) return kPrev; if (x >= 136 && x < 216 && (page + 1) * kPer < (int)games.size()) return kNext; }
    for (int i = 0; i < kPer; ++i) {
        const int g = page * kPer + i, X = kLeft + i % kCols * (kCw + kGap), Y = kTop + i / kCols * (kCh + kGap); if (g >= (int)games.size()) break;
        if (x < X || y < Y || x >= X + kCw || y >= Y + kCh) continue;
        if (games[g].kind == ShelfGame::No) return -1;
        return games[g].slot >= 0 && !(y >= Y + kCh - 58 && x >= X + kCw / 2) ? kContinue + i : kPlay + i;
    }
    return -1;
}
bool Shelf::news() { if (release) return false; release = update.answer(); return release != nullptr; }
bool Shelf::move(int x, int y) { mx = x; my = y; const int h = hit(x, y); const bool c = h != hot; hot = h; return c; }
Shelf::Act Shelf::click(int &game) {
    const int h = hit(mx, my); if (h < 0) return Act::None;
    if (h == kClose) return Act::Close;
    if (h == kAgain) { say.clear(); scan(); return Act::None; }
    if (h == kUpdate) { say = "The page is open in the browser on your PC."; UpdateCheck::openPage(); return Act::None; }
    if (h == kPrev) { --page; return Act::None; }
    if (h == kNext) { ++page; return Act::None; }
    game = page * kPer + h % 100; return h >= kContinue ? Act::Continue : Act::Play;
}

// The name over the games, with darker sides.
static void nameplate(Canvas &c, int letters) {
    constexpr int b = 9, deep = 5; const int x0 = (W - (Name::kLetters * 6 - 1) * b) / 2, y0 = 20;
    for (int pass = deep; pass >= 0; --pass) for (int l = 0; l < std::min(letters, Name::kLetters); ++l) {
        const auto k = Name::colour(Name::part(l)); const int m = pass ? 50 - 4 * pass : 100;
        for (int y = 0; y < 7; ++y) for (int x = 0; x < 5; ++x) if (Name::on(l, x, y)) c.box(x0 + (l * 6 + x) * b + pass, y0 + y * b + pass, b, b, RGB(k[0] * m / 100, k[1] * m / 100, k[2] * m / 100));
    }
}

void Shelf::draw(ScreenFrame &f, int letters) const {
    Canvas c; c.back(); nameplate(c, letters);
    if (release) {                                          // a newer version: which games it adds, and the player decides
        std::string t, extra; for (auto &g : release->games) { bool have = false; for (auto &k : kKnown) have |= g.first == k.file; if (!have) extra += (extra.empty() ? "" : ", ") + g.second; }
        t = "Version " + release->version + " is out" + (extra.empty() ? ", with improvements" : ". New games: " + extra); const bool h = hot == kUpdate;
        c.box(kLeft, 100, W - 2 * kLeft, 44, RGB(30, 74, 56)); c.text(say.empty() ? t : say, kLeft + 14, 105, W - 2 * kLeft - 228, 36, 25, say.empty() ? kWhite : kGold, DT_LEFT, true);
        c.box(W - kLeft - 200, 100, 200, 44, h ? kGold : RGB(58, 122, 92)); c.text("Open the page", W - kLeft - 200, 106, 200, 34, 24, h ? RGB(20, 20, 30) : kWhite, DT_CENTER, true);
    } else c.text(say.empty() ? "Choose a game" : say, kLeft, 108, W - 2 * kLeft, 36, 27, say.empty() ? kGrey : kGold, DT_CENTER, true);
    if (games.empty()) {
        std::error_code e; const std::string where = utf8(fs::absolute(fs::u8path(roms), e));
        c.text("No games found yet.", kLeft, 260, W - 2 * kLeft, 60, 40, kWhite, DT_CENTER, true);
        c.text("Put each game's folder (unpacked, not a zip) into:", kLeft, 340, W - 2 * kLeft, 44, 28, kGrey, DT_CENTER);
        c.text(where, kLeft, 390, W - 2 * kLeft, 80, 28, kGold, DT_CENTER | DT_WORDBREAK);
        c.text("Then choose \"Look again\".", kLeft, 480, W - 2 * kLeft, 44, 28, kGrey, DT_CENTER);
    }
    for (int i = 0; i < kPer; ++i) {
        const int n = page * kPer + i; if (n >= (int)games.size()) break; const ShelfGame &g = games[n];
        const int X = kLeft + i % kCols * (kCw + kGap), Y = kTop + i / kCols * (kCh + kGap); const bool on = hot >= 0 && hot < kPrev && hot % 100 == i, saved = g.slot >= 0;
        if (on) c.box(X - 4, Y - 4, kCw + 8, kCh + 8, kGold);
        const COLORREF back[] = {RGB(24, 62, 46), RGB(80, 66, 22), RGB(76, 30, 36)}, lit[] = {RGB(36, 92, 68), RGB(112, 92, 32), RGB(76, 30, 36)}; const char *word[] = {"3D ready", "Basic", "Not supported"};
        c.box(X, Y, kCw, kCh, (on ? lit : back)[g.kind]);
        // The picture of the last visit, 320 x 200 shown as 4 : 3 would be too tall: the upper part, where the room is.
        const int pw = kCw - 16, ph = 196; bool shown = false;
        if (HANDLE b = LoadImageW(nullptr, wide(g.saves + "/shelf.bmp").c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION)) { HDC d = CreateCompatibleDC(c.dc); SelectObject(d, b); BITMAP m; GetObject(b, sizeof m, &m); SetStretchBltMode(c.dc, HALFTONE); StretchBlt(c.dc, X + 8, Y + 8, pw, ph, d, 0, 0, m.bmWidth, m.bmHeight * 72 / 100, SRCCOPY); DeleteDC(d); DeleteObject(b); shown = true; }
        if (!shown) { c.box(X + 8, Y + 8, pw, ph, RGB(24, 26, 44)); c.text(g.title, X + 28, Y + 60, pw - 40, ph - 40, 34, kGrey, DT_CENTER | DT_WORDBREAK, true); }
        { const int w = g.kind == ShelfGame::No ? 150 : 104; const COLORREF chip[] = {RGB(60, 190, 110), RGB(240, 190, 60), RGB(225, 80, 80)}; c.box(X + 8 + pw - w, Y + 8, w, 30, chip[g.kind]); c.text(word[g.kind], X + 8 + pw - w, Y + 10, w, 26, 20, RGB(16, 18, 26), DT_CENTER, true); }
        c.text(g.title, X + 14, Y + 206, kCw - 28, 40, 27, kWhite, DT_LEFT, true); c.text(g.note, X + 14, Y + 246, kCw - 28, 34, 23, kGrey);
        auto button = [&](const char *t, int x, int w, bool h) { c.box(x, Y + kCh - 58, w, 46, h ? kGold : RGB(74, 78, 116)); c.text(t, x, Y + kCh - 52, w, 36, 24, h ? RGB(20, 20, 30) : kWhite, DT_CENTER, true); };
        if (g.kind == ShelfGame::No) continue;
        if (saved) { button("Continue", X + 12, kCw / 2 - 18, on && hot >= kContinue); button("New game", X + kCw / 2 + 6, kCw / 2 - 18, on && hot < kContinue); }
        else button("Play", X + 12, kCw - 24, on);
    }
    auto foot = [&](const char *t, int x, int w, int id) { c.box(x, H - 84, w, 60, hot == id ? kGold : kCard); c.text(t, x, H - 72, w, 40, 26, hot == id ? RGB(20, 20, 30) : kWhite, DT_CENTER, true); };
    if (page > 0) foot("<", 40, 80, kPrev);
    if ((page + 1) * kPer < (int)games.size()) foot(">", 136, 80, kNext);
    std::string hint; if (zips) hint = std::to_string(zips) + (zips == 1 ? " zip file: unpack it" : " zip files: unpack them") + " into a folder.";
    if (!hint.empty()) c.text(hint, 236, H - 70, W - 740, 36, 22, kGrey);
    c.text("Version " RDS_VERSION, 40, H - 24, 300, 22, 17, RGB(110, 114, 140));
    foot("Look again", W - 480, 240, kAgain); foot("Quit", W - 224, 184, kClose);
    c.take(f);
}

void Shelf::restart(const std::string &m) {
    std::wstring line = GetCommandLineW(); if (line.find(L"--selftest") != std::wstring::npos && !GetEnvironmentVariableW(L"RDS_RESTART", nullptr, 0)) return;   // the variable: once, to test this
    SetEnvironmentVariableW(L"RDS_RESTART", nullptr);
    SetEnvironmentVariableW(L"RDS_SAY", wide(m).c_str()); STARTUPINFOW s{}; s.cb = sizeof s; PROCESS_INFORMATION p{};
    if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &s, &p)) { CloseHandle(p.hThread); CloseHandle(p.hProcess); }
}

void Shelf::loading(ScreenFrame &f, const std::string &title) {
    Canvas c; c.back(); c.text(title, 60, 380, W - 120, 80, 48, kWhite, DT_CENTER, true); c.text("Loading...", 60, 470, W - 120, 50, 30, kGrey, DT_CENTER); c.take(f);
}

void Shelf::savePicture(const ScreenFrame &f, const std::string &saves) {
    BITMAPINFOHEADER h{sizeof h, f.w, f.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0}; BITMAPFILEHEADER b{}; b.bfType = 0x4D42; b.bfOffBits = sizeof b + sizeof h; b.bfSize = b.bfOffBits + f.w * f.h * 4;
    std::ofstream o(fs::u8path(saves + "/shelf.bmp"), std::ios::binary); o.write((char *)&b, sizeof b); o.write((char *)&h, sizeof h);
    for (int y = f.h - 1; y >= 0; --y) for (int x = 0; x < f.w; ++x) { const std::uint32_t p = f.rgba[(std::size_t)y * f.w + x], q = (p & 0xFF00) | (p >> 16 & 0xFF) | (p & 0xFF) << 16; o.write((const char *)&q, 4); }
}

} // namespace rds
