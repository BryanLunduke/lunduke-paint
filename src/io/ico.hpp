// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_IO_ICO_HPP
#define LUNDUKEPAINT_IO_ICO_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace lundukepaint {

// Pack PNG frames into a Windows ICO. `sizes` are square edges (16–256).
// Each size is nearest-neighbor scaled from the source.
bool encode_ico_memory(const std::uint8_t* rgba, int width, int height, int stride,
                       const int* sizes, int size_count, std::vector<std::uint8_t>& out,
                       std::string& error);

}  // namespace lundukepaint

#endif
