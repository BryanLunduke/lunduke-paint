// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_IO_WEBP_HPP
#define LUNDUKEPAINT_IO_WEBP_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace lundukepaint {

// quality 100 with lossless=true writes a lossless WebP. Otherwise quality
// is 1–100 for lossy VP8.
bool encode_webp_memory(const std::uint8_t* rgba, int width, int height, int stride, bool lossless,
                        int quality, std::vector<std::uint8_t>& out, std::string& error);

}  // namespace lundukepaint

#endif
