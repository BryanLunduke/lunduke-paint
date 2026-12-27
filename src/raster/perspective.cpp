// SPDX-License-Identifier: GPL-3.0-or-later

#include "raster/perspective.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace lundukepaint {
namespace {

// Homography mapping dest -> source (inverse warp).
bool invert_homography(const Quad& dest, int src_w, int src_h, double h[9]) {
  const double sx[4] = {0.0, static_cast<double>(src_w), static_cast<double>(src_w), 0.0};
  const double sy[4] = {0.0, 0.0, static_cast<double>(src_h), static_cast<double>(src_h)};
  // Solve dest -> src with 8 DLT equations.
  double a[8][9];
  for (int i = 0; i < 4; ++i) {
    const double x = dest.x[i];
    const double y = dest.y[i];
    const double u = sx[i];
    const double v = sy[i];
    a[i * 2][0] = x;
    a[i * 2][1] = y;
    a[i * 2][2] = 1;
    a[i * 2][3] = 0;
    a[i * 2][4] = 0;
    a[i * 2][5] = 0;
    a[i * 2][6] = -u * x;
    a[i * 2][7] = -u * y;
    a[i * 2][8] = u;
    a[i * 2 + 1][0] = 0;
    a[i * 2 + 1][1] = 0;
    a[i * 2 + 1][2] = 0;
    a[i * 2 + 1][3] = x;
    a[i * 2 + 1][4] = y;
    a[i * 2 + 1][5] = 1;
    a[i * 2 + 1][6] = -v * x;
    a[i * 2 + 1][7] = -v * y;
    a[i * 2 + 1][8] = v;
  }
  for (int col = 0; col < 8; ++col) {
    int pivot = col;
    double best = std::fabs(a[col][col]);
    for (int row = col + 1; row < 8; ++row) {
      const double v = std::fabs(a[row][col]);
      if (v > best) {
        best = v;
        pivot = row;
      }
    }
    if (best < 1e-12) {
      return false;
    }
    if (pivot != col) {
      for (int k = col; k < 9; ++k) {
        std::swap(a[col][k], a[pivot][k]);
      }
    }
    const double div = a[col][col];
    for (int k = col; k < 9; ++k) {
      a[col][k] /= div;
    }
    for (int row = 0; row < 8; ++row) {
      if (row == col) {
        continue;
      }
      const double f = a[row][col];
      for (int k = col; k < 9; ++k) {
        a[row][k] -= f * a[col][k];
      }
    }
  }
  for (int i = 0; i < 8; ++i) {
    h[i] = a[i][8];
  }
  h[8] = 1.0;
  return true;
}

double cross(double ax, double ay, double bx, double by, double cx, double cy) {
  return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}

bool segments_intersect(double ax, double ay, double bx, double by, double cx, double cy, double dx,
                        double dy) {
  const double c1 = cross(ax, ay, bx, by, cx, cy);
  const double c2 = cross(ax, ay, bx, by, dx, dy);
  const double c3 = cross(cx, cy, dx, dy, ax, ay);
  const double c4 = cross(cx, cy, dx, dy, bx, by);
  return (c1 * c2 < 0.0) && (c3 * c4 < 0.0);
}

}  // namespace

bool perspective_quad_valid(const Quad& dest) {
  double area = 0;
  for (int i = 0; i < 4; ++i) {
    const int j = (i + 1) % 4;
    area += dest.x[i] * dest.y[j] - dest.x[j] * dest.y[i];
  }
  if (std::fabs(area) < 1.0) {
    return false;
  }
  int sign = 0;
  for (int i = 0; i < 4; ++i) {
    const int j = (i + 1) % 4;
    const int k = (i + 2) % 4;
    const double c = cross(dest.x[i], dest.y[i], dest.x[j], dest.y[j], dest.x[k], dest.y[k]);
    if (std::fabs(c) < 1e-6) {
      return false;
    }
    const int s = c > 0.0 ? 1 : -1;
    if (sign == 0) {
      sign = s;
    } else if (sign != s) {
      return false;
    }
  }
  if (segments_intersect(dest.x[0], dest.y[0], dest.x[1], dest.y[1], dest.x[2], dest.y[2], dest.x[3],
                         dest.y[3]) ||
      segments_intersect(dest.x[1], dest.y[1], dest.x[2], dest.y[2], dest.x[3], dest.y[3], dest.x[0],
                         dest.y[0])) {
    return false;
  }
  return true;
}

SampledPixels perspective_warp_nearest(const std::uint8_t* src, int width, int height, int stride,
                                       const std::uint8_t* coverage, const Quad& dest) {
  SampledPixels out;
  if (src == nullptr || width < 1 || height < 1 || !perspective_quad_valid(dest)) {
    return out;
  }
  double minx = dest.x[0];
  double miny = dest.y[0];
  double maxx = dest.x[0];
  double maxy = dest.y[0];
  for (int i = 1; i < 4; ++i) {
    minx = std::min(minx, dest.x[i]);
    miny = std::min(miny, dest.y[i]);
    maxx = std::max(maxx, dest.x[i]);
    maxy = std::max(maxy, dest.y[i]);
  }
  const int x0 = static_cast<int>(std::floor(minx));
  const int y0 = static_cast<int>(std::floor(miny));
  const int x1 = static_cast<int>(std::ceil(maxx));
  const int y1 = static_cast<int>(std::ceil(maxy));
  out.width = std::max(1, x1 - x0);
  out.height = std::max(1, y1 - y0);
  if (out.width > kHardMaxSide || out.height > kHardMaxSide) {
    out.width = 0;
    out.height = 0;
    return out;
  }
  out.rgba.assign(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4, 0);
  out.coverage.assign(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height), 0);

  double h[9];
  if (!invert_homography(dest, width, height, h)) {
    out.width = 0;
    out.height = 0;
    out.rgba.clear();
    out.coverage.clear();
    return out;
  }

  for (int y = 0; y < out.height; ++y) {
    for (int x = 0; x < out.width; ++x) {
      const double dx = static_cast<double>(x0 + x) + 0.5;
      const double dy = static_cast<double>(y0 + y) + 0.5;
      const double w = h[6] * dx + h[7] * dy + h[8];
      if (std::fabs(w) < 1e-12) {
        continue;
      }
      const double u = (h[0] * dx + h[1] * dy + h[2]) / w;
      const double v = (h[3] * dx + h[4] * dy + h[5]) / w;
      if (!std::isfinite(u) || !std::isfinite(v) || u < 0.0 || v < 0.0 ||
          u >= static_cast<double>(width) || v >= static_cast<double>(height)) {
        continue;
      }
      const int sx = static_cast<int>(std::floor(u));
      const int sy = static_cast<int>(std::floor(v));
      if (sx < 0 || sy < 0 || sx >= width || sy >= height) {
        continue;
      }
      const std::size_t di = static_cast<std::size_t>(y) * out.width + x;
      const std::uint8_t* sp =
          src + static_cast<std::size_t>(sy) * stride + static_cast<std::size_t>(sx) * 4;
      std::uint8_t* dp = out.rgba.data() + di * 4;
      dp[0] = sp[0];
      dp[1] = sp[1];
      dp[2] = sp[2];
      dp[3] = sp[3];
      std::uint8_t cov = 255;
      if (coverage != nullptr) {
        cov = coverage[static_cast<std::size_t>(sy) * width + sx];
      }
      out.coverage[di] = cov;
      if (cov == 0) {
        dp[0] = dp[1] = dp[2] = dp[3] = 0;
      }
    }
  }
  return out;
}

}  // namespace lundukepaint
