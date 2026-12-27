// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_UI_CANVAS_VIEW_HPP
#define LUNDUKEPAINT_UI_CANVAS_VIEW_HPP

#include "raster/brush_tip.hpp"
#include "raster/types.hpp"
#include "tools/tool.hpp"

#include <cairomm/path.h>
#include <cairomm/pattern.h>
#include <cairomm/surface.h>
#include <glibmm/refptr.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/layout.h>
#include <gtkmm/scrolledwindow.h>
#include <sigc++/connection.h>
#include <sigc++/signal.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace lundukepaint {

class Document;
class Layer;
class Tool;

class CanvasView : public Gtk::ScrolledWindow {
public:
  CanvasView();
  ~CanvasView() override;

  void set_document(Document* document);
  void set_tool(Tool* tool);
  void set_space_down(bool down);
  // "crosshair" for draw and select, "text" for the text tool, "hand" for the
  // hand tool and while Space is held, "default" when no tool is set.
  const char* canvas_cursor_name() const { return cursor_name_; }

  void reset_blank();
  void invalidate_rect(Rect rect);
  void invalidate_all();
  void refresh_size();
  // Re-center the document in the viewport after the pane size changes
  // (e.g. right dock shown/hidden).
  void recenter_in_viewport();

  // Give the drawing area keyboard focus so the single-letter tool shortcuts
  // reach MainWindow::on_key_press instead of the Size entry.
  void focus_canvas();

  // Startup greeting overlay (see ui/intro_howdy.hpp). Transient only: it never
  // touches the document, the layers or the dirty flag. After the 1s stroke
  // finishes the ink stays visible (still not dirty) until skip-during-play,
  // paint-over, or a new document.
  void start_intro();
  void cancel_intro();
  void skip_intro();
  bool intro_active() const { return intro_active_; }
  bool intro_visible() const { return intro_active_ || intro_held_; }

  double zoom() const { return zoom_; }
  void set_zoom(double zoom);
  void zoom_in();
  void zoom_out();
  void zoom_in_at(double widget_x, double widget_y);
  void zoom_out_at(double widget_x, double widget_y);
  void zoom_to(double zoom, double widget_x, double widget_y, bool snap = true);
  void zoom_fit();

  bool grid_visible() const { return grid_visible_; }
  void set_grid_visible(bool visible);
  // View-only CRT overlay. Does not touch the composite cache.
  bool scanlines() const { return scanlines_; }
  void set_scanlines(bool enabled);
  bool fatbits() const { return fatbits_; }
  // True when the cached FatBits loupe image matches the current document state.
  bool fatbits_cache_valid() const { return fatbits_cache_valid_; }
  void set_fatbits(bool enabled);
  void set_checker_colors(Color light, Color dark);
  void set_grid_threshold(int percent);

  int canvas_width() const;
  int canvas_height() const;

  Color sample_pixel(int canvas_x, int canvas_y) const;

  void widget_to_canvas(double widget_x, double widget_y, double& canvas_x, double& canvas_y) const;
  bool canvas_to_screen(int canvas_x, int canvas_y, int& screen_x, int& screen_y) const;
  bool last_pointer(int& canvas_x, int& canvas_y) const;
  void viewport_center_canvas(int& canvas_x, int& canvas_y) const;
  void apply_zoom(double zoom);

  sigc::signal<void, double, double>& signal_pointer_moved() {
    return signal_pointer_moved_;
  }
  sigc::signal<void>& signal_pointer_left() { return signal_pointer_left_; }
  sigc::signal<void>& signal_view_changed() { return signal_view_changed_; }
  sigc::signal<void, bool>& signal_fatbits_changed() { return signal_fatbits_changed_; }

protected:
  void on_size_allocate(Gtk::Allocation& allocation) override;

private:
  bool on_area_draw(const Cairo::RefPtr<Cairo::Context>& cr);
  bool on_area_motion(GdkEventMotion* event);
  bool on_area_leave(GdkEventCrossing* event);
  bool on_area_button_press(GdkEventButton* event);
  bool on_area_button_release(GdkEventButton* event);
  bool on_area_scroll(GdkEventScroll* event);

  void update_area_size();
  void update_cursor();
  unsigned modifiers_from_state(guint state) const;
  CanvasEvent make_event(double widget_x, double widget_y, unsigned button, guint state) const;
  void begin_pan(double root_x, double root_y);
  void update_pan(double root_x, double root_y);
  void rebuild_checker();
  void rebuild_ants();
  double snapped_zoom(double zoom) const;
  void visible_center(double& x, double& y) const;
  int margin() const { return 24; }
  int content_pixel_width() const;
  int content_pixel_height() const;
  int origin_x() const;
  int origin_y() const;
  Color display_pixel(Color color, int x, int y) const;
  void draw_pixel_grid(const Cairo::RefPtr<Cairo::Context>& cr, int ox, int oy, int vis_x0,
                       int vis_y0, int vis_x1, int vis_y1);
  void draw_marching_ants(const Cairo::RefPtr<Cairo::Context>& cr, int ox, int oy);
  void ensure_ants_timer();
  void invalidate_ants();
  void note_composite_dirty(Rect rect);
  void drop_composite_cache();
  void queue_canvas_area(Rect rect);
  Rect viewport_canvas_rect(int clip_x0, int clip_y0, int clip_x1, int clip_y1) const;
  // True when straight-RGBA cache pixels were rewritten. Marching-ant ticks
  // do not call this with a dirty rect; they only repaint the ants on top.
  bool ensure_composite(Rect view, int out_w, int out_h, bool downscale, const Layer* tool_override,
                        int tool_index);
  // Copies the straight cache into the cairo surface and premultiplies there.
  // Skipped when neither the cache nor the floating selection has changed.
  void refresh_display_surface(int out_w, int out_h, Rect view, bool downscale);
  std::uint64_t float_display_key() const;
  void paint_scaled_float(std::uint8_t* dest, int dest_stride, Rect view, int out_w, int out_h);
  void draw_intro(const Cairo::RefPtr<Cairo::Context>& cr);
  void draw_scanlines(const Cairo::RefPtr<Cairo::Context>& cr, int ox, int oy, int canvas_w,
                      int canvas_h);
  void draw_canvas_edge(const Cairo::RefPtr<Cairo::Context>& cr, int ox, int oy, int dw, int dh);
  void draw_fatbits(const Cairo::RefPtr<Cairo::Context>& cr);
  bool fatbits_hit(double widget_x, double widget_y) const;
  bool fatbits_close_hit(double widget_x, double widget_y) const;
  void draw_pointer_outline(const Cairo::RefPtr<Cairo::Context>& cr, int ox, int oy);
  void queue_pointer_outline(double cx, double cy);
  void autoscroll_while_drawing(double area_x, double area_y, guint state);
  bool on_autoscroll_tick();
  bool on_intro_tick();

  Gtk::Layout layout_;
  Gtk::DrawingArea area_;
  Document* document_{nullptr};
  Tool* tool_{nullptr};
  const char* cursor_name_{"default"};
  double zoom_{1.0};
  bool grid_visible_{true};
  bool scanlines_{false};
  bool fatbits_{true};
  int fatbits_x_{0};
  int fatbits_y_{0};
  int fatbits_w_{0};
  int fatbits_h_{0};
  Cairo::RefPtr<Cairo::SurfacePattern> scanline_pattern_;
  int autoscroll_dx_{0};
  int autoscroll_dy_{0};
  guint autoscroll_state_{0};
  sigc::connection autoscroll_timer_;
  Color checker_light_{209, 209, 209, 255};
  Color checker_dark_{158, 158, 158, 255};
  int grid_threshold_{600};
  int ants_phase_{0};
  sigc::connection ants_timer_;
  std::unique_ptr<Cairo::Path> ants_path_;
  std::vector<Rect> ants_halos_;
  unsigned ants_generation_{0};
  int area_move_x_{0};
  int area_move_y_{0};
  Cairo::RefPtr<Cairo::ImageSurface> blit_surface_;
  int blit_w_{0};
  int blit_h_{0};
  std::uint64_t blit_serial_{0};
  std::uint64_t blit_float_key_{0};
  // Straight composite of the floating selection's origin rect with the
  // source layer omitted. Reused across ant ticks while that hole is unchanged.
  std::vector<std::uint8_t> hole_cache_;
  Rect hole_cache_origin_{};
  int hole_cache_skip_{-2};
  std::uint64_t hole_cache_fp_{0};
  bool hole_cache_valid_{false};
  // Straight RGBA of the visible canvas region. Zoomed-out views store one
  // sample per screen pixel. Ant ticks do not dirty this cache. The cairo
  // surface below is the premultiplied copy, rebuilt only when this serial
  // or the floating selection changes — not on every expose.
  std::vector<std::uint8_t> composite_cache_;
  std::uint64_t composite_serial_{0};
  Rect composite_view_{};
  int composite_out_w_{0};
  int composite_out_h_{0};
  double composite_zoom_{1.0};
  bool composite_downscale_{false};
  bool composite_tool_{false};
  int composite_tool_index_{-2};
  bool composite_valid_{false};
  bool composite_dirty_all_{true};
  Rect composite_dirty_{};
  Cairo::RefPtr<Cairo::SurfacePattern> checker_pattern_;
  bool space_down_{false};
  bool panning_{false};
  double pan_start_x_{0};
  double pan_start_y_{0};
  double pan_hadj_{0};
  double pan_vadj_{0};
  bool updating_size_{false};
  bool intro_active_{false};
  bool intro_held_{false};
  gint64 intro_start_us_{0};
  sigc::connection intro_timer_;

  sigc::signal<void, double, double> signal_pointer_moved_;
  sigc::signal<void> signal_pointer_left_;
  sigc::signal<void> signal_view_changed_;
  sigc::signal<void, bool> signal_fatbits_changed_;
  Cairo::RefPtr<Cairo::ImageSurface> fatbits_surface_;
  int fatbits_cache_cx_{0};
  int fatbits_cache_cy_{0};
  std::uint64_t fatbits_cache_serial_{0};
  bool fatbits_cache_valid_{false};
  bool has_pointer_{false};
  double last_cx_{0};
  double last_cy_{0};
};

}  // namespace lundukepaint

#endif
