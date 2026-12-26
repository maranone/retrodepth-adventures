// SPDX-License-Identifier: GPL-3.0-or-later
#include "update.h"
#include "version.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>
#else
#include "quest/quest.h"
#endif
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
namespace rds {
struct UpdateCheck::State { std::mutex m; std::shared_ptr<const Release> r; };

Release parseRelease(const std::string &text) {
    Release r; std::istringstream in(text);
    for (std::string l; std::getline(in, l) && r.games.size() < 200;) {
        while (!l.empty() && (unsigned char)l.back() <= ' ') l.pop_back();
        std::istringstream w(l); std::string key, id, title; w >> key >> id;
        if (key == "version" && id.size() < 20 && id.find_first_not_of("0123456789.") == std::string::npos) r.version = id;
        else if (key == "game" && !id.empty()) { std::getline(w >> std::ws, title); if (!title.empty() && title.size() < 60) r.games.push_back({id, title}); }
    }
    return r;
}
bool newer(const std::string &a, const std::string &b) {
    int x[3] = {}, y[3] = {}; if (std::sscanf(a.c_str(), "%d.%d.%d", x, x + 1, x + 2) < 1 || std::sscanf(b.c_str(), "%d.%d.%d", y, y + 1, y + 2) < 1) return false;
    for (int i = 0; i < 3; ++i) if (x[i] != y[i]) return x[i] > y[i];
    return false;
}
#ifndef _WIN32
static std::string fetch() { return quest::fetch(RDS_HOME "/releases/latest/download/version.txt"); }
void UpdateCheck::openPage() { quest::openPage(RDS_HOME "/releases/latest"); }
#else
static std::string fetch() {
    std::string out; auto use = [](HINTERNET h) { return std::unique_ptr<void, decltype(&WinHttpCloseHandle)>(h, WinHttpCloseHandle); };
    auto s = use(WinHttpOpen(L"retrodepth-adventures", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)); if (!s) return out;
    WinHttpSetTimeouts(s.get(), 5000, 5000, 5000, 5000);
    auto c = use(WinHttpConnect(s.get(), L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0)); if (!c) return out;
    auto q = use(WinHttpOpenRequest(c.get(), L"GET", L"/maranone/retrodepth-adventures/releases/latest/download/version.txt", nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE)); if (!q) return out;
    if (!WinHttpSendRequest(q.get(), nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(q.get(), nullptr)) return out;
    DWORD code = 0, n = sizeof code; WinHttpQueryHeaders(q.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr); if (code != 200) return out;
    char b[4096]; while (out.size() < 65536 && WinHttpReadData(q.get(), b, sizeof b, &n) && n) out.append(b, n);
    return out;
}
#endif
void UpdateCheck::start(const std::string &root) {
    std::error_code e; if (state || std::filesystem::exists(std::filesystem::u8path(root + "/no-update-check.txt"), e)) return;
    state = std::make_shared<State>();
    std::thread([s = state] {                                  // on its own: closing the program never waits for the network
        const char *f = std::getenv("RDS_UPDATE_FILE"); std::string t;      // tests: a file instead of the network
        if (f) { std::ifstream in(f, std::ios::binary); std::ostringstream o; o << in.rdbuf(); t = o.str(); } else t = fetch();
        auto r = std::make_shared<Release>(parseRelease(t)); if (!newer(r->version, RDS_VERSION)) return;
        std::lock_guard<std::mutex> l(s->m); s->r = std::move(r);
    }).detach();
}
std::shared_ptr<const Release> UpdateCheck::answer() const { if (!state) return nullptr; std::lock_guard<std::mutex> l(state->m); return state->r; }
#ifdef _WIN32
void UpdateCheck::openPage() { ShellExecuteW(nullptr, L"open", L"" RDS_HOME "/releases/latest", nullptr, nullptr, SW_SHOWNORMAL); }
#endif
}
