// SPDX-License-Identifier: GPL-3.0-or-later

#include "io/palette_io.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace lundukepaint {
namespace {

std::string trim(const std::string& s) {
  std::size_t a = 0;
  while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) {
    ++a;
  }
  std::size_t b = s.size();
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) {
    --b;
  }
  return s.substr(a, b - a);
}

std::uint32_t pack(Color c) {
  return (static_cast<std::uint32_t>(c.r) << 16) | (static_cast<std::uint32_t>(c.g) << 8) |
         static_cast<std::uint32_t>(c.b);
}

}  // namespace

PaletteFile load_gpl(const std::string& path) {
  PaletteFile out;
  std::ifstream in(path);
  if (!in) {
    out.error = "Could not open palette";
    return out;
  }
  std::string line;
  if (!std::getline(in, line) || trim(line) != "GIMP Palette") {
    out.error = "Not a GIMP palette";
    return out;
  }
  while (std::getline(in, line)) {
    const std::string t = trim(line);
    if (t.empty() || t[0] == '#') {
      continue;
    }
    if (t.rfind("Name:", 0) == 0) {
      out.name = trim(t.substr(5));
      continue;
    }
    if (t.rfind("Columns:", 0) == 0) {
      continue;
    }
    std::istringstream ss(t);
    int r = 0;
    int g = 0;
    int b = 0;
    if (!(ss >> r >> g >> b)) {
      continue;
    }
    Color c;
    c.r = static_cast<std::uint8_t>(std::clamp(r, 0, 255));
    c.g = static_cast<std::uint8_t>(std::clamp(g, 0, 255));
    c.b = static_cast<std::uint8_t>(std::clamp(b, 0, 255));
    c.a = 255;
    out.colors.push_back(c);
    if (static_cast<int>(out.colors.size()) > kMaxPaletteColors) {
      out.colors.clear();
      out.error = "Palette has more than 256 colors";
      return out;
    }
  }
  if (out.colors.empty()) {
    out.error = "Palette has no colors";
  }
  return out;
}

PaletteFile load_pal(const std::string& path) {
  PaletteFile out;
  std::ifstream in(path);
  if (!in) {
    out.error = "Could not open palette";
    return out;
  }
  std::string line;
  if (!std::getline(in, line) || trim(line) != "JASC-PAL") {
    out.error = "Not a JASC palette";
    return out;
  }
  if (!std::getline(in, line)) {
    out.error = "Palette is truncated";
    return out;
  }
  int count = 0;
  if (!std::getline(in, line) || !(std::istringstream(trim(line)) >> count) || count < 1) {
    out.error = "Palette has no colors";
    return out;
  }
  if (count > kMaxPaletteColors) {
    out.error = "Palette has more than 256 colors";
    return out;
  }
  for (int i = 0; i < count && std::getline(in, line); ++i) {
    std::istringstream ss(trim(line));
    int r = 0;
    int g = 0;
    int b = 0;
    if (!(ss >> r >> g >> b)) {
      continue;
    }
    Color c;
    c.r = static_cast<std::uint8_t>(std::clamp(r, 0, 255));
    c.g = static_cast<std::uint8_t>(std::clamp(g, 0, 255));
    c.b = static_cast<std::uint8_t>(std::clamp(b, 0, 255));
    c.a = 255;
    out.colors.push_back(c);
  }
  if (out.colors.empty()) {
    out.error = "Palette has no colors";
  }
  return out;
}

PaletteFile load_palette_file(const std::string& path) {
  std::string lower = path;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (lower.size() >= 4 && lower.compare(lower.size() - 4, 4, ".pal") == 0) {
    return load_pal(path);
  }
  return load_gpl(path);
}

bool save_gpl(const std::string& path, const std::string& name, const Color* colors, int count,
              std::string& error) {
  if (colors == nullptr || count < 1) {
    error = "Nothing to save";
    return false;
  }
  std::ofstream out(path);
  if (!out) {
    error = "Could not write palette";
    return false;
  }
  out << "GIMP Palette\n";
  out << "Name: " << (name.empty() ? "Lunduke Paint" : name) << "\n";
  out << "Columns: 8\n#\n";
  for (int i = 0; i < count; ++i) {
    if (colors[i].a == 0) {
      continue;
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%3d %3d %3d\t#%02X%02X%02X\n", colors[i].r, colors[i].g,
                  colors[i].b, colors[i].r, colors[i].g, colors[i].b);
    out << buf;
  }
  return static_cast<bool>(out);
}

bool save_pal(const std::string& path, const Color* colors, int count, std::string& error) {
  if (colors == nullptr || count < 1) {
    error = "Nothing to save";
    return false;
  }
  std::vector<Color> kept;
  kept.reserve(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) {
    if (colors[i].a != 0) {
      kept.push_back(colors[i]);
    }
  }
  if (kept.empty()) {
    error = "Nothing to save";
    return false;
  }
  std::ofstream out(path);
  if (!out) {
    error = "Could not write palette";
    return false;
  }
  out << "JASC-PAL\n0100\n" << kept.size() << "\n";
  for (const Color& c : kept) {
    out << static_cast<int>(c.r) << " " << static_cast<int>(c.g) << " " << static_cast<int>(c.b)
        << "\n";
  }
  return static_cast<bool>(out);
}

std::vector<Color> extract_palette(const std::uint8_t* rgba, int width, int height, int stride,
                                   int max_colors) {
  std::vector<Color> out;
  if (rgba == nullptr || width < 1 || height < 1 || max_colors < 1) {
    return out;
  }
  std::unordered_set<std::uint32_t> seen;
  std::vector<Color> unique;
  for (int y = 0; y < height; ++y) {
    const std::uint8_t* row = rgba + static_cast<std::size_t>(y) * stride;
    for (int x = 0; x < width; ++x) {
      const std::uint8_t* p = row + static_cast<std::size_t>(x) * 4;
      if (p[3] < 128) {
        continue;
      }
      Color c{p[0], p[1], p[2], 255};
      if (seen.insert(pack(c)).second) {
        unique.push_back(c);
        if (static_cast<int>(unique.size()) > max_colors * 4 && unique.size() > 4096) {
          break;
        }
      }
    }
  }
  if (static_cast<int>(unique.size()) <= max_colors) {
    return unique;
  }
  // Median cut on the unique set.
  struct Box {
    std::vector<Color> colors;
  };
  std::vector<Box> boxes;
  boxes.push_back(Box{unique});
  while (static_cast<int>(boxes.size()) < max_colors) {
    int best = -1;
    int best_range = -1;
    int best_ch = 0;
    for (int i = 0; i < static_cast<int>(boxes.size()); ++i) {
      if (boxes[static_cast<std::size_t>(i)].colors.size() < 2) {
        continue;
      }
      int minc[3] = {255, 255, 255};
      int maxc[3] = {0, 0, 0};
      for (const Color& c : boxes[static_cast<std::size_t>(i)].colors) {
        minc[0] = std::min(minc[0], static_cast<int>(c.r));
        minc[1] = std::min(minc[1], static_cast<int>(c.g));
        minc[2] = std::min(minc[2], static_cast<int>(c.b));
        maxc[0] = std::max(maxc[0], static_cast<int>(c.r));
        maxc[1] = std::max(maxc[1], static_cast<int>(c.g));
        maxc[2] = std::max(maxc[2], static_cast<int>(c.b));
      }
      for (int ch = 0; ch < 3; ++ch) {
        const int range = maxc[ch] - minc[ch];
        if (range > best_range) {
          best_range = range;
          best = i;
          best_ch = ch;
        }
      }
    }
    if (best < 0 || best_range <= 0) {
      break;
    }
    auto& src = boxes[static_cast<std::size_t>(best)].colors;
    std::sort(src.begin(), src.end(), [best_ch](Color a, Color b) {
      const int va = best_ch == 0 ? a.r : (best_ch == 1 ? a.g : a.b);
      const int vb = best_ch == 0 ? b.r : (best_ch == 1 ? b.g : b.b);
      return va < vb;
    });
    const std::size_t mid = src.size() / 2;
    Box right;
    right.colors.assign(src.begin() + static_cast<std::ptrdiff_t>(mid), src.end());
    src.resize(mid);
    boxes.push_back(std::move(right));
  }
  for (const Box& box : boxes) {
    if (box.colors.empty()) {
      continue;
    }
    int r = 0;
    int g = 0;
    int b = 0;
    for (const Color& c : box.colors) {
      r += c.r;
      g += c.g;
      b += c.b;
    }
    const int n = static_cast<int>(box.colors.size());
    out.push_back(Color{static_cast<std::uint8_t>(r / n), static_cast<std::uint8_t>(g / n),
                        static_cast<std::uint8_t>(b / n), 255});
  }
  return out;
}

}  // namespace lundukepaint
