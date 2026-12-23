// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_RASTER_PERSPECTIVE_HPP
#define LUNDUKEPAINT_RASTER_PERSPECTIVE_HPP

#include "raster/transform.hpp"
#include "raster/types.hpp"

#include <cstdint>

namespace lundukepaint {

struct Quad {
  double x[4] = {0, 0, 0, 0};
  double y[4] = {0, 0, 0, 0};
};

// Nearest-neighbor 4-corner warp. Source corners are the rectangle
// (0,0)-(w,0)-(w,h)-(0,h). Destination corners are `dest` in canvas pixels.
// Output is the bounding box of the destination quad; uncovered samples
// are transparent.
SampledPixels perspective_warp_nearest(const std::uint8_t* src, int width, int height, int stride,
                                       const std::uint8_t* coverage, const Quad& dest);

// False when the quad is collapsed, collinear, self-intersecting, or has no area.
bool perspective_quad_valid(const Quad& dest);

}  // namespace lundukepaint

#endif
