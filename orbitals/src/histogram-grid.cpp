// src/histogram-grid.cpp

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "histogram-grid.hpp"

namespace {

struct FileFormat {
   static constexpr std::array<std::uint8_t, 14> magic{
      '%', 'O', 'R', 'B', 'I', 'T', 'A', 'L', 'S', ' ', 'H', 'I', 'S', 'T'};

   static constexpr std::uint8_t major_version{1};
   static constexpr std::uint8_t minor_version{0};
   static constexpr std::size_t header_size{28};
   static constexpr std::uint8_t no_compression{0};

   static constexpr std::size_t buffer_size{32768};
   static constexpr std::size_t counter_size{4};
};

void store_be(std::uint8_t* dest, std::uint32_t value, int bytes) {
   for (int i = bytes - 1; i >= 0; --i) {
      dest[i] = static_cast<std::uint8_t>(value & 0xff);
      value >>= 8;
   }
}

std::uint32_t load_be(const std::uint8_t* src, int bytes) {
   std::uint32_t value{0};

   for (int i = 0; i < bytes; ++i) {
      value = (value << 8) | src[i];
   }

   return value;
}

std::array<std::uint8_t, FileFormat::header_size> make_header(int width,
                                                              int height) {
   std::array<std::uint8_t, FileFormat::header_size> header{};

   std::copy(FileFormat::magic.begin(), FileFormat::magic.end(),
             header.begin());

   header[14] = FileFormat::major_version;
   header[15] = FileFormat::minor_version;

   store_be(header.data() + 16, FileFormat::header_size, 2);
   store_be(header.data() + 18, static_cast<std::uint32_t>(width), 4);
   store_be(header.data() + 22, static_cast<std::uint32_t>(height), 4);

   header[26] = FileFormat::no_compression;
   header[27] = 0;

   return header;
}

bool valid_header(
   const std::array<std::uint8_t, FileFormat::header_size>& header) {

   if (!std::equal(FileFormat::magic.begin(), FileFormat::magic.end(),
                   header.begin())) {
      return false;
   }

   if (header[14] != FileFormat::major_version ||
       header[15] != FileFormat::minor_version) {
      return false;
   }

   if (load_be(header.data() + 16, 2) != FileFormat::header_size) {
      return false;
   }

   if (header[26] != FileFormat::no_compression || header[27] != 0) {
      return false;
   }

   return true;
}

} // namespace

bool HistogramGridFile::write(const std::string& file_name,
                              const HistogramGrid& hist, Compression) {
   std::ofstream out{file_name, std::ios::binary};

   if (!out) {
      return false;
   }

   const auto header = make_header(hist.width(), hist.height());

   out.write(reinterpret_cast<const char*>(header.data()),
             static_cast<std::streamsize>(header.size()));

   if (!out) {
      return false;
   }

   const auto& counts = hist.data();

   constexpr auto counters_per_buffer =
      FileFormat::buffer_size / FileFormat::counter_size;

   std::array<std::uint8_t, FileFormat::buffer_size> buffer{};

   for (std::size_t offset = 0; offset < counts.size();) {
      const auto count = std::min(counters_per_buffer, counts.size() - offset);

      for (std::size_t i = 0; i < count; ++i) {
         store_be(buffer.data() + i * FileFormat::counter_size,
                  counts[offset + i], FileFormat::counter_size);
      }

      const auto bytes = count * FileFormat::counter_size;

      out.write(reinterpret_cast<const char*>(buffer.data()),
                static_cast<std::streamsize>(bytes));

      if (!out) {
         return false;
      }

      offset += count;
   }

   out.close();
   return static_cast<bool>(out);
}

std::optional<HistogramGrid>
HistogramGridFile::read(const std::string& file_name) {
   std::ifstream in{file_name, std::ios::binary};

   if (!in) {
      return std::nullopt;
   }

   std::array<std::uint8_t, FileFormat::header_size> header{};

   in.read(reinterpret_cast<char*>(header.data()),
           static_cast<std::streamsize>(header.size()));

   if (!in || !valid_header(header)) {
      return std::nullopt;
   }

   const auto raw_width = load_be(header.data() + 18, 4);
   const auto raw_height = load_be(header.data() + 22, 4);

   if (raw_width == 0 || raw_height == 0 ||
       raw_width > std::numeric_limits<int>::max() ||
       raw_height > std::numeric_limits<int>::max()) {
      return std::nullopt;
   }

   const int width = static_cast<int>(raw_width);
   const int height = static_cast<int>(raw_height);

   const auto w = static_cast<std::size_t>(width);
   const auto h = static_cast<std::size_t>(height);

   if (w > std::numeric_limits<std::size_t>::max() / h) {
      return std::nullopt;
   }

   const auto total = w * h;

   if (total > std::vector<std::uint32_t>{}.max_size()) {
      return std::nullopt;
   }

   std::vector<std::uint32_t> counts(total);

   constexpr auto counters_per_buffer =
      FileFormat::buffer_size / FileFormat::counter_size;

   std::array<std::uint8_t, FileFormat::buffer_size> buffer{};

   for (std::size_t offset = 0; offset < total;) {
      const auto count = std::min(counters_per_buffer, total - offset);

      const auto bytes = count * FileFormat::counter_size;

      in.read(reinterpret_cast<char*>(buffer.data()),
              static_cast<std::streamsize>(bytes));

      if (!in) {
         return std::nullopt;
      }

      for (std::size_t i = 0; i < count; ++i) {
         counts[offset + i] =
            load_be(buffer.data() + i * FileFormat::counter_size,
                    FileFormat::counter_size);
      }

      offset += count;
   }

   // Reject trailing data in this version of the format.
   if (in.peek() != std::char_traits<char>::eof() || in.bad()) {
      return std::nullopt;
   }

   return HistogramGrid{width, height, std::move(counts)};
}

