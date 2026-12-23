// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_RASTER_PIXEL_PERFECT_HPP
#define LUNDUKEPAINT_RASTER_PIXEL_PERFECT_HPP

#include "raster/types.hpp"

#include <cstdint>
#include <vector>

namespace lundukepaint {

// Drop the middle pixel of every L-shaped corner so a 1px freehand stroke
// never doubles on a diagonal. `xs`/`ys` are rewritten in place.
void pixel_perfect_filter(std::vector<int>& xs, std::vector<int>& ys);

// Collect Bresenham pixels from (x0,y0) to (x1,y1), then stamp the
// pixel-perfect subset. Size is ignored; this path is 1px only.
void stroke_pencil_perfect(std::uint8_t* rgba, int width, int height, int stride, int x0, int y0,
                           int x1, int y1, Color color, Rect* dirty);

// Append Bresenham pixels from (x0,y0) to (x1,y1), skipping the first point
// when the polyline is already non-empty so motion events join cleanly.
void append_bresenham(std::vector<int>& xs, std::vector<int>& ys, int x0, int y0, int x1, int y1);

// Stamp a stroke-wide pixel-perfect polyline.
void stamp_pixel_perfect_polyline(std::uint8_t* rgba, int width, int height, int stride,
                                  const std::vector<int>& xs, const std::vector<int>& ys, Color color,
                                  Rect* dirty);

}  // namespace lundukepaint

#endif
