// SPDX-License-Identifier: GPL-3.0-or-later

#include "raster/upscale.hpp"

#include "raster/types.hpp"

#include <cstring>
#include <vector>

namespace lundukepaint {
namespace {

Color sample(const std::uint8_t* src, int w, int h, int stride, int x, int y) {
  if (x < 0) {
    x = 0;
  }
  if (y < 0) {
    y = 0;
  }
  if (x >= w) {
    x = w - 1;
  }
  if (y >= h) {
    y = h - 1;
  }
  const std::uint8_t* p =
      src + static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * 4;
  return {p[0], p[1], p[2], p[3]};
}

bool same(Color a, Color b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

void put(std::uint8_t* dest, int stride, int x, int y, Color c) {
  std::uint8_t* p = dest + static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * 4;
  p[0] = c.r;
  p[1] = c.g;
  p[2] = c.b;
  p[3] = c.a;
}

}  // namespace

void scale2x(const std::uint8_t* src, int src_w, int src_h, int src_stride, std::uint8_t* dest,
             int dest_stride) {
  if (src == nullptr || dest == nullptr || src_w < 1 || src_h < 1) {
    return;
  }
  for (int y = 0; y < src_h; ++y) {
    for (int x = 0; x < src_w; ++x) {
      const Color a = sample(src, src_w, src_h, src_stride, x, y - 1);
      const Color b = sample(src, src_w, src_h, src_stride, x - 1, y);
      const Color c = sample(src, src_w, src_h, src_stride, x, y);
      const Color d = sample(src, src_w, src_h, src_stride, x + 1, y);
      const Color e = sample(src, src_w, src_h, src_stride, x, y + 1);
      Color e0 = c;
      Color e1 = c;
      Color e2 = c;
      Color e3 = c;
      if (!same(b, d) && !same(a, e)) {
        e0 = same(a, b) ? a : c;
        e1 = same(a, d) ? d : c;
        e2 = same(e, b) ? b : c;
        e3 = same(e, d) ? d : c;
      }
      put(dest, dest_stride, x * 2, y * 2, e0);
      put(dest, dest_stride, x * 2 + 1, y * 2, e1);
      put(dest, dest_stride, x * 2, y * 2 + 1, e2);
      put(dest, dest_stride, x * 2 + 1, y * 2 + 1, e3);
    }
  }
}

void scale3x(const std::uint8_t* src, int src_w, int src_h, int src_stride, std::uint8_t* dest,
             int dest_stride) {
  if (src == nullptr || dest == nullptr || src_w < 1 || src_h < 1) {
    return;
  }
  for (int y = 0; y < src_h; ++y) {
    for (int x = 0; x < src_w; ++x) {
      const Color a = sample(src, src_w, src_h, src_stride, x - 1, y - 1);
      const Color b = sample(src, src_w, src_h, src_stride, x, y - 1);
      const Color c = sample(src, src_w, src_h, src_stride, x + 1, y - 1);
      const Color d = sample(src, src_w, src_h, src_stride, x - 1, y);
      const Color e = sample(src, src_w, src_h, src_stride, x, y);
      const Color f = sample(src, src_w, src_h, src_stride, x + 1, y);
      const Color g = sample(src, src_w, src_h, src_stride, x - 1, y + 1);
      const Color h = sample(src, src_w, src_h, src_stride, x, y + 1);
      const Color i = sample(src, src_w, src_h, src_stride, x + 1, y + 1);
      Color e0 = e, e1 = e, e2 = e, e3 = e, e4 = e, e5 = e, e6 = e, e7 = e, e8 = e;
      if (!same(d, f) && !same(b, h)) {
        e0 = same(d, b) ? d : e;
        e1 = (same(d, b) && !same(e, c)) || (same(b, f) && !same(e, a)) ? b : e;
        e2 = same(b, f) ? f : e;
        e3 = (same(d, b) && !same(e, g)) || (same(d, h) && !same(e, a)) ? d : e;
        e5 = (same(b, f) && !same(e, i)) || (same(h, f) && !same(e, c)) ? f : e;
        e6 = same(d, h) ? d : e;
        e7 = (same(d, h) && !same(e, i)) || (same(h, f) && !same(e, g)) ? h : e;
        e8 = same(h, f) ? f : e;
      }
      put(dest, dest_stride, x * 3, y * 3, e0);
      put(dest, dest_stride, x * 3 + 1, y * 3, e1);
      put(dest, dest_stride, x * 3 + 2, y * 3, e2);
      put(dest, dest_stride, x * 3, y * 3 + 1, e3);
      put(dest, dest_stride, x * 3 + 1, y * 3 + 1, e4);
      put(dest, dest_stride, x * 3 + 2, y * 3 + 1, e5);
      put(dest, dest_stride, x * 3, y * 3 + 2, e6);
      put(dest, dest_stride, x * 3 + 1, y * 3 + 2, e7);
      put(dest, dest_stride, x * 3 + 2, y * 3 + 2, e8);
    }
  }
}

std::vector<std::uint8_t> scale2x_rgba(const std::uint8_t* src, int src_w, int src_h, int src_stride) {
  if (src == nullptr || src_w < 1 || src_h < 1) {
    return {};
  }
  const int dw = src_w * 2;
  const int dh = src_h * 2;
  std::vector<std::uint8_t> dest(static_cast<std::size_t>(dw) * static_cast<std::size_t>(dh) * 4, 0);
  scale2x(src, src_w, src_h, src_stride, dest.data(), dw * 4);
  return dest;
}

std::vector<std::uint8_t> scale3x_rgba(const std::uint8_t* src, int src_w, int src_h, int src_stride) {
  if (src == nullptr || src_w < 1 || src_h < 1) {
    return {};
  }
  const int dw = src_w * 3;
  const int dh = src_h * 3;
  std::vector<std::uint8_t> dest(static_cast<std::size_t>(dw) * static_cast<std::size_t>(dh) * 4, 0);
  scale3x(src, src_w, src_h, src_stride, dest.data(), dw * 4);
  return dest;
}

}  // namespace lundukepaint
