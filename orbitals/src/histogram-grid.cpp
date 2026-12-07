// src/histogram-grid.cpp

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <lzma.h>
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

std::array<std::uint8_t, FileFormat::header_size>
make_header(int width, int height, Compression compression) {
   std::array<std::uint8_t, FileFormat::header_size> header{};
   std::copy(FileFormat::magic.begin(), FileFormat::magic.end(),
             header.begin());
   header[14] = FileFormat::major_version;
   header[15] = FileFormat::minor_version;
   store_be(header.data() + 16,
            static_cast<std::uint32_t>(FileFormat::header_size), 2);
   store_be(header.data() + 18, static_cast<std::uint32_t>(width), 4);
   store_be(header.data() + 22, static_cast<std::uint32_t>(height), 4);
   header[26] = static_cast<std::uint8_t>(compression);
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
   if (header[26] != static_cast<std::uint8_t>(Compression::none) &&
       header[26] != static_cast<std::uint8_t>(Compression::xz)) {
      return false;
   }
   return header[27] == 0;
}

struct LzmaStream {
   lzma_stream stream = LZMA_STREAM_INIT;
   LzmaStream() = default;
   LzmaStream(const LzmaStream&) = delete;
   LzmaStream& operator=(const LzmaStream&) = delete;
   ~LzmaStream() { lzma_end(&stream); }
};

bool encode_chunk(lzma_stream& stream, std::ofstream& out,
                  const std::uint8_t* data, std::size_t size,
                  lzma_action action) {
   stream.next_in = data;
   stream.avail_in = size;
   std::array<std::uint8_t, FileFormat::buffer_size> output{};

   while (true) {
      stream.next_out = output.data();
      stream.avail_out = output.size();
      const auto result = lzma_code(&stream, action);
      const auto produced = output.size() - stream.avail_out;
      if (produced > 0) {
         out.write(reinterpret_cast<const char*>(output.data()),
                   static_cast<std::streamsize>(produced));
         if (!out) {
            return false;
         }
      }
      if (result == LZMA_STREAM_END) {
         return action == LZMA_FINISH;
      }
      if (result != LZMA_OK) {
         return false;
      }
      if (action == LZMA_RUN && stream.avail_in == 0) {
         return true;
      }
   }
}

bool write_xz(std::ofstream& out, const std::vector<std::uint32_t>& counts) {
   LzmaStream coder;
   if (lzma_easy_encoder(&coder.stream, 6, LZMA_CHECK_CRC64) != LZMA_OK) {
      return false;
   }
   constexpr auto per_buffer =
      FileFormat::buffer_size / FileFormat::counter_size;
   std::array<std::uint8_t, FileFormat::buffer_size> buffer{};

   for (std::size_t offset = 0; offset < counts.size();) {
      const auto count = std::min(per_buffer, counts.size() - offset);
      for (std::size_t i = 0; i < count; ++i) {
         store_be(buffer.data() + i * FileFormat::counter_size,
                  counts[offset + i], 4);
      }
      if (!encode_chunk(coder.stream, out, buffer.data(),
                        count * FileFormat::counter_size, LZMA_RUN)) {
         return false;
      }
      offset += count;
   }
   return encode_chunk(coder.stream, out, nullptr, 0, LZMA_FINISH);
}

class XzReader {
 public:
   explicit XzReader(std::ifstream& in)
      : in_{in} {
      initialized_ = lzma_stream_decoder(&coder_.stream, 256ULL * 1024 * 1024,
                                         0) == LZMA_OK;
   }
   bool valid() const noexcept { return initialized_; }

   bool read_exact(std::uint8_t* dest, std::size_t size) {
      if (!initialized_ || ended_) {
         return false;
      }
      auto& stream = coder_.stream;
      stream.next_out = dest;
      stream.avail_out = size;

      while (stream.avail_out > 0) {
         if (!refill()) {
            return false;
         }
         const auto result = lzma_code(&stream, eof_ ? LZMA_FINISH : LZMA_RUN);
         if (result == LZMA_STREAM_END) {
            ended_ = true;
            return stream.avail_out == 0;
         }
         if (result != LZMA_OK) {
            return false;
         }
      }
      return true;
   }

   bool finish() {
      if (!initialized_) {
         return false;
      }
      auto& stream = coder_.stream;
      std::uint8_t extra{};
      while (!ended_) {
         if (!refill()) {
            return false;
         }
         stream.next_out = &extra;
         stream.avail_out = 1;
         const auto result = lzma_code(&stream, eof_ ? LZMA_FINISH : LZMA_RUN);
         if (stream.avail_out != 1) {
            return false; // Unexpected extra uncompressed data.
         }
         if (result == LZMA_STREAM_END) {
            ended_ = true;
            break;
         }
         if (result != LZMA_OK) {
            return false;
         }
      }
      return stream.avail_in == 0 &&
             in_.peek() == std::char_traits<char>::eof() && !in_.bad();
   }

 private:
   bool refill() {
      if (coder_.stream.avail_in != 0 || eof_) {
         return true;
      }
      in_.read(reinterpret_cast<char*>(input_.data()),
               static_cast<std::streamsize>(input_.size()));
      const auto received = in_.gcount();
      if (in_.bad()) {
         return false;
      }
      eof_ = in_.eof();
      coder_.stream.next_in = input_.data();
      coder_.stream.avail_in = static_cast<std::size_t>(received);
      return received > 0 || eof_;
   }

   std::ifstream& in_;
   LzmaStream coder_;
   std::array<std::uint8_t, FileFormat::buffer_size> input_{};
   bool initialized_{false};
   bool eof_{false};
   bool ended_{false};
};

} // namespace

bool HistogramGridFile::write(const std::string& file_name,
                              const HistogramGrid& hist,
                              Compression compression) {
   if (compression != Compression::none && compression != Compression::xz) {
      return false;
   }
   std::ofstream out{file_name, std::ios::binary};
   if (!out) {
      return false;
   }
   const auto header = make_header(hist.width(), hist.height(), compression);
   out.write(reinterpret_cast<const char*>(header.data()),
             static_cast<std::streamsize>(header.size()));
   if (!out) {
      return false;
   }
   const auto& counts = hist.data();
   if (compression == Compression::xz) {
      if (!write_xz(out, counts)) {
         return false;
      }
   } else {
      constexpr auto per_buffer =
         FileFormat::buffer_size / FileFormat::counter_size;
      std::array<std::uint8_t, FileFormat::buffer_size> buffer{};
      for (std::size_t offset = 0; offset < counts.size();) {
         const auto count = std::min(per_buffer, counts.size() - offset);
         for (std::size_t i = 0; i < count; ++i) {
            store_be(buffer.data() + i * FileFormat::counter_size,
                     counts[offset + i], 4);
         }
         out.write(
            reinterpret_cast<const char*>(buffer.data()),
            static_cast<std::streamsize>(count * FileFormat::counter_size));
         if (!out) {
            return false;
         }
         offset += count;
      }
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
   constexpr auto per_buffer =
      FileFormat::buffer_size / FileFormat::counter_size;
   std::array<std::uint8_t, FileFormat::buffer_size> buffer{};
   const auto compression = static_cast<Compression>(header[26]);

   if (compression == Compression::xz) {
      XzReader reader{in};
      if (!reader.valid()) {
         return std::nullopt;
      }
      for (std::size_t offset = 0; offset < total;) {
         const auto count = std::min(per_buffer, total - offset);
         if (!reader.read_exact(buffer.data(),
                                count * FileFormat::counter_size)) {
            return std::nullopt;
         }
         for (std::size_t i = 0; i < count; ++i) {
            counts[offset + i] =
               load_be(buffer.data() + i * FileFormat::counter_size, 4);
         }
         offset += count;
      }
      if (!reader.finish()) {
         return std::nullopt;
      }
   } else {
      for (std::size_t offset = 0; offset < total;) {
         const auto count = std::min(per_buffer, total - offset);
         in.read(
            reinterpret_cast<char*>(buffer.data()),
            static_cast<std::streamsize>(count * FileFormat::counter_size));
         if (!in) {
            return std::nullopt;
         }
         for (std::size_t i = 0; i < count; ++i) {
            counts[offset + i] =
               load_be(buffer.data() + i * FileFormat::counter_size, 4);
         }
         offset += count;
      }
      if (in.peek() != std::char_traits<char>::eof() || in.bad()) {
         return std::nullopt;
      }
   }
   return HistogramGrid{width, height, std::move(counts)};
}

