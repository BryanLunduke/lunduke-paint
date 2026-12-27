// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/tool.hpp"
#include "tools/rail_options.hpp"

#include "doc/document.hpp"
#include "doc/history.hpp"
#include "doc/layer.hpp"
#include "doc/selection.hpp"
#include "raster/annotate.hpp"
#include "raster/grid_snap.hpp"

#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/label.h>
#include <gtkmm/spinbutton.h>

#include <cmath>
#include <memory>

namespace lundukepaint {

class PixelateTool : public Tool {
public:
  const char* id() const override { return "pixelate"; }
  const char* name() const override { return "Pixelate"; }
  char shortcut() const override { return 0; }
  const char* hint() const override { return "Pixelate: drag to mosaic a region"; }
  PointerOutlineInfo pointer_outline() const override {
    PointerOutlineInfo info;
    info.kind = PointerOutline::Circle;
    info.size = radius_ * 2;
    return info;
  }
  bool is_stroking() const override { return drawing_; }
  Gtk::Widget* options_widget() override;
  void on_press(CanvasEvent event) override;
  void on_motion(CanvasEvent event) override;
  void on_release(CanvasEvent event) override;
  void on_cancel() override;
  bool on_commit() override;

private:
  int snapped(double v) const;
  void stamp_to(int x, int y);
  bool finish();

  bool drawing_ = false;
  int last_x_ = 0;
  int last_y_ = 0;
  int radius_ = 12;
  int block_ = 8;
  Rect dirty_{};
  std::unique_ptr<Gtk::Box> options_;
};

Gtk::Widget* PixelateTool::options_widget() {
  if (!options_) {
    options_ = std::make_unique<Gtk::Box>(Gtk::ORIENTATION_VERTICAL, 2);
    prepare_rail_box(*options_);
    auto* rlabel = Gtk::manage(new Gtk::Label("Size"));
    rlabel->set_halign(Gtk::ALIGN_START);
    auto* rspin = Gtk::manage(new Gtk::SpinButton());
    rspin->set_range(2, 64);
    rspin->set_increments(1, 4);
    rspin->set_digits(0);
    rspin->set_value(radius_);
    configure_rail_spin(*rspin);
    rspin->signal_value_changed().connect([this, rspin]() { radius_ = rspin->get_value_as_int(); });
    auto* blabel = Gtk::manage(new Gtk::Label("Block"));
    blabel->set_halign(Gtk::ALIGN_START);
    auto* bspin = Gtk::manage(new Gtk::SpinButton());
    bspin->set_range(2, 32);
    bspin->set_increments(1, 4);
    bspin->set_digits(0);
    bspin->set_value(block_);
    configure_rail_spin(*bspin);
    bspin->signal_value_changed().connect([this, bspin]() { block_ = bspin->get_value_as_int(); });
    options_->pack_start(*rlabel, Gtk::PACK_SHRINK);
    options_->pack_start(*rspin, Gtk::PACK_SHRINK);
    options_->pack_start(*blabel, Gtk::PACK_SHRINK);
    options_->pack_start(*bspin, Gtk::PACK_SHRINK);
    options_->show_all();
  }
  return options_.get();
}

int PixelateTool::snapped(double v) const {
  if (host_ != nullptr && host_->grid_snap_enabled()) {
    return snap_canvas_coord(v, host_->grid_snap_spacing());
  }
  return static_cast<int>(std::floor(v));
}

void PixelateTool::on_press(CanvasEvent event) {
  if (event.button != 1 && event.button != 3) {
    return;
  }
  if (host_ == nullptr || !ensure_editable() || !commit_float_or_stop()) {
    return;
  }
  drawing_ = true;
  dirty_ = {};
  arm_preview_layer();
  last_x_ = snapped(event.x);
  last_y_ = snapped(event.y);
  stamp_to(last_x_, last_y_);
}

void PixelateTool::on_motion(CanvasEvent event) {
  if (!drawing_) {
    return;
  }
  stamp_to(snapped(event.x), snapped(event.y));
}

void PixelateTool::on_release(CanvasEvent event) {
  if (!drawing_) {
    return;
  }
  stamp_to(snapped(event.x), snapped(event.y));
  finish();
}

void PixelateTool::on_cancel() {
  drawing_ = false;
  if (host_ != nullptr) {
    const Layer& active = preview_layer_ref();
    host_->document().layers().clear_tool_layer();
    host_->invalidate_canvas(layer_dirty_to_canvas(active, dirty_));
  }
  dirty_ = {};
  clear_preview_overlay();
}

bool PixelateTool::on_commit() {
  return drawing_ ? finish() : false;
}

void PixelateTool::stamp_to(int x, int y) {
  if (host_ == nullptr || !drawing_) {
    return;
  }
  const Layer& active = preview_layer_ref();
  Layer& tool = host_->document().layers().tool_layer();
  Rect stroke{};
  pixelate_stroke(tool.pixels(), tool.width(), tool.height(), tool.stride(),
                  last_x_ - active.offset_x(), last_y_ - active.offset_y(), x - active.offset_x(),
                  y - active.offset_y(), radius_, block_, &stroke);
  clip_rect_to_selection(tool, active, stroke, host_->document().selection());
  dirty_ = rect_union(dirty_, stroke);
  last_x_ = x;
  last_y_ = y;
  host_->invalidate_canvas(layer_dirty_to_canvas(active, stroke));
}

bool PixelateTool::finish() {
  if (host_ == nullptr) {
    drawing_ = false;
    return false;
  }
  const bool ok = commit_preview("Pixelate", dirty_);
  drawing_ = false;
  dirty_ = {};
  return ok;
}

class StampTool : public Tool {
public:
  const char* id() const override { return "stamp"; }
  const char* name() const override { return "Number stamp"; }
  char shortcut() const override { return 0; }
  const char* hint() const override { return "Number stamp: click to place the next number"; }
  bool is_stroking() const override { return false; }
  Gtk::Widget* options_widget() override;
  void on_press(CanvasEvent event) override;
  void on_motion(CanvasEvent event) override { (void)event; }
  void on_release(CanvasEvent event) override { (void)event; }
  void on_cancel() override {}
  void on_document_changed() override;

private:
  int next_ = 1;
  int radius_ = 12;
  Gtk::Label* readout_ = nullptr;
  std::unique_ptr<Gtk::Box> options_;
};

Gtk::Widget* StampTool::options_widget() {
  if (!options_) {
    options_ = std::make_unique<Gtk::Box>(Gtk::ORIENTATION_VERTICAL, 2);
    prepare_rail_box(*options_);
    auto* label = Gtk::manage(new Gtk::Label("Next"));
    label->set_halign(Gtk::ALIGN_START);
    readout_ = Gtk::manage(new Gtk::Label("1"));
    auto* reset = Gtk::manage(new Gtk::Button("Reset"));
    reset->set_tooltip_text("Reset the stamp counter to 1");
    reset->signal_clicked().connect([this]() {
      next_ = 1;
      if (readout_ != nullptr) {
        readout_->set_text("1");
      }
    });
    auto* spin = Gtk::manage(new Gtk::SpinButton());
    spin->set_range(6, 48);
    spin->set_increments(1, 4);
    spin->set_digits(0);
    spin->set_value(radius_);
    configure_rail_spin(*spin);
    spin->signal_value_changed().connect([this, spin]() { radius_ = spin->get_value_as_int(); });
    options_->pack_start(*label, Gtk::PACK_SHRINK);
    options_->pack_start(*readout_, Gtk::PACK_SHRINK);
    options_->pack_start(*spin, Gtk::PACK_SHRINK);
    options_->pack_start(*reset, Gtk::PACK_SHRINK);
    options_->show_all();
  }
  return options_.get();
}

void StampTool::on_press(CanvasEvent event) {
  if ((event.button != 1 && event.button != 3) || host_ == nullptr) {
    return;
  }
  if (!ensure_editable() || !commit_float_or_stop()) {
    return;
  }
  arm_preview_layer();
  const Layer& active = preview_layer_ref();
  Layer& tool = host_->document().layers().tool_layer();
  const int x = static_cast<int>(std::floor(event.x)) - active.offset_x();
  const int y = static_cast<int>(std::floor(event.y)) - active.offset_y();
  const Color fill = stroke_color(event.button);
  const Color ink = (fill.r + fill.g + fill.b) > 380 ? Color::black() : Color::white();
  Rect dirty{};
  draw_number_stamp(tool.pixels(), tool.width(), tool.height(), tool.stride(), x, y, radius_, next_,
                    fill, ink, &dirty);
  clip_rect_to_selection(tool, active, dirty, host_->document().selection());
  commit_preview("Number stamp", dirty);
  on_document_changed();
}

void StampTool::on_document_changed() {
  int n = 1;
  if (host_ != nullptr) {
    const History& history = host_->document().history();
    for (int i = 0; i <= history.index(); ++i) {
      if (history.name_at(i) == "Number stamp") {
        ++n;
      }
    }
  }
  next_ = n;
  if (readout_ != nullptr) {
    readout_->set_text(std::to_string(next_));
  }
}

class SpeechBubbleTool : public Tool {
public:
  explicit SpeechBubbleTool(ShapeFillMode mode = ShapeFillMode::Stroke,
                            const char* tool_id = "speech-bubble",
                            const char* tool_name = "Speech bubble")
      : fill_mode_(mode), id_(tool_id), name_(tool_name) {}
  const char* id() const override { return id_; }
  const char* name() const override { return name_; }
  char shortcut() const override { return 0; }
  const char* hint() const override {
    return placing_tail_ ? "Speech bubble: drag or click to place the tail"
                         : "Speech bubble: drag the body, then place the tail";
  }
  bool is_stroking() const override { return drawing_ || placing_tail_; }
  bool has_uncommitted_preview() const override { return placing_tail_; }
  void set_shape_fill_mode(ShapeFillMode mode) override { fill_mode_ = mode; }
  void on_press(CanvasEvent event) override;
  void on_motion(CanvasEvent event) override;
  void on_release(CanvasEvent event) override;
  void on_cancel() override;
  bool on_commit() override;

private:
  void preview(int x1, int y1);
  bool finish();

  bool drawing_ = false;
  bool placing_tail_ = false;
  int x0_ = 0;
  int y0_ = 0;
  int x1_ = 0;
  int y1_ = 0;
  int tail_x_ = 0;
  int tail_y_ = 0;
  unsigned button_ = 1;
  ShapeFillMode fill_mode_ = ShapeFillMode::Stroke;
  const char* id_ = "speech-bubble";
  const char* name_ = "Speech bubble";
  Rect dirty_{};
};

void SpeechBubbleTool::on_press(CanvasEvent event) {
  if (event.button != 1 && event.button != 3) {
    return;
  }
  if (host_ == nullptr || !ensure_editable() || !commit_float_or_stop()) {
    return;
  }
  if (placing_tail_) {
    tail_x_ = static_cast<int>(std::floor(event.x));
    tail_y_ = static_cast<int>(std::floor(event.y));
    preview(x1_, y1_);
    finish();
    return;
  }
  drawing_ = true;
  placing_tail_ = false;
  button_ = event.button;
  x0_ = static_cast<int>(std::floor(event.x));
  y0_ = static_cast<int>(std::floor(event.y));
  x1_ = x0_;
  y1_ = y0_;
  dirty_ = {};
  arm_preview_layer();
  preview(x1_, y1_);
}

void SpeechBubbleTool::on_motion(CanvasEvent event) {
  if (placing_tail_) {
    tail_x_ = static_cast<int>(std::floor(event.x));
    tail_y_ = static_cast<int>(std::floor(event.y));
    preview(x1_, y1_);
    return;
  }
  if (!drawing_) {
    return;
  }
  preview(static_cast<int>(std::floor(event.x)), static_cast<int>(std::floor(event.y)));
}

void SpeechBubbleTool::on_release(CanvasEvent event) {
  if (placing_tail_) {
    return;
  }
  if (!drawing_) {
    return;
  }
  preview(static_cast<int>(std::floor(event.x)), static_cast<int>(std::floor(event.y)));
  drawing_ = false;
  placing_tail_ = true;
  const int left = std::min(x0_, x1_);
  const int right = std::max(x0_, x1_);
  const int bottom = std::max(y0_, y1_);
  tail_x_ = (left + right) / 2;
  tail_y_ = bottom + std::max(8, (bottom - std::min(y0_, y1_)) / 4);
  preview(x1_, y1_);
}

void SpeechBubbleTool::on_cancel() {
  drawing_ = false;
  placing_tail_ = false;
  if (host_ != nullptr) {
    const Layer& active = preview_layer_ref();
    host_->document().layers().clear_tool_layer();
    host_->invalidate_canvas(layer_dirty_to_canvas(active, dirty_));
  }
  dirty_ = {};
  clear_preview_overlay();
}

bool SpeechBubbleTool::on_commit() {
  if (placing_tail_ || drawing_) {
    return finish();
  }
  return false;
}

void SpeechBubbleTool::preview(int x1, int y1) {
  if (host_ == nullptr || (!drawing_ && !placing_tail_)) {
    return;
  }
  const Layer& active = preview_layer_ref();
  Layer& tool = host_->document().layers().tool_layer();
  const Rect previous = dirty_;
  restore_shape_preview(tool, active, previous);
  x1_ = x1;
  y1_ = y1;
  const int left = std::min(x0_, x1_);
  const int top = std::min(y0_, y1_);
  const int right = std::max(x0_, x1_);
  const int bottom = std::max(y0_, y1_);
  if (!placing_tail_) {
    tail_x_ = x1;
    tail_y_ = y1;
  }
  Rect stroke{};
  draw_speech_bubble(tool.pixels(), tool.width(), tool.height(), tool.stride(),
                     left - active.offset_x(), top - active.offset_y(), right - active.offset_x(),
                     bottom - active.offset_y(), tail_x_ - active.offset_x(),
                     tail_y_ - active.offset_y(), stroke_px(), 8, stroke_color(button_), fill_mode_,
                     &stroke);
  clip_rect_to_selection(tool, active, stroke, host_->document().selection());
  dirty_ = stroke;
  host_->invalidate_canvas(layer_dirty_to_canvas(active, rect_union(previous, stroke)));
}

bool SpeechBubbleTool::finish() {
  if (host_ == nullptr) {
    drawing_ = false;
    placing_tail_ = false;
    dirty_ = {};
    return false;
  }
  const bool ok = commit_preview("Speech bubble", dirty_);
  if (!ok) {
    const Layer& active = preview_layer_ref();
    host_->document().layers().clear_tool_layer();
    host_->invalidate_canvas(layer_dirty_to_canvas(active, dirty_));
    clear_preview_overlay();
  }
  drawing_ = false;
  placing_tail_ = false;
  dirty_ = {};
  return ok;
}

Tool* create_pixelate_tool() { return new PixelateTool(); }
Tool* create_stamp_tool() { return new StampTool(); }
Tool* create_speech_bubble_tool() { return new SpeechBubbleTool(); }
Tool* create_speech_bubble_fill_tool() {
  return new SpeechBubbleTool(ShapeFillMode::Fill, "speech-bubble-fill", "Speech bubble filled");
}

}  // namespace lundukepaint
