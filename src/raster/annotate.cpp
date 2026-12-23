// SPDX-License-Identifier: GPL-3.0-or-later

#include "raster/annotate.hpp"

#include "raster/bitmap_font.hpp"
#include "raster/stroke.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace lundukepaint {
namespace {

void grow(Rect* dirty, int x0, int y0, int x1, int y1, int width, int height) {
  if (dirty == nullptr) {
    return;
  }
  *dirty = rect_union(*dirty, rect_clamp(Rect{x0, y0, x1 - x0, y1 - y0}, width, height));
}

}  // namespace

void pixelate_stamp(std::uint8_t* rgba, int width, int height, int stride, int cx, int cy,
                    int radius, int block, Rect* dirty) {
  if (rgba == nullptr || radius < 1) {
    return;
  }
  if (block < 2) {
    block = 2;
  }
  const int x0 = std::max(0, cx - radius);
  const int y0 = std::max(0, cy - radius);
  const int x1 = std::min(width, cx + radius + 1);
  const int y1 = std::min(height, cy + radius + 1);
  if (x0 >= x1 || y0 >= y1) {
    return;
  }
  const int r2 = radius * radius;
  for (int by = y0 - (y0 % block); by < y1; by += block) {
    for (int bx = x0 - (x0 % block); bx < x1; bx += block) {
      int sr = 0, sg = 0, sb = 0, sa = 0, n = 0;
      const int ex = std::min(width, bx + block);
      const int ey = std::min(height, by + block);
      for (int y = std::max(0, by); y < ey; ++y) {
        const std::uint8_t* row = rgba + static_cast<std::size_t>(y) * stride;
        for (int x = std::max(0, bx); x < ex; ++x) {
          const int dx = x - cx;
          const int dy = y - cy;
          if (dx * dx + dy * dy > r2) {
            continue;
          }
          const std::uint8_t* p = row + static_cast<std::size_t>(x) * 4;
          sr += p[0];
          sg += p[1];
          sb += p[2];
          sa += p[3];
          ++n;
        }
      }
      if (n < 1) {
        continue;
      }
      const Color avg{static_cast<std::uint8_t>(sr / n), static_cast<std::uint8_t>(sg / n),
                      static_cast<std::uint8_t>(sb / n), static_cast<std::uint8_t>(sa / n)};
      for (int y = std::max(0, by); y < ey; ++y) {
        std::uint8_t* row = rgba + static_cast<std::size_t>(y) * stride;
        for (int x = std::max(0, bx); x < ex; ++x) {
          const int dx = x - cx;
          const int dy = y - cy;
          if (dx * dx + dy * dy > r2) {
            continue;
          }
          std::uint8_t* p = row + static_cast<std::size_t>(x) * 4;
          p[0] = avg.r;
          p[1] = avg.g;
          p[2] = avg.b;
          p[3] = avg.a;
        }
      }
    }
  }
  grow(dirty, x0, y0, x1, y1, width, height);
}

void pixelate_stroke(std::uint8_t* rgba, int width, int height, int stride, int x0, int y0, int x1,
                     int y1, int radius, int block, Rect* dirty) {
  const int dx = x1 - x0;
  const int dy = y1 - y0;
  const int steps = std::max(1, std::max(std::abs(dx), std::abs(dy)));
  for (int i = 0; i <= steps; ++i) {
    const int x = x0 + dx * i / steps;
    const int y = y0 + dy * i / steps;
    pixelate_stamp(rgba, width, height, stride, x, y, radius, block, dirty);
  }
}

void draw_number_stamp(std::uint8_t* rgba, int width, int height, int stride, int cx, int cy,
                       int radius, int number, Color fill, Color ink, Rect* dirty) {
  if (radius < 6) {
    radius = 6;
  }
  stamp_round(rgba, width, height, stride, cx, cy, radius * 2, fill, false, dirty);
  // Hard ring.
  const int outer = radius;
  const int inner = std::max(1, radius - 2);
  for (int y = cy - outer; y <= cy + outer; ++y) {
    if (y < 0 || y >= height) {
      continue;
    }
    std::uint8_t* row = rgba + static_cast<std::size_t>(y) * stride;
    for (int x = cx - outer; x <= cx + outer; ++x) {
      if (x < 0 || x >= width) {
        continue;
      }
      const int d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
      if (d2 <= outer * outer && d2 >= inner * inner) {
        std::uint8_t* p = row + static_cast<std::size_t>(x) * 4;
        p[0] = ink.r;
        p[1] = ink.g;
        p[2] = ink.b;
        p[3] = ink.a;
      }
    }
  }
  const std::string label = std::to_string(std::max(0, number));
  std::vector<std::uint8_t> glyphs;
  int gw = 0;
  int gh = 0;
  if (!render_pixel_font(label, PixelFont::Font5x7, radius >= 14 ? 2 : 1, ink, glyphs, gw, gh)) {
    return;
  }
  const int ox = cx - gw / 2;
  const int oy = cy - gh / 2;
  for (int y = 0; y < gh; ++y) {
    const int dy = oy + y;
    if (dy < 0 || dy >= height) {
      continue;
    }
    for (int x = 0; x < gw; ++x) {
      const int dx = ox + x;
      if (dx < 0 || dx >= width) {
        continue;
      }
      const std::uint8_t* s = glyphs.data() + (static_cast<std::size_t>(y) * gw + x) * 4;
      if (s[3] < 128) {
        continue;
      }
      std::uint8_t* p = rgba + static_cast<std::size_t>(dy) * stride + static_cast<std::size_t>(dx) * 4;
      p[0] = s[0];
      p[1] = s[1];
      p[2] = s[2];
      p[3] = s[3];
    }
  }
  grow(dirty, cx - radius - 1, cy - radius - 1, cx + radius + 2, cy + radius + 2, width, height);
}

void draw_speech_bubble(std::uint8_t* rgba, int width, int height, int stride, int x0, int y0,
                        int x1, int y1, int tx, int ty, int thickness, int radius, Color color,
                        ShapeFillMode mode, Rect* dirty) {
  if (x1 < x0) {
    std::swap(x0, x1);
  }
  if (y1 < y0) {
    std::swap(y0, y1);
  }
  if (radius < 2) {
    radius = 2;
  }
  draw_rounded_rect(rgba, width, height, stride, x0, y0, x1, y1, thickness, radius, color, mode,
                    false, dirty);
  const int mx = (x0 + x1) / 2;
  const int my = (y0 + y1) / 2;
  int ax = mx;
  int ay = y1;
  int bx = mx;
  int by = y1;
  if (ty < y0) {
    ay = y0;
    by = y0;
    ax = mx - std::max(4, (x1 - x0) / 8);
    bx = mx + std::max(4, (x1 - x0) / 8);
  } else if (tx < x0) {
    ax = x0;
    bx = x0;
    ay = my - std::max(4, (y1 - y0) / 8);
    by = my + std::max(4, (y1 - y0) / 8);
  } else if (tx > x1) {
    ax = x1;
    bx = x1;
    ay = my - std::max(4, (y1 - y0) / 8);
    by = my + std::max(4, (y1 - y0) / 8);
  } else {
    ax = mx - std::max(4, (x1 - x0) / 8);
    bx = mx + std::max(4, (x1 - x0) / 8);
  }
  int xs[3] = {ax, bx, tx};
  int ys[3] = {ay, by, ty};
  draw_polygon(rgba, width, height, stride, xs, ys, 3, thickness, color, mode, false, dirty);
}

}  // namespace lundukepaint
