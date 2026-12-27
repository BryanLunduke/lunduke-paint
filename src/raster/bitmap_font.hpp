// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_RASTER_BITMAP_FONT_HPP
#define LUNDUKEPAINT_RASTER_BITMAP_FONT_HPP

#include "raster/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lundukepaint {

enum class PixelFont { Font5x7, Font8x8 };

int pixel_font_advance(PixelFont font);
int pixel_font_height(PixelFont font);

// Rasterize ASCII/Latin-1 text with a built-in bitmap font. Scale is an
// integer pixel multiplier (1 = native). Returns false when nothing was drawn.
bool render_pixel_font(const std::string& text, PixelFont font, int scale, Color color,
                       std::vector<std::uint8_t>& rgba, int& width, int& height, int wrap_px = 0,
                       int max_height_px = kHardMaxSide);

// Grow the bitmap by `pad` transparent pixels on every side.
void pad_rgba(std::vector<std::uint8_t>& rgba, int& width, int& height, int pad);

// Hard outline around opaque pixels. radius is 1 or 2.
void outline_rgba(std::vector<std::uint8_t>& rgba, int width, int height, int radius, Color outline);

// Threshold straight-alpha pixels to fully on or fully off.
void alias_rgba(std::uint8_t* rgba, int width, int height, int stride, int threshold = 128);

}  // namespace lundukepaint

#endif
