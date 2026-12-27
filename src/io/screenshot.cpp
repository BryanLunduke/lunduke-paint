// SPDX-License-Identifier: GPL-3.0-or-later

#include "io/screenshot.hpp"

#include <gdk/gdk.h>
#include <gdk/gdkkeysyms.h>
#include <gdk/gdkx.h>
#include <glib.h>
#include <gtk/gtk.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>

#include <algorithm>
#include <cmath>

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

Window toplevel_frame(Display* dpy, Window win, Window root) {
  Window current = win;
  for (int i = 0; i < 32; ++i) {
    Window parent = 0;
    Window* children = nullptr;
    unsigned n = 0;
    if (!XQueryTree(dpy, current, &root, &parent, &children, &n)) {
      break;
    }
    if (children != nullptr) {
      XFree(children);
    }
    if (parent == 0 || parent == root) {
      return current;
    }
    current = parent;
  }
  return win;
}

// Always returns a caller-owned reference (g_object_unref when done), or nullptr.
GdkWindow* focused_window() {
  GdkDisplay* display = gdk_display_get_default();
  if (display == nullptr || !GDK_IS_X11_DISPLAY(display)) {
    return nullptr;
  }
  Display* dpy = gdk_x11_display_get_xdisplay(display);
  GdkScreen* screen = gdk_display_get_default_screen(display);
  GdkWindow* root = gdk_screen_get_root_window(screen);
  const Window xroot = gdk_x11_window_get_xid(root);
  Window active = 0;

  gdk_x11_display_error_trap_push(display);
  Atom net_active = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", True);
  if (net_active != None) {
    Atom type = None;
    int format = 0;
    unsigned long nitems = 0;
    unsigned long bytes = 0;
    unsigned char* data = nullptr;
    if (XGetWindowProperty(dpy, xroot, net_active, 0, 1, False, XA_WINDOW, &type, &format, &nitems,
                           &bytes, &data) == Success &&
        data != nullptr) {
      if (nitems == 1) {
        active = *reinterpret_cast<Window*>(data);
      }
      XFree(data);
    }
  }
  if (active == 0) {
    Window focus = 0;
    int revert = 0;
    XGetInputFocus(dpy, &focus, &revert);
    if (focus != None && focus != PointerRoot) {
      active = focus;
    }
  }
  GdkWindow* result = nullptr;
  if (active == 0) {
    result = static_cast<GdkWindow*>(g_object_ref(root));
  } else {
    active = toplevel_frame(dpy, active, xroot);
    GdkWindow* found = gdk_x11_window_lookup_for_display(display, active);
    if (found != nullptr) {
      result = static_cast<GdkWindow*>(g_object_ref(found));
    } else {
      result = gdk_x11_window_foreign_new_for_display(display, active);
    }
  }
  gdk_x11_display_error_trap_pop_ignored(display);
  return result;
}

GdkPixbuf* safe_capture_window(GdkDisplay* display, GdkWindow* win, int x, int y, int w, int h) {
  const bool x11 = display != nullptr && GDK_IS_X11_DISPLAY(display);
  if (x11) {
    gdk_x11_display_error_trap_push(display);
  }
  GdkPixbuf* pixbuf = gdk_pixbuf_get_from_window(win, x, y, w, h);
  if (x11) {
    if (gdk_x11_display_error_trap_pop(display) != 0 && pixbuf != nullptr) {
      g_object_unref(pixbuf);
      pixbuf = nullptr;
    }
  }
  return pixbuf;
}

}  // namespace

LoadedImage capture_screenshot(ScreenshotKind kind, int delay_ms, Rect region) {
  LoadedImage out;
  (void)delay_ms;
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
  GdkWindow* owned_src = nullptr;
  GdkWindow* src = root;
  if (kind == ScreenshotKind::ActiveWindow) {
    owned_src = focused_window();
    src = owned_src != nullptr ? owned_src : root;
    const bool x11 = GDK_IS_X11_DISPLAY(display);
    if (x11) {
      gdk_x11_display_error_trap_push(display);
    }
    int src_x = 0;
    int src_y = 0;
    gdk_window_get_origin(src, &src_x, &src_y);
    w = gdk_window_get_width(src);
    h = gdk_window_get_height(src);
    (void)src_x;
    (void)src_y;
    if (x11 && gdk_x11_display_error_trap_pop(display) != 0) {
      w = 0;
      h = 0;
    }
  } else if (kind == ScreenshotKind::Region) {
    x = std::max(0, region.x);
    y = std::max(0, region.y);
    w = std::min(region.w, sw - x);
    h = std::min(region.h, sh - y);
  }
  if (w < 1 || h < 1) {
    if (owned_src != nullptr) {
      g_object_unref(owned_src);
    }
    out.error = "Nothing to capture";
    return out;
  }
  if (w > kHardMaxSide || h > kHardMaxSide) {
    if (owned_src != nullptr) {
      g_object_unref(owned_src);
    }
    out.error = "Image is larger than 16384 on a side";
    return out;
  }
  GdkPixbuf* pixbuf = safe_capture_window(display, kind == ScreenshotKind::ActiveWindow ? src : root,
                                          kind == ScreenshotKind::ActiveWindow ? 0 : x,
                                          kind == ScreenshotKind::ActiveWindow ? 0 : y, w, h);
  if (owned_src != nullptr) {
    g_object_unref(owned_src);
  }
  copy_pixbuf(pixbuf, out);
  if (pixbuf != nullptr) {
    g_object_unref(pixbuf);
  }
  out.layer_name = "Screenshot";
  return out;
}

bool select_screen_region(Rect& out) {
  out = {};
  GdkDisplay* display = gdk_display_get_default();
  if (display == nullptr) {
    return false;
  }
  GdkScreen* screen = gdk_display_get_default_screen(display);
  GdkWindow* root = gdk_screen_get_root_window(screen);
  const int sw = gdk_window_get_width(root);
  const int sh = gdk_window_get_height(root);
  if (sw < 1 || sh < 1) {
    return false;
  }

  // Capture a frozen snapshot of the desktop before mapping the fullscreen
  // popup so region selection works identically with or without a compositor.
  cairo_surface_t* bg_surf = nullptr;
  GdkPixbuf* bg = safe_capture_window(display, root, 0, 0, sw, sh);
  if (bg != nullptr) {
    bg_surf = gdk_cairo_surface_create_from_pixbuf(bg, 1, nullptr);
    g_object_unref(bg);
  }

  GtkWidget* win = gtk_window_new(GTK_WINDOW_POPUP);
  gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
  gtk_window_set_skip_taskbar_hint(GTK_WINDOW(win), TRUE);
  gtk_widget_set_app_paintable(win, TRUE);
  gtk_window_move(GTK_WINDOW(win), 0, 0);
  gtk_window_resize(GTK_WINDOW(win), sw, sh);
  gtk_widget_add_events(win, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
                                 GDK_POINTER_MOTION_MASK | GDK_KEY_PRESS_MASK);
  gtk_widget_set_can_focus(win, TRUE);

  struct State {
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
    bool dragging = false;
    bool done = false;
    bool ok = false;
    GtkWidget* win = nullptr;
    cairo_surface_t* bg_surf = nullptr;
  } state;
  state.win = win;
  state.bg_surf = bg_surf;

  g_signal_connect(win, "draw", G_CALLBACK(+[](GtkWidget* widget, cairo_t* cr, gpointer data) -> gboolean {
                     auto* st = static_cast<State*>(data);
                     if (st->bg_surf != nullptr) {
                       cairo_set_source_surface(cr, st->bg_surf, 0, 0);
                       cairo_paint(cr);
                     }
                     cairo_set_source_rgba(cr, 0, 0, 0, 0.35);
                     cairo_paint(cr);
                     if (st->dragging) {
                       const int x = std::min(st->x0, st->x1);
                       const int y = std::min(st->y0, st->y1);
                       const int w = std::abs(st->x1 - st->x0);
                       const int h = std::abs(st->y1 - st->y0);
                       if (st->bg_surf != nullptr && w > 0 && h > 0) {
                         cairo_save(cr);
                         cairo_rectangle(cr, x, y, w, h);
                         cairo_clip(cr);
                         cairo_set_source_surface(cr, st->bg_surf, 0, 0);
                         cairo_paint(cr);
                         cairo_restore(cr);
                       }
                       cairo_set_source_rgba(cr, 0, 0, 0, 0.85);
                       cairo_set_line_width(cr, 3.0);
                       cairo_rectangle(cr, x + 0.5, y + 0.5, w, h);
                       cairo_stroke(cr);
                       cairo_set_source_rgba(cr, 1, 1, 1, 0.95);
                       cairo_set_line_width(cr, 1.0);
                       cairo_rectangle(cr, x + 0.5, y + 0.5, w, h);
                       cairo_stroke(cr);
                     }
                     (void)widget;
                     return FALSE;
                   }),
                   &state);
  g_signal_connect(win, "button-press-event",
                   G_CALLBACK(+[](GtkWidget*, GdkEventButton* event, gpointer data) -> gboolean {
                     auto* st = static_cast<State*>(data);
                     if (event->button != 1) {
                       st->done = true;
                       st->ok = false;
                       gtk_main_quit();
                       return TRUE;
                     }
                     st->dragging = true;
                     st->x0 = st->x1 = static_cast<int>(event->x_root);
                     st->y0 = st->y1 = static_cast<int>(event->y_root);
                     return TRUE;
                   }),
                   &state);
  g_signal_connect(win, "motion-notify-event",
                   G_CALLBACK(+[](GtkWidget* widget, GdkEventMotion* event, gpointer data) -> gboolean {
                     auto* st = static_cast<State*>(data);
                     if (!st->dragging) {
                       return TRUE;
                     }
                     st->x1 = static_cast<int>(event->x_root);
                     st->y1 = static_cast<int>(event->y_root);
                     gtk_widget_queue_draw(widget);
                     return TRUE;
                   }),
                   &state);
  g_signal_connect(win, "button-release-event",
                   G_CALLBACK(+[](GtkWidget*, GdkEventButton* event, gpointer data) -> gboolean {
                     auto* st = static_cast<State*>(data);
                     if (event->button != 1 || !st->dragging) {
                       return TRUE;
                     }
                     st->x1 = static_cast<int>(event->x_root);
                     st->y1 = static_cast<int>(event->y_root);
                     st->dragging = false;
                     st->done = true;
                     st->ok = std::abs(st->x1 - st->x0) >= 1 && std::abs(st->y1 - st->y0) >= 1;
                     gtk_main_quit();
                     return TRUE;
                   }),
                   &state);
  g_signal_connect(win, "key-press-event",
                   G_CALLBACK(+[](GtkWidget*, GdkEventKey* event, gpointer data) -> gboolean {
                     auto* st = static_cast<State*>(data);
                     if (event->keyval == GDK_KEY_Escape) {
                       st->done = true;
                       st->ok = false;
                       gtk_main_quit();
                     }
                     return TRUE;
                   }),
                   &state);

  gtk_widget_show_all(win);
  gtk_window_present(GTK_WINDOW(win));
  gtk_widget_grab_focus(win);
  GdkSeat* seat = gdk_display_get_default_seat(display);
  gdk_seat_grab(seat, gtk_widget_get_window(win), GDK_SEAT_CAPABILITY_ALL, TRUE, nullptr, nullptr,
                nullptr, nullptr);
  gtk_main();
  gdk_seat_ungrab(seat);
  gtk_widget_destroy(win);
  if (bg_surf != nullptr) {
    cairo_surface_destroy(bg_surf);
  }
  if (!state.ok) {
    return false;
  }
  out.x = std::min(state.x0, state.x1);
  out.y = std::min(state.y0, state.y1);
  out.w = std::abs(state.x1 - state.x0);
  out.h = std::abs(state.y1 - state.y0);
  return out.w > 0 && out.h > 0;
}

}  // namespace lundukepaint
