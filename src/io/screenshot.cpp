// SPDX-License-Identifier: GPL-3.0-or-later

#include "io/screenshot.hpp"

#include <gdk/gdk.h>
#include <glib.h>

#include <algorithm>

namespace lundukepaint {
namespace {

void copy_pixbuf(GdkPixbuf* pixbuf, LoadedImage& out) {
  if (pixbuf == nullptr) {
    out.error = "Could not capture the screen";
    return;
  }
  out.width = gdk_pixbuf_get_width(pixbuf);
  out.height = gdk_pixbuf_get_height(pixbuf);
  const int n = gdk_pixbuf_get_n_channels(pixbuf);
  const int stride = gdk_pixbuf_get_rowstride(pixbuf);
  const guint8* src = gdk_pixbuf_get_pixels(pixbuf);
  const gboolean alpha = gdk_pixbuf_get_has_alpha(pixbuf);
  out.rgba.assign(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4, 0);
  for (int y = 0; y < out.height; ++y) {
    const guint8* row = src + static_cast<std::size_t>(y) * stride;
    std::uint8_t* dst = out.rgba.data() + static_cast<std::size_t>(y) * out.width * 4;
    for (int x = 0; x < out.width; ++x) {
      const guint8* p = row + static_cast<std::size_t>(x) * n;
      dst[0] = p[0];
      dst[1] = p[1];
      dst[2] = p[2];
      dst[3] = (alpha && n >= 4) ? p[3] : 255;
      dst += 4;
    }
  }
}

GdkWindow* focused_window() {
  GdkDisplay* display = gdk_display_get_default();
  if (display == nullptr) {
    return nullptr;
  }
  GdkScreen* screen = gdk_display_get_default_screen(display);
  GdkWindow* root = gdk_screen_get_root_window(screen);
  GdkWindow* focus = nullptr;
  // Walk the root's children and pick the topmost visible window that is not
  // the root itself. Fall back to the root.
  GList* children = gdk_window_get_children(root);
  for (GList* it = children; it != nullptr; it = it->next) {
    GdkWindow* win = static_cast<GdkWindow*>(it->data);
    if (win != nullptr && gdk_window_is_visible(win)) {
      focus = win;
    }
  }
  g_list_free(children);
  return focus != nullptr ? focus : root;
}

}  // namespace

LoadedImage capture_screenshot(ScreenshotKind kind, int delay_ms, Rect region) {
  LoadedImage out;
  if (delay_ms > 0) {
    g_usleep(static_cast<gulong>(delay_ms) * 1000u);
  }
  GdkDisplay* display = gdk_display_get_default();
  if (display == nullptr) {
    out.error = "No display";
    return out;
  }
  GdkScreen* screen = gdk_display_get_default_screen(display);
  GdkWindow* root = gdk_screen_get_root_window(screen);
  const int sw = gdk_window_get_width(root);
  const int sh = gdk_window_get_height(root);
  int x = 0;
  int y = 0;
  int w = sw;
  int h = sh;
  GdkWindow* src = root;
  if (kind == ScreenshotKind::ActiveWindow) {
    src = focused_window();
    w = gdk_window_get_width(src);
    h = gdk_window_get_height(src);
  } else if (kind == ScreenshotKind::Region) {
    x = std::max(0, region.x);
    y = std::max(0, region.y);
    w = std::min(region.w, sw - x);
    h = std::min(region.h, sh - y);
  }
  if (w < 1 || h < 1) {
    out.error = "Nothing to capture";
    return out;
  }
  if (w > kHardMaxSide || h > kHardMaxSide) {
    out.error = "Image is larger than 16384 on a side";
    return out;
  }
  GdkPixbuf* pixbuf = gdk_pixbuf_get_from_window(src, x, y, w, h);
  copy_pixbuf(pixbuf, out);
  if (pixbuf != nullptr) {
    g_object_unref(pixbuf);
  }
  out.layer_name = "Screenshot";
  return out;
}

}  // namespace lundukepaint
