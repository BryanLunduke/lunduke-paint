// SPDX-License-Identifier: GPL-3.0-or-later

#include "raster/palette.hpp"

#include "raster/effects.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace lundukepaint {
namespace {

constexpr Color kMac[] = {{0, 0, 0, 255}, {255, 255, 255, 255}};
constexpr Color kCga[] = {{0, 0, 0, 255}, {85, 255, 255, 255}, {255, 85, 255, 255}, {255, 255, 255, 255}};
constexpr Color kEga[] = {
    {0, 0, 0, 255},     {0, 0, 170, 255},    {0, 170, 0, 255},    {0, 170, 170, 255},
    {170, 0, 0, 255},   {170, 0, 170, 255},  {170, 85, 0, 255},   {170, 170, 170, 255},
    {85, 85, 85, 255},  {85, 85, 255, 255},  {85, 255, 85, 255},  {85, 255, 255, 255},
    {255, 85, 85, 255}, {255, 85, 255, 255}, {255, 255, 85, 255}, {255, 255, 255, 255},
};
constexpr Color kC64[] = {
    {0, 0, 0, 255},       {255, 255, 255, 255}, {136, 0, 0, 255},     {170, 255, 238, 255},
    {204, 68, 204, 255},  {0, 204, 85, 255},    {0, 0, 170, 255},     {238, 238, 119, 255},
    {221, 136, 85, 255},  {102, 68, 0, 255},    {255, 119, 119, 255}, {51, 51, 51, 255},
    {119, 119, 119, 255}, {170, 255, 102, 255}, {0, 136, 255, 255},   {187, 187, 187, 255},
};
constexpr Color kGameBoy[] = {
    {15, 56, 15, 255}, {48, 98, 48, 255}, {139, 172, 15, 255}, {155, 188, 15, 255},
};
constexpr Color kPico8[] = {
    {0, 0, 0, 255},       {29, 43, 83, 255},    {126, 37, 83, 255},   {0, 135, 81, 255},
    {171, 82, 54, 255},   {95, 87, 79, 255},    {194, 195, 199, 255}, {255, 241, 232, 255},
    {255, 0, 77, 255},    {255, 163, 0, 255},   {255, 236, 39, 255},  {0, 228, 54, 255},
    {41, 173, 255, 255},  {131, 118, 156, 255}, {255, 119, 168, 255}, {255, 204, 170, 255},
};
constexpr Color kAmiga[] = {
    {0, 0, 0, 255},       {255, 255, 255, 255}, {136, 0, 0, 255},     {170, 255, 238, 255},
    {204, 68, 204, 255},  {0, 204, 85, 255},    {0, 0, 170, 255},     {238, 238, 119, 255},
    {221, 136, 85, 255},  {102, 68, 0, 255},    {255, 119, 119, 255}, {51, 51, 51, 255},
    {119, 119, 119, 255}, {170, 255, 102, 255}, {0, 136, 255, 255},   {187, 187, 187, 255},
    {0, 68, 0, 255},      {0, 102, 0, 255},     {0, 136, 0, 255},     {0, 170, 0, 255},
    {0, 204, 0, 255},     {68, 0, 0, 255},      {102, 0, 0, 255},     {170, 0, 0, 255},
    {204, 0, 0, 255},     {0, 0, 68, 255},      {0, 0, 102, 255},     {0, 0, 136, 255},
    {0, 0, 204, 255},     {68, 68, 0, 255},     {136, 136, 0, 255},   {204, 204, 0, 255},
};

Color kVga[256];
Color kMacSys7[256];
Color kLcos[45];
bool g_tables_ready = false;

Color rgb(int r, int g, int b) {
  return {static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b),
          255};
}

void ensure_tables() {
  if (g_tables_ready) {
    return;
  }
  // Standard VGA 6×6×6 cube plus a 16-step gray ramp, then leftover slots.
  int i = 0;
  for (int r = 0; r < 6; ++r) {
    for (int g = 0; g < 6; ++g) {
      for (int b = 0; b < 6; ++b) {
        kVga[i++] = rgb(r * 51, g * 51, b * 51);
      }
    }
  }
  for (int s = 0; s < 16; ++s) {
    kVga[i++] = rgb(s * 17, s * 17, s * 17);
  }
  while (i < 256) {
    kVga[i] = rgb(i, i, i);
    ++i;
  }
  // Macintosh System 7 8-bit palette: 6×6×6 cube, then ramps.
  i = 0;
  for (int r = 0; r < 6; ++r) {
    for (int g = 0; g < 6; ++g) {
      for (int b = 0; b < 6; ++b) {
        kMacSys7[i++] = rgb(r * 51, g * 51, b * 51);
      }
    }
  }
  const int ramp[10] = {238, 221, 187, 170, 136, 119, 85, 68, 34, 17};
  for (int v : ramp) {
    kMacSys7[i++] = rgb(v, 0, 0);
  }
  for (int v : ramp) {
    kMacSys7[i++] = rgb(0, v, 0);
  }
  for (int v : ramp) {
    kMacSys7[i++] = rgb(0, 0, v);
  }
  for (int v : ramp) {
    kMacSys7[i++] = rgb(v, v, v);
  }
  while (i < 256) {
    kMacSys7[i] = rgb(0, 0, 0);
    ++i;
  }
  const Color shades[45] = {
      rgb(180, 220, 255), rgb(100, 170, 245), rgb(40, 110, 220), rgb(20, 60, 180), rgb(10, 30, 110),
      rgb(190, 240, 190), rgb(110, 200, 110), rgb(40, 160, 60),  rgb(20, 110, 40), rgb(10, 60, 25),
      rgb(255, 250, 180), rgb(255, 235, 90),  rgb(240, 200, 30), rgb(200, 150, 20), rgb(140, 100, 10),
      rgb(255, 220, 180), rgb(255, 170, 90),  rgb(240, 120, 30), rgb(200, 80, 15), rgb(130, 45, 10),
      rgb(255, 190, 195), rgb(255, 110, 120), rgb(220, 40, 50),  rgb(160, 20, 35), rgb(100, 10, 25),
      rgb(230, 210, 255), rgb(180, 140, 230), rgb(130, 70, 200), rgb(90, 40, 150), rgb(50, 20, 90),
      rgb(240, 220, 190), rgb(210, 170, 120), rgb(160, 110, 60), rgb(110, 70, 35), rgb(60, 35, 18),
      rgb(255, 255, 255), rgb(235, 235, 235), rgb(210, 210, 210), rgb(185, 185, 185), rgb(160, 160, 160),
      rgb(130, 130, 130), rgb(95, 95, 95),    rgb(60, 60, 60),   rgb(30, 30, 30),  rgb(0, 0, 0),
  };
  for (int n = 0; n < 45; ++n) {
    kLcos[n] = shades[n];
  }
  g_tables_ready = true;
}

constexpr int kBayer[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42}, {48, 16, 56, 24, 50, 18, 58, 26},
    {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
    {3, 35, 11, 43, 1, 33, 9, 41},  {51, 19, 59, 27, 49, 17, 57, 25},
    {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21},
};

const RetroPalette kPalettes[] = {
    {"Mac 1-bit 512×342", kMac, 2, 512, 342},
    {"CGA 320×200", kCga, 4, 320, 200},
    {"EGA 640×350", kEga, 16, 640, 350},
    {"VGA 320×200", kVga, 256, 320, 200},
    {"C64 320×200", kC64, 16, 320, 200},
    {"Game Boy 160×144", kGameBoy, 4, 160, 144},
    {"Amiga 320×256", kAmiga, 32, 320, 256},
    {"Mac System 7", kMacSys7, 256, 640, 480},
    {"PICO-8 128×128", kPico8, 16, 128, 128},
};

int clamp_channel(int v) {
  if (v < 0) {
    return 0;
  }
  if (v > 255) {
    return 255;
  }
  return v;
}

int nearest(int r, int g, int b, const Color* colors, int count) {
  int best = 0;
  int best_d = 1 << 30;
  for (int i = 0; i < count; ++i) {
    const int dr = r - colors[i].r;
    const int dg = g - colors[i].g;
    const int db = b - colors[i].b;
    const int d = dr * dr + dg * dg + db * db;
    if (d < best_d) {
      best_d = d;
      best = i;
    }
  }
  return best;
}

void write_rgb(std::uint8_t* p, Color c) {
  p[0] = c.r;
  p[1] = c.g;
  p[2] = c.b;
}

}  // namespace

int retro_palette_count() {
  ensure_tables();
  return static_cast<int>(sizeof(kPalettes) / sizeof(kPalettes[0]));
}

const RetroPalette& retro_palette_at(int index) {
  ensure_tables();
  if (index < 0) {
    index = 0;
  }
  if (index >= retro_palette_count()) {
    index = retro_palette_count() - 1;
  }
  return kPalettes[index];
}

int lcos_palette_count() {
  ensure_tables();
  return 45;
}

const Color* lcos_palette_colors() {
  ensure_tables();
  return kLcos;
}

void quantize_palette(std::uint8_t* rgba, int width, int height, int stride, const Color* colors,
                      int count, DitherKind kind) {
  if (rgba == nullptr || colors == nullptr || count < 1 || width < 1 || height < 1) {
    return;
  }
  if (kind == DitherKind::FloydSteinberg) {
    std::vector<int> err_r(static_cast<std::size_t>(width) * height, 0);
    std::vector<int> err_g(err_r.size(), 0);
    std::vector<int> err_b(err_r.size(), 0);
    auto add = [&](int x, int y, int er, int eg, int eb, int num) {
      if (x < 0 || y < 0 || x >= width || y >= height) {
        return;
      }
      const std::size_t i = static_cast<std::size_t>(y) * width + x;
      err_r[i] += er * num;
      err_g[i] += eg * num;
      err_b[i] += eb * num;
    };
    for (int y = 0; y < height; ++y) {
      std::uint8_t* row = rgba + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride);
      for (int x = 0; x < width; ++x) {
        std::uint8_t* p = row + static_cast<std::size_t>(x) * 4;
        const std::size_t i = static_cast<std::size_t>(y) * width + x;
        const int r = clamp_channel(p[0] + err_r[i] / 16);
        const int g = clamp_channel(p[1] + err_g[i] / 16);
        const int b = clamp_channel(p[2] + err_b[i] / 16);
        const Color chosen = colors[nearest(r, g, b, colors, count)];
        const int er = r - chosen.r;
        const int eg = g - chosen.g;
        const int eb = b - chosen.b;
        write_rgb(p, chosen);
        add(x + 1, y, er, eg, eb, 7);
        add(x - 1, y + 1, er, eg, eb, 3);
        add(x, y + 1, er, eg, eb, 5);
        add(x + 1, y + 1, er, eg, eb, 1);
      }
    }
    return;
  }
  for (int y = 0; y < height; ++y) {
    std::uint8_t* row = rgba + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride);
    for (int x = 0; x < width; ++x) {
      std::uint8_t* p = row + static_cast<std::size_t>(x) * 4;
      int r = p[0];
      int g = p[1];
      int b = p[2];
      if (kind == DitherKind::Ordered) {
        const int bayer = kBayer[(y + pattern_phase_y()) & 7][(x + pattern_phase_x()) & 7];
        if (count == 2) {
          const int luma = (r * 30 + g * 59 + b * 11) / 100;
          const int threshold = (bayer * 256) / 64;
          const int luma0 = (colors[0].r * 30 + colors[0].g * 59 + colors[0].b * 11) / 100;
          const int luma1 = (colors[1].r * 30 + colors[1].g * 59 + colors[1].b * 11) / 100;
          const int lighter = luma1 >= luma0 ? 1 : 0;
          write_rgb(p, colors[luma > threshold ? lighter : 1 - lighter]);
          continue;
        }
        const int bias = bayer - 32;
        r = clamp_channel(r + bias);
        g = clamp_channel(g + bias);
        b = clamp_channel(b + bias);
      }
      write_rgb(p, colors[nearest(r, g, b, colors, count)]);
    }
  }
}

}  // namespace lundukepaint
