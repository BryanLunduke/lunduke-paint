// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_IO_ICO_HPP
#define LUNDUKEPAINT_IO_ICO_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lundukepaint {

// Pack PNG frames into a Windows ICO. `sizes` are square edges (16–256).
// Each size is nearest-neighbor scaled from the source.
bool encode_ico_memory(const std::uint8_t* rgba, int width, int height, int stride,
                       const int* sizes, int size_count, std::vector<std::uint8_t>& out,
                       std::string& error);

// Read the largest frame's dimensions from a Windows ICO header without decoding pixels.
bool ico_header_size(const std::uint8_t* data, std::size_t size, int& width, int& height);

// Same as ico_header_size(), but `data` may hold only the header + directory
// prefix of a file whose full length is `file_size`.
bool ico_header_size_prefix(const std::uint8_t* data, std::size_t size, std::uint64_t file_size,
                            int& width, int& height);

// Decode the largest/highest-bpp frame of a Windows ICO (PNG-compressed or BMP/DIB)
// to straight RGBA (4 bytes/pixel).
bool decode_ico_memory(const std::uint8_t* data, std::size_t size, std::vector<std::uint8_t>& rgba,
                       int& width, int& height, std::string& error);

}  // namespace lundukepaint

#endif
