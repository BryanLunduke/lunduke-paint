// SPDX-License-Identifier: GPL-3.0-or-later

#include "doc/document.hpp"
#include "doc/selection.hpp"
#include "io/ico.hpp"
#include "io/image_io.hpp"
#include "io/palette_io.hpp"
#include "io/webp.hpp"
#include "raster/annotate.hpp"
#include "raster/bitmap_font.hpp"
#include "raster/palette.hpp"
#include "raster/perspective.hpp"
#include "raster/pixel_perfect.hpp"
#include "raster/upscale.hpp"

#include <cstdio>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

int expect(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "test_lcos11: %s\n", msg);
    return 1;
  }
  return 0;
}

}  // namespace

int main() {
  int errors = 0;

  {
    std::vector<int> xs{0, 1, 1, 2};
    std::vector<int> ys{0, 0, 1, 1};
    lundukepaint::pixel_perfect_filter(xs, ys);
    errors += expect(xs.size() == 3, "pixel-perfect drops the L corner");
    errors += expect(!(xs.size() == 4), "the doubled corner is gone");
  }

  {
    std::vector<std::uint8_t> src(4 * 4 * 4, 0);
    src[0] = 255;
    src[3] = 255;
    auto dest = lundukepaint::scale2x_rgba(src.data(), 2, 2, 8);
    errors += expect(dest.size() == 4 * 4 * 4, "Scale2x doubles both axes");
    auto dest3 = lundukepaint::scale3x_rgba(src.data(), 2, 2, 8);
    errors += expect(dest3.size() == 6 * 6 * 4, "Scale3x triples both axes");
  }

  {
    std::vector<std::uint8_t> src(4 * 4 * 4, 0);
    for (int i = 0; i < 16; ++i) {
      src[static_cast<std::size_t>(i) * 4 + 0] = 10;
      src[static_cast<std::size_t>(i) * 4 + 3] = 255;
    }
    lundukepaint::Quad quad;
    quad.x[0] = 0;
    quad.y[0] = 0;
    quad.x[1] = 4;
    quad.y[1] = 0;
    quad.x[2] = 4;
    quad.y[2] = 4;
    quad.x[3] = 0;
    quad.y[3] = 4;
    auto warped = lundukepaint::perspective_warp_nearest(src.data(), 4, 4, 16, nullptr, quad);
    errors += expect(warped.width >= 4 && warped.height >= 4, "identity perspective keeps size");
    errors += expect(!warped.rgba.empty() && warped.rgba[3] == 255, "identity perspective keeps pixels");
  }

  {
    errors += expect(lundukepaint::retro_palette_count() >= 9, "classic palettes include PICO-8 and Amiga");
    bool pico = false;
    bool amiga = false;
    bool sys7 = false;
    for (int i = 0; i < lundukepaint::retro_palette_count(); ++i) {
      const std::string name = lundukepaint::retro_palette_at(i).name;
      pico = pico || name.find("PICO-8") != std::string::npos;
      amiga = amiga || name.find("Amiga") != std::string::npos;
      sys7 = sys7 || name.find("System 7") != std::string::npos;
    }
    errors += expect(pico && amiga && sys7, "PICO-8, Amiga, and Mac System 7 palettes exist");
    errors += expect(lundukepaint::lcos_palette_count() == 45, "LCOS default palette has 45 colors");
  }

  {
    const std::string gpl = "/tmp/lunduke-paint-test.gpl";
    const std::string pal = "/tmp/lunduke-paint-test.pal";
    lundukepaint::Color colors[2] = {{255, 0, 0, 255}, {0, 255, 0, 255}};
    std::string error;
    errors += expect(lundukepaint::save_gpl(gpl, "Test", colors, 2, error), "GPL write");
    auto loaded = lundukepaint::load_gpl(gpl);
    errors += expect(loaded.ok() && loaded.colors.size() == 2, "GPL round trip");
    errors += expect(lundukepaint::save_pal(pal, colors, 2, error), "PAL write");
    auto loaded_pal = lundukepaint::load_pal(pal);
    errors += expect(loaded_pal.ok() && loaded_pal.colors.size() == 2, "PAL round trip");
    unlink(gpl.c_str());
    unlink(pal.c_str());
  }

  {
    std::vector<std::uint8_t> img(8 * 8 * 4, 0);
    for (int i = 0; i < 64; ++i) {
      img[static_cast<std::size_t>(i) * 4 + 0] = static_cast<std::uint8_t>(i < 32 ? 255 : 0);
      img[static_cast<std::size_t>(i) * 4 + 2] = static_cast<std::uint8_t>(i < 32 ? 0 : 255);
      img[static_cast<std::size_t>(i) * 4 + 3] = 255;
    }
    auto pal = lundukepaint::extract_palette(img.data(), 8, 8, 32, 16);
    errors += expect(pal.size() == 2, "extract finds the two unique colors");
  }

  {
    std::vector<std::uint8_t> img(16 * 16 * 4, 255);
    std::vector<std::uint8_t> webp;
    std::string error;
    errors += expect(lundukepaint::encode_webp_memory(img.data(), 16, 16, 64, true, 100, webp, error),
                     "lossless WebP encodes");
    errors += expect(webp.size() > 12 && webp[0] == 'R' && webp[1] == 'I' && webp[2] == 'F' &&
                         webp[3] == 'F',
                     "WebP starts with RIFF");
    const int sizes[] = {16, 32};
    std::vector<std::uint8_t> ico;
    errors += expect(lundukepaint::encode_ico_memory(img.data(), 16, 16, 64, sizes, 2, ico, error),
                     "ICO encodes");
    errors += expect(ico.size() > 22 && ico[2] == 1 && ico[4] == 2, "ICO header lists two images");
  }

  {
    auto doc = lundukepaint::Document::create(8, 8, lundukepaint::Color::white());
    errors += expect(doc != nullptr, "document creates");
    std::vector<std::uint8_t> paste(4 * 4 * 4, 0);
    paste[3] = 255;
    errors += expect(doc->paste_as_new_layer(4, 4, paste.data()), "paste as new layer");
    errors += expect(doc->layers().count() == 2, "paste as new layer adds a layer");
    doc->undo();
    errors += expect(doc->layers().count() == 1, "undo removes the pasted layer");
  }

  {
    auto doc = lundukepaint::Document::create(4, 4, lundukepaint::Color::white());
    doc->add_layer();
    doc->layers().active_layer().fill(lundukepaint::Color{255, 0, 0, 255});
    int w = 0;
    int h = 0;
    std::vector<std::uint8_t> rgba;
    lundukepaint::copy_merged_rgba(doc->layers(), doc->selection(), doc->width(), doc->height(), w, h,
                                   rgba);
    errors += expect(w == 4 && h == 4 && rgba.size() == 64, "copy merged covers the canvas");
    errors += expect(rgba[0] == 255 && rgba[1] == 0, "copy merged sees the top layer");
  }

  {
    std::vector<std::uint8_t> glyphs;
    int w = 0;
    int h = 0;
    errors += expect(lundukepaint::render_pixel_font("A", lundukepaint::PixelFont::Font5x7, 1,
                                                     lundukepaint::Color::black(), glyphs, w, h),
                     "pixel font renders");
    lundukepaint::outline_rgba(glyphs, w, h, 1, lundukepaint::Color::white());
    errors += expect(w >= 5 && h >= 7, "outlined pixel text keeps a bitmap size");
  }

  if (errors != 0) {
    std::fprintf(stderr, "test_lcos11: %d failure(s)\n", errors);
    return 1;
  }
  std::printf("test_lcos11: ok\n");
  return 0;
}
