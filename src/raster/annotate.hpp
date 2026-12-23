// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_RASTER_ANNOTATE_HPP
#define LUNDUKEPAINT_RASTER_ANNOTATE_HPP

#include "raster/shapes.hpp"
#include "raster/types.hpp"

#include <cstdint>

namespace lundukepaint {

// Replace each block_size×block_size cell with its average color.
void pixelate_stamp(std::uint8_t* rgba, int width, int height, int stride, int cx, int cy,
                    int radius, int block, Rect* dirty);
void pixelate_stroke(std::uint8_t* rgba, int width, int height, int stride, int x0, int y0, int x1,
                     int y1, int radius, int block, Rect* dirty);

// Numbered circle stamp. `number` is drawn in the contrasting of fg/bg.
void draw_number_stamp(std::uint8_t* rgba, int width, int height, int stride, int cx, int cy,
                       int radius, int number, Color fill, Color ink, Rect* dirty);

// Classic rounded speech bubble with a tail toward (tx, ty).
void draw_speech_bubble(std::uint8_t* rgba, int width, int height, int stride, int x0, int y0,
                        int x1, int y1, int tx, int ty, int thickness, int radius, Color color,
                        ShapeFillMode mode, Rect* dirty);

}  // namespace lundukepaint

#endif
