// SPDX-License-Identifier: GPL-3.0-or-later
// The menu's drawing without Windows: the same few calls shelf.cpp makes there, with a font from the package.
#pragma once
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
using COLORREF = std::uint32_t; using UINT = unsigned; using LONG = std::int32_t; using DWORD = std::uint32_t; using WORD = std::uint16_t;
constexpr COLORREF RGB(int r, int g, int b) { return (COLORREF)(r | g << 8 | b << 16); }
enum : UINT { DT_LEFT = 0, DT_CENTER = 1, DT_WORDBREAK = 16 }; enum { BI_RGB = 0 };
#pragma pack(push, 2)
struct BITMAPFILEHEADER { WORD bfType; DWORD bfSize; WORD bfReserved1, bfReserved2; DWORD bfOffBits; };
#pragma pack(pop)
struct BITMAPINFOHEADER { DWORD biSize; LONG biWidth, biHeight; WORD biPlanes, biBitCount; DWORD biCompression, biSizeImage; LONG biXPelsPerMeter, biYPelsPerMeter; DWORD biClrUsed, biClrImportant; };

struct Font {
    std::vector<unsigned char> data; stbtt_fontinfo f{}; bool ok = false; int up = 0, down = 0, gap = 0;
    Font() {
        for (const char *n : {"engine-data/menu.ttf", "/system/fonts/Roboto-Regular.ttf", "/system/fonts/RobotoStatic-Regular.ttf", "/system/fonts/DroidSans.ttf", "/system/fonts/NotoSans-Regular.ttf"}) {
            std::ifstream in(n, std::ios::binary); data.assign(std::istreambuf_iterator<char>(in), {}); if (data.size() < 1000) continue;
            if (const int at = stbtt_GetFontOffsetForIndex(data.data(), 0); at >= 0 && stbtt_InitFont(&f, data.data(), at)) { stbtt_GetFontVMetrics(&f, &up, &down, &gap); ok = true; return; }
        }
        std::fprintf(stderr, "no font for the menu\n");
    }
};
template <int W, int H> struct PlainCanvas {
    std::vector<std::uint32_t> all = std::vector<std::uint32_t>((std::size_t)W * H); std::uint32_t *px = all.data();      // 0x00RRGGBB, as in Windows
    static std::uint32_t dot(COLORREF c) { return (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF); }
    void box(int x, int y, int w, int h, COLORREF c) { for (int j = std::max(0, y); j < std::min(H, y + h); ++j) for (int i = std::max(0, x); i < std::min(W, x + w); ++i) px[(std::size_t)j * W + i] = dot(c); }
    static std::vector<int> letters(const std::string &s) { std::vector<int> r; for (std::size_t i = 0; i < s.size();) { const unsigned char c = s[i++]; int v = c, more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0; if (more) v = c & (0x3F >> more); while (more-- && i < s.size()) v = v << 6 | (s[i++] & 0x3F); r.push_back(v); } return r; }
    void text(const std::string &s, int x, int y, int w, int h, int size, COLORREF c, UINT how = DT_LEFT, bool bold = false) {
        static Font f; if (!f.ok) return; const float k = stbtt_ScaleForMappingEmToPixels(&f.f, (float)size); const std::vector<int> t = letters(s);
        auto wide = [&](const std::vector<int> &l) { float r = 0; for (int q : l) { int a, b; stbtt_GetCodepointHMetrics(&f.f, q, &a, &b); r += a * k + bold; } return r; };
        std::vector<std::vector<int>> lines(1);
        if (how & DT_WORDBREAK) {                             // between words; a path without spaces goes on where the room ends
            std::vector<int> word; auto put = [&] { std::vector<int> l = lines.back(); l.insert(l.end(), word.begin(), word.end()); if (wide(l) <= w) lines.back() = l; else { if (!lines.back().empty()) lines.emplace_back(); for (int q : word) { if (lines.back().empty() && q == ' ') continue; lines.back().push_back(q); if (wide(lines.back()) > w) { lines.back().pop_back(); lines.emplace_back(1, q); } } } word.clear(); };
            for (int q : t) { word.push_back(q); if (q == ' ' || q == '/') put(); } put();
        } else if (lines[0] = t; wide(t) > w) { while (!lines[0].empty() && (wide(lines[0]) + wide({'.', '.', '.'}) > w)) lines[0].pop_back(); lines[0].insert(lines[0].end(), {'.', '.', '.'}); }
        const int step = (int)(size * 1.33f); float base = y + size * .98f;
        for (auto &l : lines) {
            if (base - size > y + h) break; float at = how & DT_CENTER ? x + (w - wide(l)) / 2 : (float)x;
            for (int q : l) {
                int a, b; stbtt_GetCodepointHMetrics(&f.f, q, &a, &b);
                for (int twice = 0; twice <= bold; ++twice) {
                    const float px0 = at + twice * .8f; const int ix = (int)std::floor(px0); int gw, gh, ox, oy; unsigned char *m = stbtt_GetCodepointBitmapSubpixel(&f.f, k, k, px0 - ix, 0, q, &gw, &gh, &ox, &oy); if (!m) continue;
                    for (int j = 0; j < gh; ++j) for (int i = 0; i < gw; ++i) { const int X = ix + ox + i, Y = (int)base + oy + j; if (X < 0 || Y < y || X >= W || Y >= std::min(H, y + h)) continue; auto &d = px[(std::size_t)Y * W + X]; const int v = m[j * gw + i]; const std::uint32_t n = dot(c); std::uint32_t r = 0; for (int sh = 0; sh < 24; sh += 8) r |= (((d >> sh & 255) * (255 - v) + (n >> sh & 255) * v) / 255) << sh; d = r; }
                    stbtt_FreeBitmap(m, nullptr);
                }
                at += a * k + bold;
            }
            base += step;
        }
    }
    // One of our own pictures (savePicture): the upper `part` hundredths, made to fit.
    bool picture(const std::string &file, int x, int y, int w, int h, int part) {
        std::ifstream in(file, std::ios::binary); BITMAPFILEHEADER b{}; BITMAPINFOHEADER i{}; if (!in.read((char *)&b, sizeof b) || !in.read((char *)&i, sizeof i) || b.bfType != 0x4D42 || i.biBitCount != 32 || i.biWidth < 1 || i.biHeight < 1 || i.biWidth > 4096 || i.biHeight > 4096) return false;
        std::vector<std::uint32_t> p((std::size_t)i.biWidth * i.biHeight); in.seekg(b.bfOffBits); if (!in.read((char *)p.data(), (std::streamsize)p.size() * 4)) return false; const int rows = i.biHeight * part / 100;
        for (int j = 0; j < h; ++j) for (int c = 0; c < w; ++c) {      // the mean of what falls on a dot
            const int x0 = c * i.biWidth / w, x1 = std::max(x0 + 1, (c + 1) * i.biWidth / w), y0 = j * rows / h, y1 = std::max(y0 + 1, (j + 1) * rows / h); std::uint32_t s[3] = {}, n = 0;
            for (int v = y0; v < y1; ++v) for (int u = x0; u < x1; ++u, ++n) { const std::uint32_t q = p[(std::size_t)(i.biHeight - 1 - v) * i.biWidth + u]; for (int k = 0; k < 3; ++k) s[k] += q >> k * 8 & 255; }
            px[(std::size_t)(y + j) * W + x + c] = s[0] / n | s[1] / n << 8 | s[2] / n << 16;
        }
        return true;
    }
};
