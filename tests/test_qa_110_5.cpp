// SPDX-License-Identifier: GPL-3.0-or-later
// Regression tests for LCOS 1.1.0-5 QA fixes (H2, H3, M3, L1, L3, L4).

#include "io/ico.hpp"
#include "io/image_io.hpp"
#include "io/palette_io.hpp"
#include "io/webp.hpp"
#include "raster/bitmap_font.hpp"
#include "raster/perspective.hpp"
#include "raster/transform.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace lundukepaint;

namespace {

int g_failures = 0;

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

std::string temp_dir() {
  std::string tmpl = "/tmp/lp-qa-110-5-XXXXXX";
  std::vector<char> buf(tmpl.begin(), tmpl.end());
  buf.push_back('\0');
  char* dir = ::mkdtemp(buf.data());
  if (dir == nullptr) {
    std::abort();
  }
  return std::string(dir);
}

void write_bytes(const std::string& path, const std::vector<std::uint8_t>& bytes) {
  std::ofstream f(path, std::ios::binary);
  f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void test_webp_roundtrip_and_corrupt(const std::string& dir) {
  const int w = 24;
  const int h = 16;
  std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w) * h * 4, 0);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      std::uint8_t* p = rgba.data() + (static_cast<std::size_t>(y) * w + x) * 4;
      p[0] = static_cast<std::uint8_t>(x * 10);
      p[1] = static_cast<std::uint8_t>(y * 15);
      p[2] = 180;
      p[3] = (x + y) % 2 == 0 ? 255 : 128;
    }
  }

  // Lossless round-trip
  const std::string lossless_path = dir + "/test-lossless.webp";
  std::string err;
  expect(save_flat_image(lossless_path, ImageFormat::Webp, rgba.data(), w, h, w * 4, 90, err, {},
                         true, 100),
         "save lossless WebP");
  int hw = 0;
  int hh = 0;
  expect(flat_image_header_size(lossless_path, hw, hh) && hw == w && hh == h,
         "WebP header size matches");
  LoadedImage loaded = load_flat_image(lossless_path);
  expect(loaded.ok() && loaded.width == w && loaded.height == h, "re-open lossless WebP");
  expect(loaded.rgba == rgba, "lossless WebP pixels match exactly");

  // Lossy round-trip
  const std::string lossy_path = dir + "/test-lossy.webp";
  expect(save_flat_image(lossy_path, ImageFormat::Webp, rgba.data(), w, h, w * 4, 90, err, {},
                         false, 85),
         "save lossy WebP");
  LoadedImage loaded_lossy = load_flat_image(lossy_path);
  expect(loaded_lossy.ok() && loaded_lossy.width == w && loaded_lossy.height == h,
         "re-open lossy WebP");

  // Corrupt / truncated WebP
  const std::string bad_path = dir + "/corrupt.webp";
  write_bytes(bad_path, {'R', 'I', 'F', 'F', 0x10, 0, 0, 0, 'W', 'E', 'B', 'P', 'V', 'P', '8'});
  LoadedImage bad = load_flat_image(bad_path);
  expect(!bad.ok() && !bad.error.empty(), "corrupt WebP rejected cleanly");
}

void test_ico_roundtrip_and_corrupt(const std::string& dir) {
  const int w = 64;
  const int h = 64;
  std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w) * h * 4, 0);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      std::uint8_t* p = rgba.data() + (static_cast<std::size_t>(y) * w + x) * 4;
      p[0] = 40;
      p[1] = 200;
      p[2] = 90;
      p[3] = (x < 32) ? 255 : 0;
    }
  }
  const int sizes[] = {16, 32, 48, 256};
  const std::string ico_path = dir + "/test-multi.ico";
  std::string err;
  expect(save_flat_image(ico_path, ImageFormat::Ico, rgba.data(), w, h, w * 4, 90, err, {}, true,
                         90, sizes, 4),
         "save multi-size ICO");
  int hw = 0;
  int hh = 0;
  expect(flat_image_header_size(ico_path, hw, hh) && hw == 256 && hh == 256,
         "ICO header size picks largest frame (256x256)");
  LoadedImage loaded = load_flat_image(ico_path);
  expect(loaded.ok() && loaded.width == 256 && loaded.height == 256,
         "re-open PNG-compressed multi-size ICO");
  // Left half opaque green, right half transparent
  expect(loaded.rgba[3] == 255 && loaded.rgba[(255 * 4) + 3] == 0, "ICO alpha preserved");

  // Uncompressed 32-bit BMP/DIB ICO (4x4)
  std::vector<std::uint8_t> dib_ico;
  auto push_u16 = [&](std::uint16_t v) {
    dib_ico.push_back(static_cast<std::uint8_t>(v & 0xff));
    dib_ico.push_back(static_cast<std::uint8_t>((v >> 8) & 0xff));
  };
  auto push_u32 = [&](std::uint32_t v) {
    dib_ico.push_back(static_cast<std::uint8_t>(v & 0xff));
    dib_ico.push_back(static_cast<std::uint8_t>((v >> 8) & 0xff));
    dib_ico.push_back(static_cast<std::uint8_t>((v >> 16) & 0xff));
    dib_ico.push_back(static_cast<std::uint8_t>((v >> 24) & 0xff));
  };
  const std::uint32_t dib_size = 40 + 4 * 4 * 4 + 4 * 4;  // header + 4x4 BGRA + 4 rows of 4-byte padded AND mask
  push_u16(0);
  push_u16(1);
  push_u16(1);
  dib_ico.push_back(4);
  dib_ico.push_back(4);
  dib_ico.push_back(0);
  dib_ico.push_back(0);
  push_u16(1);
  push_u16(32);
  push_u32(dib_size);
  push_u32(22);
  // BITMAPINFOHEADER (40 bytes)
  push_u32(40);
  push_u32(4);
  push_u32(8);  // height * 2 (XOR + AND)
  push_u16(1);
  push_u16(32);
  push_u32(0);
  push_u32(4 * 4 * 4);
  push_u32(0);
  push_u32(0);
  push_u32(0);
  push_u32(0);
  for (int i = 0; i < 16; ++i) {
    dib_ico.push_back(10);   // B
    dib_ico.push_back(20);   // G
    dib_ico.push_back(220);  // R
    dib_ico.push_back(255);  // A
  }
  for (int i = 0; i < 16; ++i) {
    dib_ico.push_back(0);  // AND mask
  }
  const std::string dib_path = dir + "/dib.ico";
  write_bytes(dib_path, dib_ico);
  LoadedImage loaded_dib = load_flat_image(dib_path);
  expect(loaded_dib.ok() && loaded_dib.width == 4 && loaded_dib.height == 4,
         "re-open BMP/DIB ICO");
  expect(loaded_dib.rgba[0] == 220 && loaded_dib.rgba[1] == 20 && loaded_dib.rgba[2] == 10,
         "BMP/DIB ICO RGB channels decoded");

  // Corrupt ICOs
  const std::string bad_ico = dir + "/bad.ico";
  write_bytes(bad_ico, {0, 0, 1, 0, 0xff, 0xff, 16, 16});
  LoadedImage bad = load_flat_image(bad_ico);
  expect(!bad.ok() && !bad.error.empty(), "truncated ICO rejected cleanly");
}

void test_scale_hard_max_guard() {
  std::vector<std::uint8_t> wide(10000u * 4u * 4u, 255);
  PlacedPixels p2 = place_scale_method(wide.data(), 10000, 4, 10000 * 4, 0, 0, 10000, 4, 16384, 8,
                                       ScaleMethod::Scale2x);
  expect(p2.width == 0 && p2.height == 0 && p2.pixels.empty(),
         "Scale2x refuses >16384 output width");

  std::vector<std::uint8_t> mid(6000u * 4u * 4u, 255);
  PlacedPixels p3 = place_scale_method(mid.data(), 6000, 4, 6000 * 4, 0, 0, 6000, 4, 16384, 12,
                                       ScaleMethod::Scale3x);
  expect(p3.width == 0 && p3.height == 0 && p3.pixels.empty(),
         "Scale3x refuses >16384 output width");

  std::vector<std::uint8_t> small(16u * 16u * 4u, 255);
  PlacedPixels ok = place_scale_method(small.data(), 16, 16, 16 * 4, 0, 0, 16, 16, 32, 32,
                                       ScaleMethod::Scale2x);
  expect(ok.width == 32 && ok.height == 32 && ok.pixels.size() == 32u * 32u * 4u,
         "Scale2x succeeds within kHardMaxSide");
}

void test_perspective_convexity_and_bounds() {
  // Concave dart quad must be rejected
  Quad dart;
  dart.x[0] = 0;   dart.y[0] = 0;
  dart.x[1] = 100; dart.y[1] = 0;
  dart.x[2] = 10;  dart.y[2] = 10;
  dart.x[3] = 0;   dart.y[3] = 100;
  expect(!perspective_quad_valid(dart), "concave dart quad rejected");

  std::vector<std::uint8_t> src(32u * 32u * 4u, 255);
  SampledPixels bad = perspective_warp_nearest(src.data(), 32, 32, 32 * 4, nullptr, dart);
  expect(bad.width == 0 && bad.height == 0, "concave dart warp returns empty");

  // Extreme convex trapezoid near vanishing line (must not UB under UBSan)
  Quad trap;
  trap.x[0] = 0;     trap.y[0] = 0;
  trap.x[1] = 200;   trap.y[1] = 0;
  trap.x[2] = 100.5; trap.y[2] = 200;
  trap.x[3] = 99.5;  trap.y[3] = 200;
  expect(perspective_quad_valid(trap), "valid convex trapezoid accepted");
  SampledPixels warped = perspective_warp_nearest(src.data(), 32, 32, 32 * 4, nullptr, trap);
  expect(warped.width == 200 && warped.height == 200, "convex trapezoid warps safely");
}

void test_pixel_font_height_cap() {
  std::string many_lines;
  many_lines.reserve(10000);
  for (int i = 0; i < 5000; ++i) {
    many_lines += "A\n";
  }
  std::vector<std::uint8_t> rgba;
  int w = 0;
  int h = 0;
  expect(render_pixel_font(many_lines, PixelFont::Font8x8, 2, Color{0, 0, 0, 255}, rgba, w, h, 200),
         "render_pixel_font with 5000 lines succeeds");
  expect(h > 0 && h <= kHardMaxSide, "render_pixel_font default height capped at kHardMaxSide");

  expect(render_pixel_font(many_lines, PixelFont::Font8x8, 2, Color{0, 0, 0, 255}, rgba, w, h, 200,
                           64),
         "render_pixel_font with explicit 64px cap succeeds");
  expect(h > 0 && h <= 64, "render_pixel_font honors max_height_px=64");
}

void test_readonly_file_refused(const std::string& dir) {
  const std::string ro_path = dir + "/readonly.png";
  std::vector<std::uint8_t> rgba(4u * 4u * 4u, 200);
  std::string err;
  expect(save_flat_image(ro_path, ImageFormat::Png, rgba.data(), 4, 4, 4 * 4, 90, err),
         "initial PNG save");
  expect(::chmod(ro_path.c_str(), 0444) == 0, "chmod 0444");

  std::vector<std::uint8_t> rgba2(4u * 4u * 4u, 50);
  std::string err2;
  const bool overwritten =
      save_flat_image(ro_path, ImageFormat::Png, rgba2.data(), 4, 4, 4 * 4, 90, err2);
  expect(!overwritten && !err2.empty(), "save_flat_image refuses overwriting 0444 file");

  LoadedImage check = load_flat_image(ro_path);
  expect(check.ok() && check.rgba[0] == 200, "0444 file contents preserved");
  ::chmod(ro_path.c_str(), 0644);
}

void test_palette_uppercase_extensions(const std::string& dir) {
  const Color pal[2] = {Color{255, 0, 0, 255}, Color{0, 0, 255, 255}};
  std::string err;
  const std::string pal_path = dir + "/RETRO.PAL";
  const std::string gpl_path = dir + "/RETRO.GPL";
  expect(save_pal(pal_path, pal, 2, err), "save uppercase .PAL");
  expect(save_gpl(gpl_path, "Test", pal, 2, err), "save uppercase .GPL");
  PaletteFile p1 = load_palette_file(pal_path);
  PaletteFile p2 = load_palette_file(gpl_path);
  expect(p1.ok() && p1.colors.size() == 2, "load uppercase .PAL");
  expect(p2.ok() && p2.colors.size() == 2, "load uppercase .GPL");
}

}  // namespace

int main() {
  const std::string dir = temp_dir();
  test_webp_roundtrip_and_corrupt(dir);
  test_ico_roundtrip_and_corrupt(dir);
  test_scale_hard_max_guard();
  test_perspective_convexity_and_bounds();
  test_pixel_font_height_cap();
  test_readonly_file_refused(dir);
  test_palette_uppercase_extensions(dir);
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  if (g_failures > 0) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "All 1.1.0-5 QA regression tests passed.\n";
  return 0;
}
