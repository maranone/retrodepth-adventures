// RetroDepth Adventures: the picture behind things that were cut out of it. GPLv3.
#pragma once
#include <cstdint>
#include <vector>

namespace rds {
// For every pixel of `cut`: the index of the pixel elsewhere in the picture to show there, so that what is around goes on behind it
// (matching pieces are searched, coarse to fine). Other pixels: themselves. Takes a fraction of a second: meant for another thread.
std::vector<int> matchFill(const std::vector<std::uint8_t> &picture, const std::vector<std::uint8_t> &palette, const std::vector<std::uint8_t> &cut, int w, int h);
}
