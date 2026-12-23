// SPDX-License-Identifier: GPL-3.0-or-later

#include "raster/pixel_perfect.hpp"

#include "raster/stroke.hpp"

#include <cmath>

namespace lundukepaint {
namespace {

void collect_bresenham(int x0, int y0, int x1, int y1, std::vector<int>& xs, std::vector<int>& ys) {
  int dx = std::abs(x1 - x0);
  int dy = -std::abs(y1 - y0);
  const int sx = x0 < x1 ? 1 : -1;
  const int sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  int x = x0;
  int y = y0;
  for (;;) {
    xs.push_back(x);
    ys.push_back(y);
    if (x == x1 && y == y1) {
      break;
    }
    const int e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y += sy;
    }
  }
}

bool is_l_corner(int x0, int y0, int x1, int y1, int x2, int y2) {
  const bool first_axis = (x0 == x1) || (y0 == y1);
  const bool second_axis = (x1 == x2) || (y1 == y2);
  if (!first_axis || !second_axis) {
    return false;
  }
  if (x0 == x2 && y0 == y2) {
    return false;
  }
  // An L turns: the two segments share the middle pixel and change axis.
  return (x0 == x1 && y1 == y2 && y0 != y2 && x1 != x2) ||
         (y0 == y1 && x1 == x2 && x0 != x2 && y1 != y2);
}

}  // namespace

void pixel_perfect_filter(std::vector<int>& xs, std::vector<int>& ys) {
  if (xs.size() != ys.size() || xs.size() < 3) {
    return;
  }
  std::vector<int> ox;
  std::vector<int> oy;
  ox.reserve(xs.size());
  oy.reserve(ys.size());
  ox.push_back(xs[0]);
  oy.push_back(ys[0]);
  for (std::size_t i = 1; i + 1 < xs.size(); ++i) {
    const int px = ox.back();
    const int py = oy.back();
    if (is_l_corner(px, py, xs[i], ys[i], xs[i + 1], ys[i + 1])) {
      continue;
    }
    ox.push_back(xs[i]);
    oy.push_back(ys[i]);
  }
  ox.push_back(xs.back());
  oy.push_back(ys.back());
  xs.swap(ox);
  ys.swap(oy);
}

void append_bresenham(std::vector<int>& xs, std::vector<int>& ys, int x0, int y0, int x1, int y1) {
  std::vector<int> nx;
  std::vector<int> ny;
  collect_bresenham(x0, y0, x1, y1, nx, ny);
  const std::size_t start = (!xs.empty() && !nx.empty()) ? 1 : 0;
  for (std::size_t i = start; i < nx.size(); ++i) {
    xs.push_back(nx[i]);
    ys.push_back(ny[i]);
  }
}

void stamp_pixel_perfect_polyline(std::uint8_t* rgba, int width, int height, int stride,
                                  const std::vector<int>& xs, const std::vector<int>& ys, Color color,
                                  Rect* dirty) {
  std::vector<int> fx = xs;
  std::vector<int> fy = ys;
  pixel_perfect_filter(fx, fy);
  for (std::size_t i = 0; i < fx.size(); ++i) {
    stamp_square(rgba, width, height, stride, fx[i], fy[i], 1, color, dirty);
  }
}

void stroke_pencil_perfect(std::uint8_t* rgba, int width, int height, int stride, int x0, int y0,
                           int x1, int y1, Color color, Rect* dirty) {
  std::vector<int> xs;
  std::vector<int> ys;
  collect_bresenham(x0, y0, x1, y1, xs, ys);
  stamp_pixel_perfect_polyline(rgba, width, height, stride, xs, ys, color, dirty);
}

}  // namespace lundukepaint
