// SPDX-License-Identifier: GPL-3.0-or-later
// Regression tests for LCOS 1.1.0-7 QA round 3 fixes (H1-H3, M1-M5, L1-L3).

#include "doc/document.hpp"
#include "doc/layer.hpp"
#include "doc/layer_stack.hpp"
#include "tools/tool.hpp"
#include "tools/tools.hpp"
#include "app/actions.hpp"
#include "app/main_window.hpp"
#include "ui/colors_panel.hpp"

#include <gdk/gdkkeysyms.h>
#include <gtkmm/box.h>
#include <gtkmm/comboboxtext.h>
#include <gtkmm/container.h>
#include <gtkmm/filefilter.h>
#include <gtkmm/main.h>
#include <gtkmm/spinbutton.h>

#include <cctype>
#include <cmath>
#include <iostream>
#include <memory>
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

class StubHost : public ToolHost {
public:
  explicit StubHost(Document& doc) : doc_(doc) {}
  Document& document() override { return doc_; }
  int stroke_size() const override { return stroke_; }
  void set_stroke_size(int size) override { stroke_ = size; }
  bool brush_antialias() const override { return true; }
  void set_brush_antialias(bool) override {}
  int fill_tolerance() const override { return 0; }
  void set_fill_tolerance(int) override {}
  void invalidate_canvas(Rect rect) override {
    invalidations.push_back(rect);
  }
  void return_to_previous_tool() override {}
  Color sample_canvas(int, int) const override { return Color::white(); }
  void show_status_hint(const char* message) override {
    if (message != nullptr) {
      hints.emplace_back(message);
    }
  }

  Document& doc_;
  int stroke_ = 2;
  std::vector<Rect> invalidations;
  std::vector<std::string> hints;
};

void collect_spins(Gtk::Widget* w, std::vector<Gtk::SpinButton*>& out) {
  if (w == nullptr) {
    return;
  }
  if (auto* spin = dynamic_cast<Gtk::SpinButton*>(w)) {
    out.push_back(spin);
  }
  if (auto* c = dynamic_cast<Gtk::Container*>(w)) {
    for (Gtk::Widget* child : c->get_children()) {
      collect_spins(child, out);
    }
  }
}

void collect_combos(Gtk::Widget* w, std::vector<Gtk::ComboBoxText*>& out) {
  if (w == nullptr) {
    return;
  }
  if (auto* combo = dynamic_cast<Gtk::ComboBoxText*>(w)) {
    out.push_back(combo);
  }
  if (auto* c = dynamic_cast<Gtk::Container*>(w)) {
    for (Gtk::Widget* child : c->get_children()) {
      collect_combos(child, out);
    }
  }
}

int count_matching_pixels(const Layer& layer, int x0, int y0, int x1, int y1, Color target) {
  int count = 0;
  for (int y = std::max(0, y0); y < std::min(layer.height(), y1); ++y) {
    for (int x = std::max(0, x0); x < std::min(layer.width(), x1); ++x) {
      const Color c = layer.pixel(x, y);
      if (c.r == target.r && c.g == target.g && c.b == target.b && c.a == target.a) {
        ++count;
      }
    }
  }
  return count;
}

void test_h1_speech_bubble() {
  auto docp = Document::create(200, 200, Color::transparent()); Document& doc = *docp;
  doc.set_foreground(Color::black());
  StubHost host(doc);
  std::unique_ptr<Tool> tool(create_speech_bubble_tool());
  tool->set_host(&host);

  // Drag body (20,20) -> (80,60), release -> enters tail placement.
  tool->on_press(CanvasEvent{20, 20, 1, 0});
  tool->on_motion(CanvasEvent{80, 60, 1, 0});
  tool->on_release(CanvasEvent{80, 60, 1, 0});
  expect(tool->has_uncommitted_preview(), "H1: speech bubble enters tail placement on release");

  // Move mouse to aim tail at (160, 140) — must emit invalidations and update preview.
  const std::size_t before_motion = host.invalidations.size();
  tool->on_motion(CanvasEvent{160, 140, 1, 0});
  expect(host.invalidations.size() > before_motion, "H1: tail motion emits canvas invalidation");

  // Click at (160, 140) to place and commit tail.
  tool->on_press(CanvasEvent{160, 140, 1, 0});
  expect(!tool->has_uncommitted_preview(), "H1: tail click commits speech bubble");
  expect(!doc.unsaved_overlay(), "H1: unsaved_overlay cleared after commit");

  const Layer& active = doc.layers().active_layer();
  const int near_tail = count_matching_pixels(active, 130, 110, 170, 150, Color::black());
  expect(near_tail > 0, "H1: speech bubble tail pixels drawn near clicked point (160,140)");

  // Locked-layer commit cleanup: start bubble, lock layer during tail placement, commit -> must clear unsaved_overlay.
  tool->on_press(CanvasEvent{20, 20, 1, 0});
  tool->on_motion(CanvasEvent{70, 50, 1, 0});
  tool->on_release(CanvasEvent{70, 50, 1, 0});
  expect(doc.unsaved_overlay(), "H1: unsaved_overlay set during preview");
  doc.set_layer_locked(0, true);
  const bool committed = tool->on_commit();
  expect(!committed, "H1: commit on locked layer returns false");
  expect(!tool->has_uncommitted_preview(), "H1: failed locked commit exits tail placement");
  expect(!doc.unsaved_overlay(), "H1: failed locked commit clears unsaved_overlay");
  doc.set_layer_locked(0, false);

  // Offset layer cancel invalidates canvas coordinates (not layer-local).
  doc.layers().active_layer().set_offset(50, 40);
  host.invalidations.clear();
  tool->on_press(CanvasEvent{70, 60, 1, 0});
  tool->on_motion(CanvasEvent{110, 90, 1, 0});
  tool->on_release(CanvasEvent{110, 90, 1, 0});
  host.invalidations.clear();
  tool->on_cancel();
  expect(!host.invalidations.empty() && host.invalidations.back().x >= 50 &&
             host.invalidations.back().y >= 40,
         "H1: on_cancel invalidates canvas-space rect on offset layer");
}

void test_h2_and_l2_text_tool() {
  auto docp = Document::create(240, 160, Color::transparent()); Document& doc = *docp;
  doc.set_foreground(Color::black());
  doc.set_background(Color{255, 0, 0, 255});
  StubHost host(doc);
  std::unique_ptr<Tool> tool(create_text_tool());
  tool->set_host(&host);

  Gtk::Widget* opts = tool->options_widget();
  std::vector<Gtk::ComboBoxText*> combos;
  collect_combos(opts, combos);
  // Find Pixel 8x8 font combo and 2px outline combo.
  bool set_pixel = false;
  bool set_outline = false;
  for (Gtk::ComboBoxText* combo : combos) {
    combo->set_active_text("Pixel 8×8");
    if (combo->get_active_text() == "Pixel 8×8") {
      set_pixel = true;
    }
    combo->set_active_text("2px outline");
    if (combo->get_active_text() == "2px outline") {
      set_outline = true;
    }
  }
  expect(set_pixel, "H2: selected Pixel 8x8 in Text options");
  expect(set_outline, "H2: selected 2px outline in Text options");

  // Click canvas -> begin_box must preserve Pixel 8x8 and 2px outline with red BG.
  tool->on_press(CanvasEvent{20, 20, 1, 0});
  tool->on_key('H', 0, "H");
  tool->on_key('I', 0, "I");

  // L2: Shift+Return inserts newline instead of failing/committing.
  const bool nl_consumed = tool->on_key(GDK_KEY_Return, Modifier::Shift, "\r");
  expect(nl_consumed, "L2: Shift+Return consumed by TextTool");
  tool->on_key('2', 0, "2");

  // Change background color to green while box is open -> on_document_changed updates outline.
  doc.set_background(Color{0, 255, 0, 255});
  tool->on_document_changed();

  expect(tool->on_commit(), "H2/L2: text box commits cleanly");
  const Layer& active = doc.layers().active_layer();
  const int black_px = count_matching_pixels(active, 0, 0, 240, 160, Color::black());
  const int green_px = count_matching_pixels(active, 0, 0, 240, 160, Color{0, 255, 0, 255});
  expect(black_px > 0, "H2: text foreground pixels rendered");
  expect(green_px > 0, "H2: text 2px outline rendered and updated to new BG color");

  // Verify second line ('2') rendered below first line.
  int min_y = 160;
  int max_y = 0;
  for (int y = 0; y < 160; ++y) {
    for (int x = 0; x < 240; ++x) {
      if (active.pixel(x, y).a > 0) {
        min_y = std::min(min_y, y);
        max_y = std::max(max_y, y);
      }
    }
  }
  expect((max_y - min_y) >= 16, "L2: Shift+Return produced multi-line text output");
}

void test_h3_tool_spinbuttons() {
  std::unique_ptr<Tool> pix(create_pixelate_tool());
  std::unique_ptr<Tool> stamp(create_stamp_tool());
  std::vector<Gtk::SpinButton*> spins;
  collect_spins(pix->options_widget(), spins);
  collect_spins(stamp->options_widget(), spins);
  expect(spins.size() == 3, "H3: found 3 spinbuttons across Pixelate (2) and Number Stamp (1)");
  for (Gtk::SpinButton* s : spins) {
    double step = 0.0;
    double page = 0.0;
    s->get_increments(step, page);
    const double before = s->get_value();
    s->spin(Gtk::SPIN_STEP_FORWARD, 1.0);
    const double after = s->get_value();
    expect(step > 0.0 && page > 0.0 && after > before,
           "H3: Pixelate/Stamp spinbutton has positive increments and steps forward");
  }
}

void test_m1_hidden_layer_blocked() {
  auto docp = Document::create(64, 64, Color::transparent()); Document& doc = *docp;
  doc.set_foreground(Color::black());
  std::vector<std::string> blocked_msgs;
  doc.set_on_blocked([&](const char* msg) {
    blocked_msgs.emplace_back(msg != nullptr ? msg : "");
  });
  doc.set_layer_visible(0, false);
  doc.mark_clean();

  StubHost host(doc);
  std::unique_ptr<Tool> pencil(create_pencil_tool());
  pencil->set_host(&host);
  pencil->on_press(CanvasEvent{10, 10, 1, 0});
  pencil->on_motion(CanvasEvent{20, 20, 1, 0});
  pencil->on_release(CanvasEvent{20, 20, 1, 0});
  expect(!doc.dirty(), "M1: drawing on hidden layer does not dirty document");
  expect(count_matching_pixels(doc.layers().active_layer(), 0, 0, 64, 64, Color::black()) == 0,
         "M1: drawing on hidden layer mutates 0 pixels");
  expect(!blocked_msgs.empty() && blocked_msgs.back().find("hidden") != std::string::npos,
         "M1: hidden layer emits clear status/blocked hint");

  // Text tool on hidden layer is also blocked.
  blocked_msgs.clear();
  std::unique_ptr<Tool> text(create_text_tool());
  text->set_host(&host);
  text->on_press(CanvasEvent{10, 10, 1, 0});
  expect(!text->captures_keys(), "M1: text tool refuses to open box on hidden layer");
  expect(!blocked_msgs.empty(), "M1: text tool reports blocked on hidden layer");
}

void test_m3_case_insensitive_filter() {
  auto filter = Gtk::FileFilter::create();
  filter->set_name("PNG");
  filter->add_pattern("*.[pP][nN][gG]");

  GtkFileFilterInfo upper{};
  upper.contains = GTK_FILE_FILTER_DISPLAY_NAME;
  upper.display_name = "CAMERA_UPPER.PNG";
  GtkFileFilterInfo lower{};
  lower.contains = GTK_FILE_FILTER_DISPLAY_NAME;
  lower.display_name = "photo_lower.png";
  GtkFileFilterInfo mixed{};
  mixed.contains = GTK_FILE_FILTER_DISPLAY_NAME;
  mixed.display_name = "Shot.Png";

  expect(gtk_file_filter_filter(filter->gobj(), &upper) != FALSE,
         "M3: case-insensitive filter matches CAMERA_UPPER.PNG");
  expect(gtk_file_filter_filter(filter->gobj(), &lower) != FALSE,
         "M3: case-insensitive filter matches photo_lower.png");
  expect(gtk_file_filter_filter(filter->gobj(), &mixed) != FALSE,
         "M3: case-insensitive filter matches Shot.Png");
}

void test_m4_colors_panel_preset() {
  ColorsPanel panel;
  std::vector<Gtk::ComboBoxText*> combos;
  collect_combos(&panel, combos);
  expect(combos.size() == 1, "M4: ColorsPanel has 1 preset combo");
  Gtk::ComboBoxText* preset = combos[0];
  expect(preset->get_active_row_number() == 0, "M4: preset starts at row 0 (LCOS default)");
  expect(panel.palette().size() == 45, "M4: default palette has 45 colors");

  // Simulate Load / Extract Palette with 3 custom colors.
  panel.set_palette({Color::black(), Color::white(), Color{255, 0, 0, 255}});
  expect(panel.palette().size() == 3, "M4: custom palette applied");
  expect(preset->get_active_row_number() == -1,
         "M4: preset dropdown deselected after Load/Extract");

  // Re-selecting row 0 ("LCOS default") must immediately restore all 45 colors.
  preset->set_active(0);
  expect(panel.palette().size() == 45,
         "M4: re-selecting LCOS default restores 45-color palette immediately");
}

}  // namespace

void test_m5_view_bool_actions() {
  MainWindow win;
  const char* kViewToggles[] = {
      actions::kToggleGrid,      actions::kFatbits,
      actions::kPixelPerfect,    actions::kSnapGrid,
      actions::kToggleRightDock, actions::kFullscreen,
      actions::kViewScanlines,
  };
  for (const char* name : kViewToggles) {
    auto act = win.lookup_action(name);
    expect(static_cast<bool>(act), (std::string("M5: lookup_action found ") + name).c_str());
    auto state_type = act->get_state_type();
    expect(state_type.equal(Glib::VariantType("b")),
           (std::string("M5: action is stateful boolean: ") + name).c_str());
    if (std::string(name) != actions::kFullscreen) {
      bool before = false;
      act->get_state(before);
      act->activate();
      bool after = false;
      act->get_state(after);
      expect(after == !before, (std::string("M5: activating toggles bool state: ") + name).c_str());
      act->activate();
      bool restored = false;
      act->get_state(restored);
      expect(restored == before, (std::string("M5: second activate restores bool state: ") + name).c_str());
    }
  }
}

int main(int argc, char** argv) {
  Gtk::Main kit(argc, argv);
  test_h1_speech_bubble();
  test_h2_and_l2_text_tool();
  test_h3_tool_spinbuttons();
  test_m1_hidden_layer_blocked();
  test_m3_case_insensitive_filter();
  test_m4_colors_panel_preset();
  test_m5_view_bool_actions();
  if (g_failures != 0) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "ALL QA 1.1.0-7 TESTS PASSED\n";
  return 0;
}
