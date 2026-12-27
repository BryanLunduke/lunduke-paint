// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/colors_panel.hpp"

#include "raster/palette.hpp"
#include "ui/palette_click.hpp"

#include <gtkmm/colorchooserdialog.h>
#include <gtkmm/widget.h>
#include <gtkmm/window.h>

#include <cmath>

namespace lundukepaint {
namespace {

Color rgb(int r, int g, int b) {
  return {static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g),
          static_cast<std::uint8_t>(b), 255};
}

// 9 hue columns × 5 shades (light → dark). Matches the reference vibe.
const Color kShadePalette[45] = {
    // Blue
    rgb(180, 220, 255), rgb(100, 170, 245), rgb(40, 110, 220), rgb(20, 60, 180), rgb(10, 30, 110),
    // Green
    rgb(190, 240, 190), rgb(110, 200, 110), rgb(40, 160, 60), rgb(20, 110, 40), rgb(10, 60, 25),
    // Yellow
    rgb(255, 250, 180), rgb(255, 235, 90), rgb(240, 200, 30), rgb(200, 150, 20), rgb(140, 100, 10),
    // Orange
    rgb(255, 220, 180), rgb(255, 170, 90), rgb(240, 120, 30), rgb(200, 80, 15), rgb(130, 45, 10),
    // Red / crimson
    rgb(255, 190, 195), rgb(255, 110, 120), rgb(220, 40, 50), rgb(160, 20, 35), rgb(100, 10, 25),
    // Purple / lavender
    rgb(230, 210, 255), rgb(180, 140, 230), rgb(130, 70, 200), rgb(90, 40, 150), rgb(50, 20, 90),
    // Brown / tan
    rgb(240, 220, 190), rgb(210, 170, 120), rgb(160, 110, 60), rgb(110, 70, 35), rgb(60, 35, 18),
    // Light greys (white → mid)
    rgb(255, 255, 255), rgb(235, 235, 235), rgb(210, 210, 210), rgb(185, 185, 185), rgb(160, 160, 160),
    // Dark greys → black
    rgb(130, 130, 130), rgb(95, 95, 95), rgb(60, 60, 60), rgb(30, 30, 30), rgb(0, 0, 0),
};

void path_rounded_rect(const Cairo::RefPtr<Cairo::Context>& cr, double x, double y, double w,
                       double h, double radius) {
  const double r = std::min(radius, std::min(w, h) / 2.0);
  cr->begin_new_sub_path();
  cr->arc(x + w - r, y + r, r, -M_PI / 2.0, 0.0);
  cr->arc(x + w - r, y + h - r, r, 0.0, M_PI / 2.0);
  cr->arc(x + r, y + h - r, r, M_PI / 2.0, M_PI);
  cr->arc(x + r, y + r, r, M_PI, 3.0 * M_PI / 2.0);
  cr->close_path();
}

double luminance(Color c) {
  return (0.299 * c.r + 0.587 * c.g + 0.114 * c.b) / 255.0;
}

void draw_checker(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
  const int cell = std::max(4, std::min(w, h) / 3);
  for (int y = 0; y < h; y += cell) {
    for (int x = 0; x < w; x += cell) {
      const bool dark = ((x / cell) + (y / cell)) % 2 == 0;
      if (dark) {
        cr->set_source_rgb(0.72, 0.72, 0.72);
      } else {
        cr->set_source_rgb(0.92, 0.92, 0.92);
      }
      cr->rectangle(x, y, cell, cell);
      cr->fill();
    }
  }
}

void draw_checkmark(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h, bool light_on_dark) {
  if (light_on_dark) {
    cr->set_source_rgb(1.0, 1.0, 1.0);
  } else {
    cr->set_source_rgb(0.05, 0.05, 0.05);
  }
  cr->set_line_width(std::max(1.5, std::min(w, h) / 8.0));
  cr->set_line_cap(Cairo::LINE_CAP_ROUND);
  cr->set_line_join(Cairo::LINE_JOIN_ROUND);
  const double x0 = w * 0.22;
  const double y0 = h * 0.52;
  const double x1 = w * 0.42;
  const double y1 = h * 0.72;
  const double x2 = w * 0.78;
  const double y2 = h * 0.28;
  cr->move_to(x0, y0);
  cr->line_to(x1, y1);
  cr->line_to(x2, y2);
  cr->stroke();
}

}  // namespace

ColorsPanel::ColorsPanel()
    : Gtk::Box(Gtk::ORIENTATION_VERTICAL, 4), custom_row_(Gtk::ORIENTATION_HORIZONTAL, 3) {
  set_border_width(4);

  palette_grid_.set_row_spacing(2);
  palette_grid_.set_column_spacing(2);
  palette_grid_.set_column_homogeneous(true);
  palette_grid_.set_row_homogeneous(true);

  custom_label_.set_text("Custom");
  custom_label_.set_xalign(0.0f);
  custom_label_.get_style_context()->add_class("dim-label");

  hint_.set_text("Left: foreground. Other: background.");
  hint_.set_tooltip_text(
      "Left: foreground. Right, middle, or Shift+left: background. Double-click a swatch to edit it.");
  hint_.set_xalign(0.0f);
  hint_.set_line_wrap(false);
  hint_.set_ellipsize(Pango::ELLIPSIZE_END);
  hint_.get_style_context()->add_class("dim-label");

  preset_.append("LCOS default");
  for (int i = 0; i < retro_palette_count(); ++i) {
    preset_.append(retro_palette_at(i).name);
  }
  preset_.set_active(0);
  preset_.set_tooltip_text("Classic palette presets");
  preset_.signal_changed().connect([this]() {
    if (updating_preset_) {
      return;
    }
    const int row = preset_.get_active_row_number();
    if (row < 0) {
      return;
    }
    if (row == 0) {
      restore_default_palette();
      return;
    }
    const RetroPalette& pal = retro_palette_at(row - 1);
    std::vector<Color> colors(pal.colors, pal.colors + pal.count);
    applying_preset_ = true;
    set_palette(colors);
    applying_preset_ = false;
  });
  load_btn_.set_tooltip_text("Load a GIMP .gpl or JASC .pal palette");
  save_btn_.set_tooltip_text("Save the current palette as .gpl or .pal");
  extract_btn_.set_tooltip_text("Extract a palette from the active image");
  load_btn_.signal_clicked().connect([this]() {
    if (on_load_palette) {
      on_load_palette();
    }
  });
  save_btn_.signal_clicked().connect([this]() {
    if (on_save_palette) {
      on_save_palette();
    }
  });
  extract_btn_.signal_clicked().connect([this]() {
    if (on_extract_palette) {
      on_extract_palette();
    }
  });
  palette_actions_.pack_start(load_btn_, Gtk::PACK_SHRINK);
  palette_actions_.pack_start(save_btn_, Gtk::PACK_SHRINK);
  palette_actions_.pack_start(extract_btn_, Gtk::PACK_SHRINK);
  pack_start(preset_, Gtk::PACK_SHRINK);
  pack_start(palette_actions_, Gtk::PACK_SHRINK);
  palette_scroll_.set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  palette_scroll_.set_min_content_height(72);
  palette_scroll_.set_max_content_height(140);
  palette_scroll_.add(palette_grid_);
  pack_start(palette_scroll_, Gtk::PACK_SHRINK);
  pack_start(custom_label_, Gtk::PACK_SHRINK);
  pack_start(custom_row_, Gtk::PACK_SHRINK);
  pack_start(hint_, Gtk::PACK_SHRINK);

  palette_.assign(kShadePalette, kShadePalette + kCols * kRows);
  // Seed Custom with transparent so alpha remains reachable.
  custom_.push_back(Color::transparent());

  build_palette_grid();
  rebuild_custom_row();
}

int ColorsPanel::default_swatch_index(Color color) {
  if (color.a != 255) {
    return -1;
  }
  for (int i = 0; i < kCols * kRows; ++i) {
    if (kShadePalette[i].r == color.r && kShadePalette[i].g == color.g && kShadePalette[i].b == color.b) {
      return i;
    }
  }
  return -1;
}

int ColorsPanel::swatch_index(Color color) const {
  if (color.a != 255) {
    return -1;
  }
  for (int i = 0; i < static_cast<int>(palette_.size()); ++i) {
    if (palette_[static_cast<std::size_t>(i)].r == color.r &&
        palette_[static_cast<std::size_t>(i)].g == color.g &&
        palette_[static_cast<std::size_t>(i)].b == color.b) {
      return i;
    }
  }
  return -1;
}

void ColorsPanel::set_palette(const std::vector<Color>& colors) {
  palette_ = colors;
  if (palette_.empty()) {
    restore_default_palette();
    return;
  }
  if (!applying_preset_) {
    updating_preset_ = true;
    preset_.set_active(-1);
    updating_preset_ = false;
  }
  build_palette_grid();
}

void ColorsPanel::restore_default_palette() {
  palette_.assign(kShadePalette, kShadePalette + kCols * kRows);
  updating_preset_ = true;
  preset_.set_active(0);
  updating_preset_ = false;
  build_palette_grid();
}

void ColorsPanel::set_colors(Color fg, Color bg) {
  fg_ = fg;
  bg_ = bg;
  queue_all_draws();
}

void ColorsPanel::build_palette_grid() {
  const std::vector<Gtk::Widget*> kids = palette_grid_.get_children();
  for (Gtk::Widget* child : kids) {
    palette_grid_.remove(*child);
  }
  palette_areas_.clear();
  const int count = std::max(1, static_cast<int>(palette_.size()));
  const int cols = count <= 45 ? std::min(kCols, count) : 16;
  for (int i = 0; i < count; ++i) {
    auto* area = make_swatch(SlotKind::Palette, i, "Palette color");
    palette_grid_.attach(*area, i % cols, i / cols, 1, 1);
    palette_areas_.push_back(area);
  }
  palette_grid_.show_all();
  palette_scroll_.show_all();
}

void ColorsPanel::rebuild_custom_row() {
  const std::vector<Gtk::Widget*> kids = custom_row_.get_children();
  for (Gtk::Widget* child : kids) {
    custom_row_.remove(*child);
    delete child;
  }
  custom_areas_.clear();
  add_area_ = nullptr;

  add_area_ = make_swatch(SlotKind::Add, 0, "Add custom color");
  custom_row_.pack_start(*add_area_, Gtk::PACK_SHRINK);

  for (int i = 0; i < static_cast<int>(custom_.size()); ++i) {
    const char* tip = custom_[static_cast<std::size_t>(i)].a == 0 ? "Transparent" : "Custom color";
    auto* area = make_swatch(SlotKind::Custom, i, tip);
    custom_row_.pack_start(*area, Gtk::PACK_SHRINK);
    custom_areas_.push_back(area);
  }
  custom_row_.show_all();
}

Gtk::DrawingArea* ColorsPanel::make_swatch(SlotKind kind, int index, const char* tip) {
  auto* area = Gtk::manage(new Gtk::DrawingArea());
  area->set_size_request(kSwatchW, kSwatchH);
  area->set_tooltip_text(tip);
  area->add_events(Gdk::BUTTON_PRESS_MASK);
  area->signal_draw().connect(
      [this, area, kind, index](const Cairo::RefPtr<Cairo::Context>& cr) {
        return on_swatch_draw(area, cr, kind, index);
      });
  area->signal_button_press_event().connect(
      [this, kind, index](GdkEventButton* event) { return on_swatch_press(event, kind, index); });
  return area;
}

void ColorsPanel::queue_all_draws() {
  for (auto* a : palette_areas_) {
    if (a) {
      a->queue_draw();
    }
  }
  for (auto* a : custom_areas_) {
    if (a) {
      a->queue_draw();
    }
  }
  if (add_area_) {
    add_area_->queue_draw();
  }
}

Color ColorsPanel::slot_color(SlotKind kind, int index) const {
  if (kind == SlotKind::Palette && index >= 0 && index < static_cast<int>(palette_.size())) {
    return palette_[static_cast<std::size_t>(index)];
  }
  if (kind == SlotKind::Custom && index >= 0 && index < static_cast<int>(custom_.size())) {
    return custom_[static_cast<std::size_t>(index)];
  }
  return Color::transparent();
}

bool ColorsPanel::color_matches_fg(Color c) const {
  return c == fg_;
}

bool ColorsPanel::on_swatch_draw(Gtk::DrawingArea* area, const Cairo::RefPtr<Cairo::Context>& cr,
                                 SlotKind kind, int index) {
  const int w = area->get_allocated_width();
  const int h = area->get_allocated_height();
  const double radius = 4.0;

  if (kind == SlotKind::Add) {
    path_rounded_rect(cr, 0.5, 0.5, w - 1.0, h - 1.0, radius);
    cr->set_source_rgb(1.0, 1.0, 1.0);
    cr->fill_preserve();
    cr->set_source_rgb(0.35, 0.35, 0.35);
    cr->set_line_width(1.0);
    cr->stroke();
    cr->set_source_rgb(0.15, 0.15, 0.15);
    cr->set_line_width(2.0);
    cr->set_line_cap(Cairo::LINE_CAP_ROUND);
    const double cx = w / 2.0;
    const double cy = h / 2.0;
    const double arm = std::min(w, h) * 0.28;
    cr->move_to(cx - arm, cy);
    cr->line_to(cx + arm, cy);
    cr->move_to(cx, cy - arm);
    cr->line_to(cx, cy + arm);
    cr->stroke();
    return true;
  }

  const Color color = slot_color(kind, index);

  // Clip to rounded rect then fill.
  path_rounded_rect(cr, 0.5, 0.5, w - 1.0, h - 1.0, radius);
  cr->clip();

  if (color.a == 0) {
    draw_checker(cr, w, h);
  } else if (color.a < 255) {
    draw_checker(cr, w, h);
    cr->set_source_rgba(color.r / 255.0, color.g / 255.0, color.b / 255.0, color.a / 255.0);
    cr->paint();
  } else {
    cr->set_source_rgb(color.r / 255.0, color.g / 255.0, color.b / 255.0);
    cr->paint();
  }

  cr->reset_clip();
  path_rounded_rect(cr, 0.5, 0.5, w - 1.0, h - 1.0, radius);
  cr->set_source_rgb(0.28, 0.28, 0.28);
  cr->set_line_width(1.0);
  cr->stroke();

  if (color == bg_) {
    path_rounded_rect(cr, 2.5, 2.5, w - 5.0, h - 5.0, std::max(1.0, radius - 2.0));
    if (luminance(color) < 0.55 || color.a < 128) {
      cr->set_source_rgb(1.0, 1.0, 1.0);
    } else {
      cr->set_source_rgb(0.05, 0.05, 0.05);
    }
    cr->set_line_width(1.5);
    cr->stroke();
  }
  if (color_matches_fg(color)) {
    draw_checkmark(cr, w, h, luminance(color) < 0.55 || color.a < 128);
  }
  return true;
}

bool ColorsPanel::on_swatch_press(GdkEventButton* event, SlotKind kind, int index) {
  if (event == nullptr) {
    return false;
  }
  if (kind == SlotKind::Add) {
    if (event->button == 1) {
      add_custom_color();
      return true;
    }
    return false;
  }

  Color* slot = nullptr;
  Gtk::DrawingArea* area = nullptr;
  if (kind == SlotKind::Palette && index >= 0 && index < static_cast<int>(palette_.size())) {
    slot = &palette_[static_cast<std::size_t>(index)];
    area = palette_areas_[static_cast<std::size_t>(index)];
  } else if (kind == SlotKind::Custom && index >= 0 && index < static_cast<int>(custom_.size())) {
    slot = &custom_[static_cast<std::size_t>(index)];
    area = custom_areas_[static_cast<std::size_t>(index)];
  } else {
    return false;
  }

  const bool shift = (event->state & GDK_SHIFT_MASK) != 0;
  const bool dbl = event->type == GDK_2BUTTON_PRESS;
  const PaletteClick action = palette_click(event->button, shift, dbl);
  if (action == PaletteClick::Edit) {
    edit_slot(kind, index);
    return true;
  }
  if (action == PaletteClick::Ignore || !on_swatch) {
    return false;
  }
  on_swatch(*slot, action == PaletteClick::Background);
  queue_all_draws();
  (void)area;
  return true;
}

void ColorsPanel::edit_slot(SlotKind kind, int index) {
  Color* slot = nullptr;
  if (kind == SlotKind::Palette && index >= 0 && index < static_cast<int>(palette_.size())) {
    slot = &palette_[static_cast<std::size_t>(index)];
  } else if (kind == SlotKind::Custom && index >= 0 && index < static_cast<int>(custom_.size())) {
    slot = &custom_[static_cast<std::size_t>(index)];
  } else {
    return;
  }
  Gtk::ColorChooserDialog dialog("Edit palette color");
  if (auto* top = dynamic_cast<Gtk::Window*>(get_toplevel())) {
    dialog.set_transient_for(*top);
  }
  dialog.set_use_alpha(true);
  Gdk::RGBA rgba;
  rgba.set_rgba(slot->r / 255.0, slot->g / 255.0, slot->b / 255.0, slot->a / 255.0);
  dialog.set_rgba(rgba);
  if (dialog.run() != Gtk::RESPONSE_OK) {
    return;
  }
  const Gdk::RGBA chosen = dialog.get_rgba();
  slot->r = static_cast<std::uint8_t>(chosen.get_red() * 255.0 + 0.5);
  slot->g = static_cast<std::uint8_t>(chosen.get_green() * 255.0 + 0.5);
  slot->b = static_cast<std::uint8_t>(chosen.get_blue() * 255.0 + 0.5);
  slot->a = static_cast<std::uint8_t>(chosen.get_alpha() * 255.0 + 0.5);
  queue_all_draws();
}

void ColorsPanel::add_custom_color() {
  if (static_cast<int>(custom_.size()) >= kMaxCustom) {
    return;
  }
  Gtk::ColorChooserDialog dialog("Add custom color");
  if (auto* top = dynamic_cast<Gtk::Window*>(get_toplevel())) {
    dialog.set_transient_for(*top);
  }
  dialog.set_use_alpha(true);
  Gdk::RGBA rgba;
  rgba.set_rgba(fg_.r / 255.0, fg_.g / 255.0, fg_.b / 255.0, fg_.a / 255.0);
  dialog.set_rgba(rgba);
  if (dialog.run() != Gtk::RESPONSE_OK) {
    return;
  }
  const Gdk::RGBA chosen = dialog.get_rgba();
  Color color;
  color.r = static_cast<std::uint8_t>(chosen.get_red() * 255.0 + 0.5);
  color.g = static_cast<std::uint8_t>(chosen.get_green() * 255.0 + 0.5);
  color.b = static_cast<std::uint8_t>(chosen.get_blue() * 255.0 + 0.5);
  color.a = static_cast<std::uint8_t>(chosen.get_alpha() * 255.0 + 0.5);
  custom_.push_back(color);
  rebuild_custom_row();
  if (on_swatch) {
    on_swatch(color, false);
  }
  queue_all_draws();
}

}  // namespace lundukepaint
