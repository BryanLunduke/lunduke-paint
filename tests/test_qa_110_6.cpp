// SPDX-License-Identifier: GPL-3.0-or-later
// Regression tests for LCOS 1.1.0-6 QA round 2 fixes (M2, M3, L1, L2, L3).

#include "doc/document.hpp"
#include "doc/effect_preview.hpp"
#include "doc/layer.hpp"
#include "doc/layer_stack.hpp"
#include "io/image_io.hpp"
#include "io/webp.hpp"
#include "ui/canvas_view.hpp"

#include <gtkmm/main.h>
#include <gtkmm/window.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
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
  } else {
    std::cout << "ok: " << msg << "\n";
  }
}

std::string temp_dir() {
  std::string tmpl = "/tmp/lp-qa-110-6-XXXXXX";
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

std::vector<std::uint8_t> read_bytes(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(f)),
                                  std::istreambuf_iterator<char>());
}

void w16(std::vector<std::uint8_t>& v, std::uint16_t x) {
  v.push_back(static_cast<std::uint8_t>(x & 0xff));
  v.push_back(static_cast<std::uint8_t>(x >> 8));
}
void w32(std::vector<std::uint8_t>& v, std::uint32_t x) {
  for (int i = 0; i < 4; ++i) {
    v.push_back(static_cast<std::uint8_t>((x >> (8 * i)) & 0xff));
  }
}

std::vector<std::uint8_t> make_pixels(int w, int h) {
  std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w) * h * 4);
  for (int i = 0; i < w * h; ++i) {
    rgba[i * 4 + 0] = static_cast<std::uint8_t>(i * 7);
    rgba[i * 4 + 1] = static_cast<std::uint8_t>(i * 3);
    rgba[i * 4 + 2] = 90;
    rgba[i * 4 + 3] = 255;
  }
  return rgba;
}

std::vector<std::uint8_t> make_animated_webp(const std::vector<std::uint8_t>& frame_chunk) {
  std::vector<std::uint8_t> body;
  body.insert(body.end(), {'V', 'P', '8', 'X'});
  w32(body, 10);
  body.push_back(0x02 | 0x10);
  body.push_back(0);
  body.push_back(0);
  body.push_back(0);
  body.push_back(15);
  body.push_back(0);
  body.push_back(0);
  body.push_back(15);
  body.push_back(0);
  body.push_back(0);
  body.insert(body.end(), {'A', 'N', 'I', 'M'});
  w32(body, 6);
  w32(body, 0);
  w16(body, 0);
  std::vector<std::uint8_t> anmf;
  for (int i = 0; i < 6; ++i) anmf.push_back(0);
  anmf.push_back(15);
  anmf.push_back(0);
  anmf.push_back(0);
  anmf.push_back(15);
  anmf.push_back(0);
  anmf.push_back(0);
  anmf.push_back(100);
  anmf.push_back(0);
  anmf.push_back(0);
  anmf.push_back(0);
  anmf.insert(anmf.end(), frame_chunk.begin(), frame_chunk.end());
  body.insert(body.end(), {'A', 'N', 'M', 'F'});
  w32(body, static_cast<std::uint32_t>(anmf.size()));
  body.insert(body.end(), anmf.begin(), anmf.end());
  if (anmf.size() & 1) body.push_back(0);
  std::vector<std::uint8_t> riff;
  riff.insert(riff.end(), {'R', 'I', 'F', 'F'});
  w32(riff, static_cast<std::uint32_t>(4 + body.size()));
  riff.insert(riff.end(), {'W', 'E', 'B', 'P'});
  riff.insert(riff.end(), body.begin(), body.end());
  return riff;
}

void pump(int ms) {
  const gint64 end = g_get_monotonic_time() + static_cast<gint64>(ms) * 1000;
  do {
    while (gtk_events_pending()) {
      gtk_main_iteration_do(FALSE);
    }
    g_usleep(2000);
  } while (g_get_monotonic_time() < end);
}

}  // namespace

int main(int argc, char** argv) {
  const std::string dir = temp_dir();
  std::string err;

  // --- M3: bounded reads, regular-file checks, prefix header probes --------
  {
    const int w = 20;
    const int h = 12;
    auto rgba = make_pixels(w, h);
    const std::string webp = dir + "/ok.webp";
    expect(save_flat_image(webp, ImageFormat::Webp, rgba.data(), w, h, w * 4, 90, err, {}, true, 100),
           "M3: save WebP");
    int hw = 0;
    int hh = 0;
    expect(flat_image_header_size(webp, hw, hh) && hw == w && hh == h,
           "M3: WebP header probe from 64-byte prefix");
    LoadedImage lw = load_flat_image(webp);
    expect(lw.ok() && lw.width == w && lw.height == h && lw.rgba == rgba,
           "M3: WebP still loads fully");

    const int sizes[] = {16, 32, 48};
    const std::string ico = dir + "/ok.ico";
    expect(save_flat_image(ico, ImageFormat::Ico, rgba.data(), w, h, w * 4, 90, err, {}, true, 90,
                           sizes, 3),
           "M3: save ICO");
    expect(flat_image_header_size(ico, hw, hh) && hw == 48 && hh == 48,
           "M3: ICO header probe from directory prefix picks largest frame");
    LoadedImage li = load_flat_image(ico);
    expect(li.ok() && li.width == 48 && li.height == 48, "M3: ICO still loads fully");

    // FIFO with a .webp name must be rejected without blocking.
    const std::string fifo = dir + "/pipe.webp";
    expect(::mkfifo(fifo.c_str(), 0600) == 0, "M3: create FIFO");
    alarm(10);
    LoadedImage lf = load_flat_image(fifo);
    expect(!lf.ok() && lf.error == "Not a regular file", "M3: FIFO .webp rejected as non-regular");
    hw = hh = 0;
    flat_image_header_size(fifo, hw, hh);
    alarm(0);
    expect(hw == 0 && hh == 0, "M3: FIFO header probe returns no size without blocking");

    const std::string dirwebp = dir + "/adir.webp";
    ::mkdir(dirwebp.c_str(), 0700);
    LoadedImage ld = load_flat_image(dirwebp);
    expect(!ld.ok(), "M3: directory named .webp rejected");

    // Sparse file larger than the cap.
    const std::string big = dir + "/huge.webp";
    {
      auto bytes = read_bytes(webp);
      write_bytes(big, bytes);
      expect(::truncate(big.c_str(), 600ll * 1024 * 1024) == 0, "M3: create sparse 600 MiB .webp");
    }
    LoadedImage lb = load_flat_image(big);
    expect(!lb.ok() && lb.error == "Image file is too large to open",
           "M3: oversized .webp rejected with clear error");
  }

  // --- L2: animated WebP gets a descriptive error ---------------------------
  {
    const int w = 16;
    const int h = 16;
    auto rgba = make_pixels(w, h);
    std::vector<std::uint8_t> still;
    expect(encode_webp_memory(rgba.data(), w, h, w * 4, true, 100, still, err), "L2: encode still");
    // Frame chunk is the still file minus the 12-byte RIFF header.
    std::vector<std::uint8_t> chunk(still.begin() + 12, still.end());
    auto anim = make_animated_webp(chunk);
    const std::string ap = dir + "/anim.webp";
    write_bytes(ap, anim);
    int hw = 0;
    int hh = 0;
    const bool hdr = flat_image_header_size(ap, hw, hh);
    std::cout << "  animated header probe: " << hdr << " " << hw << "x" << hh << "\n";
    LoadedImage la = load_flat_image(ap);
    std::cout << "  animated load error: '" << la.error << "'\n";
    expect(!la.ok() && la.error == "Animated WebP is not supported",
           "L2: animated WebP reports 'Animated WebP is not supported'");
    std::vector<std::uint8_t> out;
    int dw = 0;
    int dh = 0;
    std::string derr;
    expect(!decode_webp_memory(anim.data(), anim.size(), out, dw, dh, derr) &&
               derr == "Animated WebP is not supported",
           "L2: decode_webp_memory reports animated error");
  }

  // --- L3: misnamed PNG saved as .webp / .ico --------------------------------
  {
    const int w = 9;
    const int h = 7;
    auto rgba = make_pixels(w, h);
    const std::string png = dir + "/real.png";
    expect(save_flat_image(png, ImageFormat::Png, rgba.data(), w, h, w * 4, 90, err), "L3: save PNG");
    auto png_bytes = read_bytes(png);
    for (const char* ext : {".webp", ".ico"}) {
      const std::string mis = dir + "/fake_png" + ext;
      write_bytes(mis, png_bytes);
      int hw = 0;
      int hh = 0;
      const bool hdr = flat_image_header_size(mis, hw, hh);
      LoadedImage lm = load_flat_image(mis);
      expect(hdr && hw == w && hh == h, "L3: header probe reads misnamed PNG dimensions");
      expect(lm.ok() && lm.width == w && lm.height == h && lm.rgba == rgba,
             "L3: loader opens misnamed PNG by content");
    }
    // Real WebP named .png is still decoded as WebP (magic wins).
    const std::string webp_png = dir + "/real_webp.png";
    auto wb = read_bytes(dir + "/ok.webp");
    write_bytes(webp_png, wb);
    LoadedImage lwp = load_flat_image(webp_png);
    expect(lwp.ok() && lwp.width == 20 && lwp.height == 12, "L3: WebP content named .png loads");
    // Corrupt content with .webp extension still reports a WebP error.
    const std::string junk = dir + "/junk.webp";
    write_bytes(junk, {'x', 'y', 'z', 1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
    LoadedImage lj = load_flat_image(junk);
    expect(!lj.ok() && lj.error.find("WebP") != std::string::npos,
           "L3: corrupt .webp keeps WebP error message");
  }

  // --- L1: no-op commit invalidates canvas coordinates on an offset layer ---
  {
    auto doc = Document::create(64, 64, Color::white(), "Background");
    Layer& layer = doc->layers().active_layer();
    layer.set_offset(-10, -8);
    EffectPreview fx(*doc);
    expect(fx.valid(), "L1: snapshot taken");
    auto identity = [](std::uint8_t*, int, int, int) {};
    fx.preview(identity);
    std::vector<Rect> seen;
    doc->set_on_invalidated([&](Rect r) { seen.push_back(r); });
    const bool committed = fx.commit("Identity", identity);
    doc->set_on_invalidated(nullptr);
    expect(!committed, "L1: identity effect is a no-op commit");
    expect(!seen.empty(), "L1: no-op commit invalidated something");
    if (!seen.empty()) {
      const Rect r = seen.back();
      std::cout << "  no-op invalidation rect: " << r.x << "," << r.y << " " << r.w << "x" << r.h
                << "\n";
      expect(r.x == -10 && r.y == -8 && r.w == layer.width() && r.h == layer.height(),
             "L1: no-op commit invalidation uses canvas coordinates");
    }
  }

  // --- M2: FatBits cache invalidated on tab switch / checker change --------
  if (!gtk_init_check(&argc, &argv)) {
    std::cout << "M2: no display, skipping CanvasView checks\n";
  } else {
    Gtk::Main::init_gtkmm_internals();
    Gtk::Window window;
    window.set_default_size(800, 600);
    CanvasView canvas;
    window.add(canvas);
    window.show_all();
    pump(200);
    auto a = Document::create(32, 32, Color{255, 0, 0, 255}, "A");
    auto b = Document::create(32, 32, Color{0, 0, 255, 255}, "B");
    canvas.set_fatbits(true);
    canvas.set_zoom(8.0);  // FatBits only draws at zoom >= 4
    canvas.set_document(a.get());
    pump(300);
    expect(canvas.fatbits_cache_valid(), "M2: FatBits cache filled after drawing tab A");
    canvas.set_document(b.get());
    expect(!canvas.fatbits_cache_valid(), "M2: set_document() invalidates FatBits cache");
    pump(300);
    expect(canvas.fatbits_cache_valid(), "M2: FatBits cache refilled for tab B");
    canvas.set_checker_colors(Color{10, 20, 30, 255}, Color{40, 50, 60, 255});
    expect(!canvas.fatbits_cache_valid(), "M2: set_checker_colors() invalidates FatBits cache");
    window.hide();
  }

  std::cout << (g_failures == 0 ? "ALL PASS" : "FAILURES") << ": " << g_failures << "\n";
  return g_failures == 0 ? 0 : 1;
}
