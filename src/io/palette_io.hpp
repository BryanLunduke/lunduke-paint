// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_IO_PALETTE_IO_HPP
#define LUNDUKEPAINT_IO_PALETTE_IO_HPP

#include "raster/types.hpp"

#include <string>
#include <vector>

namespace lundukepaint {

struct PaletteFile {
  std::string name;
  std::vector<Color> colors;
  std::string error;
  bool ok() const { return error.empty() && !colors.empty(); }
};

constexpr int kMaxPaletteColors = 256;

PaletteFile load_gpl(const std::string& path);
PaletteFile load_pal(const std::string& path);
PaletteFile load_palette_file(const std::string& path);

bool save_gpl(const std::string& path, const std::string& name, const Color* colors, int count,
              std::string& error);
bool save_pal(const std::string& path, const Color* colors, int count, std::string& error);

// Unique opaque colors, or a median-cut reduction when there are more than
// `max_colors`. Transparent pixels are skipped.
std::vector<Color> extract_palette(const std::uint8_t* rgba, int width, int height, int stride,
                                   int max_colors = 256);

}  // namespace lundukepaint

#endif
