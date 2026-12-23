// SPDX-License-Identifier: GPL-3.0-or-later

#include "io/ico.hpp"

#include "io/image_io.hpp"
#include "raster/transform.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace lundukepaint {
namespace {

void write_u16(std::vector<std::uint8_t>& out, std::uint16_t v) {
  out.push_back(static_cast<std::uint8_t>(v & 0xff));
  out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xff));
}

void write_u32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  out.push_back(static_cast<std::uint8_t>(v & 0xff));
  out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xff));
  out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xff));
  out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xff));
}

}  // namespace

bool encode_ico_memory(const std::uint8_t* rgba, int width, int height, int stride,
                       const int* sizes, int size_count, std::vector<std::uint8_t>& out,
                       std::string& error) {
  out.clear();
  if (rgba == nullptr || width < 1 || height < 1 || sizes == nullptr || size_count < 1) {
    error = "Nothing to save";
    return false;
  }
  std::vector<int> edges;
  for (int i = 0; i < size_count; ++i) {
    int s = sizes[i];
    if (s < 1) {
      continue;
    }
    if (s > 256) {
      s = 256;
    }
    if (std::find(edges.begin(), edges.end(), s) == edges.end()) {
      edges.push_back(s);
    }
  }
  if (edges.empty()) {
    error = "No icon sizes selected";
    return false;
  }
  std::sort(edges.begin(), edges.end());

  std::vector<std::vector<std::uint8_t>> frames;
  frames.reserve(edges.size());
  for (int edge : edges) {
    std::vector<std::uint8_t> scaled(static_cast<std::size_t>(edge) * static_cast<std::size_t>(edge) * 4,
                                     0);
    const double sx = static_cast<double>(edge) / static_cast<double>(width);
    const double sy = static_cast<double>(edge) / static_cast<double>(height);
    const double scale = std::min(sx, sy);
    const int dw = std::max(1, static_cast<int>(width * scale + 0.5));
    const int dh = std::max(1, static_cast<int>(height * scale + 0.5));
    std::vector<std::uint8_t> fitted(static_cast<std::size_t>(dw) * static_cast<std::size_t>(dh) * 4, 0);
    scale_nearest(rgba, width, height, stride, fitted.data(), dw, dh, dw * 4);
    const int ox = (edge - dw) / 2;
    const int oy = (edge - dh) / 2;
    for (int y = 0; y < dh; ++y) {
      std::memcpy(scaled.data() + (static_cast<std::size_t>(oy + y) * edge + ox) * 4,
                  fitted.data() + static_cast<std::size_t>(y) * dw * 4,
                  static_cast<std::size_t>(dw) * 4);
    }
    std::vector<std::uint8_t> png;
    if (!encode_png_memory(scaled.data(), edge, edge, edge * 4, png, error)) {
      return false;
    }
    frames.push_back(std::move(png));
  }

  const std::uint16_t count = static_cast<std::uint16_t>(frames.size());
  write_u16(out, 0);
  write_u16(out, 1);
  write_u16(out, count);
  std::uint32_t offset = 6 + 16u * count;
  for (std::size_t i = 0; i < frames.size(); ++i) {
    const int edge = edges[i];
    out.push_back(static_cast<std::uint8_t>(edge >= 256 ? 0 : edge));
    out.push_back(static_cast<std::uint8_t>(edge >= 256 ? 0 : edge));
    out.push_back(0);
    out.push_back(0);
    write_u16(out, 1);
    write_u16(out, 32);
    write_u32(out, static_cast<std::uint32_t>(frames[i].size()));
    write_u32(out, offset);
    offset += static_cast<std::uint32_t>(frames[i].size());
  }
  for (const auto& frame : frames) {
    out.insert(out.end(), frame.begin(), frame.end());
  }
  return true;
}

}  // namespace lundukepaint
