// SPDX-License-Identifier: GPL-3.0-or-later
#include "shelf.h"
#include "name.h"
#include "host.h"
#include "keyboard.h"
#include "version.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <cmath>
#include <windows.h>
#else
#include "quest/quest.h"
#include "quest/canvas.h"
#endif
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
#ifdef _WIN32
const char *kBrowser = "The page is open in the browser on your PC.";
#else
const char *kBrowser = "The page is open in the headset's browser.";
#endif
constexpr int kLook = 205, kThings = 206;
constexpr int kPlay = 0, kContinue = 100, kPrev = 200, kNext = 201, kAgain = 202, kClose = 203, kUpdate = 204;    // what a point of the menu does

struct Known { const char *file, *title, *index = ".000", *data = ".001"; };      // the names of its two files of data
const Known kKnown[] = {{"tentacle", "Day of the Tentacle"}, {"monkey", "Monkey Island 1"}, {"monkey1", "Monkey Island 1"},
    {"monkey2", "Monkey Island 2"}, {"atlantis", "Fate of Atlantis"}, {"samnmax", "Sam & Max"}, {"ft", "Full Throttle", ".la0", ".la1"}, {"dig", "The Dig", ".la0", ".la1"},
    {"comi", "Curse of Monkey Island", ".la0", ".la2"}};
// Older games with depth: their files are called the same in all of them.
const Known kOld[] = {{"loom", "Loom"}, {"indy3", "The Last Crusade"}, {"maniac", "Maniac Mansion"}, {"kq6", ""}, {"sq4", ""}, {"qfg1vga", ""}, {"gob1", ""}, {"gob2", ""}, {"kyra1", ""}, {"gk1", ""}, {"sky", ""}, {"sword1", ""}, {"ihnm", ""}, {"bladerunner", ""}, {"grim", ""}, {"ags", ""}, {"wme", ""}};      // the games of version.txt this version knows
// Sierra's games all have files of the same names: the version is told by the size of the index, some languages by that of the messages.
struct Sierra { int map; const char *title, *language; int msg = 0; };
// Coktel Vision's: told by the size of their only common file. Those with several languages: see speaks().
struct Gob { int size; const char *title, *language; };
const Gob kGob[] = {{3295368, "Gobliiins", "Five languages"}, {4049248, "Gobliiins", "Four languages"}, {4049267, "Gobliiins", "Polish"}, {233466, "Gobliiins", "English"}, {288972, "Gobliiins", "Five languages"}, {313472, "Gobliiins", "Five languages"},
    {4328864, "Gobliins 2", "English"}, {4541724, "Gobliins 2", "Five languages"}, {5006236, "Gobliins 2", "Five languages"}, {893302, "Gobliins 2", "English"}, {845172, "Gobliins 2", "English"}, {837275, "Gobliins 2", "French"}, {837286, "Gobliins 2", "French"}, {883756, "Gobliins 2", "French"}, {828799, "Gobliins 2", "Italian"}, {829232, "Gobliins 2", "Spanish"}, {874488, "Gobliins 2", "Russian"}, {947966, "Gobliins 2", "German"}, {4696209, "Gobliins 2", "Hebrew"}, {5011726, "Gobliins 2", "Polish"}, {619825, "Gobliins 2", "Polish"}};
const Sierra kSierra[] = {{10783, "Gabriel Knight", "English"}, {10789, "Gabriel Knight", "German"}, {10801, "Gabriel Knight", "French"}, {10996, "Gabriel Knight", "English"}, {11404, "Gabriel Knight", "Spanish"}, {11392, "Gabriel Knight", "German or French"},
    {9215, "King's Quest VI", "English"}, {8703, "King's Quest VI", "French", 265194}, {8703, "King's Quest VI", "German", 282822}, {8703, "King's Quest VI", "English"}, {8953, "King's Quest VI", "Spanish"}, {8942, "King's Quest VI", "Italian"},
    {7054, "Space Quest IV", "English"}, {7139, "Space Quest IV", "English"}, {7144, "Space Quest IV", "English"}, {5928, "Space Quest IV", "English"}, {6153, "Space Quest IV", "English"}, {6159, "Space Quest IV", "French"}, {6339, "Space Quest IV", "German"}, {6345, "Space Quest IV", "Spanish"}, {6135, "Space Quest IV", "Italian"}, {8469, "Quest for Glory 1", "English"}};
// Older games of the same engine run too, without depth. Their files do not tell which game it is: the folder's name does.
const Known kFolders[] = {{"maniac", "Maniac Mansion"}, {"zak", "Zak McKracken"}, {"loom", "Loom"}, {"indy3", "The Last Crusade"}};

std::string g_look;
} // namespace
void loadLook(const std::string &folder) { g_look = folder + "/look.txt"; std::ifstream f(fs::u8path(g_look)); std::string w, t; int e = 100; f >> w >> t; if (!(f >> e)) e = 100; edgeLight = std::clamp(e, 0, 100); smoothLook = w != "original"; flatThings = t == "flat"; if (const char *k = std::getenv("RDS_THINGS")) flatThings = std::string(k) == "flat"; if (const char *k = std::getenv("RDS_LOOK")) smoothLook = std::string(k) != "original"; }
static void saveLook() { if (!g_look.empty()) { std::ofstream f(fs::u8path(g_look)); f << (smoothLook ? "smooth" : "original") << (flatThings ? " flat" : " solid") << " " << edgeLight << "\n"; } }
void setEdgeLight(int percent, bool keep) { edgeLight = std::clamp(percent, 0, 100); if (keep) saveLook(); }
void toggleLook() { smoothLook = !smoothLook; saveLook(); }
void toggleThings() { flatThings = !flatThings; saveLook(); }
// A disc with several languages: a file called spanish.txt (or english, french, german, italian) beside the game decides, then the language of Windows, then English.
std::string speaks(const std::string &dir) {
    const char *all[][2] = {{"english", "en"}, {"spanish", "es"}, {"french", "fr"}, {"german", "de"}, {"italian", "it"}}; std::error_code e;
    for (auto &k : all) if (fs::exists(fs::u8path(dir) / (std::string(k[0]) + ".txt"), e)) return k[1];
#ifdef _WIN32
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) { case LANG_SPANISH: return "es"; case LANG_FRENCH: return "fr"; case LANG_GERMAN: return "de"; case LANG_ITALIAN: return "it"; }
#else
    for (auto &k : all) if (quest::language() == k[1]) return k[1];
#endif
    return "en";
}
// Broken Sword has all its texts on every disc; which one it is tells its index: the international version (1), the American or Spanish one (2), others (3); 0: not this game.
static int swordDisc(const std::string &dir) {
    std::error_code e; fs::path p = fs::u8path(dir) / "swordres.rif"; if (!fs::exists(p, e)) p = fs::u8path(dir) / "SWORDRES.RIF"; if (!fs::exists(p, e)) p = fs::u8path(dir) / "clusters" / "swordres.rif"; if (!fs::exists(p, e)) p = fs::u8path(dir) / "CLUSTERS" / "SWORDRES.RIF"; std::ifstream in(p, std::ios::binary); if (!in) return 0;
    char b[5000]; in.read(b, sizeof b); std::uint32_t h = 2166136261u; for (int i = 0; i < (int)in.gcount(); ++i) h = (h ^ (std::uint8_t)b[i]) * 16777619u; return h == 0x83b5c420u ? 1 : h == 0xd1c408c2u ? 2 : 3;
}
bool manyLanguages(const std::string &dir) { std::error_code e; if (const int d = swordDisc(dir); d == 1 || d == 2) return true; if (fs::exists(fs::u8path(dir) / "sky.dsk", e)) return true;      // the engine takes English if it is not there
    const auto n = fs::file_size(fs::u8path(dir) / "intro.stk", e); if (e) return false; for (auto &k : kGob) if (k.size == (int)n) return std::strstr(k.language, "languages"); return false; }
namespace {
std::string lower(std::string s) { for (auto &c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
std::string utf8(const fs::path &p) { auto u = p.u8string(); return {u.begin(), u.end()}; }
#ifdef _WIN32
std::wstring wide(const std::string &s) { std::wstring r(MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), r.data(), (int)r.size()); return r; }
#endif

// The texts are stored plainly, each byte xor 0x69 (not in the newer games): count common words.
std::string wording(const std::string &d, int most) {
    const std::pair<const char *, std::vector<const char *>> L[] = {{"English", {" the ", " you "}}, {"French", {" les ", " vous "}}, {"German", {" und ", " nicht "}}, {"Italian", {" che ", " non "}}, {"Spanish", {" los ", " una "}}};
    const char *best = "";
    for (auto &[name, words] : L) { int n = 1 << 30; for (auto *w : words) { int k = 0; for (std::size_t p = 0; (p = d.find(w, p)) != std::string::npos; ++p) ++k; n = std::min(n, k); } if (n > most) { most = n; best = name; } }
    return best;
}
std::string language(const fs::path &data, bool plain, char key = 0x69) {
    std::ifstream in(data, std::ios::binary); std::string d((plain ? 48 : 12) << 20, 0); in.read(d.data(), (std::streamsize)d.size()); d.resize((std::size_t)in.gcount());
    if (!plain) for (auto &c : d) c ^= key;
    return wording(d, plain ? 15 : 40);
}
// The oldest ones: a file for every room, plain or each byte turned round.
std::string language(const std::map<std::string, fs::path> &files) {
    std::string d; for (auto &[f, p] : files) if (f.size() == 6 && f.substr(2) == ".lfl") { std::ifstream in(p, std::ios::binary); d.append(std::istreambuf_iterator<char>(in), {}); }
    std::string r = wording(d, 30); if (r.empty()) { for (auto &c : d) c = (char)~c; r = wording(d, 30); }
    if (r.empty()) { std::string k; k.reserve(d.size() * 2); for (char c : d) { k += (char)(c & 127); if (c & 128) k += ' '; } r = wording(k, 4); } return r;      // SCUMM 2: a space is the top bit of the letter before it
}

// Adventure Game Studio: one big file, the program itself (.exe), .ags or ac2game.dat. It begins with a mark, or ends with one.
bool studio(const fs::path &p, const std::string &name) {
    const std::string x = name.size() > 4 ? name.substr(name.size() - 4) : ""; if (x != ".exe" && x != ".ags" && name != "ac2game.dat") return false;
    std::ifstream in(p, std::ios::binary); char b[12] = {}; if (x != ".exe") { in.read(b, 5); if (!std::memcmp(b, "CLIB\x1a", 5)) return true; in.clear(); }
    in.seekg(-12, std::ios::end); in.read(b, 12); return in && !std::memcmp(b, "CLIB\1\2\3\4SIGE", 12);
}

// Newest saved position: <name>.sNN, Sierra's: <name>.NNN, Grim Fandango's: grimNN.gsv
int newest(const fs::path &dir) {
    int slot = -1; fs::file_time_type when{}; std::error_code e;
    for (auto &f : fs::directory_iterator(dir, e)) {
        const std::string x = lower(utf8(f.path().extension())); int n = 0; const bool grim = x == ".gsv" && std::sscanf(lower(utf8(f.path().filename())).c_str(), "grim%2d.gsv", &n) == 1;
        if (!grim) if (x.size() != 4 || (std::sscanf(x.c_str(), ".s%2d", &n) != 1 && !(x[1] >= '0' && x[1] <= '9' && std::sscanf(x.c_str(), ".%3d", &n) == 1))) continue;
        if (n == 999) continue;      // Adventure Game Studio: "start again", written by the game itself
        const auto t = f.last_write_time(e); if (slot < 0 || t > when) { slot = n; when = t; }
    }
    return slot;
}

#ifdef _WIN32
struct Canvas {
    HDC dc = CreateCompatibleDC(nullptr); HBITMAP bmp; std::uint32_t *px = nullptr;
    Canvas() { BITMAPINFO b{}; b.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB, 0, 0, 0, 0, 0}; bmp = CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void **)&px, nullptr, 0); SelectObject(dc, bmp); SetBkMode(dc, TRANSPARENT); }
    ~Canvas() { DeleteDC(dc); DeleteObject(bmp); }
    void box(int x, int y, int w, int h, COLORREF c) { RECT r{x, y, x + w, y + h}; HBRUSH b = CreateSolidBrush(c); FillRect(dc, &r, b); DeleteObject(b); }
    void text(const std::string &s, int x, int y, int w, int h, int size, COLORREF c, UINT how = DT_LEFT, bool bold = false) {
        HFONT f = CreateFontW(-size, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI"); HGDIOBJ o = SelectObject(dc, f);
        SetTextColor(dc, c); RECT r{x, y, x + w, y + h}; const std::wstring t = wide(s); DrawTextW(dc, t.c_str(), (int)t.size(), &r, how | DT_NOPREFIX | DT_END_ELLIPSIS); SelectObject(dc, o); DeleteObject(f);
    }
    // One of our own pictures (savePicture): the upper `part` hundredths, made to fit.
    bool picture(const std::string &file, int x, int y, int w, int h, int part) {
        HANDLE b = LoadImageW(nullptr, wide(file).c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION); if (!b) return false;
        HDC d = CreateCompatibleDC(dc); SelectObject(d, b); BITMAP m; GetObject(b, sizeof m, &m); SetStretchBltMode(dc, HALFTONE); StretchBlt(dc, x, y, w, h, d, 0, 0, m.bmWidth, m.bmHeight * part / 100, SRCCOPY); DeleteDC(d); DeleteObject(b); return true;
    }
    void flush() { GdiFlush(); }
#else
struct Canvas : PlainCanvas<W, H> {
    void flush() {}
#endif
    void take(ScreenFrame &f, int w = W, int h = H) {
        flush(); f.w = w; f.h = h; f.overlay = true; f.rgba.resize(static_cast<std::size_t>(w) * h);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const std::uint32_t p = px[y * W + x];
            f.rgba[y * w + x] = 0xFF000000u | (p & 0xFF00) | (p >> 16 & 0xFF) | (p & 0xFF) << 16;
        }
    }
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
            const std::string n = k.file; if (!files.count(n + k.index) || !files.count(n + k.data)) continue;
            ShelfGame g; g.title = k.title; place(g, dir, n);
            g.note = n == "dig" && files.count("language.bnd") ? language(files["language.bnd"], false, 0x13) : language(files[n + k.data], k.data[1] == 'l');
            bool voices = false, cd = false;
            if (n == "comi") {                             // its texts and voices are in a folder of their own; the texts are plain or xor 0x13
                const fs::path more = dir / "RESOURCE"; std::error_code e2; voices = fs::exists(more / "VOXDISK1.BUN", e2);
                if (const fs::path t = more / "LANGUAGE.TAB"; fs::exists(t, e2)) { g.note = language(t, false, 0); if (g.note.empty()) g.note = language(t, false, 0x13); }
            }
            for (auto &[f, p] : files) { const auto x = f.substr(f.find_last_of('.') + 1); voices |= x == "sou" || x == "so3" || x == "sog" || x == "sof" || f == "digvoice.bun"; cd |= f.rfind("track", 0) == 0 && x != "txt"; }
            if (voices) g.note += ", with voices"; if (cd) g.note += ", CD music"; else if (files.count("mt32_control.rom") && files.count("mt32_pcm.rom")) g.note += ", MT-32 music";
            if (g.note.rfind(", ", 0) == 0) g.note.erase(0, 2);
            games.push_back(std::move(g)); found = true;
        }
        for (auto &[f, p] : files) if (f.size() > 4 && f.substr(f.size() - 4) == ".zip") ++zips;
        if (!found && files.count("000.lfl") && files.count("disk01.lec") && files.count("901.lfl") && !files.count("disk02.lec")) {      // Loom on CD: one single disk (Monkey Island 1 has four)
            ShelfGame g; g.title = "Loom"; place(g, dir, "loom"); g.note = language(files["disk01.lec"], false); bool cd = false; for (auto &[f, p] : files) cd |= f.rfind("track", 0) == 0 && f.substr(f.size() - 3) != "txt";
            g.note += cd ? (g.note.empty() ? "With voices" : ", with voices") : (g.note.empty() ? "Track 1 of the CD is missing" : ", track 1 missing"); games.push_back(std::move(g)); found = true;
        }
        // The Last Crusade for DOS: told by the size of its index, in 256 or 16 colours.
        if (const auto size = files.count("00.lfl") && files.count("94.lfl") ? fs::file_size(files["00.lfl"], e) : 0; !found && (size == 6295 || size == 5361)) {
            ShelfGame g; g.title = "The Last Crusade"; place(g, dir, "indy3"); g.note = language(files); g.note += std::string(g.note.empty() ? "" : ", ") + (size == 6295 ? "256 colours" : "16 colours"); games.push_back(std::move(g)); found = true;
        }
        // Maniac Mansion, the enhanced version for DOS.
        if (const auto size = files.count("00.lfl") && files.count("53.lfl") ? fs::file_size(files["00.lfl"], e) : 0; !found && size == 1988) {
            ShelfGame g; g.title = "Maniac Mansion"; place(g, dir, "maniac"); g.note = language(files); if (std::error_code e2; fs::exists(dir.parent_path() / "TENTACLE.001", e2)) g.note += std::string(g.note.empty() ? "" : ", ") + "part of Day of the Tentacle"; games.push_back(std::move(g)); found = true;
        }
        // Kyrandia, the CD version: the language is in the name of its texts.
        if (!found && ((files.count("gemcut.pak") && files.count("startup.pak")) || (files.count("gemcut.emc") && files.count("dat.pak")))) {
            ShelfGame g; g.title = "Kyrandia"; place(g, dir, "kyra"); const char *l[][2] = {{"spa", "Spanish"}, {"eng", "English"}, {"fre", "French"}, {"ger", "German"}, {"ita", "Italian"}}; for (auto &k : l) if (files.count(std::string("main_") + k[0] + ".cps") && g.note.empty()) g.note = k[1];
            if (files.count("chapter1.vrm")) g.note += g.note.empty() ? "With voices" : ", with voices"; else if (g.note.empty()) g.note = "Floppy version"; games.push_back(std::move(g)); found = true;
        }
        // Beneath a Steel Sky: how many files its index lists tells the version.
        if (!found && files.count("sky.dsk") && files.count("sky.dnr")) {
            const auto n = (fs::file_size(files["sky.dnr"], e) - 4) / 8; ShelfGame g; g.title = "Beneath a Steel Sky"; place(g, dir, "sky"); const std::string l = speaks(g.dir); g.note = l == "es" ? "Spanish" : l == "fr" ? "French" : l == "de" ? "German" : l == "it" ? "Italian" : "English";
            g.note += n > 5000 ? ", with voices" : n < 300 || n == 1711 ? ", demo" : ", floppy version"; if (files.count("mt32_control.rom") && files.count("mt32_pcm.rom")) g.note += ", MT-32 music"; games.push_back(std::move(g)); found = true;
        }
        // Broken Sword: The Shadow of the Templars, the original. Its files lie together, or in a folder called clusters with the films and the music beside it.
        if (!found && files.count("swordres.rif") && files.count("scripts.clu") && files.count("compacts.clu")) {
            const fs::path home = lower(folder) == "clusters" ? dir.parent_path() : dir; ShelfGame g; g.title = "Broken Sword"; place(g, home, "sword1"); const int d = swordDisc(utf8(home)); if (d == 1 || d == 2) { const std::string l = speaks(g.dir); g.note = l == "es" ? "Spanish" : l == "fr" ? "French" : l == "de" ? "German" : l == "it" ? "Italian" : "English"; }
            games.push_back(std::move(g)); found = true;
        }
        // I Have No Mouth, and I Must Scream: the language is in the size of its largest file.
        if (!found && files.count("scream.res") && files.count("scripts.res")) {
            const auto size = fs::file_size(files["scream.res"], e); ShelfGame g; g.title = "I Have No Mouth"; place(g, dir, "ihnm"); g.note = size == 78517884 || size == 79219797 ? "German" : size == 78560025 ? "Spanish" : size == 78519324 || size == 79211674 ? "French" : size == 79211498 ? "Italian" : size == 79210049 ? "Russian" : size == 83411541 ? "Hungarian" : size == 78792732 ? "Chinese" : files.count("sbh1616.fnt") ? "Korean" : size == 16687179 ? "Demo" : size == 79211140 ? "English" : ""; if (!files.count("voicess.res") && !files.count("voicess.cmp")) g.note += g.note.empty() ? "Without voices" : ", without voices"; games.push_back(std::move(g)); found = true;
        }
        // Blade Runner: the original of 1997. The remaster has it among its files; by itself it is another program.
        if (!found && files.count("startup.mix") && files.count("coreanim.dat")) {
            const auto size = fs::file_size(files["startup.mix"], e); ShelfGame g; g.title = "Blade Runner"; place(g, dir, "bladerunner"); g.note = size == 2312374 ? "English" : size == 2314301 ? "German" : size == 2314526 ? "French" : size == 2314461 ? "Italian" : size == 2312976 ? "Spanish" : size == 2483111 || size == 2678672 || size == 2810053 ? "Russian" : "";
            if (!files.count("hdframes.dat") && !files.count("cdframes.dat") && !files.count("cdframes1.dat")) g.note += g.note.empty() ? "Files of the CDs are missing" : ", files of the CDs are missing"; games.push_back(std::move(g)); found = true;
        }
        if (!found && files.count("bladerunner.kpf")) { ShelfGame g; g.kind = ShelfGame::No; g.title = "Blade Runner"; g.dir = utf8(dir); g.note = "Enhanced Edition: use the original that comes with it"; games.push_back(std::move(g)); found = true; }
        // Grim Fandango, the original of 1998: the language is in the size of its credits. The remaster packs its files differently.
        if (!found && files.count("data000.lab") && files.count("data001.lab") && files.count("vox0000.lab")) {
            ShelfGame g; g.title = "Grim Fandango"; place(g, dir, "grim"); const auto size = files.count("credits.lab") ? fs::file_size(files["credits.lab"], e) : 0; g.note = files.count("local.lab") ? "Translated" : size ? "English" : ""; int gone = 0; for (const char *n : {"data002.lab", "data003.lab", "data004.lab", "movie01.lab", "movie02.lab", "movie03.lab", "movie04.lab", "vox0001.lab", "vox0002.lab", "vox0003.lab", "vox0004.lab", "year1mus.lab", "year2mus.lab", "year3mus.lab", "year4mus.lab"}) gone += !files.count(n);
            if (gone) g.note = std::to_string(gone) + " files of the CDs are missing"; games.push_back(std::move(g)); found = true;
        }
        // Adventure Game Studio: the file has the game's name. Its rooms get their depth by themselves.
        if (!found) for (auto &[f, p] : files) if (studio(p, f)) {
            ShelfGame g; g.title = f == "ac2game.dat" ? folder : utf8(p.stem()); g.note = "Automatic depth"; place(g, dir, "ags"); games.push_back(std::move(g)); found = true; break;
        }
        // Wintermute Engine: packages, .dcp. The first is data.dcp; the others are languages and voices.
        if (!found && files.count("data.dcp")) {
            ShelfGame g; g.title = depth ? folder : "Wintermute game"; for (auto &[f, p] : files) if (f.size() > 4 && f.substr(f.size() - 4) == ".exe" && f != "game.exe" && f != "wme.exe" && f != "settings.exe" && f.rfind("unins", 0) && !depth) { g.title = utf8(p.stem()); break; }
            g.note = "Automatic depth"; place(g, dir, "wme"); games.push_back(std::move(g)); found = true;
        }
        if (!found && files.count("intro.stk")) {
            const auto size = (int)fs::file_size(files["intro.stk"], e); const Gob *is = nullptr; for (auto &k : kGob) if (k.size == size) { is = &k; break; }
            ShelfGame g; place(g, dir, "gob"); if (is) {
                g.title = is->title; g.note = is->language; if (std::strstr(is->language, "languages")) { const std::string l = speaks(g.dir); g.note = l == "es" ? "Spanish" : l == "fr" ? "French" : l == "de" ? "German" : l == "it" ? "Italian" : "English"; }
                for (auto &[f, p] : files) if (f.rfind("track", 0) == 0 && f.substr(f.size() - 3) != "txt") { g.note += ", CD music"; break; }
                if (g.title == "Gobliins 2") g.slot = -1;     // its saved games are opened inside the game
            } else { g.kind = ShelfGame::Basic; g.title = depth ? folder : "Coktel Vision game"; g.note = "No depth made for this version"; }
            games.push_back(std::move(g)); found = true;
        }
        if (!found && files.count("resource.map") && files.count("resource.000")) {
            const auto size = [&](const char *f) { return files.count(f) ? (int)fs::file_size(files[f], e) : 0; }; const int map = size("resource.map"), msg = size("resource.msg"); const Sierra *is = nullptr;
            for (auto &k : kSierra) if (k.map == map && (!k.msg || k.msg == msg)) { is = &k; break; }
            ShelfGame g; place(g, dir, "sierra"); if (is) { g.title = is->title; g.note = is->language; if (is->map == 11392) g.note = size("resource.000") == 13325145 ? "French" : "German"; if (files.count("resource.aud")) g.note += ", with voices"; if (files.count("mt32_control.rom") && files.count("mt32_pcm.rom")) g.note += ", MT-32 music"; }
            else { g.kind = ShelfGame::Basic; g.title = depth ? folder : "Sierra game"; g.note = "Flat screen, no depth yet"; }
            games.push_back(std::move(g)); found = true;
        }
        if (!found && (files.count("000.lfl") || files.count("00.lfl"))) {
            ShelfGame g; g.kind = ShelfGame::Basic; g.title = depth ? folder : "Older game"; for (auto &k : kFolders) if (lower(folder) == k.file) g.title = k.title; g.note = "Flat screen, no depth yet";
            place(g, dir, "older"); games.push_back(std::move(g)); found = true;
        }
        std::sort(sub.begin(), sub.end()); if (depth < 3) for (auto &d : sub) look(d, depth + 1);
        // A folder with something in it, but no game this version can play: say so, and what is missing if that is clear.
        if (depth == 1 && games.size() == before && zips == zipped) {
            ShelfGame g; g.kind = ShelfGame::No; g.title = folder; g.dir = utf8(dir); bool any = false; g.note = "Not a game this version can play";
            for (auto &f : fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, e)) if (f.is_regular_file(e)) { any = true; const std::string n = lower(utf8(f.path().filename())); for (auto &k : kKnown) for (int i = 0; i < 2; ++i) if (n == std::string(k.file) + (i ? k.data : k.index)) { g.title = k.title; g.note = "File missing: " + std::string(k.file) + (i ? k.index : k.data); } }
            if (any) games.push_back(std::move(g));
        }
    };
    look(fs::u8path(roms), 0);
    std::stable_sort(games.begin(), games.end(), [](auto &a, auto &b) { return a.kind != b.kind ? a.kind < b.kind : lower(a.title) < lower(b.title); });
    page = std::clamp(page, 0, std::max(0, ((int)games.size() - 1) / kPer));
}

int Shelf::hit(int x, int y) const {
    if (release && y >= 100 && y < 144 && x >= W - kLeft - 200 && x < W - kLeft) return kUpdate;
    if (y >= H - 84 && y < H - 24) { if (x >= W - 224 && x < W - 40) return kClose; if (x >= W - 480 && x < W - 240) return kAgain; if (x >= 236 && x < 556) return kLook; if (x >= 572 && x < 784) return kThings; if (x >= 40 && x < 120 && page > 0) return kPrev; if (x >= 136 && x < 216 && (page + 1) * kPer < (int)games.size()) return kNext; }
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
    if (h == kLook) { toggleLook(); return Act::None; }
    if (h == kThings) { toggleThings(); return Act::None; }
    if (h == kAgain) { say.clear(); scan(); return Act::None; }
    if (h == kUpdate) { say = kBrowser; UpdateCheck::openPage(); return Act::None; }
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
        std::string t, extra; for (auto &g : release->games) { bool have = false; for (auto &k : kKnown) have |= g.first == k.file; for (auto &k : kOld) have |= g.first == k.file; if (!have) extra += (extra.empty() ? "" : ", ") + g.second; }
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
        shown = c.picture(g.saves + "/shelf.bmp", X + 8, Y + 8, pw, ph, 72);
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
    if (!hint.empty()) c.text(hint, 340, H - 24, W - 400, 22, 17, kGrey);
    c.text("Version " RDS_VERSION, 40, H - 24, 300, 22, 17, RGB(110, 114, 140));
    foot(smoothLook ? "Pictures: Smooth" : "Pictures: Original", 236, 320, kLook); foot(flatThings ? "Things: Flat" : "Things: Solid", 572, 212, kThings);
    foot("Look again", W - 480, 240, kAgain); foot("Quit", W - 224, 184, kClose);
    c.take(f);
}

static void quickBox(int i, int &x, int &y, int &w, int &h) { const bool wide = i >= QuickMenu::kWide; const int row = wide ? 6 + i - QuickMenu::kWide : i / 2; w = wide ? 1200 : 584; h = 96; x = wide ? 40 : 40 + i % 2 * (584 + 32); y = 12 + row * (h + 8); }
static constexpr int kTrack0 = 640, kTrack1 = 1190;
int QuickMenu::slide(float x) { return std::clamp((int)std::lround((x - kTrack0) / (kTrack1 - kTrack0) * 20) * 5, 0, 100); }
int QuickMenu::hit(float px, float py, int n) { for (int i = 0; i < n; ++i) { int x, y, w, h; quickBox(i, x, y, w, h); if (px >= x && px < x + w && py >= y && py < y + h) return i; } return -1; }
void QuickMenu::middle(int i, int &x, int &y) { int w, h; quickBox(i, x, y, w, h); x += w / 2; y += h / 2; }
void QuickMenu::draw(ScreenFrame &f, const std::vector<std::string> &labels, int hot, int percent) {
    Canvas c; c.back();
    for (int i = 0; i < (int)labels.size(); ++i) {
        int x, y, w, h; quickBox(i, x, y, w, h); std::string t = labels[i]; const bool off = t[0] == '-', set = t[0] == '*', on = i == hot && !off; if (off || set) t.erase(0, 1);
        if (set) c.box(x - 6, y - 6, w + 12, h + 12, RGB(60, 190, 110)); c.box(x, y, w, h, off ? RGB(24, 26, 40) : on ? kGold : RGB(58, 62, 100));
        std::string sub; if (const auto k = t.find('|'); k != std::string::npos) { sub = t.substr(k + 1); t.resize(k); }
        if (i == kSlider) {
            const int at = kTrack0 + (kTrack1 - kTrack0) * percent / 100, mid = y + h / 2; w = kTrack0 - x - 30; const auto line = off ? RGB(60, 64, 86) : on ? RGB(110, 90, 40) : RGB(24, 26, 40), full = off ? RGB(80, 84, 106) : on ? RGB(20, 20, 30) : kGold;
            c.box(kTrack0, mid - 8, kTrack1 - kTrack0, 16, line); c.box(kTrack0, mid - 8, at - kTrack0, 16, full); c.box(at - 13, mid - 34, 26, 68, full);
        }
        c.text(t, x + 10, y + (sub.empty() ? 18 : 1), w - 20, 66, 46, off ? RGB(96, 100, 124) : on ? RGB(20, 20, 30) : kWhite, DT_CENTER, true); if (!sub.empty()) c.text(sub, x + 10, y + 56, w - 20, 42, 31, off ? RGB(80, 84, 106) : on ? RGB(40, 40, 50) : kGrey, DT_CENTER);
    }
    c.take(f);
}

void QuickMenu::hint(ScreenFrame &f, const std::string &big, const std::string &small) {
    Canvas c; c.back(); c.text(big, 20, 14, 1240, 76, 52, kWhite, DT_CENTER, true); c.text(small, 20, 96, 1240, 60, 36, kGold, DT_CENTER); c.take(f); f.h = 170; f.rgba.resize((std::size_t)f.w * f.h);
}

namespace {
struct KeyboardButton { const char *label; char key; int x, y, w; };
constexpr int keyHeight = 85;
constexpr char shiftKey = 1;
const auto keyboardButtons = [] {
    std::vector<KeyboardButton> keys;
    auto row = [&](const char *letters, int x, int y) {
        for (; *letters; ++letters, x += 124) keys.push_back({nullptr, *letters, x, y, 114});
    };
    row("1234567890", 25, 16);
    row("qwertyuiop", 25, 114);
    row("asdfghjkl", 87, 212);
    row("zxcvbnm", 209, 310);
    keys.push_back({"Shift", shiftKey, 25, 310, 174});
    keys.push_back({"Backspace", '\b', 1077, 310, 178});
    keys.push_back({"Close", 0, 25, 408, 172});
    row("-',.", 207, 408);
    keys.push_back({"Space", ' ', 703, 408, 343});
    keys.push_back({"Enter", '\r', 1056, 408, 199});
    return keys;
}();

void keyboardButton(Canvas &c, const std::string &label, int x, int y, int w, int h, int font, bool hot, bool active = false) {
    c.box(x, y, w, h, hot ? kGold : active ? RGB(50, 105, 78) : kHot);
    c.text(label, x, y + (h - font) / 2, w, font + 5, font, hot ? RGB(20, 20, 30) : kWhite, DT_CENTER, true);
}

} // namespace

int VirtualKeyboard::hit(float x, float y) const {
    for (int i = 0; i < (int)keyboardButtons.size(); ++i) {
        const auto &b = keyboardButtons[i];
        if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + keyHeight) return i;
    }
    return -1;
}

void VirtualKeyboard::press(ScummHost &host) {
    if (!open || hot < 0 || hot >= (int)keyboardButtons.size()) return;
    const auto &b = keyboardButtons[hot];
    if (b.key == shiftKey) { shift = !shift; return; }
    char ch = b.key;
    if (shift && ch >= 'a' && ch <= 'z') { ch = ch - 'a' + 'A'; shift = false; }
    if (ch) host.textKey(ch);
    if (!ch || ch == '\r') toggle();
}

void VirtualKeyboard::draw(ScreenFrame &frame) const {
    Canvas c; c.back();
    for (int i = 0; i < (int)keyboardButtons.size(); ++i) {
        const auto &b = keyboardButtons[i];
        const char ch = shift && b.key >= 'a' && b.key <= 'z' ? b.key - 'a' + 'A' : b.key;
        const bool active = shift && b.key == shiftKey;
        keyboardButton(c, b.label ? b.label : std::string(1, ch), b.x, b.y, b.w, keyHeight, b.label ? 32 : 46, i == hot, active);
    }
    c.take(frame, width, height);
}

void VirtualKeyboard::drawButton(ScreenFrame &frame, bool hot) {
    Canvas c;
    keyboardButton(c, "Keyboard", 0, 0, buttonWidth, buttonHeight, 34, hot);
    c.take(frame, buttonWidth, buttonHeight);
}

#ifndef _WIN32
void Shelf::restart(const std::string &m) { quest::restart(m); }
#else
void Shelf::restart(const std::string &m) {
    std::wstring line = GetCommandLineW(); if (line.find(L"--selftest") != std::wstring::npos && !GetEnvironmentVariableW(L"RDS_RESTART", nullptr, 0)) return;   // the variable: once, to test this
    SetEnvironmentVariableW(L"RDS_RESTART", nullptr);
    SetEnvironmentVariableW(L"RDS_SAY", wide(m).c_str()); STARTUPINFOW s{}; s.cb = sizeof s; PROCESS_INFORMATION p{};
    if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &s, &p)) { CloseHandle(p.hThread); CloseHandle(p.hProcess); }
}
#endif

void Shelf::loading(ScreenFrame &f, const std::string &title) {
    Canvas c; c.back(); c.text(title, 60, 380, W - 120, 80, 48, kWhite, DT_CENTER, true); c.text("Loading...", 60, 470, W - 120, 50, 30, kGrey, DT_CENTER); c.take(f);
}

void Shelf::savePicture(const ScreenFrame &f, const std::string &saves) {
    BITMAPINFOHEADER h{sizeof h, f.w, f.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0}; BITMAPFILEHEADER b{}; b.bfType = 0x4D42; b.bfOffBits = sizeof b + sizeof h; b.bfSize = b.bfOffBits + f.w * f.h * 4;
    std::ofstream o(fs::u8path(saves + "/shelf.bmp"), std::ios::binary); o.write((char *)&b, sizeof b); o.write((char *)&h, sizeof h);
    for (int y = f.h - 1; y >= 0; --y) for (int x = 0; x < f.w; ++x) { const std::uint32_t p = f.rgba[(std::size_t)y * f.w + x], q = (p & 0xFF00) | (p >> 16 & 0xFF) | (p & 0xFF) << 16; o.write((const char *)&q, 4); }
}

} // namespace rds
