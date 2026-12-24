// SPDX-License-Identifier: GPL-3.0-or-later
// RETRODEPTH ADVENTURES in blocks of 5 x 7: a red R, a green D, the rest white.
#pragma once
#include <array>

namespace rds {
struct Name {
    static constexpr int kLetters = 21;
    static bool on(int letter, int x, int y) {
        static const char *const all[] = {   // rows of a letter one after the other
            "####.#...##...#####.#.#..#..#.#...#",
            "######....#....####.#....#....#####",
            "#####..#....#....#....#....#....#..",
            ".###.#...##...##...##...##...#.###.",
            "####.#...##...##...##...##...#####.",
            "####.#...##...#####.#....#....#....",
            "#...##...##...#######...##...##...#",
            ".###.#...##...#######...##...##...#",
            "#...##...##...##...##...#.#.#...#..",
            "#...###..###..##.#.##..###..###...#",
            "#...##...##...##...##...##...#.###.",
            ".#####....#.....###.....#....#####.",
            "..................................."};
        static const char text[] = "RETRODEPTH ADVENTURES", have[] = "RETODPHAVNUS ";
        if (letter < 0 || letter >= kLetters || x < 0 || y < 0 || x >= 5 || y >= 7) return false;
        int i = 0; while (have[i] != text[letter]) ++i; return all[i][y * 5 + x] == '#';
    }
    static int part(int letter) { return letter == 0 ? 0 : letter == 5 ? 1 : 2; }          // Retro, Depth
    static std::array<int, 3> colour(int part) { if (part == 0) return {225, 45, 45}; if (part == 1) return {60, 205, 80}; return {240, 240, 248}; }
};
} // namespace rds
