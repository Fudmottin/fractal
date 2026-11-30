// src/color-palette.hpp

#ifndef COLOR_PALETTE_HPP
#define COLOR_PALETTE_HPP

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <vector>

struct ColorRGBA {
   std::uint8_t red{0};
   std::uint8_t green{0};
   std::uint8_t blue{0};
   std::uint8_t alpha{255};
};

using ColorPalette = std::vector<ColorRGBA>;

ColorPalette make_palette(std::string_view name, std::size_t size);

#endif // COLOR_PALETTE_HPP

