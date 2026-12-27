// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_UI_COLORS_PANEL_HPP
#define LUNDUKEPAINT_UI_COLORS_PANEL_HPP

#include "raster/types.hpp"

#include <functional>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/comboboxtext.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/grid.h>
#include <gtkmm/label.h>
#include <gtkmm/scrolledwindow.h>
#include <vector>

namespace lundukepaint {

// Column-of-shades palette (light→dark per hue) + Custom row with "+".
// Left sets the foreground. Right, middle, and Shift+left set the background
// and never overwrite the cell. Double-click edits that swatch.
class ColorsPanel : public Gtk::Box {
public:
  ColorsPanel();

  void set_colors(Color fg, Color bg);

  std::function<void(Color color, bool background)> on_swatch;
  std::function<void()> on_load_palette;
  std::function<void()> on_save_palette;
  std::function<void()> on_extract_palette;

  // Exact match in the active palette, or -1.
  int swatch_index(Color color) const;
  static int default_swatch_index(Color color);

  void set_palette(const std::vector<Color>& colors);
  void restore_default_palette();
  const std::vector<Color>& palette() const { return palette_; }

private:
  enum class SlotKind { Palette, Custom, Add };

  void build_palette_grid();
  void rebuild_custom_row();
  Gtk::DrawingArea* make_swatch(SlotKind kind, int index, const char* tip);
  void queue_all_draws();
  bool on_swatch_draw(Gtk::DrawingArea* area, const Cairo::RefPtr<Cairo::Context>& cr,
                      SlotKind kind, int index);
  bool on_swatch_press(GdkEventButton* event, SlotKind kind, int index);
  void add_custom_color();
  void edit_slot(SlotKind kind, int index);
  Color slot_color(SlotKind kind, int index) const;
  bool color_matches_fg(Color c) const;

  Gtk::ScrolledWindow palette_scroll_;
  Gtk::Grid palette_grid_;
  Gtk::Label custom_label_;
  Gtk::Box custom_row_;
  Gtk::Label hint_;
  Gtk::ComboBoxText preset_;
  Gtk::Box palette_actions_;
  Gtk::Button load_btn_{"Load"};
  Gtk::Button save_btn_{"Save"};
  Gtk::Button extract_btn_{"Extract"};

  Color fg_ = Color::black();
  Color bg_ = Color::white();
  std::vector<Color> palette_;
  std::vector<Color> custom_;
  std::vector<Gtk::DrawingArea*> palette_areas_;
  std::vector<Gtk::DrawingArea*> custom_areas_;
  Gtk::DrawingArea* add_area_ = nullptr;
  bool updating_preset_ = false;
  bool applying_preset_ = false;

  static constexpr int kCols = 9;
  static constexpr int kRows = 5;
  static constexpr int kSwatchW = 20;
  static constexpr int kSwatchH = 24;
  static constexpr int kMaxCustom = 12;
};

}  // namespace lundukepaint

#endif
