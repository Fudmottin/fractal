// src/color-palette.cpp

#include <array>
#include <string>
#include <string_view>

#include "color-palette.hpp"

namespace {

template<std::size_t N>
ColorPalette make_palette_from_anchors(const std::array<ColorRGBA, N>& anchors,
                                       std::size_t size) {

   if (size < 2) {
      throw std::invalid_argument("Palette must contain at least two colors");
   }

   ColorPalette palette;
   palette.reserve(size);

   for (std::size_t i = 0; i < size; ++i) {
      const double position = static_cast<double>(i) /
                              (static_cast<double>(size) - 1.0) *
                              static_cast<double>(N - 1);

      const auto first = std::min(static_cast<std::size_t>(position), N - 2);

      const double fraction = position - static_cast<double>(first);

      const auto interpolate = [fraction](std::uint8_t a, std::uint8_t b) {
         return static_cast<std::uint8_t>(std::lround(std::lerp(
            static_cast<double>(a), static_cast<double>(b), fraction)));
      };

      const auto& a = anchors[first];
      const auto& b = anchors[first + 1];

      palette.push_back({interpolate(a.red, b.red),
                         interpolate(a.green, b.green),
                         interpolate(a.blue, b.blue), 255});
   }

   return palette;
}

ColorPalette make_ironbow(std::size_t size) {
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

   return make_palette_from_anchors(anchors, size);
}

ColorPalette make_viridis(std::size_t size) {
   constexpr std::array<ColorRGBA, 10> anchors{{
      {68, 1, 84, 255}, // Deep purple
      {72, 40, 120, 255},
      {62, 73, 137, 255},
      {49, 104, 142, 255},
      {38, 130, 142, 255},
      {31, 158, 137, 255},
      {53, 183, 121, 255},
      {110, 206, 88, 255},
      {181, 222, 43, 255},
      {253, 231, 37, 255} // Yellow
   }};

   return make_palette_from_anchors(anchors, size);
}

ColorPalette make_inferno(std::size_t size) {
   constexpr std::array<ColorRGBA, 11> anchors{{
      {0, 0, 4, 255}, // Near black
      {22, 11, 57, 255},
      {66, 10, 104, 255},
      {106, 23, 110, 255},
      {147, 38, 103, 255},
      {188, 55, 84, 255},
      {221, 81, 58, 255},
      {243, 120, 25, 255},
      {252, 165, 10, 255},
      {246, 215, 70, 255},
      {252, 255, 164, 255} // Pale yellow
   }};

   return make_palette_from_anchors(anchors, size);
}

ColorPalette make_magma(std::size_t size) {
   constexpr std::array<ColorRGBA, 10> anchors{{
      {0, 0, 4, 255}, // Near black
      {24, 15, 61, 255},
      {68, 15, 118, 255},
      {114, 31, 129, 255},
      {158, 47, 127, 255},
      {205, 64, 113, 255},
      {241, 96, 93, 255},
      {253, 150, 104, 255},
      {254, 202, 141, 255},
      {252, 253, 191, 255} // Pale yellow-white
   }};

   return make_palette_from_anchors(anchors, size);
}

} // namespace

ColorPalette make_palette(std::string_view name, std::size_t size) {
   if (name == "ironbow") {
      return make_ironbow(size);
   }

   if (name == "viridis") {
      return make_viridis(size);
   }

   if (name == "inferno") {
      return make_inferno(size);
   }

   if (name == "magma") {
      return make_magma(size);
   }

   throw std::invalid_argument("Unknown color palette: " + std::string{name});
}

