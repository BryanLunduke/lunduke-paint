// SPDX-License-Identifier: GPL-3.0-or-later

#include "io/ico.hpp"

#include "io/image_io.hpp"
#include "raster/transform.hpp"

#include <gdk-pixbuf/gdk-pixbuf.h>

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

std::uint16_t read_u16(const std::uint8_t* p) {
  return static_cast<std::uint16_t>(p[0]) | (static_cast<std::uint16_t>(p[1]) << 8);
}

std::uint32_t read_u32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

struct IcoEntry {
  int width = 0;
  int height = 0;
  int bpp = 0;
  std::uint32_t bytes = 0;
  std::uint32_t offset = 0;
  const std::uint8_t* raw_entry = nullptr;
};

bool pick_best_ico_entry_limited(const std::uint8_t* data, std::size_t size,
                                 std::uint64_t file_size, IcoEntry& best) {
  if (data == nullptr || size < 6) {
    return false;
  }
  const std::uint16_t reserved = read_u16(data);
  const std::uint16_t type = read_u16(data + 2);
  const std::uint16_t count = read_u16(data + 4);
  if (reserved != 0 || type != 1 || count < 1) {
    return false;
  }
  const std::size_t dir_end = 6u + static_cast<std::size_t>(count) * 16u;
  if (dir_end > size) {
    return false;
  }
  bool found = false;
  std::int64_t best_area = -1;
  int best_bpp = -1;
  for (std::uint16_t i = 0; i < count; ++i) {
    const std::uint8_t* e = data + 6u + static_cast<std::size_t>(i) * 16u;
    const int w = e[0] == 0 ? 256 : static_cast<int>(e[0]);
    const int h = e[1] == 0 ? 256 : static_cast<int>(e[1]);
    const int bpp = static_cast<int>(read_u16(e + 6));
    const std::uint32_t bytes = read_u32(e + 8);
    const std::uint32_t offset = read_u32(e + 12);
    // Frame bounds are checked against the whole file, which may be larger
    // than the header/directory prefix held in `data`.
    if (bytes == 0 || offset < dir_end || offset > file_size || bytes > file_size - offset) {
      continue;
    }
    const std::int64_t area = static_cast<std::int64_t>(w) * static_cast<std::int64_t>(h);
    if (!found || area > best_area || (area == best_area && bpp >= best_bpp)) {
      found = true;
      best_area = area;
      best_bpp = bpp;
      best.width = w;
      best.height = h;
      best.bpp = bpp;
      best.bytes = bytes;
      best.offset = offset;
      best.raw_entry = e;
    }
  }
  return found;
}

bool is_png_signature(const std::uint8_t* p, std::size_t n) {
  static constexpr std::uint8_t kSig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
  return n >= 8 && std::memcmp(p, kSig, 8) == 0;
}

bool decode_dib_ico_via_gdk(const IcoEntry& entry, const std::uint8_t* frame,
                            std::vector<std::uint8_t>& rgba, int& width, int& height,
                            std::string& error) {
  // Build a valid single-frame ICO containing only the selected BMP/DIB frame
  // so GdkPixbuf's ICO loader decodes 1/4/8/24/32-bit DIBs + AND masks cleanly.
  std::vector<std::uint8_t> single;
  single.reserve(22u + entry.bytes);
  write_u16(single, 0);
  write_u16(single, 1);
  write_u16(single, 1);
  single.insert(single.end(), entry.raw_entry, entry.raw_entry + 12);
  write_u32(single, 22u);
  single.insert(single.end(), frame, frame + entry.bytes);

  GError* gerr = nullptr;
  GdkPixbufLoader* loader = gdk_pixbuf_loader_new_with_type("ico", &gerr);
  if (loader == nullptr) {
    error = gerr != nullptr ? gerr->message : "ICO loader failed";
    if (gerr != nullptr) {
      g_error_free(gerr);
    }
    return false;
  }
  if (!gdk_pixbuf_loader_write(loader, single.data(), single.size(), &gerr)) {
    error = gerr != nullptr ? gerr->message : "Truncated or corrupt ICO";
    if (gerr != nullptr) {
      g_error_free(gerr);
    }
    gdk_pixbuf_loader_close(loader, nullptr);
    g_object_unref(loader);
    return false;
  }
  if (!gdk_pixbuf_loader_close(loader, &gerr)) {
    error = gerr != nullptr ? gerr->message : "Truncated or corrupt ICO";
    if (gerr != nullptr) {
      g_error_free(gerr);
    }
    g_object_unref(loader);
    return false;
  }
  GdkPixbuf* pixbuf = gdk_pixbuf_loader_get_pixbuf(loader);
  if (pixbuf == nullptr) {
    error = "ICO contained no image";
    g_object_unref(loader);
    return false;
  }
  g_object_ref(pixbuf);
  g_object_unref(loader);
  const int w = gdk_pixbuf_get_width(pixbuf);
  const int h = gdk_pixbuf_get_height(pixbuf);
  if (w < 1 || h < 1 || w > kHardMaxSide || h > kHardMaxSide) {
    error = (w > kHardMaxSide || h > kHardMaxSide) ? "Image is larger than 16384 on a side"
                                                   : "Invalid ICO dimensions";
    g_object_unref(pixbuf);
    return false;
  }
  const int n_channels = gdk_pixbuf_get_n_channels(pixbuf);
  const int rowstride = gdk_pixbuf_get_rowstride(pixbuf);
  const gboolean has_alpha = gdk_pixbuf_get_has_alpha(pixbuf);
  const guint8* src = gdk_pixbuf_get_pixels(pixbuf);
  rgba.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u, 0);
  for (int y = 0; y < h; ++y) {
    const guint8* row = src + static_cast<std::size_t>(y) * rowstride;
    std::uint8_t* dst = rgba.data() + static_cast<std::size_t>(y) * w * 4u;
    for (int x = 0; x < w; ++x) {
      const guint8* p = row + static_cast<std::size_t>(x) * n_channels;
      dst[0] = p[0];
      dst[1] = p[1];
      dst[2] = p[2];
      dst[3] = (has_alpha && n_channels >= 4) ? p[3] : 255;
      dst += 4;
    }
  }
  g_object_unref(pixbuf);
  width = w;
  height = h;
  return true;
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

bool pick_best_ico_entry(const std::uint8_t* data, std::size_t size, IcoEntry& best) {
  return pick_best_ico_entry_limited(data, size, size, best);
}

bool ico_header_size_prefix(const std::uint8_t* data, std::size_t size, std::uint64_t file_size,
                            int& width, int& height) {
  width = 0;
  height = 0;
  IcoEntry best;
  if (!pick_best_ico_entry_limited(data, size, file_size, best)) {
    return false;
  }
  width = best.width;
  height = best.height;
  return true;
}

bool ico_header_size(const std::uint8_t* data, std::size_t size, int& width, int& height) {
  width = 0;
  height = 0;
  IcoEntry best;
  if (!pick_best_ico_entry(data, size, best)) {
    return false;
  }
  width = best.width;
  height = best.height;
  return true;
}

bool decode_ico_memory(const std::uint8_t* data, std::size_t size, std::vector<std::uint8_t>& rgba,
                       int& width, int& height, std::string& error) {
  rgba.clear();
  width = 0;
  height = 0;
  IcoEntry best;
  if (!pick_best_ico_entry(data, size, best)) {
    error = "Truncated or corrupt ICO";
    return false;
  }
  const std::uint8_t* frame = data + best.offset;
  if (is_png_signature(frame, best.bytes)) {
    LoadedImage img;
    if (!decode_png_memory(frame, best.bytes, img)) {
      error = img.error.empty() ? "Could not decode PNG frame in ICO" : img.error;
      return false;
    }
    rgba = std::move(img.rgba);
    width = img.width;
    height = img.height;
    return true;
  }
  return decode_dib_ico_via_gdk(best, frame, rgba, width, height, error);
}

}  // namespace lundukepaint
