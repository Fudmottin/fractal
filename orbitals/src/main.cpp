// src/main.cpp

#include <boost/program_options.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <limits>
#include <locale>
#include <optional>
#include <png.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "color-palette.hpp"
#include "histogram-grid.hpp"

using Complex = std::complex<double>;
namespace po = boost::program_options;

struct OrbitalResult {
   std::vector<Complex> points;
   int iterations{0};
   bool escaped{false};
};

struct CoordinateGrid {
   std::vector<double> real;
   std::vector<double> imag;

   CoordinateGrid(Complex top_left, Complex bottom_right, int columns, int rows)
      : real(make_axis(top_left.real(), bottom_right.real(), columns))
      , imag(make_axis(top_left.imag(), bottom_right.imag(), rows)) {}

 private:
   static std::vector<double> make_axis(double start, double end, int samples) {
      const double step = (end - start) / samples;

      std::vector<double> coordinates;
      coordinates.reserve(static_cast<std::size_t>(samples));

      for (int i = 0; i < samples; ++i) {
         coordinates.push_back(start + (i + 0.5) * step);
      }

      return coordinates;
   }
};

inline void compute_orbits(Complex c, int max_iterations,
                           OrbitalResult& result) {
   result.points.clear();
   result.points.reserve(static_cast<std::size_t>(max_iterations));

   result.iterations = 0;
   result.escaped = false;

   Complex z{0.0, 0.0};

   for (int i = 0; i < max_iterations; ++i) {
      z = z * z + c;
      ++result.iterations;

      if (std::norm(z) > 4.0) {
         result.escaped = true;
         break;
      }

      result.points.push_back(z);
   }
}

std::vector<OrbitalResult> compute_orbital_results(const CoordinateGrid& grid,
                                                   int max_iterations) {
   std::vector<OrbitalResult> results;

   results.reserve(grid.imag.size() * grid.real.size());
   for (double imag : grid.imag) {
      for (double real : grid.real) {
         auto& result = results.emplace_back();
         const Complex c{real, imag};

         compute_orbits(c, max_iterations, result);
         result.points.shrink_to_fit();
      }
   }

   return results;
}

struct VisualizationType {
   static constexpr const char* Dual{"dual"};
   static constexpr const char* Orbitals{"orbitals"};
   static constexpr const char* Buddhabrot{"buddhabrot"};
};

struct Configuration {
   static constexpr int default_max_iterations{1000};
   static constexpr int default_width{640};
   static constexpr int default_samples{640};
   static constexpr int default_escape_threshold{16};
   static constexpr bool default_escaped_only{false};
   static constexpr bool default_color_off{false};
   static constexpr Complex default_top_left{-2.0, 2.0};
   static constexpr Complex default_bottom_right{2.0, -2.0};
   static constexpr const char* default_output{"out"};
   static constexpr const char* default_palette{"ironbow"};
   static constexpr int default_palette_size{256};
   static constexpr bool default_transparent_background{false};
   static constexpr const char* default_compression{"xz"};
   static constexpr const char* default_visualization{
      VisualizationType::Orbitals};

   Complex top_left{default_top_left};
   Complex bottom_right{default_bottom_right};

   std::string palette{default_palette};
   std::string output{default_output};
   std::optional<std::string> input;
   std::optional<std::string> save_histogram;
   std::string compression{default_compression};
   std::string visualization{default_visualization};
   int max_iterations{default_max_iterations};
   int width{default_width};
   int samples{default_samples};
   int sample_rows{0};
   int escape_threshold{default_escape_threshold};
   int palette_size{default_palette_size};
   bool escaped_only{default_escaped_only};
   bool color_off{default_color_off};
   bool transparent_background{default_transparent_background};
};

Complex parse_complex(const std::string& value) {
   std::istringstream stream{value};
   stream.imbue(std::locale::classic());

   double real{};
   double imag{};
   char separator{};

   if (!(stream >> real >> separator >> imag) || separator != ',') {
      throw std::invalid_argument("Expected complex coordinate as real,imag");
   }

   stream >> std::ws;

   if (!stream.eof() || !std::isfinite(real) || !std::isfinite(imag)) {
      throw std::invalid_argument("Invalid complex coordinate: " + value);
   }

   return {real, imag};
}

int compute_sample_rows(const Configuration& config) {
   const double rectangle_width =
      config.bottom_right.real() - config.top_left.real();

   const double rectangle_height =
      config.top_left.imag() - config.bottom_right.imag();

   const double rows = config.samples * (rectangle_height / rectangle_width);

   if (!std::isfinite(rows) ||
       rows > static_cast<double>(std::numeric_limits<int>::max() - 1)) {
      throw std::invalid_argument("Computed sampling height is out of range");
   }

   return static_cast<int>(std::max(1L, std::lround(rows)));
}

std::optional<Configuration> parse_arguments(int argc, char* argv[]) {
   po::options_description options{"Options"};

   auto add = options.add_options();
   add("help,h", "Display this help message");
   add("version,v", "Display version information");
   add("max-iterations,n",
       po::value<int>()->default_value(Configuration::default_max_iterations),
       "Maximum iterations per orbit");
   add("width,w", po::value<int>()->default_value(Configuration::default_width),
       "Square output image width in pixels");
   add("samples,s",
       po::value<int>()->default_value(Configuration::default_samples),
       "Number of sampling columns in the complex plane");
   add("top-left", po::value<std::string>(),
       "Top-left complex coordinate (real,imag)");
   add("bottom-right", po::value<std::string>(),
       "Bottom-right complex coordinate (real,imag)");
   add("output,o",
       po::value<std::string>()->default_value(Configuration::default_output),
       "Output filename without extension");
   add("input", po::value<std::string>(),
       "Load histogram from file instead of computing");
   add("save-histogram", po::value<std::string>(),
       "Save computed histogram to file");
   add("escape-threshold",
       po::value<int>()->default_value(Configuration::default_escape_threshold),
       "Minimum recorded points for an escaping orbit");
   add("escaped-only",
       po::bool_switch()->default_value(Configuration::default_escaped_only),
       "Accumulate escaping orbits instead of bounded orbits");
   add("color-off",
       po::bool_switch()->default_value(Configuration::default_color_off),
       "Use grayscale palette");
   add("palette,p",
       po::value<std::string>()->default_value(Configuration::default_palette),
       "Color palette name (ironbow, viridis, inferno, magma)");
   add("palette-size",
       po::value<int>()->default_value(Configuration::default_palette_size),
       "Number of entries in the color palette");
   add("transparent-background",
       po::bool_switch()->default_value(
          Configuration::default_transparent_background),
       "Make unvisited pixels transparent (color mode only)");
   add("compression",
       po::value<std::string>()->default_value(
          Configuration::default_compression),
       "Histogram compression method (none, xz)");
   add("visualization",
       po::value<std::string>()->default_value(
          Configuration::default_visualization),
       "Visualization (orbitals, buddhabrot, dual)");

   po::variables_map vm;
   po::store(po::parse_command_line(argc, argv, options), vm);

   if (vm.count("help") != 0) {
      std::cout << "Usage: orbitals [options]\n\n";
      std::cout << options << '\n';
      return std::nullopt;
   }

   if (vm.count("version") != 0) {
      std::cout << "orbitals " << ORBITALS_VERSION << '\n';
      return std::nullopt;
   }

   po::notify(vm);

   Configuration config;

   config.max_iterations = vm["max-iterations"].as<int>();
   config.width = vm["width"].as<int>();
   config.samples = vm["samples"].as<int>();
   config.output = vm["output"].as<std::string>();
   config.escape_threshold = vm["escape-threshold"].as<int>();
   config.escaped_only = vm["escaped-only"].as<bool>();
   config.color_off = vm["color-off"].as<bool>();
   config.palette = vm["palette"].as<std::string>();
   config.palette_size = vm["palette-size"].as<int>();
   config.transparent_background = vm["transparent-background"].as<bool>();
   config.compression = vm["compression"].as<std::string>();
   config.visualization = vm["visualization"].as<std::string>();

   if (vm.count("input") != 0) {
      config.input = vm["input"].as<std::string>();
   }
   if (vm.count("save-histogram") != 0) {
      config.save_histogram = vm["save-histogram"].as<std::string>();
   }

   // Validate options and fail hard on invalid option
   if (config.max_iterations <= 0) {
      throw std::invalid_argument("max-iterations must be positive");
   }
   if (config.width <= 0 || config.width % 2 != 0) {
      throw std::invalid_argument(
         "width must be an even number greater than 0");
   }
   if (config.samples < 16) {
      throw std::invalid_argument("Samples must be at least 16");
   }
   if (vm.count("top-left") != 0) {
      config.top_left = parse_complex(vm["top-left"].as<std::string>());
   }
   if (vm.count("bottom-right") != 0) {
      config.bottom_right = parse_complex(vm["bottom-right"].as<std::string>());
   }
   if (config.top_left.real() >= config.bottom_right.real()) {
      throw std::invalid_argument("top-left must be left of bottom-right");
   }
   if (config.top_left.imag() <= config.bottom_right.imag()) {
      throw std::invalid_argument("top-left must be above bottom-right");
   }
   if (config.output.empty()) {
      throw std::invalid_argument("output filename must not be empty");
   }
   if (config.escape_threshold < 0) {
      throw std::invalid_argument("escape-threshold must be nonnegative");
   }
   if (config.palette_size < 2) {
      throw std::invalid_argument("palette-size must be at least 2");
   }
   if (config.input && config.input->empty()) {
      throw std::invalid_argument("input filename must not be empty");
   }
   if (config.save_histogram && config.save_histogram->empty()) {
      throw std::invalid_argument("save-histogram filename must not be empty");
   }
   if (config.input && config.save_histogram) {
      throw std::invalid_argument(
         "--input and --save-histogram cannot be combined");
   }
   if (config.compression != "none" && config.compression != "xz") {
      throw std::invalid_argument("compression must be 'none' or 'xz'");
   }
   if (config.escaped_only) {
      config.visualization = "buddhabrot";
   }
   if (config.visualization != VisualizationType::Orbitals &&
       config.visualization != VisualizationType::Buddhabrot &&
       config.visualization != VisualizationType::Dual) {
      throw std::invalid_argument(
         "visualization must be 'orbitals', 'buddhabrot', or 'dual'");
   }
   if (config.visualization == VisualizationType::Buddhabrot) {
      config.escaped_only = true;
   }

   config.sample_rows = compute_sample_rows(config);

   return config;
}

std::vector<std::uint8_t> make_grayscale(const HistogramGrid& histogram,
                                         std::uint32_t max_count) {
   const auto& counts = histogram.data();
   std::vector<std::uint8_t> pixels(counts.size(), 0);

   if (max_count == 0) {
      return pixels;
   }

   const double scale = 255.0 / std::log1p(static_cast<double>(max_count));

   for (std::size_t i = 0; i < counts.size(); ++i) {
      if (counts[i] > 0) {
         const double intensity =
            std::log1p(static_cast<double>(counts[i])) * scale;
         pixels[i] = static_cast<std::uint8_t>(
            std::clamp(std::lround(intensity), 0L, 255L));
      }
   }

   return pixels;
}

void write_grayscale_png(const std::string& filename, int width, int height,
                         const std::vector<std::uint8_t>& pixels) {
   if (width <= 0 || height <= 0) {
      throw std::invalid_argument("PNG dimensions must be positive");
   }

   const auto expected_size =
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height);

   if (pixels.size() != expected_size) {
      throw std::invalid_argument(
         "Pixel buffer size does not match image dimensions");
   }

   FILE* fp = std::fopen(filename.c_str(), "wb");

   if (fp == nullptr) {
      throw std::runtime_error("Failed to open output PNG file");
   }

   png_structp png_ptr =
      png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);

   if (png_ptr == nullptr) {
      std::fclose(fp);
      throw std::runtime_error("Failed to create PNG write structure");
   }

   png_infop info_ptr = png_create_info_struct(png_ptr);

   if (info_ptr == nullptr) {
      png_destroy_write_struct(&png_ptr, nullptr);
      std::fclose(fp);
      throw std::runtime_error("Failed to create PNG info structure");
   }

   if (setjmp(png_jmpbuf(png_ptr))) {
      png_destroy_write_struct(&png_ptr, &info_ptr);
      std::fclose(fp);
      throw std::runtime_error("libpng failed while writing PNG");
   }

   png_init_io(png_ptr, fp);

   png_set_IHDR(png_ptr, info_ptr, static_cast<png_uint_32>(width),
                static_cast<png_uint_32>(height), 8, PNG_COLOR_TYPE_GRAY,
                PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT,
                PNG_FILTER_TYPE_DEFAULT);

   png_write_info(png_ptr, info_ptr);

   for (int row = 0; row < height; ++row) {
      const auto offset =
         static_cast<std::size_t>(row) * static_cast<std::size_t>(width);

      auto* row_data = const_cast<png_bytep>(pixels.data() + offset);
      png_write_row(png_ptr, row_data);
   }

   png_write_end(png_ptr, info_ptr);

   png_destroy_write_struct(&png_ptr, &info_ptr);
   std::fclose(fp);
}

std::vector<ColorRGBA> make_color(const HistogramGrid& histogram,
                                  std::uint32_t max_count,
                                  const ColorPalette& palette,
                                  bool transparent_background) {
   if (palette.size() < 2) {
      throw std::invalid_argument("Palette must contain at least two colors");
   }

   const auto& counts = histogram.data();

   const ColorRGBA background =
      transparent_background ? ColorRGBA{0, 0, 0, 0} : ColorRGBA{0, 0, 0, 255};

   std::vector<ColorRGBA> pixels(counts.size(), background);

   if (max_count == 0) {
      return pixels;
   }

   const double scale = static_cast<double>(palette.size() - 1) /
                        std::log1p(static_cast<double>(max_count));

   for (std::size_t i = 0; i < counts.size(); ++i) {
      if (counts[i] > 0) {
         const double intensity =
            std::log1p(static_cast<double>(counts[i])) * scale;

         const auto index = static_cast<std::size_t>(
            std::clamp(std::round(intensity), 0.0,
                       static_cast<double>(palette.size() - 1)));

         pixels[i] = palette[index];
      }
   }

   return pixels;
}

void write_color_png(const std::string& filename, int width, int height,
                     const std::vector<ColorRGBA>& pixels) {
   static_assert(sizeof(ColorRGBA) == 4);
   static_assert(std::is_standard_layout_v<ColorRGBA>);
   static_assert(offsetof(ColorRGBA, red) == 0);
   static_assert(offsetof(ColorRGBA, green) == 1);
   static_assert(offsetof(ColorRGBA, blue) == 2);
   static_assert(offsetof(ColorRGBA, alpha) == 3);

   if (width <= 0 || height <= 0) {
      throw std::invalid_argument("PNG dimensions must be positive");
   }

   const auto w = static_cast<std::size_t>(width);
   const auto h = static_cast<std::size_t>(height);

   if (pixels.size() / w != h || pixels.size() % w != 0) {
      throw std::invalid_argument(
         "Pixel buffer size does not match image dimensions");
   }

   png_image image{};
   image.version = PNG_IMAGE_VERSION;
   image.width = static_cast<png_uint_32>(width);
   image.height = static_cast<png_uint_32>(height);
   image.format = PNG_FORMAT_RGBA;

   if (!png_image_write_to_file(&image, filename.c_str(), 0, pixels.data(), 0,
                                nullptr)) {
      const std::string error{image.message};
      png_image_free(&image);
      throw std::runtime_error("PNG write failed: " + error);
   }

   png_image_free(&image);
}

HistogramGrid read_histogram_file(const std::string& file) {
   std::cout << "Reading histogram: " << file << '\n';

   auto loaded = HistogramGridFile::read(file);

   if (!loaded) {
      throw std::runtime_error("Failed to read histogram: " + file);
   }

   return std::move(*loaded);
}

HistogramGrid
make_orbitals_histogram(int width, const std::vector<OrbitalResult>& results) {
   HistogramGrid histogram{width, width};

   for (const auto& result : results) {
      if (!result.escaped) {
         for (const auto& z : result.points) {
            histogram.increment(z);
         }
      }
   }

   return histogram;
}

HistogramGrid
make_buddhabrot_histogram(int width, int escape_threshold,
                          const std::vector<OrbitalResult>& results) {
   HistogramGrid histogram{width, width};

   for (const auto& result : results) {
      if (result.escaped &&
          result.points.size() >= static_cast<std::size_t>(escape_threshold)) {
         for (const auto& z : result.points) {
            histogram.increment(z);
         }
      }
   }

   return histogram;
}

void write_histogram_to_png_file(const Configuration& config,
                                 const std::string& file_name_suffix,
                                 const HistogramGrid& histogram) {
   const auto& counts = histogram.data();
   const auto max_count = std::max_element(counts.begin(), counts.end());
   const std::string filename = config.output + file_name_suffix;

   std::cout << "Image dimensions: " << histogram.width() << " x "
             << histogram.height() << '\n';
   std::cout << "Maximum histogram count: " << *max_count << '\n';

   if (config.color_off) {
      const auto pixel_data = make_grayscale(histogram, *max_count);

      write_grayscale_png(filename, histogram.width(), histogram.height(),
                          pixel_data);
   } else {
      const auto palette = make_palette(
         config.palette, static_cast<std::size_t>(config.palette_size));

      const auto pixel_data = make_color(histogram, *max_count, palette,
                                         config.transparent_background);

      write_color_png(filename, histogram.width(), histogram.height(),
                      pixel_data);
   }

   std::cout << "Wrote " << filename << '\n';
}

int main(int argc, char* argv[]) try {
   const auto config = parse_arguments(argc, argv);

   if (!config) {
      return EXIT_SUCCESS;
   }

   if (config->input) {
      const auto histogram = read_histogram_file(config->input.value());
      write_histogram_to_png_file(*config, ".png", histogram);
      return EXIT_SUCCESS;
   }

   std::cout << "Beginning computation...\n";
   std::cout << "Visualization: " + config->visualization << '\n';

   if (config->escaped_only) {
      std::cout << "Escape threshold: " << config->escape_threshold << '\n';
   }

   std::cout << "Maximum iterations: " << config->max_iterations << '\n';
   std::cout << "Top left point: " << config->top_left << '\n';
   std::cout << "Bottom right point: " << config->bottom_right << '\n';
   std::cout << "Image dimensions: " << config->width << " x " << config->width
             << '\n';
   std::cout << "Sampling dimensions: " << config->samples << " x "
             << config->sample_rows << '\n';

   const CoordinateGrid sampling{config->top_left, config->bottom_right,
                                 config->samples, config->sample_rows};
   const auto orbital_results =
      compute_orbital_results(sampling, config->max_iterations);

   if (config->visualization == VisualizationType::Orbitals ||
       config->visualization == VisualizationType::Dual) {
      const auto histogram =
         make_orbitals_histogram(config->width, orbital_results);

      if (config->save_histogram) {
         const std::string histogram_file{*config->save_histogram +
                                          "-orbitals.hist"};
         const Compression compression =
            config->compression == "xz" ? Compression::xz : Compression::none;

         if (!HistogramGridFile::write(histogram_file, histogram,
                                       compression)) {
            throw std::runtime_error("Failed to write histogram: " +
                                     *config->save_histogram);
         }

         std::cout << "Wrote histogram: " << *config->save_histogram << '\n';
      }

      write_histogram_to_png_file(*config, "-orbitals.png", histogram);
   }

   if (config->visualization == VisualizationType::Buddhabrot ||
       config->visualization == VisualizationType::Dual) {
      const auto histogram = make_buddhabrot_histogram(
         config->width, config->escape_threshold, orbital_results);

      if (config->save_histogram) {
         const std::string histogram_file{*config->save_histogram +
                                          "-buddhabrot.hist"};
         const Compression compression =
            config->compression == "xz" ? Compression::xz : Compression::none;

         if (!HistogramGridFile::write(histogram_file, histogram,
                                       compression)) {
            throw std::runtime_error("Failed to write histogram: " +
                                     *config->save_histogram);
         }

         std::cout << "Wrote histogram: " << *config->save_histogram << '\n';
      }

      write_histogram_to_png_file(*config, "-buddhabrot.png", histogram);
   }

   return EXIT_SUCCESS;

} catch (const std::exception& ex) {
   std::cerr << "Error: " << ex.what() << '\n';
   return EXIT_FAILURE;
}

