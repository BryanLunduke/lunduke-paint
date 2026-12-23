// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_RASTER_UPSCALE_HPP
#define LUNDUKEPAINT_RASTER_UPSCALE_HPP

#include <cstdint>
#include <vector>

namespace lundukepaint {

// EPX / Scale2x. dest must be 2*src_w by 2*src_h.
void scale2x(const std::uint8_t* src, int src_w, int src_h, int src_stride, std::uint8_t* dest,
             int dest_stride);

// Scale3x. dest must be 3*src_w by 3*src_h.
void scale3x(const std::uint8_t* src, int src_w, int src_h, int src_stride, std::uint8_t* dest,
             int dest_stride);

// Convenience: allocate dest and return it. Empty on bad input.
std::vector<std::uint8_t> scale2x_rgba(const std::uint8_t* src, int src_w, int src_h, int src_stride);
std::vector<std::uint8_t> scale3x_rgba(const std::uint8_t* src, int src_w, int src_h, int src_stride);

}  // namespace lundukepaint

#endif
