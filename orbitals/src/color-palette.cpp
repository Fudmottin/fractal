// src/color-palette.cpp

#include "color-palette.hpp"

namespace {} // namespace

ColorPalette make_ironbow(std::size_t size) {
   if (size < 2) {
      throw std::invalid_argument("Palette must contain at least two colors");
   }

   constexpr std::array<ColorRGBA, 8> anchors{{
      {0, 0, 0, 255},      // Black
      {24, 12, 66, 255},   // Dark blue
      {96, 32, 96, 255},   // Purple
      {179, 38, 101, 255}, // Magenta
      {223, 55, 48, 255},  // Red
      {244, 126, 34, 255}, // Orange
      {255, 218, 85, 255}, // Yellow
      {255, 255, 255, 255} // White
   }};

   ColorPalette palette;
   palette.reserve(size);

   for (std::size_t i = 0; i < size; ++i) {
      const double position = static_cast<double>(i) /
                              (static_cast<double>(size) - 1) *
                              (anchors.size() - 1);

      const auto first =
         std::min(static_cast<std::size_t>(position), anchors.size() - 2);

      const double fraction = position - static_cast<double>(first);

      const auto interpolate = [fraction](std::uint8_t a, std::uint8_t b) {
         return static_cast<std::uint8_t>(std::lround(std::lerp(
            static_cast<double>(a), static_cast<double>(b), fraction)));
      };

      const auto& a = anchors[first];
      const auto& b = anchors[first + 1];

      palette.push_back({interpolate(a.red, b.red),
                         interpolate(a.green, b.green),
                         interpolate(a.blue, b.blue)});
   }

   return palette;
}

