// SPDX-License-Identifier: GPL-3.0-or-later

#include "io/save_error.hpp"
#include "app/main_window.hpp"

#include "app/actions.hpp"
#include "app/live_edit.hpp"
#include "app/recent_files.hpp"
#include "raster/brush_tip.hpp"
#include "app/shortcut_dispatch.hpp"
#include "app/shortcut_help.hpp"
#include "doc/commands_image.hpp"
#include "doc/commands_layers.hpp"
#include "doc/commands_pixels.hpp"
#include "doc/effect_preview.hpp"
#include "doc/selection.hpp"
#include "app/save_dialog.hpp"
#include "io/image_io.hpp"
#include "io/ora.hpp"
#include "io/save_target.hpp"
#include "io/crash_recovery.hpp"
#include "raster/brush_tip.hpp"
#include "raster/custom_brush.hpp"
#include "raster/effects.hpp"
#include "raster/palette.hpp"
#include "raster/perspective.hpp"
#include "raster/transform.hpp"
#include "io/palette_io.hpp"
#include "io/screenshot.hpp"
#include "ui/dialogs_adjust.hpp"
#include "ui/dialogs_image.hpp"
#include "ui/dialogs_new.hpp"
#include "ui/dialogs_prefs.hpp"
#include "ui/intro_howdy.hpp"
#include "ui/rail_sizes.hpp"
#include "ui/toolbox_catalog.hpp"
#include "tools/tools.hpp"

#include <cstdio>
#include <cstring>
#include <cctype>
#include <cmath>
#include <memory>

#include <gtkmm/button.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/dialog.h>
#include <gtkmm/filechooserdialog.h>
#include <gtkmm/grid.h>
#include <gtkmm/radiobutton.h>
#include <gtkmm/spinbutton.h>

#include <unistd.h>

#include <new>
#include <gtkmm/selectiondata.h>
#include <mutex>
#include <thread>

#include <glibmm/error.h>
#include <glibmm/fileutils.h>
#include <giomm/menu.h>
#include <gtkmm/builder.h>
#include <glibmm/miscutils.h>
#include <glibmm/main.h>
#include <gtk/gtk.h>
#include <gdkmm/pixbuf.h>
#include <gtkmm/button.h>
#include <gtkmm/label.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/clipboard.h>
#include <gtkmm/colorchooserdialog.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/progressbar.h>
#include <gtkmm/filechooserdialog.h>
#include <gtkmm/filefilter.h>
#include <gtkmm/image.h>
#include <gtkmm/messagedialog.h>
#include <gtkmm/menubar.h>
#include <gtkmm/separator.h>
#include <gtkmm/aboutdialog.h>
#include <gtkmm/printoperation.h>
#include <gtkmm/grid.h>
#include <gtkmm/spinbutton.h>
#include <giomm/file.h>
#include <gtkmm/menuitem.h>
#include <gtkmm/targetentry.h>
#include <gtkmm/separatormenuitem.h>
#include <algorithm>
#include <cstring>
#include <functional>
#include <iostream>
#include <vector>
#include <stdexcept>

namespace lundukepaint {
namespace {

Gtk::Button* toolbar_button(const char* icon, const char* tooltip, const char* action) {
  auto* button = Gtk::manage(new Gtk::Button());
  button->set_image_from_icon_name(icon, Gtk::ICON_SIZE_SMALL_TOOLBAR);
  button->set_tooltip_text(tooltip);
  gtk_actionable_set_action_name(GTK_ACTIONABLE(button->gobj()), action);
  button->set_can_focus(false);
  return button;
}

}  // namespace

struct MainWindow::RecoverySlot {
  std::mutex mu;
  MainWindow* window = nullptr;
  bool busy = false;
  bool pending = false;
  // P-1 (round 9): per-job outcome of the last background write, applied to
  // recovery_sig_ on the GTK thread.
  struct Result {
    std::uint64_t id = 0;
    std::string sig;
    bool ok = false;
  };
  std::vector<Result> results;
};

struct RecoveryIdle {
  std::shared_ptr<MainWindow::RecoverySlot> slot;
};

MainWindow::MainWindow() {
  recovery_slot_ = std::make_shared<RecoverySlot>();
  recovery_slot_->window = this;
  Glib::add_exception_handler(sigc::mem_fun(*this, &MainWindow::on_unhandled_exception));
  last_edit_us_ = g_get_monotonic_time();
  prefs_.load();
  set_custom_patterns(prefs_.custom_patterns);
  auto startup = Document::create(prefs_.default_width, prefs_.default_height, Color::white());
  startup->history().set_depth(prefs_.undo_limit);
  startup->history().set_byte_cap(suggested_undo_bytes());
  workspace_.add(std::move(startup));
  set_title(Glib::ustring("Untitled — ") + actions::kProductName);
  // 640 fits a 1280×768 work area after a panel and a title bar. GTK grows
  // this up to the requisition, so the requisition itself has to fit too.
  set_default_size(1100, 640);
  // Reinforce default icon for WMs that ignore gtk_window_set_default_icon_name.
  set_icon_name(actions::kAppId);
  // Traditional WM decorations: do not call set_titlebar() / GtkHeaderBar.

  right_dock_action_ = add_action_bool(
      actions::kToggleRightDock, sigc::mem_fun(*this, &MainWindow::on_toggle_right_dock), true);
  undo_action_ = add_action(actions::kUndo, sigc::mem_fun(*this, &MainWindow::on_undo));
  redo_action_ = add_action(actions::kRedo, sigc::mem_fun(*this, &MainWindow::on_redo));
  add_action(actions::kZoomIn, [this]() { canvas_.zoom_in(); });
  add_action(actions::kZoomOut, [this]() { canvas_.zoom_out(); });
  add_action(actions::kZoom100, [this]() { canvas_.set_zoom(1.0); });
  add_action(actions::kZoomFit, sigc::mem_fun(*this, &MainWindow::action_zoom_fit));
  grid_action_ = add_action_bool(
      actions::kToggleGrid, sigc::mem_fun(*this, &MainWindow::action_toggle_grid), false);
  snap_grid_action_ = add_action_bool(
      actions::kSnapGrid, sigc::mem_fun(*this, &MainWindow::action_snap_grid), false);
  cut_action_ = add_action(actions::kCut, sigc::mem_fun(*this, &MainWindow::action_cut));
  copy_action_ = add_action(actions::kCopy, sigc::mem_fun(*this, &MainWindow::action_copy));
  copy_merged_action_ = add_action(actions::kCopyMerged, sigc::mem_fun(*this, &MainWindow::action_copy_merged));
  add_action(actions::kPaste, sigc::mem_fun(*this, &MainWindow::action_paste));
  add_action(actions::kPasteIntoNew, sigc::mem_fun(*this, &MainWindow::action_paste_into_new));
  add_action(actions::kPasteAsLayer, sigc::mem_fun(*this, &MainWindow::action_paste_as_layer));
  add_action(actions::kNewScreenshot, sigc::mem_fun(*this, &MainWindow::action_new_screenshot));
  add_action(actions::kSaveWebp, sigc::mem_fun(*this, &MainWindow::action_save_webp));
  add_action(actions::kSaveIco, sigc::mem_fun(*this, &MainWindow::action_save_ico));
  fatbits_action_ = add_action_bool(
      actions::kFatbits, sigc::mem_fun(*this, &MainWindow::action_fatbits), false);
  pixel_perfect_action_ = add_action_bool(
      actions::kPixelPerfect, sigc::mem_fun(*this, &MainWindow::action_pixel_perfect), false);
  add_action(actions::kPerspective, sigc::mem_fun(*this, &MainWindow::action_perspective));
  delete_action_ = add_action(actions::kDelete, sigc::mem_fun(*this, &MainWindow::action_delete));
  duplicate_action_ = add_action(actions::kDuplicate, sigc::mem_fun(*this, &MainWindow::action_duplicate));
  add_action(actions::kSelectAll, sigc::mem_fun(*this, &MainWindow::action_select_all));
  deselect_action_ = add_action(actions::kDeselect, sigc::mem_fun(*this, &MainWindow::action_deselect));
  invert_action_ = add_action(actions::kInvertSelection,
                             sigc::mem_fun(*this, &MainWindow::action_invert_selection));
  add_action(actions::kCanvasSize, sigc::mem_fun(*this, &MainWindow::action_canvas_size));
  add_action(actions::kScale, sigc::mem_fun(*this, &MainWindow::action_scale));
  crop_action_ = add_action(actions::kCrop, sigc::mem_fun(*this, &MainWindow::action_crop));
  add_action(actions::kAutocrop, sigc::mem_fun(*this, &MainWindow::action_autocrop));
  add_action(actions::kRotate90, sigc::mem_fun(*this, &MainWindow::action_rotate_90));
  add_action(actions::kRotate180, sigc::mem_fun(*this, &MainWindow::action_rotate_180));
  add_action(actions::kRotateCcw, sigc::mem_fun(*this, &MainWindow::action_rotate_ccw));
  add_action(actions::kFlipH, sigc::mem_fun(*this, &MainWindow::action_flip_h));
  add_action(actions::kFlipV, sigc::mem_fun(*this, &MainWindow::action_flip_v));
  add_action(actions::kClear, sigc::mem_fun(*this, &MainWindow::action_clear));
  add_action(actions::kQuantize, sigc::mem_fun(*this, &MainWindow::action_quantize));
  add_action(actions::kPrint, sigc::mem_fun(*this, &MainWindow::action_print));
  add_action(actions::kLayerNew, sigc::mem_fun(*this, &MainWindow::action_layer_new));
  add_action(actions::kLayerDuplicate, sigc::mem_fun(*this, &MainWindow::action_layer_duplicate));
  layer_delete_action_ = add_action(actions::kLayerDelete,
                                    sigc::mem_fun(*this, &MainWindow::action_layer_delete));
  layer_raise_action_ = add_action(actions::kLayerRaise,
                                   sigc::mem_fun(*this, &MainWindow::action_layer_raise));
  layer_lower_action_ = add_action(actions::kLayerLower,
                                   sigc::mem_fun(*this, &MainWindow::action_layer_lower));
  layer_merge_action_ = add_action(actions::kLayerMergeDown,
                                   sigc::mem_fun(*this, &MainWindow::action_layer_merge_down));
  layer_flatten_action_ = add_action(actions::kLayerFlatten,
                                     sigc::mem_fun(*this, &MainWindow::action_layer_flatten));
  add_action(actions::kLayerProperties, sigc::mem_fun(*this, &MainWindow::action_layer_properties));
  add_action(actions::kCloseTab, sigc::mem_fun(*this, &MainWindow::action_close_tab));
  add_action(actions::kAdjustBrightness, sigc::mem_fun(*this, &MainWindow::action_adjust_brightness));
  add_action(actions::kAdjustInvert, sigc::mem_fun(*this, &MainWindow::action_adjust_invert));
  add_action(actions::kAdjustGrayscale, sigc::mem_fun(*this, &MainWindow::action_adjust_grayscale));
  add_action(actions::kAdjustHue, sigc::mem_fun(*this, &MainWindow::action_adjust_hue));
  add_action(actions::kAdjustPosterize, sigc::mem_fun(*this, &MainWindow::action_adjust_posterize));
  add_action(actions::kEffectBlur, sigc::mem_fun(*this, &MainWindow::action_effect_blur));
  add_action(actions::kEffectSharpen, sigc::mem_fun(*this, &MainWindow::action_effect_sharpen));
  add_action(actions::kEffectEmboss, sigc::mem_fun(*this, &MainWindow::action_effect_emboss));
  add_action(actions::kEffectTrace, sigc::mem_fun(*this, &MainWindow::action_effect_trace));
  add_action(actions::kEffectHalftone, sigc::mem_fun(*this, &MainWindow::action_effect_halftone));
  add_action(actions::kEffectDiffuse, sigc::mem_fun(*this, &MainWindow::action_effect_diffuse));
  add_action(actions::kEffectShadow, sigc::mem_fun(*this, &MainWindow::action_effect_shadow));
  add_action(actions::kEffectWind, sigc::mem_fun(*this, &MainWindow::action_effect_wind));
  add_action(actions::kEffectScanlines, sigc::mem_fun(*this, &MainWindow::action_effect_scanlines));
  repeat_action_ = add_action(actions::kRepeatEffect, sigc::mem_fun(*this, &MainWindow::action_repeat_effect));
  repeat_action_->set_enabled(false);
  scanlines_action_ = add_action_bool(
      actions::kViewScanlines, sigc::mem_fun(*this, &MainWindow::action_view_scanlines), false);
  add_action(actions::kSaveGif, sigc::mem_fun(*this, &MainWindow::action_save_gif));
  add_action(actions::kBrushWorkshop, sigc::mem_fun(*this, &MainWindow::action_brush_workshop));
  add_action(actions::kSelectionExpand, sigc::mem_fun(*this, &MainWindow::action_selection_expand));
  add_action(actions::kSelectionShrink, sigc::mem_fun(*this, &MainWindow::action_selection_shrink));
  add_action(actions::kSelectionBorder, sigc::mem_fun(*this, &MainWindow::action_selection_border));
  add_action(actions::kFreeRotate, sigc::mem_fun(*this, &MainWindow::action_free_rotate));
  add_action(actions::kSelectionBrush, sigc::mem_fun(*this, &MainWindow::action_selection_brush));
  add_action(actions::kClearBrush, sigc::mem_fun(*this, &MainWindow::action_clear_brush));
  add_action(actions::kPatternFromSelection,
             sigc::mem_fun(*this, &MainWindow::action_pattern_from_selection));
  add_action(actions::kPreferences, sigc::mem_fun(*this, &MainWindow::action_preferences));
  add_action(actions::kShortcuts, sigc::mem_fun(*this, &MainWindow::action_shortcuts));
  add_action(actions::kAbout, sigc::mem_fun(*this, &MainWindow::action_about));
  fullscreen_action_ = add_action_bool(
      actions::kFullscreen, sigc::mem_fun(*this, &MainWindow::action_fullscreen), false);
  revert_action_ = add_action(actions::kRevert, sigc::mem_fun(*this, &MainWindow::action_revert));
  add_action("recent-none", []() {});
  add_action(actions::kClearRecent, [this]() {
    prefs_.recent_files.clear();
    prefs_.save();
    rebuild_recent_menu();
  });

  // MacPaint toolbox set (+ keep ellipse-select/wand/picker/polyline/curve for shortcuts).
  tools_.emplace_back(create_lasso_tool());
  tools_.emplace_back(create_rect_select_tool());
  tools_.emplace_back(create_hand_tool());
  tools_.emplace_back(create_text_tool());
  tools_.emplace_back(create_fill_tool());
  tools_.emplace_back(create_spray_tool());
  tools_.emplace_back(create_brush_tool());
  tools_.emplace_back(create_pencil_tool());
  tools_.emplace_back(create_line_tool());
  tools_.emplace_back(create_eraser_tool());
  tools_.emplace_back(create_rectangle_tool());
  tools_.emplace_back(create_rectangle_fill_tool());
  tools_.emplace_back(create_rounded_rect_tool());
  tools_.emplace_back(create_rounded_rect_fill_tool());
  tools_.emplace_back(create_ellipse_tool());
  tools_.emplace_back(create_ellipse_fill_tool());
  tools_.emplace_back(create_freeform_tool());
  tools_.emplace_back(create_freeform_fill_tool());
  tools_.emplace_back(create_polygon_tool());
  tools_.emplace_back(create_polygon_fill_tool());
  tools_.emplace_back(create_ellipse_select_tool());
  tools_.emplace_back(create_magic_wand_tool());
  tools_.emplace_back(create_picker_tool());
  tools_.emplace_back(create_polyline_tool());
  tools_.emplace_back(create_curve_tool());
  tools_.emplace_back(create_pixelate_tool());
  tools_.emplace_back(create_stamp_tool());
  tools_.emplace_back(create_speech_bubble_tool());
  tools_.emplace_back(create_speech_bubble_fill_tool());
  for (auto& tool : tools_) {
    tool->set_host(this);
  }
  active_tool_ = tools_.front().get();

  add_events(Gdk::KEY_PRESS_MASK | Gdk::KEY_RELEASE_MASK);
  signal_key_press_event().connect(sigc::mem_fun(*this, &MainWindow::on_key_press), false);
  signal_key_release_event().connect(sigc::mem_fun(*this, &MainWindow::on_key_release), false);

  build_ui();
  apply_preferences();
  bind_document();
  set_active_tool("pencil");
  signal_window_state_event().connect([this](GdkEventWindowState* event) {
    if (fullscreen_action_ && event != nullptr) {
      const bool is_full = (event->new_window_state & GDK_WINDOW_STATE_FULLSCREEN) != 0;
      fullscreen_action_->set_state(Glib::Variant<bool>::create(is_full));
    }
    return false;
  });
  show_all();
  sync_view_actions();
  // Keep initial focus on the canvas so single-letter tool shortcuts work
  // (editable widgets in docks must not steal first focus).
  canvas_.focus_canvas();
  rebuild_tabs();
  update_chrome();
  rebuild_recent_menu();
  std::vector<Gtk::TargetEntry> targets;
  targets.emplace_back("text/uri-list");
  drag_dest_set(targets, Gtk::DEST_DEFAULT_ALL, Gdk::ACTION_COPY);
  signal_drag_data_received().connect(sigc::mem_fun(*this, &MainWindow::on_drag_data_received));
  recovery_timer_ = Glib::signal_timeout().connect_seconds(
      sigc::mem_fun(*this, &MainWindow::on_recovery_tick), 30);
  recovery_idle_conn_ = Glib::signal_idle().connect([this]() {
    offer_recovery();
    return false;
  });
}

MainWindow::~MainWindow() {
  toolbox_.set_tool_options(nullptr);
  recovery_timer_.disconnect();
  recovery_idle_conn_.disconnect();
  recenter_idle_conn_.disconnect();
  deferred_open_timer_.disconnect();
  // The notebook outlives workspace_ during member destruction. Its pages
  // are shown now, so removing them emits switch-page; that must not reach
  // a workspace that is already gone.
  tab_switch_conn_.disconnect();
  if (recovery_slot_) {
    std::lock_guard<std::mutex> lock(recovery_slot_->mu);
    recovery_slot_->window = nullptr;
  }
}

gboolean MainWindow::recovery_idle_cb(gpointer data) {
  std::unique_ptr<RecoveryIdle> args(static_cast<RecoveryIdle*>(data));
  MainWindow* window = nullptr;
  bool again = false;
  std::vector<RecoverySlot::Result> results;
  {
    std::lock_guard<std::mutex> lock(args->slot->mu);
    window = args->slot->window;
    args->slot->busy = false;
    results.swap(args->slot->results);
    again = window != nullptr && args->slot->pending;
    if (again) {
      args->slot->pending = false;
    }
  }
  if (window != nullptr) {
    // Mark a recovery file current only once it is really on disk. A failed
    // write leaves no fingerprint, so the next tick retries it.
    for (const auto& r : results) {
      window->recovery_sig_.record_result(r.id, r.sig, r.ok);
    }
  }
  if (again && window != nullptr) {
    window->start_recovery_save();
  }
  return G_SOURCE_REMOVE;
}

void MainWindow::build_ui() {
  auto model = load_menubar_model();
  menubar_menu_ = Glib::RefPtr<Gio::Menu>::cast_dynamic(model);
  sync_repeat_item();
  auto* menubar = Gtk::make_managed<Gtk::MenuBar>(model);
  auto mchildren = menubar->get_children();
  if (!mchildren.empty()) {
    if (auto* file_item = dynamic_cast<Gtk::MenuItem*>(mchildren[0])) {
      if (auto* file_menu = file_item->get_submenu()) {
        for (auto* child : file_menu->get_children()) {
          if (auto* item = dynamic_cast<Gtk::MenuItem*>(child)) {
            if (item->get_label().find("Recent") != Glib::ustring::npos) {
              recent_item_ = item;
              break;
            }
          }
        }
      }
    }
  }

  build_toolbar();

  canvas_.set_hexpand(true);
  canvas_.set_vexpand(true);

  // MacPaint order, then the tools that used to be keyboard-only. Icons are the
  // app's own symbolic SVGs.
  int catalog_count = 0;
  const ToolboxTool* catalog = toolbox_tools(catalog_count);
  for (int i = 0; i < catalog_count; ++i) {
    toolbox_.add_tool_button(catalog[i].id, catalog[i].tooltip, catalog[i].icon);
  }
  toolbox_.on_tool_chosen = [this](const std::string& id) {
    set_active_tool(id);
    canvas_.focus_canvas();
  };
  toolbox_.on_line_width_chosen = [this](int width) { set_stroke_size(width); };
  toolbox_.set_line_width(stroke_size_);
  toolbox_.on_brush_tip_chosen = [this](int index) { set_brush_tip(index); };
  toolbox_.set_brush_tip(brush_tip_);
  toolbox_.on_spray_radius_chosen = [this](int radius) { set_spray_radius(radius); };
  toolbox_.set_spray_radius(spray_radius_);
  toolbox_.on_swap_colors = [this]() { document().swap_colors(); };
  toolbox_.on_reset_colors = [this]() { document().reset_colors(); };
  toolbox_.on_edit_color = [this](bool background) { choose_color(background); };

  pattern_strip_.on_pattern_chosen = [this](int index) { set_pattern_index(index); };
  pattern_strip_.ensure_count(pattern_count());
  colors_panel_.on_load_palette = [this]() { action_palette_load(); };
  colors_panel_.on_save_palette = [this]() { action_palette_save(); };
  colors_panel_.on_extract_palette = [this]() { action_palette_extract(); };
  colors_panel_.on_swatch = [this](Color color, bool background) {
    if (background) {
      document().set_background(color);
    } else {
      document().set_foreground(color);
    }
  };

  constexpr int kRightDockWidth = 240;
  layers_frame_.set_shadow_type(Gtk::SHADOW_IN);
  history_frame_.set_shadow_type(Gtk::SHADOW_IN);
  colors_frame_.set_shadow_type(Gtk::SHADOW_IN);
  layers_frame_.add(layers_panel_);
  history_frame_.add(history_panel_);
  colors_frame_.add(colors_panel_);
  layers_panel_.set_hexpand(true);
  layers_panel_.set_vexpand(true);
  history_panel_.set_hexpand(true);
  history_panel_.set_vexpand(true);
  colors_panel_.set_hexpand(true);
  colors_panel_.set_valign(Gtk::ALIGN_END);

  right_sidebar_.set_size_request(kRightDockWidth, -1);
  layers_frame_.set_size_request(kRightDockWidth, -1);
  history_frame_.set_size_request(kRightDockWidth, -1);
  colors_frame_.set_size_request(kRightDockWidth, -1);

  right_sidebar_.set_spacing(2);
  right_sidebar_.set_hexpand(false);
  right_sidebar_.set_vexpand(true);
  right_sidebar_.set_halign(Gtk::ALIGN_FILL);
  right_sidebar_.set_valign(Gtk::ALIGN_FILL);
  // Top Layers (grows) / middle History / bottom Colors (not a notebook).
  right_sidebar_.pack_start(layers_frame_, Gtk::PACK_EXPAND_WIDGET);
  right_sidebar_.pack_start(history_frame_, Gtk::PACK_SHRINK);
  right_sidebar_.pack_start(colors_frame_, Gtk::PACK_SHRINK);

  // The dock's natural height (layers + history + the full palette) is taller
  // than a 768 px screen. Scrolling keeps every row reachable and lets the
  // window shrink. The minimum is the scrolled window's, not the child's.
  right_scroll_.set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  right_scroll_.set_propagate_natural_width(true);
  right_scroll_.set_propagate_natural_height(false);
  right_scroll_.set_min_content_width(kRightDockWidth);
  right_scroll_.set_max_content_width(kRightDockWidth);
  right_scroll_.set_min_content_height(120);
  right_scroll_.set_shadow_type(Gtk::SHADOW_NONE);
  right_scroll_.set_hexpand(false);
  right_scroll_.set_vexpand(true);
  right_scroll_.add(right_sidebar_);

  center_column_.set_spacing(0);
  center_column_.set_hexpand(true);
  center_column_.set_vexpand(true);
  canvas_.set_hexpand(true);
  canvas_.set_vexpand(true);
  pattern_strip_.set_hexpand(true);
  // Pattern strip spans under the canvas only (not under the right rail).
  center_column_.pack_start(canvas_, Gtk::PACK_EXPAND_WIDGET);
  center_column_.pack_start(pattern_strip_, Gtk::PACK_SHRINK);

  auto* left_sep = Gtk::make_managed<Gtk::Separator>(Gtk::ORIENTATION_VERTICAL);

  work_area_.pack_start(toolbox_, Gtk::PACK_SHRINK);
  work_area_.pack_start(*left_sep, Gtk::PACK_SHRINK);
  work_area_.pack_start(center_column_, Gtk::PACK_EXPAND_WIDGET);
  work_area_.pack_start(right_scroll_, Gtk::PACK_SHRINK);
  work_area_.set_hexpand(true);
  work_area_.set_vexpand(true);

  tab_bar_.set_scrollable(true);
  tab_bar_.set_show_border(false);
  tab_bar_.set_no_show_all(true);
  tab_switch_conn_ = tab_bar_.signal_switch_page().connect([this](Gtk::Widget*, guint page) {
    if (switching_tabs_) {
      return;
    }
    if (static_cast<int>(page) == workspace_.active_index()) {
      return;
    }
    if (!preserve_live_edits_for_tab_switch()) {
      switching_tabs_ = true;
      tab_bar_.set_current_page(workspace_.active_index());
      switching_tabs_ = false;
      return;
    }
    workspace_.set_active(static_cast<int>(page));
    attach_active_document();
  });

  root_.pack_start(*menubar, Gtk::PACK_SHRINK);
  root_.pack_start(toolbar_, Gtk::PACK_SHRINK);
  root_.pack_start(tab_bar_, Gtk::PACK_SHRINK);
  root_.pack_start(work_area_, Gtk::PACK_EXPAND_WIDGET);
  root_.pack_start(status_bar_, Gtk::PACK_SHRINK);

  canvas_.signal_pointer_moved().connect([this](double x, double y) {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    if (document_ptr() == nullptr || ix < 0 || iy < 0 || ix >= document().width() ||
        iy >= document().height()) {
      status_bar_.show_pointer_readout(x, y, "");
      return;
    }
    const Color color = canvas_.sample_pixel(ix, iy);
    char buffer[80];
    std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X", color.r, color.g, color.b);
    Glib::ustring text = buffer;
    if (color.a < 255) {
      char alpha[16];
      std::snprintf(alpha, sizeof(alpha), " a%d", color.a);
      text += alpha;
    }
    const int swatch = colors_panel_.swatch_index(color);
    if (swatch >= 0) {
      char hint[16];
      std::snprintf(hint, sizeof(hint), " p%d", swatch);
      text += hint;
    }
    status_bar_.show_pointer_readout(x, y, text);
  });
  canvas_.signal_pointer_left().connect(
      sigc::mem_fun(status_bar_, &StatusBar::clear_coordinates));
  canvas_.signal_view_changed().connect([this]() {
    if (document_ptr() != nullptr) {
      document().set_view_zoom(canvas_.zoom());
    }
    update_chrome();
  });
  canvas_.signal_fatbits_changed().connect([this](bool enabled) {
    prefs_.fatbits = enabled;
    prefs_.save();
    sync_view_actions();
    show_status(enabled ? "FatBits preview on" : "FatBits preview off");
  });

  add(root_);
}

void MainWindow::build_toolbar() {
  toolbar_.set_spacing(4);
  toolbar_.set_border_width(4);
  toolbar_.get_style_context()->add_class("toolbar");
  toolbar_.set_size_request(-1, 36);

  toolbar_.pack_start(*toolbar_button("document-new", "New", "app.new"), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*toolbar_button("document-open", "Open", "app.open"), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*toolbar_button("document-save", "Save", "app.save"), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL)), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*toolbar_button("edit-cut", "Cut", "win.cut"), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*toolbar_button("edit-copy", "Copy", "win.copy"), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*toolbar_button("edit-paste", "Paste", "win.paste"), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL)), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*toolbar_button("edit-undo", "Undo", "win.undo"), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*toolbar_button("edit-redo", "Redo", "win.redo"), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL)), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*toolbar_button("zoom-out", "Zoom out", "win.zoom-out"), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*toolbar_button("zoom-original", "100%", "win.zoom-100"), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*toolbar_button("zoom-in", "Zoom in", "win.zoom-in"), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL)), Gtk::PACK_SHRINK);
  toolbar_.pack_start(*toolbar_button("view-sidebar-end-symbolic", "Layers, history, and colors (F12)",
                                     "win.toggle-right-dock"),
                      Gtk::PACK_SHRINK);
}

Glib::RefPtr<Gio::MenuModel> MainWindow::load_menubar_model() {
  try {
    auto builder = Gtk::Builder::create_from_resource(
        "/org/lunduke/LundukePaint/ui/menus.xml");
    auto object = builder->get_object("menubar");
    auto menu = Glib::RefPtr<Gio::Menu>::cast_dynamic(object);
    if (!menu) {
      throw std::runtime_error("menus.xml is missing the 'menubar' object");
    }
    return menu;
  } catch (const Glib::Error& error) {
    std::cerr << "Failed to load menus.xml: " << error.what() << '\n';
    throw;
  }
}

void MainWindow::bind_document() {
  attach_active_document();
}

void MainWindow::detach_document() {
  // The panels keep a raw Document*. Clear them before the workspace frees the
  // document they point at, otherwise the refresh that canvas_.set_document()
  // triggers reads freed memory (this crashed every File > Open).
  canvas_.cancel_intro();
  layers_panel_.set_document(nullptr);
  history_panel_.set_document(nullptr);
  canvas_.set_document(nullptr);
}

void MainWindow::attach_active_document() {
  // Panels first: canvas_.set_document() emits view-changed, which runs
  // update_chrome(), which refreshes both panels.
  layers_panel_.set_document(document_ptr());
  history_panel_.set_document(document_ptr());
  canvas_.set_document(document_ptr());
  canvas_.apply_zoom(document().view_zoom());
  canvas_.set_tool(active_tool_);
  history_panel_.on_jump = [this](int index) { document().jump_history(index); };
  document().set_on_blocked([this](const char* message) { report_blocked(message); });
  document().set_on_disrupt([this](const char* action) { return disrupt_allowed(action); });
  document().set_on_changed([this]() {
    last_edit_us_ = g_get_monotonic_time();
    update_chrome();
  });
  document().set_on_selection([this]() { update_selection_status(); });
  document().set_on_invalidated([this](Rect rect) { canvas_.invalidate_rect(rect); });
  pattern_strip_.set_colors(document().foreground(), document().background());
  update_chrome();
}

void MainWindow::reset_canvas() {
  new_document(kDefaultWidth, kDefaultHeight, Color::white());
}

void MainWindow::new_document(int width, int height, Color background) {
  adopt_document(Document::create(width, height, background), false);
}

bool MainWindow::adopt_document(std::unique_ptr<Document> document, bool prefer_replace, LivePath path) {
  if (!document) {
    return false;
  }
  document->history().set_depth(prefs_.undo_limit);
  document->history().set_byte_cap(suggested_undo_bytes());
  if (document_ptr() != nullptr &&
      settle_tool_live(active_tool_, document_ptr(), path) == SettleResult::Blocked) {
    return false;
  }
  detach_document();
  if (prefer_replace && workspace_.count() == 1 && workspace_.is_placeholder(0)) {
    workspace_.replace_active(std::move(document));
  } else {
    workspace_.add(std::move(document));
  }
  attach_active_document();
  rebuild_tabs();
  return true;
}

void MainWindow::play_intro() {
  // Preference, default off. A fresh empty canvas stays blank until it is on.
  if (!prefs_.show_howdy || intro_played_) {
    return;
  }
  const Document* doc = workspace_.active_ptr();
  if (doc == nullptr || doc->dirty() || !doc->path().empty() || doc->history().can_undo()) {
    return;
  }
  intro_played_ = true;
  canvas_.start_intro();
}

void MainWindow::show_status(const Glib::ustring& message) {
  status_bar_.show_message(message);
}

void MainWindow::report_blocked(const char* message) {
  if (message == nullptr || message[0] == '\0' || blocked_dialog_) {
    return;
  }
  blocked_dialog_ = true;
  Gtk::MessageDialog err(*this, message, false, Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
  err.run();
  blocked_dialog_ = false;
}

bool MainWindow::preserve_live_edits_for_tab_switch() {
  if (active_tool_ == nullptr || document_ptr() == nullptr) {
    return true;
  }
  return settle_tool_live(active_tool_, document_ptr(), LivePath::TabSwitch) != SettleResult::Blocked;
}

bool MainWindow::disrupt_allowed(const char* action) {
  LivePath path = LivePath::LayerChange;
  if (action != nullptr) {
    const std::string name(action);
    if (name == "undo") {
      path = LivePath::Undo;
    } else if (name == "redo") {
      path = LivePath::Redo;
    } else if (name == "history-jump") {
      path = LivePath::HistoryJump;
    } else if (name == "layer-add") {
      path = LivePath::LayerAdd;
    } else if (name == "layer-delete") {
      path = LivePath::LayerDelete;
    } else if (name == "layer-move") {
      path = LivePath::LayerMove;
    } else if (name == "layer-lock") {
      path = LivePath::LayerLock;
    } else if (name == "paste") {
      path = LivePath::Paste;
    }
  }
  if (settle_tool_live(active_tool_, document_ptr(), path) == SettleResult::Blocked) {
    if (path == LivePath::Undo || path == LivePath::Redo || path == LivePath::HistoryJump) {
      show_status("Finish or cancel the in-progress edit first");
    }
    return false;
  }
  return true;
}

bool MainWindow::other_documents_dirty(const Document* except) const {
  for (int i = 0; i < workspace_.count(); ++i) {
    if (&workspace_.at(i) == except) {
      continue;
    }
    if (workspace_.at(i).dirty()) {
      return true;
    }
  }
  return false;
}

void MainWindow::clear_document_recovery(const Document& document) {
  crash_recovery::clear_file(crash_recovery::autosave_path_for(document.recovery_id()));
  if (!other_documents_dirty(&document)) {
    crash_recovery::clear();
  }
}

void MainWindow::set_active_tool(const std::string& id) {
  Tool* found = nullptr;
  for (auto& tool : tools_) {
    if (id == tool->id()) {
      found = tool.get();
      break;
    }
  }
  if (found == nullptr || found == active_tool_) {
    if (found != nullptr) {
      toolbox_.set_active_tool(id);
      toolbox_.set_tool_options(found->options_widget());
    }
    return;
  }
  if (active_tool_ != nullptr) {
    if (settle_tool_live(active_tool_, document_ptr(), LivePath::ToolChange) == SettleResult::Blocked) {
      toolbox_.set_active_tool(active_tool_->id());
      toolbox_.set_tool_options(active_tool_->options_widget());
      return;
    }
    const bool floating = document_ptr() != nullptr && document().selection().floating();
    if (!floating && active_tool_->is_stroking() && !active_tool_->uses_tool_layer()) {
      active_tool_->on_cancel();
    } else {
      active_tool_->release_pointer();
    }
    previous_tool_ = active_tool_;
  }
  active_tool_ = found;
  canvas_.set_tool(active_tool_);
  toolbox_.set_active_tool(id);
  active_tool_->sync_options_from_document();
  toolbox_.set_tool_options(active_tool_->options_widget());
  status_bar_.set_hint(active_tool_->hint());
}

void MainWindow::set_stroke_size(int size) {
  if (size < 1) {
    size = 1;
  }
  stroke_size_ = size;
  toolbox_.set_line_width(stroke_size_);
}

void MainWindow::set_pattern_index(int index) {
  pattern_index_ = clamp_pattern_index(index);
  pattern_strip_.set_pattern_index(pattern_index_);
}

const Pattern& MainWindow::active_pattern() const {
  return pattern_at(pattern_index_);
}

void MainWindow::set_brush_tip(int index) {
  brush_tip_ = clamp_brush_tip_index(index);
  brush_tip_px_ = brush_tip_at(brush_tip_).size;
  toolbox_.set_brush_tip(brush_tip_);
  toolbox_.set_brush_px(brush_tip_px_);
  if (active_tool_ != nullptr) {
    active_tool_->set_size_readout(brush_tip_px_);
  }
  // The tip picker is its own control. It must not move the line-width mark
  // onto a size that stack cannot show.
  const BrushTip tip = brush_tip_at(brush_tip_);
  set_stroke_size(stroke_after_selecting_brush_tip(stroke_size_, std::max(1, tip.size)));
}

void MainWindow::set_spray_radius(int radius) {
  if (radius < 1) {
    radius = 1;
  }
  spray_radius_ = radius;
  toolbox_.set_spray_radius(spray_radius_);
}

void MainWindow::set_brush_antialias(bool enabled) {
  brush_aa_ = enabled;
}

void MainWindow::set_fill_tolerance(int tolerance) {
  if (tolerance < 0) {
    tolerance = 0;
  }
  fill_tolerance_ = tolerance;
}

void MainWindow::invalidate_canvas(Rect rect) {
  canvas_.invalidate_rect(rect);
}

void MainWindow::return_to_previous_tool() {
  if (previous_tool_ != nullptr) {
    set_active_tool(previous_tool_->id());
  }
}

Color MainWindow::sample_canvas(int x, int y) const {
  return canvas_.sample_pixel(x, y);
}

void MainWindow::show_status_hint(const char* message) {
  if (message != nullptr) {
    show_status(message);
  }
}

bool MainWindow::canvas_to_screen(int canvas_x, int canvas_y, int& screen_x, int& screen_y) {
  return canvas_.canvas_to_screen(canvas_x, canvas_y, screen_x, screen_y);
}

void MainWindow::on_undo() {
  if (document_ptr() != nullptr && document().pending_transform()) {
    document().cancel_floating();
    canvas_.invalidate_all();
    update_chrome();
    return;
  }
  document().undo();
}

void MainWindow::on_redo() {
  document().redo();
}

void MainWindow::update_selection_status() {
  if (document_ptr() == nullptr) {
    return;
  }
  const Selection& sel = document().selection();
  const bool has_sel = !sel.empty();
  if (cut_action_) {
    cut_action_->set_enabled(has_sel);
  }
  if (copy_action_) {
    copy_action_->set_enabled(has_sel);
  }
  if (delete_action_) {
    delete_action_->set_enabled(has_sel);
  }
  if (duplicate_action_) {
    duplicate_action_->set_enabled(has_sel && !sel.inverted());
  }
  if (deselect_action_) {
    deselect_action_->set_enabled(has_sel);
  }
  if (crop_action_) {
    crop_action_->set_enabled(has_sel && !sel.inverted());
  }
  if (has_sel) {
    const Rect b = sel.bounds();
    status_bar_.set_selection_size(b.w, b.h, true);
  } else {
    status_bar_.set_selection_size(0, 0, false);
  }
}

void MainWindow::update_chrome() {
  update_title();
  undo_action_->set_enabled(document().history().can_undo());
  redo_action_->set_enabled(document().history().can_redo());
  const Selection& sel = document().selection();
  const bool has_sel = !sel.empty();
  cut_action_->set_enabled(has_sel);
  copy_action_->set_enabled(has_sel);
  if (copy_merged_action_) {
    copy_merged_action_->set_enabled(true);
  }
  if (revert_action_) {
    revert_action_->set_enabled(!document().path().empty());
  }
  delete_action_->set_enabled(has_sel);
  duplicate_action_->set_enabled(has_sel && !sel.inverted());
  deselect_action_->set_enabled(has_sel);
  invert_action_->set_enabled(true);
  crop_action_->set_enabled(has_sel && !sel.inverted());
  if (has_sel) {
    const Rect b = sel.bounds();
    status_bar_.set_selection_size(b.w, b.h, true);
  } else {
    status_bar_.set_selection_size(0, 0, false);
  }
  status_bar_.set_canvas_size(document().width(), document().height());
  status_bar_.set_zoom(canvas_.zoom());
  status_bar_.set_modified(document().dirty());
  if (active_tool_ != nullptr) {
    status_bar_.set_hint(active_tool_->hint());
    active_tool_->on_document_changed();
  }
  pattern_strip_.set_colors(document().foreground(), document().background());
  colors_panel_.set_colors(document().foreground(), document().background());
  toolbox_.set_colors(document().foreground(), document().background());
  canvas_.refresh_size();
  layers_panel_.refresh();
  history_panel_.refresh();
  const int nlayers = document().layers().count();
  const int active = document().layers().active_index();
  layer_delete_action_->set_enabled(nlayers > 1);
  layer_raise_action_->set_enabled(active + 1 < nlayers);
  layer_lower_action_->set_enabled(active > 0);
  layer_merge_action_->set_enabled(active > 0);
  layer_flatten_action_->set_enabled(nlayers > 1);
  update_tab_labels();
  if (document_ptr() != nullptr && document().history().consume_drop_notice()) {
    show_status(kUndoDroppedNotice);
  }
}

void MainWindow::update_title() {
  Glib::ustring name = "Untitled";
  if (!document().path().empty()) {
    name = Glib::path_get_basename(document().path());
  }
  if (document().dirty()) {
    name += "*";
  }
  set_title(name + " — " + actions::kProductName);
}

void MainWindow::choose_color(bool background) {
  Gtk::ColorChooserDialog dialog(background ? "Background color" : "Foreground color");
  dialog.set_transient_for(*this);
  dialog.set_use_alpha(true);
  const Color current = background ? document().background() : document().foreground();
  Gdk::RGBA rgba;
  rgba.set_rgba(current.r / 255.0, current.g / 255.0, current.b / 255.0, current.a / 255.0);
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
  if (background) {
    document().set_background(color);
  } else {
    document().set_foreground(color);
  }
}

bool MainWindow::focus_is_editable() const {
  auto* focus = get_focus();
  if (focus == nullptr) {
    return false;
  }
  return GTK_IS_EDITABLE(focus->gobj());
}

bool MainWindow::on_key_press(GdkEventKey* event) {
  if (save_blocks_input_) {
    return true;
  }
  if (event == nullptr) {
    return false;
  }
  canvas_.skip_intro();  // skip mid-animation; a finished howdy stays
  if (event->keyval == GDK_KEY_Escape && active_tool_ != nullptr && active_tool_->captures_keys()) {
    active_tool_->on_cancel();
    return true;
  }
  const bool texting =
      active_tool_ != nullptr && active_tool_->captures_keys() && !focus_is_editable();
  auto mods_of = [](guint state) {
    unsigned mods = 0;
    if ((state & GDK_SHIFT_MASK) != 0) {
      mods |= Modifier::Shift;
    }
    if ((state & GDK_CONTROL_MASK) != 0) {
      mods |= Modifier::Ctrl;
    }
    if ((state & GDK_MOD1_MASK) != 0) {
      mods |= Modifier::Alt;
    }
    return mods;
  };
  if (event->keyval == GDK_KEY_space) {
    if (texting) {
      const std::string typed = event->string != nullptr ? event->string : " ";
      return active_tool_->on_key(event->keyval, mods_of(event->state), typed);
    }
    canvas_.set_space_down(true);
    return false;
  }
  if (focus_is_editable()) {
    return false;
  }
  if (event->keyval == GDK_KEY_Escape) {
    const bool busy =
        active_tool_ != nullptr && (active_tool_->is_stroking() || active_tool_->captures_keys());
    const bool floating = document_ptr() != nullptr && document().selection().floating();
    switch (escape_target(busy, floating)) {
      case EscapeTarget::ToolCancel:
        active_tool_->on_cancel();
        return true;
      case EscapeTarget::FloatCancel:
        document().cancel_floating();
        return true;
      case EscapeTarget::Deselect:
        action_deselect();
        return true;
    }
  }
  if (document_ptr() != nullptr && document().selection().floating() &&
      (event->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) == 0) {
    int dx = 0;
    int dy = 0;
    if (event->keyval == GDK_KEY_Left) {
      dx = -1;
    } else if (event->keyval == GDK_KEY_Right) {
      dx = 1;
    } else if (event->keyval == GDK_KEY_Up) {
      dy = -1;
    } else if (event->keyval == GDK_KEY_Down) {
      dy = 1;
    }
    if (dx != 0 || dy != 0) {
      if ((event->state & GDK_SHIFT_MASK) != 0) {
        dx *= 10;
        dy *= 10;
      }
      document().nudge_floating(dx, dy);
      return true;
    }
  }
  if (event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter) {
    const bool shift = (event->state & GDK_SHIFT_MASK) != 0;
    if (!(texting && shift)) {
      if (active_tool_ != nullptr && active_tool_->on_commit()) {
        return true;
      }
    }
  }
  if (texting) {
    const bool ctrl = (event->state & GDK_CONTROL_MASK) != 0;
    const bool alt = (event->state & GDK_MOD1_MASK) != 0;
    const bool paste = ctrl && !alt && (event->keyval == GDK_KEY_v || event->keyval == GDK_KEY_V);
    const bool shift_insert =
        !ctrl && !alt && (event->state & GDK_SHIFT_MASK) != 0 && event->keyval == GDK_KEY_Insert;
    if ((!ctrl && !alt) || paste || shift_insert) {
      const std::string typed = event->string != nullptr ? event->string : "";
      if (active_tool_->on_key(event->keyval, mods_of(event->state), typed)) {
        return true;
      }
    }
    // Plain keys must not fall through to tool shortcuts while a text box is
    // open. Accelerators (Ctrl/Alt, other than paste) still propagate.
    if (!ctrl && !alt) {
      return false;
    }
  }
  if (event->keyval == GDK_KEY_bracketleft || event->keyval == GDK_KEY_bracketright) {
    step_tool_size(event->keyval == GDK_KEY_bracketright ? 1 : -1);
    return true;
  }
  if ((event->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) != 0) {
    return false;
  }
  const guint32 ch = gdk_keyval_to_unicode(gdk_keyval_to_upper(event->keyval));
  std::vector<ToolKey> keys;
  keys.reserve(tools_.size());
  for (const auto& tool : tools_) {
    keys.push_back(ToolKey{tool->id(), tool->shortcut()});
  }
  const CanvasKeyResult resolved = resolve_canvas_key(
      static_cast<char>(ch), keys.data(), static_cast<int>(keys.size()),
      active_tool_ != nullptr ? active_tool_->id() : nullptr);
  if (resolved.action == CanvasKeyAction::SwapColors) {
    document().swap_colors();
    return true;
  }
  if (resolved.action == CanvasKeyAction::ResetColors) {
    document().reset_colors();
    return true;
  }
  if (resolved.action == CanvasKeyAction::SelectTool && resolved.tool_id != nullptr) {
    set_active_tool(resolved.tool_id);
    return true;
  }
  return false;
}

bool MainWindow::on_key_release(GdkEventKey* event) {
  if (event != nullptr && event->keyval == GDK_KEY_space) {
    canvas_.set_space_down(false);
  }
  return false;
}

void MainWindow::on_toggle_right_dock() {
  right_sidebar_.set_visible(!right_sidebar_.get_visible());
  sync_view_actions();
  // Dock show/hide changes the canvas pane size; force a resize pass then re-center.
  queue_resize();
  recenter_idle_conn_.disconnect();
  recenter_idle_conn_ = Glib::signal_idle().connect([this]() {
    canvas_.recenter_in_viewport();
    return false;
  });
}

void MainWindow::action_new() {
  NewImageDialog dialog(*this, prefs_.default_width, prefs_.default_height);
  if (dialog.run() != Gtk::RESPONSE_OK) {
    return;
  }
  const int width = dialog.image_width();
  const int height = dialog.image_height();
  if (width < 1 || height < 1) {
    return;
  }
  if (width > kHardMaxSide || height > kHardMaxSide) {
    Gtk::MessageDialog refuse(*this, "Images cannot be larger than 16384 pixels on a side.", false,
                              Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
    refuse.run();
    return;
  }
  if (dialog.oversized()) {
    Gtk::MessageDialog warn(*this,
                            "This canvas is larger than 8192 pixels on a side and may use a lot of memory.",
                            false, Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK_CANCEL, true);
    if (warn.run() != Gtk::RESPONSE_OK) {
      return;
    }
  }
  new_document(width, height, dialog.background_color());
  show_status("New canvas");
}

void MainWindow::action_open() {
  const std::string path = choose_open_path();
  if (path.empty()) {
    return;
  }
  open_path(path);
}

bool MainWindow::open_path(const std::string& path, bool force_replace) {
  if (path.empty()) {
    return false;
  }
  if (format_from_path(path) == ImageFormat::Ora) {
    LoadedOra loaded = load_ora(path);
    if (!loaded.ok()) {
      Gtk::MessageDialog err(*this, "Could not open OpenRaster file.", false, Gtk::MESSAGE_ERROR,
                             Gtk::BUTTONS_OK, true);
      err.set_secondary_text(loaded.error);
      err.run();
      return false;
    }
    if (loaded.warn_size) {
      Gtk::MessageDialog warn(*this,
                              "This image is larger than 8192 pixels on a side and may use a lot of memory.",
                              false, Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK_CANCEL, true);
      if (warn.run() != Gtk::RESPONSE_OK) {
        return false;
      }
    }
    if (loaded.warn_layers) {
      Gtk::MessageDialog warn(*this, "This file has more than 64 layers and may use a lot of memory.",
                              false, Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK_CANCEL, true);
      if (warn.run() != Gtk::RESPONSE_OK) {
        return false;
      }
    }
    std::vector<std::unique_ptr<Layer>> layers;
    layers.reserve(loaded.layers.size());
    for (const auto& snap : loaded.layers) {
      layers.push_back(layer_from_snapshot(snap));
    }
    auto doc = Document::create(loaded.width, loaded.height, Color::transparent(),
                                loaded.layers.front().name);
    doc->replace_stack(loaded.width, loaded.height, std::move(layers),
                       static_cast<int>(loaded.layers.size()) - 1);
    if (loaded.has_stack) {
      doc->set_ora_stack(loaded.stack);
    }
    doc->set_path(path);
    doc->mark_clean();
    if (force_replace) {
      if (active_tool_ != nullptr) {
        active_tool_->on_cancel();
      }
      doc->history().set_depth(prefs_.undo_limit);
      detach_document();
      workspace_.replace_active(std::move(doc));
      attach_active_document();
      rebuild_tabs();
    } else if (!adopt_document(std::move(doc), true, LivePath::Open)) {
      return false;
    }
    remember_recent(path);
    show_status("Opened " + Glib::path_get_basename(path));
    return true;
  }
  // 0.9.5-2: warn about a large image from its header, before the pixels
  // are decoded, and decode nothing on Cancel. Sizes over the hard limit are
  // refused by load_flat_image itself, also from the header.
  bool size_warned = false;
  {
    int header_w = 0;
    int header_h = 0;
    if (flat_image_header_size(path, header_w, header_h) && header_w <= kHardMaxSide &&
        header_h <= kHardMaxSide && (header_w > kSoftMaxSide || header_h > kSoftMaxSide)) {
      Gtk::MessageDialog warn(*this,
                              "This image is larger than 8192 pixels on a side and may use a lot of memory.",
                              false, Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK_CANCEL, true);
      if (warn.run() != Gtk::RESPONSE_OK) {
        return false;
      }
      size_warned = true;
    }
  }
  LoadedImage loaded = load_flat_image(path);
  if (!loaded.ok()) {
    Gtk::MessageDialog err(*this, "Could not open image.", false, Gtk::MESSAGE_ERROR,
                           Gtk::BUTTONS_OK, true);
    err.set_secondary_text(loaded.error);
    err.run();
    return false;
  }
  if (loaded.animated) {
    Gtk::MessageDialog warn(*this,
                            "This GIF has more than one frame. Only the first frame was opened.",
                            false, Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK, true);
    warn.run();
  }
  if (!size_warned && (loaded.width > kSoftMaxSide || loaded.height > kSoftMaxSide)) {
    // Only when the header gave no size: the decoded size is the fallback.
    Gtk::MessageDialog warn(*this,
                            "This image is larger than 8192 pixels on a side and may use a lot of memory.",
                            false, Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK_CANCEL, true);
    if (warn.run() != Gtk::RESPONSE_OK) {
      return false;
    }
  }
  auto doc = Document::create(loaded.width, loaded.height, Color::transparent(), loaded.layer_name);
  doc->layers().active_layer().write_rect(Rect{0, 0, loaded.width, loaded.height},
                                          loaded.rgba.data());
  doc->set_path(path);
  doc->mark_clean();
  if (force_replace) {
    if (active_tool_ != nullptr) {
      active_tool_->on_cancel();
    }
    doc->history().set_depth(prefs_.undo_limit);
    detach_document();
    workspace_.replace_active(std::move(doc));
    attach_active_document();
    rebuild_tabs();
  } else if (!adopt_document(std::move(doc), true, LivePath::Open)) {
    return false;
  }
  remember_recent(path);
  show_status("Opened " + Glib::path_get_basename(path));
  return true;
}
bool MainWindow::opens_must_wait() const {
  if (busy_depth_ > 0) {
    return true;
  }
  // gtk_dialog_run() makes every Paint dialog modal, including the file
  // choosers and message boxes, so a visible modal toplevel means a dialog
  // (and its nested main loop) is up.
  bool modal = false;
  GList* tops = gtk_window_list_toplevels();
  for (GList* item = tops; item != nullptr; item = item->next) {
    GtkWindow* top = GTK_WINDOW(item->data);
    if (static_cast<const void*>(top) != static_cast<const void*>(gobj()) &&
        gtk_widget_get_visible(GTK_WIDGET(top)) && gtk_window_get_modal(top)) {
      modal = true;
      break;
    }
  }
  g_list_free(tops);
  return modal;
}

void MainWindow::request_open(const std::string& path) {
  if (path.empty()) {
    return;
  }
  if (deferred_opens_.empty() && !opens_must_wait()) {
    open_path(path);
    return;
  }
  deferred_opens_.push_back(path);
  if (!deferred_open_timer_.connected()) {
    deferred_open_timer_ = Glib::signal_timeout().connect(
        sigc::mem_fun(*this, &MainWindow::drain_deferred_opens), 100);
  }
}

bool MainWindow::drain_deferred_opens() {
  // One path per tick, in arrival order. An open that shows its own dialog
  // holds the rest until that dialog closes.
  if (deferred_opens_.empty()) {
    return false;
  }
  if (opens_must_wait()) {
    return true;
  }
  const std::string path = deferred_opens_.front();
  deferred_opens_.erase(deferred_opens_.begin());
  open_path(path);
  return !deferred_opens_.empty();
}

bool MainWindow::snapshot_still_current() {
  return save_snapshot_valid_ && document_ptr() != nullptr &&
         document().edit_serial() == save_snapshot_serial_;
}

bool MainWindow::rebind_save_target(bool file_written) {
  if (save_bound_ == nullptr || save_bound_ == document_ptr()) {
    return true;
  }
  const int index = workspace_.index_of(save_bound_);
  if (index < 0) {
    Gtk::MessageDialog err(*this, "The picture being saved was closed.", false, Gtk::MESSAGE_ERROR,
                           Gtk::BUTTONS_OK, true);
    err.set_secondary_text(closed_during_save_detail(file_written));
    err.run();
    return false;
  }
  detach_document();
  workspace_.set_active(index);
  attach_active_document();
  switching_tabs_ = true;
  tab_bar_.set_current_page(index);
  switching_tabs_ = false;
  return true;
}

void MainWindow::action_save() {
  // Same resolver as Save As. A writable known extension is written as
  // itself. Anything else (no name, no extension, an unknown suffix, or a
  // format Paint only reads such as GIF) opens Save As, which proposes PNG.
  if (save_needs_chooser(document().path())) {
    action_save_as();
    return;
  }
  const SaveBinding binding(*this);
  const SaveTarget target = resolve_save_target(document().path(), ImageFormat::Unknown);
  if (target.format == ImageFormat::Ora) {
    document().clear_companion_ora_path();
  }
  if (save_to_path(target.path, target.format)) {
    if (!rebind_save_target(true)) {
      return;
    }
    if (!save_companion_ora()) {
      update_chrome();
      return;
    }
    if (!rebind_save_target(true)) {
      return;
    }
    if (target.path != document().path()) {
      document().set_path(target.path);
    }
    if (flat_save_marks_clean(target.format, snapshot_still_current())) {
      document().mark_clean();
      clear_document_recovery(document());
    }
    remember_recent(document().path());
    update_chrome();
    show_status("Saved");
  }
}

void MainWindow::action_save_as() {
  // 0.9.5-2: everything below writes the document that was active when Save
  // As started, even if something switched tabs while a dialog was up.
  const SaveBinding binding(*this);
  std::string path;
  ImageFormat format = ImageFormat::Ora;
  if (!choose_save_path(path, format)) {
    return;
  }
  if (!rebind_save_target()) {
    return;
  }
  bool also_ora = false;
  std::string ora_path;
  const bool multi = document().layers().count() > 1;
  const bool transparent = format != ImageFormat::Ora && flat_export_transparent();
  if (flat_save_needs_warning(format, multi, transparent)) {
    const std::string message = flat_save_message(format, multi, transparent);
    Gtk::MessageDialog warn(*this, message, false, Gtk::MESSAGE_WARNING, Gtk::BUTTONS_NONE, true);
    warn.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
    if (multi) {
      ora_path = companion_ora_path(path);
      const std::string ora_name = Glib::path_get_basename(ora_path);
      warn.set_secondary_text("Flatten and keep .ora also saves the layers as \"" + ora_name +
                              "\" and updates that file each time you save.");
      warn.add_button("Flatten only", Gtk::RESPONSE_NO);
      warn.add_button("Flatten and keep .ora", Gtk::RESPONSE_YES);
      warn.set_default_response(Gtk::RESPONSE_NO);
    } else {
      warn.add_button("_OK", Gtk::RESPONSE_OK);
      warn.set_default_response(Gtk::RESPONSE_OK);
    }
    const int response = warn.run();
    if (response == Gtk::RESPONSE_CANCEL || response == Gtk::RESPONSE_DELETE_EVENT) {
      return;
    }
    if (!rebind_save_target()) {
      return;
    }
    also_ora = response == Gtk::RESPONSE_YES;
    if (also_ora) {
      const bool exists = Glib::file_test(ora_path, Glib::FILE_TEST_EXISTS);
      const bool own =
          ora_path == document().path() || ora_path == document().companion_ora_path();
      if (ora_companion_needs_confirm(exists, own)) {
        const std::string ora_name = Glib::path_get_basename(ora_path);
        Gtk::MessageDialog overwrite(*this,
                                     "A file named \"" + ora_name + "\" already exists. Replace it?",
                                     false, Gtk::MESSAGE_QUESTION, Gtk::BUTTONS_NONE, true);
        overwrite.set_secondary_text("Flatten and keep .ora would replace this file with the layers of the picture you are saving.");
        overwrite.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
        overwrite.add_button("_Replace", Gtk::RESPONSE_ACCEPT);
        overwrite.set_default_response(Gtk::RESPONSE_CANCEL);
        if (overwrite.run() != Gtk::RESPONSE_ACCEPT) {
          return;
        }
        if (!rebind_save_target()) {
          return;
        }
      }
    }
  }
  if (format == ImageFormat::Ora || !also_ora) {
    document().clear_companion_ora_path();
  }
  if (save_to_path(path, format, true)) {
    if (!rebind_save_target(true)) {
      return;
    }
    // Save as GIF is an export. The document path and the unsaved marker stay.
    if ((format == ImageFormat::Gif || format == ImageFormat::Webp || format == ImageFormat::Ico) &&
        !also_ora) {
      show_status(format == ImageFormat::Gif    ? "Exported GIF"
                  : format == ImageFormat::Webp ? "Exported WebP"
                                                : "Exported ICO");
      update_chrome();
      return;
    }
    bool ora_ok = true;
    if (also_ora) {
      document().set_companion_ora_path(ora_path);
      std::string error;
      ora_ok = save_ora(ora_path, document(), error);
      if (!ora_ok) {
        Gtk::MessageDialog err(*this, "Saved the flat file, but could not write the .ora copy.",
                               false, Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK, true);
        err.set_secondary_text(error);
        err.run();
        if (!rebind_save_target(true)) {
          return;
        }
      }
    }
    const KeepOraDecision kept = decide_keep_ora(true, also_ora, ora_ok);
    if (!kept.adopt_path) {
      update_chrome();
      return;
    }
    document().set_path(path);
    if (kept.mark_clean && flat_save_marks_clean(format, snapshot_still_current())) {
      document().mark_clean();
      if (kept.clear_recovery) {
        clear_document_recovery(document());
      }
    }
    remember_recent(path);
    update_chrome();
    show_status("Saved");
  }
}

bool MainWindow::active_document_holds_live_work(const Document* document) {
  if (document == nullptr || document != document_ptr()) {
    return false;
  }
  return live_edit_blocks_silent_close(classify_live(active_tool_, document));
}

bool MainWindow::confirm_close() {
  const int original = workspace_.active_index();
  std::vector<int> order;
  order.reserve(static_cast<std::size_t>(workspace_.count()));
  if (original >= 0) {
    order.push_back(original);
  }
  for (int i = 0; i < workspace_.count(); ++i) {
    if (i != original) {
      order.push_back(i);
    }
  }
  for (int i : order) {
    if (i < 0 || i >= workspace_.count()) {
      continue;
    }
    Document& doc = workspace_.at(i);
    if (!doc.dirty() && !active_document_holds_live_work(&doc)) {
      continue;
    }
    if (!confirm_lose_document(doc)) {
      if (workspace_.active_index() != original && original >= 0 && original < workspace_.count()) {
        workspace_.set_active(original);
        attach_active_document();
      }
      return false;
    }
  }
  return true;
}

bool MainWindow::on_delete_event(GdkEventAny* event) {
  if (opens_must_wait()) {
    GList* tops = gtk_window_list_toplevels();
    for (GList* item = tops; item != nullptr; item = item->next) {
      GtkWindow* top = GTK_WINDOW(item->data);
      if (static_cast<const void*>(top) != static_cast<const void*>(gobj()) &&
          gtk_widget_get_visible(GTK_WIDGET(top)) && gtk_window_get_modal(top)) {
        gtk_window_present(top);
        break;
      }
    }
    g_list_free(tops);
    return true;
  }
  if (!confirm_close()) {
    return true;
  }
  return Gtk::ApplicationWindow::on_delete_event(event);
}

bool MainWindow::confirm_lose_changes() {
  return confirm_lose_document(document());
}

bool MainWindow::confirm_lose_document(Document& document) {
  if (!document.dirty() && !active_document_holds_live_work(&document)) {
    return true;
  }
  Glib::ustring name = document.path().empty() ? "Untitled" : Glib::path_get_basename(document.path());
  Gtk::MessageDialog dialog(*this, "Save changes to " + name + "?", false,
                            Gtk::MESSAGE_QUESTION, Gtk::BUTTONS_NONE, true);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Discard", Gtk::RESPONSE_NO);
  dialog.add_button("_Save", Gtk::RESPONSE_YES);
  const int response = dialog.run();
  CloseAnswer answer = CloseAnswer::Cancel;
  if (response == Gtk::RESPONSE_YES) {
    answer = CloseAnswer::Save;
  } else if (response == Gtk::RESPONSE_NO) {
    answer = CloseAnswer::Discard;
  }
  const LiveEditAction edit = live_edit_for_close(answer);
  if (edit == LiveEditAction::Leave) {
    return false;
  }
  const int idx = workspace_.index_of(&document);
  const bool is_active = idx >= 0 && idx == workspace_.active_index();
  // 0.9.5-2: GIF and other read-only formats need Save As too, so Save in
  // this prompt never dead-ends on "GIF save is not supported".
  const bool needs_chooser = save_needs_chooser(document.path());
  const CloseSavePlan plan = plan_close_save(answer, needs_chooser, false);
  if (plan.discard_edit) {
    if (is_active && active_tool_ != nullptr) {
      active_tool_->on_cancel();
    }
    crash_recovery::clear_file(crash_recovery::autosave_path_for(document.recovery_id()));
    crash_recovery::clear_after_discard(other_documents_dirty(&document));
    return true;
  }
  if (!plan.commit_then_write && answer != CloseAnswer::Save) {
    return false;
  }
  // A path is not known yet when Save As must run. Stamp only inside
  // save_to_path, after the chooser has accepted a name.
  if (!is_active && idx >= 0) {
    if (!preserve_live_edits_for_tab_switch()) {
      return false;
    }
    workspace_.set_active(idx);
    attach_active_document();
  }
  action_save();
  return !document.dirty();
}

bool MainWindow::layer_has_transparency() const {
  return flat_export_transparent();
}

bool MainWindow::flat_export_transparent() const {
  std::vector<std::uint8_t> flat;
  composite_visible(flat);
  const int n = document().width() * document().height();
  for (int i = 0; i < n; ++i) {
    if (flat[static_cast<std::size_t>(i) * 4 + 3] != 255) {
      return true;
    }
  }
  if (document().selection().floating() && document().selection().float_pixels() != nullptr) {
    const int fw = document().selection().float_w();
    const int fh = document().selection().float_h();
    const std::uint8_t* pixels = document().selection().float_pixels();
    const std::uint8_t* coverage = document().selection().float_coverage();
    for (int i = 0; i < fw * fh; ++i) {
      if (coverage != nullptr && coverage[i] == 0) {
        continue;
      }
      if (pixels[static_cast<std::size_t>(i) * 4 + 3] != 255) {
        return true;
      }
    }
  }
  return false;
}

bool MainWindow::save_companion_ora() {
  const std::string ora = document().companion_ora_path();
  if (ora.empty() || ora == document().path()) {
    return true;
  }
  std::string error;
  if (!save_ora(ora, document(), error)) {
    Gtk::MessageDialog err(*this, "Saved the flat file, but could not update the .ora copy.", false,
                           Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK, true);
    err.set_secondary_text(error.empty() ? ora : error);
    err.run();
    return false;
  }
  return true;
}

void MainWindow::composite_visible(std::vector<std::uint8_t>& dest) const {
  const int w = document().width();
  const int h = document().height();
  dest.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 0);
  document().layers().composite_rect(dest.data(), w * 4, Rect{0, 0, w, h});
}

bool MainWindow::confirm_large_canvas(int width, int height) {
  return warn_size(width, height);
}

bool MainWindow::commit_live_edits() {
  if (document_ptr() == nullptr) {
    return true;
  }
  return settle_tool_live(active_tool_, document_ptr(), LivePath::Save) != SettleResult::Blocked;
}

bool MainWindow::save_to_path(const std::string& path, ImageFormat format, bool flatten_confirmed) {
  if (!rebind_save_target()) {
    return false;
  }
  // Reject and warn before any stamp. Cancelling a chooser never reaches
  // here; cancelling one of these dialogs must leave the live edit up too.
  if (format != ImageFormat::Ora) {
    const bool multi = document().layers().count() > 1;
    const bool transparent = flat_export_transparent();
    const std::string key = flat_save_ack_key(path, format, multi, transparent);
    const bool acked = document().flat_save_acked(key);
    if (should_warn_flat_save(format, multi, transparent, flatten_confirmed, acked)) {
      Gtk::MessageDialog warn(*this, flat_save_message(format, multi, transparent), false,
                              Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK_CANCEL, true);
      if (warn.run() != Gtk::RESPONSE_OK) {
        return false;
      }
      if (!rebind_save_target()) {
        return false;
      }
    }
    document().ack_flat_save(key);
  }
  if (!commit_live_edits()) {
    return false;
  }
  if (format == ImageFormat::Ora) {
    save_snapshot_serial_ = document().edit_serial();
    save_snapshot_valid_ = true;
    std::string error;
    if (!save_ora(path, document(), error)) {
      Gtk::MessageDialog err(*this, save_error_title(path), false, Gtk::MESSAGE_ERROR,
                             Gtk::BUTTONS_OK, true);
      err.set_secondary_text(save_error_detail(path, error));
      err.run();
      return false;
    }
    return true;
  }

  std::vector<std::uint8_t> flat;
  composite_visible(flat);
  // Captured with the bytes above, before the progress dialog can pump edits.
  save_snapshot_serial_ = document().edit_serial();
  save_snapshot_valid_ = true;
  std::string error;
  const int pixels = document().width() * document().height();
  std::unique_ptr<Gtk::Dialog> exporting;
  Gtk::ProgressBar* bar = nullptr;
  bool cancel = false;
  const bool show_progress = format == ImageFormat::Gif && pixels >= 512 * 512;
  if (show_progress) {
    exporting = std::make_unique<Gtk::Dialog>("Exporting GIF", *this, true);
    exporting->set_modal(true);
    exporting->set_deletable(false);
    exporting->add_button("_Cancel", Gtk::RESPONSE_CANCEL);
    exporting->signal_response().connect([&cancel](int) { cancel = true; });
    exporting->signal_key_press_event().connect([&cancel](GdkEventKey* event) {
      if (event != nullptr && event->keyval == GDK_KEY_Escape) {
        cancel = true;
        return true;
      }
      return false;
    });
    bar = Gtk::manage(new Gtk::ProgressBar());
    bar->set_show_text(true);
    bar->set_text("Writing GIF…");
    bar->set_margin_start(12);
    bar->set_margin_end(12);
    bar->set_margin_top(12);
    bar->set_margin_bottom(12);
    bar->set_size_request(260, -1);
    exporting->get_content_area()->pack_start(*bar, Gtk::PACK_SHRINK);
    exporting->show_all();
    canvas_.set_sensitive(false);
    toolbox_.set_sensitive(false);
    save_blocks_input_ = true;
    while (Glib::MainContext::get_default()->pending()) {
      Glib::MainContext::get_default()->iteration(false);
    }
  }
  GifProgress gif_progress;
  if (bar != nullptr) {
    gif_progress = [bar, &cancel](int done, int total) {
      if (cancel) {
        return false;
      }
      if (total > 0) {
        bar->set_fraction(std::min(1.0, static_cast<double>(done) / static_cast<double>(total)));
      }
      while (Glib::MainContext::get_default()->pending()) {
        Glib::MainContext::get_default()->iteration(false);
      }
      return !cancel;
    };
  }
  const bool saved = save_flat_image(path, format, flat.data(), document().width(), document().height(),
                                     document().width() * 4, jpeg_quality_, error, gif_progress,
                                     webp_lossless_, webp_quality_, ico_sizes_.empty() ? nullptr : ico_sizes_.data(),
                                     static_cast<int>(ico_sizes_.size()));
  if (show_progress) {
    save_blocks_input_ = false;
    canvas_.set_sensitive(true);
    toolbox_.set_sensitive(true);
  }
  if (exporting) {
    exporting->hide();
  }
  if (!saved) {
    if (error == "cancelled") {
      show_status("Save cancelled");
      return false;
    }
    Gtk::MessageDialog err(*this, save_error_title(path), false, Gtk::MESSAGE_ERROR,
                           Gtk::BUTTONS_OK, true);
    err.set_secondary_text(save_error_detail(path, error));
    err.run();
    return false;
  }
  return true;
}

namespace {

Glib::RefPtr<Gdk::Pixbuf> pixbuf_from_preview(const LoadedImage& image) {
  if (!image.ok()) {
    return {};
  }
  auto pixbuf = Gdk::Pixbuf::create(Gdk::COLORSPACE_RGB, true, 8, image.width, image.height);
  if (!pixbuf) {
    return {};
  }
  guint8* dst = pixbuf->get_pixels();
  const int stride = pixbuf->get_rowstride();
  const int channels = pixbuf->get_n_channels();
  for (int y = 0; y < image.height; ++y) {
    const std::uint8_t* src =
        image.rgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) * 4;
    guint8* row = dst + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride);
    for (int x = 0; x < image.width; ++x) {
      guint8* pixel = row + static_cast<std::size_t>(x) * static_cast<std::size_t>(channels);
      pixel[0] = src[static_cast<std::size_t>(x) * 4 + 0];
      pixel[1] = src[static_cast<std::size_t>(x) * 4 + 1];
      pixel[2] = src[static_cast<std::size_t>(x) * 4 + 2];
      if (channels > 3) {
        pixel[3] = src[static_cast<std::size_t>(x) * 4 + 3];
      }
    }
  }
  return pixbuf;
}

}  // namespace

std::string MainWindow::choose_open_path() {
  Gtk::FileChooserDialog dialog(*this, "Open Image", Gtk::FILE_CHOOSER_ACTION_OPEN);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Open", Gtk::RESPONSE_ACCEPT);
  Gtk::Image preview;
  preview.set_margin_start(8);
  preview.set_margin_end(8);
  preview.set_margin_top(8);
  preview.set_margin_bottom(8);
  preview.set_halign(Gtk::ALIGN_CENTER);
  preview.set_valign(Gtk::ALIGN_CENTER);
  dialog.set_preview_widget(preview);
  dialog.set_use_preview_label(false);
  dialog.set_preview_widget_active(false);
  dialog.signal_update_preview().connect([&dialog, &preview]() {
    try {
      preview.clear();
      const std::string path = dialog.get_preview_filename();
      LoadedImage image;
      if (path.empty() || !load_image_preview(path, 240, image)) {
        dialog.set_preview_widget_active(false);
        return;
      }
      const auto pixbuf = pixbuf_from_preview(image);
      if (!pixbuf) {
        dialog.set_preview_widget_active(false);
        return;
      }
      preview.set(pixbuf);
      dialog.set_preview_widget_active(true);
    } catch (const Glib::Error&) {
      preview.clear();
      dialog.set_preview_widget_active(false);
    }
  });
  auto add_ci_ext = [](const Glib::RefPtr<Gtk::FileFilter>& f, const char* ext) {
    std::string pattern = "*.";
    for (const char* p = ext; *p != '\0'; ++p) {
      const char lo = static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
      const char hi = static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
      if (lo != hi) {
        pattern += '[';
        pattern += lo;
        pattern += hi;
        pattern += ']';
      } else {
        pattern += lo;
      }
    }
    f->add_pattern(pattern);
  };
  auto all = Gtk::FileFilter::create();
  all->set_name("Images");
  add_ci_ext(all, "ora");
  add_ci_ext(all, "png");
  add_ci_ext(all, "jpg");
  add_ci_ext(all, "jpeg");
  add_ci_ext(all, "bmp");
  add_ci_ext(all, "gif");
  add_ci_ext(all, "webp");
  add_ci_ext(all, "ico");
  dialog.add_filter(all);
  auto ora = Gtk::FileFilter::create();
  ora->set_name("OpenRaster (*.ora)");
  add_ci_ext(ora, "ora");
  dialog.add_filter(ora);
  auto png = Gtk::FileFilter::create();
  png->set_name("PNG");
  add_ci_ext(png, "png");
  dialog.add_filter(png);
  auto jpeg = Gtk::FileFilter::create();
  jpeg->set_name("JPEG");
  add_ci_ext(jpeg, "jpg");
  add_ci_ext(jpeg, "jpeg");
  dialog.add_filter(jpeg);
  auto bmp = Gtk::FileFilter::create();
  bmp->set_name("BMP");
  add_ci_ext(bmp, "bmp");
  dialog.add_filter(bmp);
  auto gif = Gtk::FileFilter::create();
  gif->set_name("GIF");
  add_ci_ext(gif, "gif");
  dialog.add_filter(gif);
  auto webp = Gtk::FileFilter::create();
  webp->set_name("WebP");
  add_ci_ext(webp, "webp");
  dialog.add_filter(webp);
  auto ico = Gtk::FileFilter::create();
  ico->set_name("ICO");
  add_ci_ext(ico, "ico");
  dialog.add_filter(ico);
  auto any = Gtk::FileFilter::create();
  any->set_name("All Files");
  any->add_pattern("*");
  dialog.add_filter(any);
  if (dialog.run() != Gtk::RESPONSE_ACCEPT) {
    return {};
  }
  return dialog.get_filename();
}

bool MainWindow::choose_save_path(std::string& path, ImageFormat& format) {
  Gtk::FileChooserDialog dialog(*this, "Save Image", Gtk::FILE_CHOOSER_ACTION_SAVE);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Save", Gtk::RESPONSE_ACCEPT);
  dialog.set_do_overwrite_confirmation(true);
  // Default GTK file chooser mirrors the parent size on many themes — pin it.
  dialog.set_default_size(620, 400);
  dialog.signal_map().connect([&dialog]() { dialog.resize(620, 400); });
  const SaveFilters filters = add_save_filters(dialog);
  ImageFormat initial = ImageFormat::Ora;
  if (!document().path().empty()) {
    dialog.set_filename(document().path());
    const ImageFormat existing = format_from_path(document().path());
    if (existing == ImageFormat::Png) {
      dialog.set_filter(filters.png);
      initial = ImageFormat::Png;
    } else if (existing == ImageFormat::Jpeg) {
      dialog.set_filter(filters.jpeg);
      initial = ImageFormat::Jpeg;
    } else if (existing == ImageFormat::Bmp) {
      dialog.set_filter(filters.bmp);
      initial = ImageFormat::Bmp;
    } else if (existing == ImageFormat::Ora) {
      dialog.set_filter(filters.ora);
      initial = ImageFormat::Ora;
    } else {
      // GIF, or a format opened read-only: propose the same title as PNG in
      // the same folder (0.9.5-2).
      dialog.set_current_folder(Glib::path_get_dirname(document().path()));
      dialog.set_current_name(save_as_png_name(document().path()));
      dialog.set_filter(filters.png);
      initial = ImageFormat::Png;
    }
  } else {
    dialog.set_current_name("untitled.ora");
    dialog.set_filter(filters.ora);
    initial = ImageFormat::Ora;
  }
  watch_save_filter(dialog, filters, initial);
  Gtk::Box extra(Gtk::ORIENTATION_HORIZONTAL, 8);
  extra.set_border_width(4);
  extra.set_name("jpeg-quality-row");
  auto* qlabel = Gtk::manage(new Gtk::Label("JPEG quality"));
  auto* qspin = Gtk::manage(new Gtk::SpinButton());
  qspin->set_range(1, 100);
  qspin->set_increments(1, 10);
  qspin->set_digits(0);
  qspin->set_value(jpeg_quality_);
  qspin->set_activates_default(true);
  extra.pack_start(*qlabel, Gtk::PACK_SHRINK);
  extra.pack_start(*qspin, Gtk::PACK_SHRINK);
  extra.show_all();
  dialog.set_extra_widget(extra);
  watch_jpeg_quality(dialog, filters, extra);
  if (dialog.run() != Gtk::RESPONSE_ACCEPT) {
    return false;
  }
  jpeg_quality_ = qspin->get_value_as_int();
  std::string chosen = dialog.get_filename();
  if (chosen.empty()) {
    const std::string folder = dialog.get_current_folder();
    const std::string name = dialog.get_current_name();
    if (!folder.empty() && !name.empty()) {
      chosen = folder;
      if (chosen.back() != '/') {
        chosen.push_back('/');
      }
      chosen += name;
    }
  }
  const ImageFormat filter_format = format_of_save_filter(dialog.get_filter(), filters);
  std::string error;
  const bool accepted = complete_save_choice(
      chosen, filter_format,
      [this](const SaveTarget& target) {
        Gtk::MessageDialog ask(*this, "Unknown file extension", false, Gtk::MESSAGE_QUESTION,
                               Gtk::BUTTONS_NONE, true);
        ask.set_secondary_text(target.message);
        ask.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
        const std::string label =
            std::string("_Save as ") + save_format_label(target.offered_format);
        ask.add_button(label, Gtk::RESPONSE_ACCEPT);
        return ask.run() == Gtk::RESPONSE_ACCEPT;
      },
      path, format, error);
  if (!accepted && !error.empty()) {
    Gtk::MessageDialog err(*this, "Can't save with that file name.", false, Gtk::MESSAGE_ERROR,
                           Gtk::BUTTONS_OK, true);
    err.set_secondary_text(error);
    err.run();
  }
  // The chooser confirmed the typed name. An appended extension is a different
  // file, so confirm before replacing that one too.
  if (accepted && path != chosen && !confirm_overwrite_if_exists(path)) {
    return false;
  }
  return accepted;
}

bool MainWindow::confirm_overwrite_if_exists(const std::string& path) {
  if (!Glib::file_test(path, Glib::FILE_TEST_EXISTS)) {
    return true;
  }
  Gtk::MessageDialog overwrite(*this,
                               "A file named \"" + Glib::path_get_basename(path) +
                                   "\" already exists. Replace it?",
                               false, Gtk::MESSAGE_QUESTION, Gtk::BUTTONS_NONE, true);
  overwrite.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  overwrite.add_button("_Replace", Gtk::RESPONSE_ACCEPT);
  overwrite.set_default_response(Gtk::RESPONSE_CANCEL);
  return overwrite.run() == Gtk::RESPONSE_ACCEPT;
}


void MainWindow::copy_selection_to_clipboard() {
  if (document().selection().empty()) {
    return;
  }
  int w = 0;
  int h = 0;
  std::vector<std::uint8_t> rgba;
  std::vector<std::uint8_t> coverage;
  copy_selection_rgba(document().layers().active_layer(), document().selection(), document().width(),
                      document().height(), w, h, rgba, &coverage);
  if (w < 1 || h < 1 || rgba.empty()) {
    return;
  }
  clip_w_ = w;
  clip_h_ = h;
  clip_rgba_ = rgba;
  clip_coverage_ = std::move(coverage);
  auto pixbuf = Gdk::Pixbuf::create(Gdk::COLORSPACE_RGB, true, 8, w, h);
  const int dst_stride = pixbuf->get_rowstride();
  std::uint8_t* dst = pixbuf->get_pixels();
  for (int y = 0; y < h; ++y) {
    std::memcpy(dst + static_cast<std::size_t>(y) * dst_stride,
                rgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4,
                static_cast<std::size_t>(w) * 4);
  }
  Gtk::Clipboard::get()->set_image(pixbuf);
  show_status("Copied");
}

void MainWindow::copy_merged_to_clipboard() {
  int w = 0;
  int h = 0;
  std::vector<std::uint8_t> rgba;
  std::vector<std::uint8_t> coverage;
  copy_merged_rgba(document().layers(), document().selection(), document().width(),
                   document().height(), w, h, rgba, &coverage);
  if (w < 1 || h < 1 || rgba.empty()) {
    return;
  }
  clip_w_ = w;
  clip_h_ = h;
  clip_rgba_ = rgba;
  clip_coverage_ = std::move(coverage);
  auto pixbuf = Gdk::Pixbuf::create(Gdk::COLORSPACE_RGB, true, 8, w, h);
  const int dst_stride = pixbuf->get_rowstride();
  std::uint8_t* dst = pixbuf->get_pixels();
  for (int y = 0; y < h; ++y) {
    std::memcpy(dst + static_cast<std::size_t>(y) * dst_stride,
                rgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4,
                static_cast<std::size_t>(w) * 4);
  }
  Gtk::Clipboard::get()->set_image(pixbuf);
  show_status("Copied merged");
}

bool MainWindow::read_clipboard_image(int& w, int& h, std::vector<std::uint8_t>& rgba) {
  // The clipboard waits iterate the main loop; hold outside opens meanwhile.
  const BusyScope busy(*this);
  w = 0;
  h = 0;
  rgba.clear();
  auto clipboard = Gtk::Clipboard::get();
  // Pick an encoded image target the pixbuf loaders understand. PNG first.
  std::vector<std::string> readable;
  for (const auto& format : Gdk::Pixbuf::get_formats()) {
    for (const auto& mime : format.get_mime_types()) {
      readable.push_back(mime);
    }
  }
  std::string target;
  for (const auto& t : clipboard->wait_for_targets()) {
    const std::string name = t;
    if (std::find(readable.begin(), readable.end(), name) == readable.end()) {
      continue;
    }
    if (name == "image/png") {
      target = name;
      break;
    }
    if (target.empty()) {
      target = name;
    }
  }
  if (target.empty()) {
    report_blocked("Clipboard has no image");
    return false;
  }
  const Gtk::SelectionData selection = clipboard->wait_for_contents(target);
  const int length = selection.get_length();
  const guint8* bytes = selection.get_data();
  if (bytes == nullptr || length <= 0) {
    report_blocked("Clipboard has no image");
    return false;
  }
  // P-1 (round 10): read the size from the header and apply the 16384 limit
  // and the large-canvas warning before any pixels are decoded.
  int cw = 0;
  int ch = 0;
  if (!encoded_image_size(bytes, static_cast<std::size_t>(length), target, cw, ch)) {
    report_blocked("Clipboard has no image");
    return false;
  }
  if (!warn_size(cw, ch)) {
    return false;
  }
  LoadedImage decoded;
  bool out_of_memory = false;
  bool ok = false;
  try {
    ok = decode_encoded_image(bytes, static_cast<std::size_t>(length), target, decoded,
                              out_of_memory);
  } catch (const std::bad_alloc&) {
    out_of_memory = true;
  }
  if (!ok) {
    if (out_of_memory) {
      Gtk::MessageDialog dialog(*this, "Not enough memory to paste this image", false,
                                Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
      dialog.set_secondary_text("The clipboard image is " + std::to_string(cw) + " \u00d7 " +
                                std::to_string(ch) +
                                " pixels and there was not enough memory to load it. Your "
                                "picture was not changed.");
      dialog.run();
      show_status("Not enough memory to paste");
    } else {
      report_blocked("Clipboard image could not be read");
    }
    return false;
  }
  w = decoded.width;
  h = decoded.height;
  rgba = std::move(decoded.rgba);
  return true;
}

bool MainWindow::paste_from_clipboard() {
  int w = 0;
  int h = 0;
  std::vector<std::uint8_t> rgba;
  // P-3 (round 9) / P-1 (round 10): plain Paste gets the same 16384 limit and
  // large-canvas warning as Paste into New, checked before decoding.
  if (!read_clipboard_image(w, h, rgba)) {
    return false;
  }
  int px = 0;
  int py = 0;
  if (!canvas_.last_pointer(px, py)) {
    canvas_.viewport_center_canvas(px, py);
  }
  std::vector<std::uint8_t> coverage;
  if (w == clip_w_ && h == clip_h_ && clip_rgba_ == rgba && !clip_coverage_.empty()) {
    coverage = clip_coverage_;
  }
  document().paste_floating(px, py, w, h, std::move(rgba), std::move(coverage));
  set_active_tool("rect-select");
  show_status("Pasted");
  return true;
}

void MainWindow::action_paste_into_new() {
  int w = 0;
  int h = 0;
  std::vector<std::uint8_t> rgba;
  // Same 16384 limit and large-canvas warning as New, Canvas Size and Scale,
  // checked from the image header before any pixels are decoded.
  if (!read_clipboard_image(w, h, rgba)) {
    return;
  }
  const std::uint8_t* coverage = nullptr;
  if (w == clip_w_ && h == clip_h_ && clip_rgba_ == rgba &&
      clip_coverage_.size() == static_cast<std::size_t>(w) * static_cast<std::size_t>(h)) {
    coverage = clip_coverage_.data();
  }
  auto pasted = Document::from_masked_paste(w, h, rgba.data(), coverage);
  if (!adopt_document(std::move(pasted), false, LivePath::Paste)) {
    return;
  }
  show_status("Pasted into new image");
}

void MainWindow::action_cut() {
  if (document().selection().empty()) {
    return;
  }
  copy_selection_to_clipboard();
  document().delete_selection();
}

void MainWindow::action_copy() {
  copy_selection_to_clipboard();
}

void MainWindow::action_copy_merged() {
  copy_merged_to_clipboard();
}

void MainWindow::action_paste() {
  paste_from_clipboard();
}

void MainWindow::action_delete() {
  if (focus_is_editable()) {
    return;
  }
  document().delete_selection();
}

void MainWindow::action_duplicate() {
  document().duplicate_selection();
  set_active_tool("rect-select");
}

void MainWindow::action_select_all() {
  document().select_all();
}

void MainWindow::action_deselect() {
  if (!commit_live_edits()) {
    return;
  }
  document().deselect();
}

void MainWindow::action_invert_selection() {
  document().invert_selection();
}

void MainWindow::action_zoom_fit() {
  canvas_.zoom_fit();
}

void MainWindow::action_toggle_grid() {
  canvas_.set_grid_visible(!canvas_.grid_visible());
  sync_view_actions();
  show_status(canvas_.grid_visible() ? "Grid on" : "Grid off");
}

void MainWindow::action_snap_grid() {
  grid_snap_ = !grid_snap_;
  sync_view_actions();
  show_status(grid_snap_ ? "Snap to 8-pixel grid on" : "Snap to grid off");
}

bool MainWindow::warn_size(int width, int height) {
  if (width < 1 || height < 1) {
    return false;
  }
  if (width > kHardMaxSide || height > kHardMaxSide) {
    Gtk::MessageDialog refuse(*this, "Images cannot be larger than 16384 pixels on a side.", false,
                              Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
    refuse.run();
    return false;
  }
  if (width > kSoftMaxSide || height > kSoftMaxSide) {
    Gtk::MessageDialog warn(*this,
                            "This canvas is larger than 8192 pixels on a side and may use a lot of memory.",
                            false, Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK_CANCEL, true);
    if (warn.run() != Gtk::RESPONSE_OK) {
      return false;
    }
  }
  return true;
}

void MainWindow::commit_buffer_change(const char* name, int new_w, int new_h,
                                      const std::uint8_t* rgba, int stride) {
  const Layer& layer = document().layers().active_layer();
  auto cmd = LayerBufferCommand::from_buffers(name, document().width(), document().height(),
                                              layer.pixels(), layer.stride(), new_w, new_h, rgba,
                                              stride, document().layers().active_index());
  document().commit(std::move(cmd));
  canvas_.refresh_size();
  canvas_.invalidate_all();
}

void MainWindow::commit_stack_transform(const char* name, const StackXform& xform) {
  auto old_layers = document().snapshot_layers();
  auto cmd = std::make_unique<AllLayersBufferCommand>(
      name, std::move(old_layers), document().layers().active_index(), xform);
  document().commit(std::move(cmd));
  canvas_.refresh_size();
  canvas_.invalidate_all();
}

void MainWindow::action_canvas_size() {
  if (!commit_live_edits()) {
    return;
  }
  CanvasSizeDialog dialog(*this, document().width(), document().height());
  if (dialog.run() != Gtk::RESPONSE_OK) {
    return;
  }
  const int nw = dialog.image_width();
  const int nh = dialog.image_height();
  if (!warn_size(nw, nh)) {
    return;
  }
  const Color fill = dialog.fill_color(document().background());
  StackXform xform;
  xform.kind = StackXformKind::ResizeCanvas;
  xform.old_w = document().width();
  xform.old_h = document().height();
  xform.new_w = nw;
  xform.new_h = nh;
  xform.fill = fill;
  xform.anchor = dialog.anchor();
  commit_stack_transform("Canvas size", xform);
}

void MainWindow::action_scale() {
  if (!commit_live_edits()) {
    return;
  }
  ScaleImageDialog dialog(*this, document().width(), document().height());
  if (dialog.run() != Gtk::RESPONSE_OK) {
    return;
  }
  int nw = dialog.image_width();
  int nh = dialog.image_height();
  const int method = dialog.interpolation();
  if (method == 2 || method == 3) {
    const int factor = method == 2 ? 2 : 3;
    const std::int64_t cw = static_cast<std::int64_t>(document().width()) * factor;
    const std::int64_t ch = static_cast<std::int64_t>(document().height()) * factor;
    bool exceeds = cw > kHardMaxSide || ch > kHardMaxSide;
    for (int i = 0; !exceeds && i < document().layers().count(); ++i) {
      const Layer& layer = document().layers().at(i);
      if (static_cast<std::int64_t>(layer.width()) * factor > kHardMaxSide ||
          static_cast<std::int64_t>(layer.height()) * factor > kHardMaxSide) {
        exceeds = true;
      }
    }
    if (exceeds) {
      warn_size(kHardMaxSide + 1, kHardMaxSide + 1);
      return;
    }
    nw = static_cast<int>(cw);
    nh = static_cast<int>(ch);
  }
  if (!warn_size(nw, nh)) {
    return;
  }
  StackXform xform;
  xform.kind = StackXformKind::Scale;
  xform.old_w = document().width();
  xform.old_h = document().height();
  xform.new_w = nw;
  xform.new_h = nh;
  xform.nearest = dialog.nearest();
  xform.scale_method = method;
  commit_stack_transform("Scale", xform);
}

void MainWindow::action_crop() {
  if (!commit_live_edits()) {
    return;
  }
  if (!document().crop_to_selection()) {
    return;
  }
  canvas_.refresh_size();
  canvas_.invalidate_all();
}

void MainWindow::action_autocrop() {
  if (!commit_live_edits()) {
    return;
  }
  std::vector<std::uint8_t> flat;
  composite_visible(flat);
  const int canvas_w = document().width();
  const int canvas_h = document().height();
  const Rect local =
      autocrop_bounds(flat.data(), canvas_w, canvas_h, canvas_w * 4);
  if (local.empty() ||
      (local.x == 0 && local.y == 0 && local.w == canvas_w && local.h == canvas_h)) {
    report_blocked("Nothing to autocrop");
    return;
  }
  const Rect r = local;
  StackXform xform;
  xform.kind = StackXformKind::Crop;
  xform.old_w = document().width();
  xform.old_h = document().height();
  xform.new_w = r.w;
  xform.new_h = r.h;
  xform.crop = r;
  commit_stack_transform("Autocrop", xform);
}

void MainWindow::action_rotate_90() {
  if (!commit_live_edits()) {
    return;
  }
  StackXform xform;
  xform.kind = StackXformKind::Rotate90;
  xform.old_w = document().width();
  xform.old_h = document().height();
  xform.new_w = document().height();
  xform.new_h = document().width();
  commit_stack_transform("Rotate 90", xform);
}

void MainWindow::action_rotate_180() {
  if (!commit_live_edits()) {
    return;
  }
  StackXform xform;
  xform.kind = StackXformKind::Rotate180;
  xform.old_w = document().width();
  xform.old_h = document().height();
  xform.new_w = xform.old_w;
  xform.new_h = xform.old_h;
  commit_stack_transform("Rotate 180", xform);
}

void MainWindow::action_rotate_ccw() {
  if (!commit_live_edits()) {
    return;
  }
  StackXform xform;
  xform.kind = StackXformKind::Rotate270;
  xform.old_w = document().width();
  xform.old_h = document().height();
  xform.new_w = document().height();
  xform.new_h = document().width();
  commit_stack_transform("Rotate 270", xform);
}

void MainWindow::action_flip_h() {
  if (document_ptr() != nullptr && document().selection().floating()) {
    document().selection().flip_horizontal();
    document().notify_invalidated(document().selection().dirty_union());
    document().notify_changed();
    canvas_.invalidate_all();
    return;
  }
  if (!commit_live_edits()) {
    return;
  }
  StackXform xform;
  xform.kind = StackXformKind::FlipH;
  xform.old_w = document().width();
  xform.old_h = document().height();
  xform.new_w = xform.old_w;
  xform.new_h = xform.old_h;
  commit_stack_transform("Flip horizontal", xform);
}

void MainWindow::action_flip_v() {
  if (document_ptr() != nullptr && document().selection().floating()) {
    document().selection().flip_vertical();
    document().notify_invalidated(document().selection().dirty_union());
    document().notify_changed();
    canvas_.invalidate_all();
    return;
  }
  if (!commit_live_edits()) {
    return;
  }
  StackXform xform;
  xform.kind = StackXformKind::FlipV;
  xform.old_w = document().width();
  xform.old_h = document().height();
  xform.new_w = xform.old_w;
  xform.new_h = xform.old_h;
  commit_stack_transform("Flip vertical", xform);
}

void MainWindow::action_quantize() {
  QuantizeDialog dialog(*this, !colors_panel_.palette().empty());
  if (dialog.run() != Gtk::RESPONSE_OK) {
    return;
  }
  const int dither = dialog.dither_index();
  const DitherKind kind = dither <= 0 ? DitherKind::None
                                      : (dither == 2 ? DitherKind::FloydSteinberg : DitherKind::Ordered);
  std::vector<Color> current = colors_panel_.palette();
  if (dialog.palette_index() > 0) {
    const RetroPalette& palette = retro_palette_at(dialog.palette_index() - 1);
    current.assign(palette.colors, palette.colors + palette.count);
  }
  apply_layer_effect("Quantize", [current, kind](std::uint8_t* px, int w, int h, int stride) {
    quantize_palette(px, w, h, stride, current.data(), static_cast<int>(current.size()), kind);
  });
}

void MainWindow::action_clear() {
  if (document().active_locked()) {
    report_blocked("Layer is locked");
    return;
  }
  if (!document().layers().active_layer().visible()) {
    report_blocked("Active layer is hidden");
    return;
  }
  if (!commit_live_edits()) {
    return;
  }
  document().deselect();
  Layer& layer = document().layers().active_layer();
  Layer before(layer.width(), layer.height(), Color::transparent(), "before");
  before.copy_from(layer);
  layer.fill(document().background());
  auto cmd = PixelPatchCommand::from_layers(before, layer, Rect{0, 0, layer.width(), layer.height()},
                                            "Clear", document().layers().active_index());
  if (cmd && !cmd->empty()) {
    document().commit(std::move(cmd));
  }
}


void MainWindow::action_layer_new() {
  if (document().layers().count() >= kSoftMaxLayers) {
    Gtk::MessageDialog warn(*this,
                            "This document has 64 or more layers and may use a lot of memory.",
                            false, Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK_CANCEL, true);
    if (warn.run() != Gtk::RESPONSE_OK) {
      return;
    }
  }
  if (!document().add_layer()) {
    return;
  }
  show_status("Added layer");
}

void MainWindow::action_layer_duplicate() {
  if (!document().duplicate_layer()) {
    return;
  }
  show_status("Duplicated layer");
}

void MainWindow::action_layer_delete() {
  if (document().layers().count() <= 1) {
    show_status("Cannot delete the last layer");
    return;
  }
  if (!document().delete_layer()) {
    return;
  }
  show_status("Deleted layer");
}

void MainWindow::action_layer_raise() {
  if (!document().raise_layer()) {
    return;
  }
  show_status("Raised layer");
}

void MainWindow::action_layer_lower() {
  if (!document().lower_layer()) {
    return;
  }
  show_status("Lowered layer");
}

void MainWindow::action_layer_merge_down() {
  if (document().width() > kSoftMaxSide || document().height() > kSoftMaxSide) {
    show_status("Merging layers…");
  }
  const bool can_merge =
      document().layers().count() >= 2 && document().layers().active_index() > 0;
  if (!document().merge_down()) {
    if (!can_merge) {
      show_status("Nothing below to merge");
    }
    return;
  }
  show_status("Merged down");
}

void MainWindow::action_layer_flatten() {
  if (document().layers().count() <= 1) {
    return;
  }
  if (!commit_live_edits()) {
    return;
  }
  if (!document().flatten()) {
    return;
  }
  show_status("Flattened");
}

void MainWindow::action_layer_properties() {
  layers_panel_.show_properties();
}


std::string MainWindow::tab_title(const Document& document) const {
  Glib::ustring name = document.path().empty() ? "Untitled" : Glib::path_get_basename(document.path());
  if (document.dirty()) {
    name += "*";
  }
  return name;
}

void MainWindow::rebuild_tabs() {
  switching_tabs_ = true;
  while (tab_bar_.get_n_pages() > 0) {
    tab_bar_.remove_page(0);
  }
  for (int i = 0; i < workspace_.count(); ++i) {
    auto* page = Gtk::manage(new Gtk::Box());
    auto* box = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 4));
    auto* label = Gtk::manage(new Gtk::Label(tab_title(workspace_.at(i))));
    auto* close = Gtk::manage(new Gtk::Button());
    close->set_image_from_icon_name("window-close-symbolic", Gtk::ICON_SIZE_MENU);
    close->set_relief(Gtk::RELIEF_NONE);
    close->set_can_focus(false);
    close->set_tooltip_text("Close tab");
    Document* doc = &workspace_.at(i);
    close->signal_clicked().connect([this, doc]() {
      const int idx = workspace_.index_of(doc);
      if (idx >= 0) {
        close_document_at(idx);
      }
    });
    box->pack_start(*label, Gtk::PACK_SHRINK);
    box->pack_start(*close, Gtk::PACK_SHRINK);
    box->show_all();
    // The notebook is no_show_all, so show_all() on the window never reaches
    // its pages. GtkNotebook draws no tab for a hidden page and will not make
    // one current, so each page must be shown here (0.9.5-2).
    page->show();
    tab_bar_.append_page(*page, *box);
  }
  if (workspace_.count() > 1) {
    tab_bar_.show();
    tab_bar_.set_current_page(workspace_.active_index());
  } else {
    tab_bar_.hide();
  }
  switching_tabs_ = false;
}

void MainWindow::update_tab_labels() {
  if (tab_bar_.get_n_pages() != workspace_.count()) {
    rebuild_tabs();
    return;
  }
  for (int i = 0; i < workspace_.count(); ++i) {
    auto* widget = tab_bar_.get_tab_label(*tab_bar_.get_nth_page(i));
    if (auto* box = dynamic_cast<Gtk::Box*>(widget)) {
      auto children = box->get_children();
      if (!children.empty()) {
        if (auto* label = dynamic_cast<Gtk::Label*>(children[0])) {
          label->set_text(tab_title(workspace_.at(i)));
        }
      }
    }
  }
  if (workspace_.count() > 1) {
    tab_bar_.show();
  } else {
    tab_bar_.hide();
  }
}

bool MainWindow::close_document_at(int index) {
  if (index < 0 || index >= workspace_.count()) {
    return false;
  }
  const int original = workspace_.active_index();
  Document* target = &workspace_.at(index);
  if (!confirm_lose_document(*target)) {
    if (workspace_.active_index() != original && original >= 0 && original < workspace_.count()) {
      workspace_.set_active(original);
      attach_active_document();
    }
    return false;
  }
  index = workspace_.index_of(target);
  if (index < 0) {
    return false;
  }
  if (index == workspace_.active_index() && active_tool_ != nullptr) {
    active_tool_->on_cancel();
  }
  detach_document();
  if (workspace_.count() == 1) {
    auto blank = Document::create(prefs_.default_width, prefs_.default_height, Color::white());
    blank->history().set_depth(prefs_.undo_limit);
    workspace_.replace_active(std::move(blank));
  } else {
    workspace_.close(index);
  }
  attach_active_document();
  rebuild_tabs();
  return true;
}

void MainWindow::action_close_tab() {
  close_document_at(workspace_.active_index());
}

void MainWindow::apply_layer_effect(const char* name,
                                    const std::function<void(std::uint8_t*, int, int, int)>& fn) {
  if (document().active_locked()) {
    report_blocked("Layer is locked");
    return;
  }
  if (!document().layers().active_layer().visible()) {
    report_blocked("Active layer is hidden");
    return;
  }
  if (!commit_live_edits()) {
    return;
  }
  EffectPreview effect(document());
  if (!effect.valid()) {
    return;
  }
  if (effect.commit(name != nullptr ? name : "Adjust", fn)) {
    remember_effect(name, fn);
    canvas_.invalidate_all();
    update_chrome();
  }
}

void MainWindow::remember_effect(const char* name, const EffectPreview::EffectFn& fn) {
  if (!fn) {
    return;
  }
  last_effect_name_ = name != nullptr ? name : "Effect";
  last_effect_ = fn;
  if (repeat_action_) {
    repeat_action_->set_enabled(true);
  }
  sync_repeat_item();
}

void MainWindow::sync_repeat_item() {
  if (!menubar_menu_) {
    return;
  }
  const bool has = static_cast<bool>(last_effect_);
  const Glib::ustring label = has ? Glib::ustring("Repeat ") + last_effect_name_ : "Repeat Last Effect";
  if (repeat_action_) {
    repeat_action_->set_enabled(has);
  }
  std::function<void(const Glib::RefPtr<Gio::Menu>&)> walk;
  walk = [&](const Glib::RefPtr<Gio::Menu>& menu) {
    if (!menu) {
      return;
    }
    const int n = menu->get_n_items();
    for (int i = 0; i < n; ++i) {
      gchar* action = nullptr;
      if (g_menu_model_get_item_attribute(G_MENU_MODEL(menu->gobj()), i, G_MENU_ATTRIBUTE_ACTION, "s",
                                         &action) &&
          action != nullptr && std::strcmp(action, "win.repeat-effect") == 0) {
        g_free(action);
        menu->remove(i);
        menu->insert(i, label, "win.repeat-effect");
        return;
      }
      g_free(action);
      auto section = Glib::RefPtr<Gio::Menu>::cast_dynamic(menu->get_item_link(i, Gio::MENU_LINK_SECTION));
      if (section) {
        walk(section);
      }
      auto sub = Glib::RefPtr<Gio::Menu>::cast_dynamic(menu->get_item_link(i, Gio::MENU_LINK_SUBMENU));
      if (sub) {
        walk(sub);
      }
    }
  };
  walk(menubar_menu_);
}

void MainWindow::step_tool_size(int delta) {
  const char* id = active_tool_ != nullptr && active_tool_->id() != nullptr ? active_tool_->id() : "";
  if (std::strcmp(id, "spray") == 0) {
    set_spray_radius(step_choice(spray_radius_, kSprayRadiusChoices, kSprayRadiusChoiceCount, delta));
  } else if (std::strcmp(id, "brush") == 0) {
    const BrushTipStep stepped = step_brush_tip_size(brush_tip_, brush_tip_px_, delta);
    brush_tip_ = stepped.index;
    brush_tip_px_ = stepped.size;
    toolbox_.set_brush_tip(brush_tip_);
    toolbox_.set_brush_px(brush_tip_px_);
    if (active_tool_ != nullptr) {
      active_tool_->set_size_readout(brush_tip_px_);
    }
    show_status(Glib::ustring::compose("Brush %1 px", brush_tip_px_));
  } else {
    set_stroke_size(step_choice(stroke_size_, kLineWidthChoices, kLineWidthChoiceCount, delta));
  }
  canvas_.queue_draw();
}

bool MainWindow::run_adjust_dialog(LivePreviewDialog& dialog, const char* name,
                                   const std::function<EffectPreview::EffectFn()>& build_effect) {
  if (document().active_locked()) {
    report_blocked("Layer is locked");
    return false;
  }
  if (!document().layers().active_layer().visible()) {
    report_blocked("Active layer is hidden");
    return false;
  }
  if (!commit_live_edits()) {
    return false;
  }
  EffectPreview effect(document());
  if (!effect.valid()) {
    return false;
  }
  effect_preview_ = &effect;
  // Live preview repaints the layer in place, straight from the snapshot, so
  // dragging never stacks and never pushes history.
  dialog.on_preview = [this, &effect, &build_effect]() {
    const EffectPreview::EffectFn fn = build_effect();
    if (fn) {
      effect.preview(fn);
    } else {
      effect.restore();
    }
    live_effect_preview_ = effect.previewing();
    canvas_.invalidate_all();
  };
  dialog.on_preview_reset = [this, &effect]() {
    effect.restore();
    live_effect_preview_ = false;
    canvas_.invalidate_all();
  };

  const int response = dialog.run();
  effect_preview_ = nullptr;
  live_effect_preview_ = false;
  const EffectPreview::EffectFn fn = build_effect();
  dialog.hide();
  // The callbacks captured locals; make sure a late signal cannot reach them.
  dialog.on_preview = nullptr;
  dialog.on_preview_reset = nullptr;

  if (response != Gtk::RESPONSE_OK || !fn) {
    // Cancel (or a no-op setting): put the original pixels back exactly.
    if (effect.restore()) {
      canvas_.invalidate_all();
      update_chrome();
    }
    return false;
  }
  // OK: discard the preview pixels and apply once, as a single undo step.
  const bool committed = effect.commit(name != nullptr ? name : "Adjust", fn);
  if (committed) {
    remember_effect(name, fn);
  }
  canvas_.invalidate_all();
  update_chrome();
  return committed;
}

void MainWindow::action_adjust_brightness() {
  BrightnessContrastDialog dialog(*this);
  run_adjust_dialog(dialog, "Brightness / Contrast", [&dialog]() -> EffectPreview::EffectFn {
    const int brightness = dialog.brightness();
    const int contrast = dialog.contrast();
    if (brightness == 0 && contrast == 0) {
      return nullptr;
    }
    return [brightness, contrast](std::uint8_t* px, int w, int h, int stride) {
      brightness_contrast_rgba(px, w, h, stride, brightness, contrast);
    };
  });
}

void MainWindow::action_adjust_invert() {
  apply_layer_effect("Invert", [](std::uint8_t* px, int w, int h, int stride) {
    invert_rgba(px, w, h, stride);
  });
}

void MainWindow::action_adjust_grayscale() {
  apply_layer_effect("Grayscale", [](std::uint8_t* px, int w, int h, int stride) {
    grayscale_rgba(px, w, h, stride);
  });
}

void MainWindow::action_adjust_hue() {
  HueSaturationDialog dialog(*this);
  run_adjust_dialog(dialog, "Hue / Saturation", [&dialog]() -> EffectPreview::EffectFn {
    const int hue = dialog.hue();
    const int saturation = dialog.saturation();
    if (hue == 0 && saturation == 0) {
      return nullptr;
    }
    return [hue, saturation](std::uint8_t* px, int w, int h, int stride) {
      hue_saturation_rgba(px, w, h, stride, hue, saturation);
    };
  });
}

void MainWindow::action_adjust_posterize() {
  PosterizeDialog dialog(*this);
  run_adjust_dialog(dialog, "Posterize", [&dialog]() -> EffectPreview::EffectFn {
    const int levels = dialog.levels();
    return [levels](std::uint8_t* px, int w, int h, int stride) {
      posterize_rgba(px, w, h, stride, levels);
    };
  });
}

void MainWindow::action_effect_blur() {
  BlurDialog dialog(*this);
  // The selection is read when the effect runs, not captured here, so Ctrl+F
  // follows whatever is selected now.
  run_adjust_dialog(dialog, "Blur", [&dialog]() -> EffectPreview::EffectFn {
    const int radius = dialog.radius();
    return [radius](std::uint8_t* px, int w, int h, int stride) {
      std::vector<std::uint8_t> src(static_cast<std::size_t>(h) * static_cast<std::size_t>(stride));
      std::memcpy(src.data(), px, src.size());
      box_blur_rect(src.data(), w, h, stride, px, stride, radius, Rect{0, 0, w, h});
    };
  });
}

void MainWindow::action_effect_sharpen() {
  apply_layer_effect("Sharpen", [](std::uint8_t* px, int w, int h, int stride) {
    std::vector<std::uint8_t> src(static_cast<std::size_t>(h) * static_cast<std::size_t>(stride));
    std::memcpy(src.data(), px, src.size());
    sharpen_rgba(src.data(), w, h, stride, px, stride);
  });
}

void MainWindow::action_pattern_from_selection() {
  if (document_ptr() == nullptr) {
    return;
  }
  const Selection& sel = document().selection();
  if (sel.empty() || sel.inverted()) {
    show_status("Select an area to turn into a pattern");
    return;
  }
  int bw = 0;
  int bh = 0;
  std::vector<std::uint8_t> pixels;
  if (sel.floating()) {
    bw = sel.float_w();
    bh = sel.float_h();
    pixels.assign(static_cast<std::size_t>(bw) * bh * 4, 0);
    for (int y = 0; y < bh; ++y) {
      for (int x = 0; x < bw; ++x) {
        const Color c = sel.float_covers(x, y) ? sel.float_pixel(x, y) : Color::transparent();
        std::uint8_t* p = pixels.data() + (static_cast<std::size_t>(y) * bw + x) * 4;
        p[0] = c.r;
        p[1] = c.g;
        p[2] = c.b;
        p[3] = c.a;
      }
    }
  } else {
    const Rect bounds = rect_intersect(sel.bounds(), Rect{0, 0, document().width(), document().height()});
    if (bounds.empty()) {
      show_status("Select an area to turn into a pattern");
      return;
    }
    bw = bounds.w;
    bh = bounds.h;
    pixels.assign(static_cast<std::size_t>(bw) * bh * 4, 0);
    const Layer& layer = document().layers().active_layer();
    for (int y = 0; y < bh; ++y) {
      for (int x = 0; x < bw; ++x) {
        const int cx = bounds.x + x;
        const int cy = bounds.y + y;
        Color c = Color::transparent();
        if (sel.contains(cx, cy)) {
          const int lx = cx - layer.offset_x();
          const int ly = cy - layer.offset_y();
          if (lx >= 0 && ly >= 0 && lx < layer.width() && ly < layer.height()) {
            c = layer.pixel(lx, ly);
          }
        }
        std::uint8_t* p = pixels.data() + (static_cast<std::size_t>(y) * bw + x) * 4;
        p[0] = c.r;
        p[1] = c.g;
        p[2] = c.b;
        p[3] = c.a;
      }
    }
  }
  const Pattern made = pattern_from_rgba(pixels.data(), bw, bh, bw * 4, document().background());
  const int index = add_custom_pattern(made);
  prefs_.custom_patterns = custom_patterns();
  prefs_.save();
  pattern_strip_.ensure_count(pattern_count());
  set_pattern_index(index);
  show_status("Added an 8×8 pattern");
}

void MainWindow::action_clear_brush() {
  brush_image_ = {};
  show_status("Custom brush cleared");
}

void MainWindow::action_save_gif() {
  const SaveBinding binding(*this);
  Gtk::FileChooserDialog dialog(*this, "Save as GIF", Gtk::FILE_CHOOSER_ACTION_SAVE);
  dialog.set_do_overwrite_confirmation(true);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Save", Gtk::RESPONSE_ACCEPT);
  dialog.set_default_response(Gtk::RESPONSE_ACCEPT);
  auto filter = Gtk::FileFilter::create();
  filter->set_name("GIF image (*.gif)");
  filter->add_pattern("*.gif");
  dialog.add_filter(filter);
  dialog.set_filter(filter);
  std::string stem = "untitled";
  if (!document().path().empty()) {
    stem = Glib::path_get_basename(document().path());
    const auto dot = stem.find_last_of('.');
    if (dot != std::string::npos && dot > 0) {
      stem = stem.substr(0, dot);
    }
  }
  dialog.set_current_name(stem + ".gif");
  if (dialog.run() != Gtk::RESPONSE_ACCEPT) {
    return;
  }
  const std::string chosen = dialog.get_filename();
  std::string path = chosen;
  if (path.empty()) {
    return;
  }
  if (format_from_path(path) != ImageFormat::Gif) {
    path += ".gif";
  }
  // The chooser confirmed the typed name. An appended extension is a different
  // file, so confirm before replacing that one too.
  if (path != chosen && !confirm_overwrite_if_exists(path)) {
    return;
  }
  if (!rebind_save_target()) {
    return;
  }
  if (!save_to_path(path, ImageFormat::Gif, false)) {
    return;
  }
  if (!rebind_save_target(true)) {
    return;
  }
  // GIF is an export. The document title and the unsaved marker stay put.
  show_status("Exported GIF");
}

void MainWindow::action_brush_workshop() {
  if (brush_image_.empty()) {
    show_status("Pick up a selection as a brush first");
    return;
  }
  const CustomBrush original = brush_image_;
  CustomBrush working = brush_image_;
  std::vector<CustomBrush> undo_stack;
  Gtk::Dialog dialog("Brush Workshop", *this, true);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_OK", Gtk::RESPONSE_OK);
  dialog.set_default_response(Gtk::RESPONSE_OK);
  auto* undo_button = Gtk::manage(new Gtk::Button("_Undo"));
  undo_button->set_use_underline(true);
  auto* preview = Gtk::manage(new Gtk::DrawingArea());
  preview->set_size_request(160, 120);
  preview->signal_draw().connect([&working](const Cairo::RefPtr<Cairo::Context>& cr) {
    const int pw = 160;
    const int ph = 120;
    for (int y = 0; y < ph; y += 8) {
      for (int x = 0; x < pw; x += 8) {
        const bool dark = ((x / 8) + (y / 8)) % 2 == 0;
        cr->set_source_rgb(dark ? 0.75 : 0.9, dark ? 0.75 : 0.9, dark ? 0.75 : 0.9);
        cr->rectangle(x, y, 8, 8);
        cr->fill();
      }
    }
    if (working.empty()) {
      return true;
    }
    // One nearest-neighbor image. Per-pixel fills antialias and leave seams.
    auto surface = Cairo::ImageSurface::create(Cairo::FORMAT_ARGB32, working.width, working.height);
    unsigned char* data = surface->get_data();
    const int row_stride = surface->get_stride();
    std::memset(data, 0, static_cast<std::size_t>(row_stride) * static_cast<std::size_t>(working.height));
    for (int y = 0; y < working.height; ++y) {
      unsigned char* row = data + static_cast<std::size_t>(y) * static_cast<std::size_t>(row_stride);
      for (int x = 0; x < working.width; ++x) {
        const std::uint8_t* p =
            working.rgba.data() + (static_cast<std::size_t>(y) * working.width + x) * 4;
        const int a = p[3];
        unsigned char* dst = row + static_cast<std::size_t>(x) * 4;
        dst[0] = static_cast<unsigned char>(p[2] * a / 255);
        dst[1] = static_cast<unsigned char>(p[1] * a / 255);
        dst[2] = static_cast<unsigned char>(p[0] * a / 255);
        dst[3] = static_cast<unsigned char>(a);
      }
    }
    surface->mark_dirty();
    const int scale = std::max(1, static_cast<int>(std::floor(std::min(140.0 / working.width, 100.0 / working.height))));
    const double ox = (pw - working.width * scale) * 0.5;
    const double oy = (ph - working.height * scale) * 0.5;
    auto pattern = Cairo::SurfacePattern::create(surface);
    cairo_pattern_set_filter(pattern->cobj(), CAIRO_FILTER_NEAREST);
    cairo_pattern_set_extend(pattern->cobj(), CAIRO_EXTEND_NONE);
    cr->save();
    cr->set_antialias(Cairo::ANTIALIAS_NONE);
    cr->translate(ox, oy);
    cr->scale(scale, scale);
    cr->set_source(pattern);
    cr->paint();
    cr->restore();
    return true;
  });
  auto* grid = Gtk::manage(new Gtk::Grid());
  grid->set_row_spacing(6);
  grid->set_column_spacing(6);
  grid->set_border_width(8);
  auto edit = [&](const std::function<void()>& fn) {
    undo_stack.push_back(working);
    fn();
    undo_button->set_sensitive(!undo_stack.empty());
    preview->queue_draw();
  };
  auto add = [&](const char* label, int col, int row, const std::function<void()>& fn) {
    auto* button = Gtk::manage(new Gtk::Button(label));
    button->signal_clicked().connect([edit, fn]() { edit(fn); });
    grid->attach(*button, col, row, 1, 1);
  };
  add("Flip H", 0, 0, [&working]() { custom_brush_flip_h(working); });
  add("Flip V", 1, 0, [&working]() { custom_brush_flip_v(working); });
  add("Rotate 90", 2, 0, [&working]() { custom_brush_rotate_90(working); });
  add("Double", 0, 1, [&working]() { custom_brush_scale(working, 2, 1); });
  add("Halve", 1, 1, [&working]() { custom_brush_scale(working, 1, 2); });
  add("Remap FG", 2, 1, [this, &working, &undo_stack, undo_button]() {
    const Color ink = document().foreground();
    if (ink.a == 0) {
      if (!undo_stack.empty()) {
        undo_stack.pop_back();
      }
      undo_button->set_sensitive(!undo_stack.empty());
      show_status("Pick an opaque foreground color to remap");
      return;
    }
    custom_brush_remap(working, ink);
  });
  auto* spacing = Gtk::manage(new Gtk::SpinButton());
  spacing->set_range(0, 64);
  spacing->set_increments(1, 4);
  spacing->set_digits(0);
  spacing->set_value(working.spacing);
  spacing->set_tooltip_text("Stamp gap in pixels. 0 keeps the automatic step.");
  spacing->set_activates_default(true);
  spacing->signal_value_changed().connect([&working, spacing, &undo_stack, undo_button, preview]() {
    if (working.spacing == spacing->get_value_as_int()) {
      return;
    }
    undo_stack.push_back(working);
    working.spacing = spacing->get_value_as_int();
    undo_button->set_sensitive(!undo_stack.empty());
    preview->queue_draw();
  });
  undo_button->signal_clicked().connect([&working, &undo_stack, undo_button, preview, spacing]() {
    if (undo_stack.empty()) {
      return;
    }
    working = undo_stack.back();
    undo_stack.pop_back();
    spacing->set_value(working.spacing);
    undo_button->set_sensitive(!undo_stack.empty());
    preview->queue_draw();
  });
  undo_button->set_sensitive(false);
  grid->attach(*undo_button, 0, 4, 3, 1);
  grid->attach(*Gtk::manage(new Gtk::Label("Spacing")), 0, 2, 1, 1);
  grid->attach(*spacing, 1, 2, 2, 1);
  grid->attach(*preview, 0, 3, 3, 1);
  dialog.get_content_area()->pack_start(*grid, Gtk::PACK_SHRINK);
  dialog.show_all();
  const int response = dialog.run();
  if (response != Gtk::RESPONSE_OK) {
    brush_image_ = original;
    show_status("Brush workshop cancelled");
    return;
  }
  brush_image_ = working;
  show_status(Glib::ustring::compose("Custom brush %1×%2", brush_image_.width, brush_image_.height));
  canvas_.queue_draw();
}

void MainWindow::morph_active_selection(SelectionMorph kind, const char* title) {
  if (document_ptr() == nullptr || document().selection().empty()) {
    show_status("Nothing is selected");
    return;
  }
  if (!commit_live_edits()) {
    return;
  }
  PixelCountDialog dialog(*this, title, 1);
  if (dialog.run() != Gtk::RESPONSE_OK) {
    return;
  }
  if (!document().try_commit_floating(title)) {
    report_blocked("Unlock the layer to place the selection");
    return;
  }
  Selection& sel = document().selection();
  const SelectionState before = sel.capture();
  if (!morph_selection(sel, document().width(), document().height(), kind, dialog.pixels())) {
    show_status("Nothing is selected");
    return;
  }
  document().commit(std::make_unique<SelectionCommand>(title, before, sel.capture()));
  canvas_.invalidate_all();
  update_chrome();
}

void MainWindow::action_selection_expand() {
  morph_active_selection(SelectionMorph::Expand, "Expand selection");
}

void MainWindow::action_selection_shrink() {
  morph_active_selection(SelectionMorph::Contract, "Shrink selection");
}

void MainWindow::action_selection_border() {
  morph_active_selection(SelectionMorph::Border, "Border selection");
}

bool MainWindow::prepare_float_for_transform() {
  if (document_ptr() == nullptr || document().selection().empty()) {
    show_status("Select an area to rotate");
    return false;
  }
  if (document().selection().inverted()) {
    show_status("Free rotate needs a normal selection");
    return false;
  }
  int index = document().layers().active_index();
  if (document().selection().floating() && document().selection().source_layer() >= 0) {
    index = document().selection().source_layer();
  }
  if (index < 0 || index >= document().layers().count() || document().layers().at(index).locked()) {
    report_blocked("Layer is locked");
    return false;
  }
  if (!document().layers().at(index).visible()) {
    report_blocked("Active layer is hidden");
    return false;
  }
  if (!commit_live_edits()) {
    return false;
  }
  if (document().selection().floating()) {
    return true;
  }
  if (!document().selection().lift(document().layers().active_layer(), document().layers().active_index())) {
    show_status("Could not lift the selection");
    return false;
  }
  return true;
}

void MainWindow::action_free_rotate() {
  const SelectionState before = document_ptr() != nullptr ? document().selection().capture() : SelectionState{};
  if (!prepare_float_for_transform()) {
    return;
  }
  RotateShearDialog dialog(*this);
  if (dialog.run() != Gtk::RESPONSE_OK) {
    if (!before.floating && document().selection().floating() && !before.empty) {
      document().selection().restore(before);
      canvas_.invalidate_all();
    }
    return;
  }
  Selection& sel = document().selection();
  const std::uint8_t* coverage = sel.float_coverage();
  SampledPixels sampled = rotate_nearest_angle(sel.float_pixels(), sel.float_w(), sel.float_h(),
                                               sel.float_w() * 4, coverage, dialog.degrees());
  if (dialog.shear_x() != 0) {
    sampled = shear_horizontal_nearest(sampled.rgba.data(), sampled.width, sampled.height, sampled.width * 4,
                                       sampled.coverage.empty() ? nullptr : sampled.coverage.data(),
                                       dialog.shear_x());
  }
  if (dialog.shear_y() != 0) {
    sampled = shear_vertical_nearest(sampled.rgba.data(), sampled.width, sampled.height, sampled.width * 4,
                                     sampled.coverage.empty() ? nullptr : sampled.coverage.data(),
                                     dialog.shear_y());
  }
  if (sampled.width < 1 || sampled.height < 1) {
    document().selection().restore(before);
    return;
  }
  const double cx = sel.float_x() + sel.float_w() * 0.5;
  const double cy = sel.float_y() + sel.float_h() * 0.5;
  const int nx = static_cast<int>(std::lround(cx - sampled.width * 0.5));
  const int ny = static_cast<int>(std::lround(cy - sampled.height * 0.5));
  sel.transform_float(nx, ny, sampled.width, sampled.height, std::move(sampled.rgba),
                      std::move(sampled.coverage));
  // One step, written when the float is placed. Escape and Ctrl+Z cancel
  // without a history entry. Undo after placing does not return to the float.
  document().arm_pending_transform("Free rotate", before);
  canvas_.invalidate_all();
  update_chrome();
}

void MainWindow::action_selection_brush() {
  if (document_ptr() == nullptr) {
    return;
  }
  const Selection& sel = document().selection();
  if (sel.empty()) {
    show_status("Select an area to pick up as a brush");
    return;
  }
  const Color background = document().background();
  std::vector<std::uint8_t> pixels;
  int bw = 0;
  int bh = 0;
  if (sel.floating()) {
    bw = sel.float_w();
    bh = sel.float_h();
    pixels.assign(static_cast<std::size_t>(bw) * static_cast<std::size_t>(bh) * 4, 0);
    for (int y = 0; y < bh; ++y) {
      for (int x = 0; x < bw; ++x) {
        Color c = sel.float_covers(x, y) ? sel.float_pixel(x, y) : Color::transparent();
        std::uint8_t* p = pixels.data() + (static_cast<std::size_t>(y) * bw + x) * 4;
        p[0] = c.r;
        p[1] = c.g;
        p[2] = c.b;
        p[3] = c.a;
      }
    }
  } else {
    const Rect bounds = rect_intersect(sel.bounds(), Rect{0, 0, document().width(), document().height()});
    if (bounds.empty()) {
      show_status("Select an area to pick up as a brush");
      return;
    }
    bw = bounds.w;
    bh = bounds.h;
    pixels.assign(static_cast<std::size_t>(bw) * static_cast<std::size_t>(bh) * 4, 0);
    const Layer& layer = document().layers().active_layer();
    for (int y = 0; y < bh; ++y) {
      for (int x = 0; x < bw; ++x) {
        const int cx = bounds.x + x;
        const int cy = bounds.y + y;
        Color c = Color::transparent();
        if (sel.contains(cx, cy)) {
          const int lx = cx - layer.offset_x();
          const int ly = cy - layer.offset_y();
          if (lx >= 0 && ly >= 0 && lx < layer.width() && ly < layer.height()) {
            c = layer.pixel(lx, ly);
          }
        }
        std::uint8_t* p = pixels.data() + (static_cast<std::size_t>(y) * bw + x) * 4;
        p[0] = c.r;
        p[1] = c.g;
        p[2] = c.b;
        p[3] = c.a;
      }
    }
  }
  brush_image_ = custom_brush_from_rgba(pixels.data(), bw, bh, bw * 4, background);
  if (brush_image_.empty()) {
    show_status("Could not pick up a brush");
    return;
  }
  show_status(Glib::ustring::compose("Custom brush %1×%2 — background color is transparent",
                                     brush_image_.width, brush_image_.height));
}

void MainWindow::action_effect_halftone() {
  HalftoneDialog dialog(*this);
  run_adjust_dialog(dialog, "Halftone", [&dialog, this]() -> EffectPreview::EffectFn {
    const Color ink = document().foreground().a == 0 ? Color::black() : document().foreground();
    const Color paper = document().background();
    const int cell = dialog.cell();
    const HalftoneScreen screen =
        dialog.screen() == 0 ? HalftoneScreen::Bayer : HalftoneScreen::Clustered;
    return [ink, paper, cell, screen](std::uint8_t* px, int w, int h, int stride) {
      halftone_rgba(px, w, h, stride, ink, paper, cell, screen);
    };
  });
}

void MainWindow::action_effect_diffuse() {
  DiffuseDialog dialog(*this);
  run_adjust_dialog(dialog, "Diffuse", [&dialog]() -> EffectPreview::EffectFn {
    const int radius = dialog.radius();
    return [radius](std::uint8_t* px, int w, int h, int stride) {
      diffuse_rgba(px, w, h, stride, radius, 0xC0FFEEu);
    };
  });
}

void MainWindow::action_effect_shadow() {
  DropShadowDialog dialog(*this);
  run_adjust_dialog(dialog, "Drop shadow", [&dialog]() -> EffectPreview::EffectFn {
    const int dx = dialog.offset_x();
    const int dy = dialog.offset_y();
    const Color shadow = dialog.shadow_color();
    if (dx == 0 && dy == 0) {
      return nullptr;
    }
    return [dx, dy, shadow](std::uint8_t* px, int w, int h, int stride) {
      drop_shadow_rgba(px, w, h, stride, dx, dy, shadow, infer_paper(px, w, h, stride));
    };
  });
}

void MainWindow::action_effect_wind() {
  WindDialog dialog(*this);
  run_adjust_dialog(dialog, "Wind", [&dialog]() -> EffectPreview::EffectFn {
    const int which = dialog.direction();
    const WindDirection direction = which == 1   ? WindDirection::Left
                                    : which == 2 ? WindDirection::Down
                                    : which == 3 ? WindDirection::Up
                                                 : WindDirection::Right;
    const int strength = dialog.strength();
    return [direction, strength](std::uint8_t* px, int w, int h, int stride) {
      wind_rgba(px, w, h, stride, direction, strength, 0xA11CEu, infer_paper(px, w, h, stride));
    };
  });
}

void MainWindow::action_effect_scanlines() {
  ScanlineDialog dialog(*this);
  run_adjust_dialog(dialog, "CRT scanlines", [&dialog]() -> EffectPreview::EffectFn {
    const int percent = dialog.percent();
    return [percent](std::uint8_t* px, int w, int h, int stride) {
      crt_scanlines_rgba(px, w, h, stride, percent);
    };
  });
}

void MainWindow::action_repeat_effect() {
  if (!last_effect_) {
    show_status("No effect to repeat");
    return;
  }
  apply_layer_effect(last_effect_name_.c_str(), last_effect_);
}

void MainWindow::action_view_scanlines() {
  canvas_.set_scanlines(!canvas_.scanlines());
  sync_view_actions();
  show_status(canvas_.scanlines() ? "CRT scanlines on" : "CRT scanlines off");
}

void MainWindow::action_effect_trace() {
  const Color ink = document().foreground().a == 0 ? Color::black() : document().foreground();
  apply_layer_effect("Trace edges", [ink](std::uint8_t* px, int w, int h, int stride) {
    trace_edges_rgba(px, w, h, stride, ink, infer_paper(px, w, h, stride));
  });
}

void MainWindow::action_effect_emboss() {
  apply_layer_effect("Emboss", [](std::uint8_t* px, int w, int h, int stride) {
    std::vector<std::uint8_t> src(static_cast<std::size_t>(h) * static_cast<std::size_t>(stride));
    std::memcpy(src.data(), px, src.size());
    emboss_rgba(src.data(), w, h, stride, px, stride);
  });
}

void MainWindow::apply_preferences() {
  canvas_.set_checker_colors(prefs_.checker_light, prefs_.checker_dark);
  if (prefs_.show_howdy) {
    play_intro();
  }
  canvas_.set_grid_threshold(prefs_.grid_threshold);
  canvas_.set_fatbits(prefs_.fatbits);
  pixel_perfect_ = prefs_.pixel_perfect;
  for (int i = 0; i < workspace_.count(); ++i) {
    workspace_.at(i).history().set_depth(prefs_.undo_limit);
    workspace_.at(i).history().set_byte_cap(suggested_undo_bytes());
  }
  sync_view_actions();
}

void MainWindow::sync_view_actions() {
  auto set_bool = [](const Glib::RefPtr<Gio::SimpleAction>& act, bool val) {
    if (act) {
      act->set_state(Glib::Variant<bool>::create(val));
    }
  };
  set_bool(grid_action_, canvas_.grid_visible());
  set_bool(fatbits_action_, canvas_.fatbits());
  set_bool(pixel_perfect_action_, pixel_perfect_);
  set_bool(snap_grid_action_, grid_snap_);
  set_bool(right_dock_action_, right_sidebar_.get_visible());
  set_bool(scanlines_action_, canvas_.scanlines());
  const auto win = get_window();
  const bool is_full =
      win && (win->get_state() & Gdk::WINDOW_STATE_FULLSCREEN) != Gdk::WindowState(0);
  set_bool(fullscreen_action_, is_full);
}

std::string MainWindow::export_filename_stem() {
  std::string stem = "untitled";
  if (document_ptr() != nullptr && !document().path().empty()) {
    stem = Glib::path_get_basename(document().path());
    const auto dot = stem.find_last_of('.');
    if (dot != std::string::npos && dot > 0) {
      stem = stem.substr(0, dot);
    }
  }
  return stem;
}

void MainWindow::action_preferences() {
  PreferencesDialog dialog(*this, prefs_);
  if (dialog.run() != Gtk::RESPONSE_OK) {
    return;
  }
  dialog.apply_to(prefs_);
  if (!prefs_.save()) {
    Gtk::MessageDialog err(*this, "Could not save preferences.", false, Gtk::MESSAGE_WARNING,
                           Gtk::BUTTONS_OK, true);
    err.set_secondary_text(Preferences::config_path());
    err.run();
  }
  apply_preferences();
  update_chrome();
  show_status("Preferences saved");
}

void MainWindow::action_shortcuts() {
  Gtk::Dialog dialog("Keyboard Shortcuts", *this, true);
  dialog.add_button("_Close", Gtk::RESPONSE_CLOSE);
  dialog.set_default_response(Gtk::RESPONSE_CLOSE);
  dialog.set_default_size(640, 560);
  dialog.set_resizable(true);
  auto* scroll = Gtk::manage(new Gtk::ScrolledWindow());
  scroll->set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  scroll->set_shadow_type(Gtk::SHADOW_NONE);
  auto* grid = Gtk::manage(new Gtk::Grid());
  grid->set_row_spacing(4);
  grid->set_column_spacing(24);
  grid->set_border_width(12);
  int nrows = 0;
  const ShortcutHelpRow* rows = shortcut_help_rows(nrows);
  for (int i = 0; i < nrows; ++i) {
    auto* action = Gtk::manage(new Gtk::Label(rows[i].action, Gtk::ALIGN_START));
    auto* keys = Gtk::manage(new Gtk::Label(rows[i].keys, Gtk::ALIGN_START));
    grid->attach(*action, 0, i, 1, 1);
    grid->attach(*keys, 1, i, 1, 1);
  }
  scroll->add(*grid);
  dialog.get_content_area()->pack_start(*scroll, Gtk::PACK_EXPAND_WIDGET);
  dialog.show_all();
  dialog.run();
}

void MainWindow::action_about() {
  Gtk::AboutDialog dialog;
  dialog.set_transient_for(*this);
  dialog.set_program_name(actions::kProductName);
  dialog.set_version(actions::kVersion);
  dialog.set_comments("Graphic design software inspired by the greats.");
  dialog.set_copyright("Copyright © 2026 The Lunduke Journal");
  dialog.set_license_type(Gtk::LICENSE_GPL_3_0);
  dialog.set_wrap_license(true);
  dialog.set_website("https://lunduke.com");
  dialog.set_website_label("lunduke.com");
  dialog.set_logo_icon_name(actions::kAppId);
  dialog.run();
}

void MainWindow::action_print() {
  if (!commit_live_edits()) {
    return;
  }
  auto op = Gtk::PrintOperation::create();
  op->set_n_pages(1);
  op->set_embed_page_setup(true);
  op->set_unit(Gtk::UNIT_POINTS);
  op->signal_draw_page().connect([this](const Glib::RefPtr<Gtk::PrintContext>& ctx, int) {
    if (!ctx) {
      return;
    }
    const int w = document().width();
    const int h = document().height();
    if (w < 1 || h < 1) {
      return;
    }
    std::vector<std::uint8_t> flat;
    composite_visible(flat);
    auto surface = Cairo::ImageSurface::create(Cairo::FORMAT_ARGB32, w, h);
    std::uint8_t* dst = surface->get_data();
    const int dst_stride = surface->get_stride();
    for (int y = 0; y < h; ++y) {
      std::uint8_t* drow = dst + static_cast<std::size_t>(y) * static_cast<std::size_t>(dst_stride);
      const std::uint8_t* srow =
          flat.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4;
      for (int x = 0; x < w; ++x) {
        const std::uint8_t* s = srow + static_cast<std::size_t>(x) * 4;
        const int a = s[3];
        drow[static_cast<std::size_t>(x) * 4 + 0] =
            static_cast<std::uint8_t>((static_cast<int>(s[2]) * a + 127) / 255);
        drow[static_cast<std::size_t>(x) * 4 + 1] =
            static_cast<std::uint8_t>((static_cast<int>(s[1]) * a + 127) / 255);
        drow[static_cast<std::size_t>(x) * 4 + 2] =
            static_cast<std::uint8_t>((static_cast<int>(s[0]) * a + 127) / 255);
        drow[static_cast<std::size_t>(x) * 4 + 3] = static_cast<std::uint8_t>(a);
      }
    }
    surface->mark_dirty();
    auto cr = ctx->get_cairo_context();
    const double pw = ctx->get_width();
    const double ph = ctx->get_height();
    const double scale = std::min(pw / static_cast<double>(w), ph / static_cast<double>(h));
    const double dw = static_cast<double>(w) * scale;
    const double dh = static_cast<double>(h) * scale;
    cr->save();
    cr->set_source_rgb(1.0, 1.0, 1.0);
    cr->paint();
    cr->translate((pw - dw) * 0.5, (ph - dh) * 0.5);
    cr->scale(scale, scale);
    cr->set_source(surface, 0, 0);
    cr->paint();
    cr->restore();
  });
  try {
    op->run(Gtk::PRINT_OPERATION_ACTION_PRINT_DIALOG, *this);
  } catch (const Gtk::PrintError& error) {
    Gtk::MessageDialog err(*this, "Could not print.", false, Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK,
                           true);
    err.set_secondary_text(error.what());
    err.run();
  }
}


void MainWindow::action_fullscreen() {
  const auto win = get_window();
  const bool is_full =
      win && (win->get_state() & Gdk::WINDOW_STATE_FULLSCREEN) != Gdk::WindowState(0);
  if (is_full) {
    unfullscreen();
  } else {
    fullscreen();
  }
  if (fullscreen_action_) {
    fullscreen_action_->set_state(Glib::Variant<bool>::create(!is_full));
  }
}

void MainWindow::action_revert() {
  const std::string path = document().path();
  if (path.empty()) {
    show_status("Nothing to revert");
    return;
  }
  const bool live = active_tool_ != nullptr &&
                    (active_tool_->captures_keys() || active_tool_->has_uncommitted_preview() ||
                     active_tool_->is_stroking());
  if (document().dirty() || live || document().selection().floating()) {
    Gtk::MessageDialog dialog(*this, "Revert to last saved file? Unsaved changes will be lost.",
                              false, Gtk::MESSAGE_QUESTION, Gtk::BUTTONS_NONE, true);
    dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
    dialog.add_button("_Revert", Gtk::RESPONSE_YES);
    if (dialog.run() != Gtk::RESPONSE_YES) {
      return;
    }
  }
  if (!open_path(path, true)) {
    return;
  }
  show_status("Reverted");
}

void MainWindow::remember_recent(const std::string& path) {
  if (path.empty() || path[0] != '/') {
    return;
  }
  if (crash_recovery::path_is_recovery(path)) {
    return;
  }
  prefs_.add_recent(path);
  rebuild_recent_menu();
  // Round 15 P-4: also the desktop-wide list (file chooser "Recent").
  register_recent_file(path);
}

void MainWindow::rebuild_recent_menu() {
  if (recent_item_ == nullptr) {
    return;
  }
  auto* submenu = Gtk::manage(new Gtk::Menu());
  if (prefs_.recent_files.empty()) {
    auto* empty = Gtk::manage(new Gtk::MenuItem("(empty)"));
    empty->set_sensitive(false);
    submenu->append(*empty);
  } else {
    int i = 0;
    for (const auto& path : prefs_.recent_files) {
      auto* item = Gtk::manage(new Gtk::MenuItem(path, false));
      item->signal_activate().connect([this, path]() { open_path(path); });
      submenu->append(*item);
      ++i;
      if (i >= 10) {
        break;
      }
    }
    submenu->append(*Gtk::manage(new Gtk::SeparatorMenuItem()));
    auto* clear = Gtk::manage(new Gtk::MenuItem("Clear Recent"));
    clear->signal_activate().connect([this]() {
      prefs_.recent_files.clear();
      prefs_.save();
      rebuild_recent_menu();
    });
    submenu->append(*clear);
  }
  submenu->show_all();
  recent_item_->set_submenu(*submenu);
}

void MainWindow::offer_recovery() {
  const std::vector<std::string> files = crash_recovery::list_recovery_files();
  if (files.empty()) {
    return;
  }
  // P-2 (round 11): show the document's name and when it was last
  // autosaved, not the internal recovery file name. Long lists are cut so
  // the dialog stays on screen at GDK_SCALE=2.
  Glib::ustring secondary = files.size() == 1 ? "Unsaved work from a previous session:\n"
                                              : "Unsaved documents from a previous session:\n";
  const std::size_t shown_max = 5;
  for (std::size_t i = 0; i < files.size() && i < shown_max; ++i) {
    secondary += "\u2022 ";
    secondary += crash_recovery::describe(files[i]);
    secondary += "\n";
  }
  if (files.size() > shown_max) {
    secondary += Glib::ustring::compose("\u2026and %1 more\n", files.size() - shown_max);
  }
  secondary += "\n\"Not Now\" keeps them for the next time Paint starts.";
  Gtk::MessageDialog dialog(*this, "Recover unsaved documents?", false, Gtk::MESSAGE_QUESTION,
                            Gtk::BUTTONS_NONE, true);
  dialog.set_secondary_text(secondary);
  dialog.set_position(Gtk::WIN_POS_CENTER);
  dialog.add_button("_Discard\u2026", Gtk::RESPONSE_NO);
  dialog.add_button("_Not Now", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Recover", Gtk::RESPONSE_YES);
  dialog.set_default_response(Gtk::RESPONSE_YES);
  int response = Gtk::RESPONSE_CANCEL;
  bool confirmed = false;
  // P-2 (round 13): cancelling "Delete unsaved work?" goes back to this prompt.
  for (;;) {
  response = dialog.run();
  dialog.hide();
  confirmed = false;
  if (response == Gtk::RESPONSE_NO) {
    // P-1 (round 11): deleting recovered work needs a second, explicit yes.
    Gtk::MessageDialog confirm(*this, "Delete unsaved work?", false, Gtk::MESSAGE_WARNING,
                               Gtk::BUTTONS_NONE, true);
    confirm.set_secondary_text(files.size() == 1
                                   ? "The recovered document will be deleted permanently."
                                   : "All recovered documents will be deleted permanently.");
    confirm.set_position(Gtk::WIN_POS_CENTER);
    confirm.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
    confirm.add_button("_Delete", Gtk::RESPONSE_ACCEPT);
    confirm.set_default_response(Gtk::RESPONSE_CANCEL);
    confirmed = confirm.run() == Gtk::RESPONSE_ACCEPT;
    confirm.hide();
  }
  if (!crash_recovery::discard_cancel_returns_to_prompt(response == Gtk::RESPONSE_NO, confirmed)) {
    break;
  }
  }
  switch (crash_recovery::recovery_choice(response == Gtk::RESPONSE_YES,
                                          response == Gtk::RESPONSE_NO, confirmed)) {
    case crash_recovery::RecoveryChoice::Recover:
      for (const std::string& path : files) {
        // P-1 (round 12): read the name and original path before the open
        // and before the sidecar is cleared.
        const std::string shown = crash_recovery::recovered_name(path);
        const std::string original = crash_recovery::read_original_path(path);
        if (open_path(path) && document_ptr() != nullptr && recovery_file_consumed(true)) {
          document().set_path(original);
          document().set_dirty(true);
          update_title();
          update_tab_labels();
          show_status("Recovered \u201c" + shown + "\u201d" +
                      (original.empty() ? std::string(" (not saved yet)")
                                        : std::string(" from ") +
                                              original));
          // P-1 (round 13): the recovered work lives only in memory until
          // the next autosave tick. Keep the file as this document's
          // autosave instead of deleting it; the next autosave replaces it
          // and saving the document removes it.
          const std::string dest = crash_recovery::autosave_path_for(document().recovery_id());
          // P-2 (round 14): an unsaved (legacy) drawing keeps the label
          // it was offered under, here and in every later autosave.
          if (original.empty()) {
            document().set_recovery_label(shown);
          }
          if (crash_recovery::adopt_file(path, dest)) {
            crash_recovery::write_name(
                dest, crash_recovery::sidecar_title(original, document().recovery_label()), original);
          }
        } else {
          show_status("Recovery was not applied. The file was kept.");
        }
      }
      break;
    case crash_recovery::RecoveryChoice::Discard:
      for (const std::string& path : files) {
        crash_recovery::clear_file(path);
      }
      crash_recovery::clear();
      break;
    case crash_recovery::RecoveryChoice::Keep:
      show_status("Unsaved work was kept. Paint will offer it again next time.");
      break;
  }
}

void MainWindow::on_unhandled_exception() {
  try {
    throw;
  } catch (const std::bad_alloc&) {
    report_out_of_memory();
  }
}

void MainWindow::report_out_of_memory() {
  static bool busy = false;
  if (busy) {
    return;
  }
  busy = true;
  // The failed step threw before it was committed, so the document is
  // unchanged. Try to write a recovery copy now in case memory stays short.
  int saved = 0;
  for (int i = 0; i < workspace_.count(); ++i) {
    Document& doc = workspace_.at(i);
    if (!doc.dirty()) {
      continue;
    }
    try {
      std::string error;
      // No merged image: cached layer PNGs are reused, so this copies little.
      const OraSnapshot snap = capture_ora_snapshot(doc, false);
      if (crash_recovery::prepare_state_dir(error) &&
          save_ora_snapshot(crash_recovery::autosave_path_for(doc.recovery_id()), snap, error)) {
        crash_recovery::write_name(crash_recovery::autosave_path_for(doc.recovery_id()),
                                   crash_recovery::sidecar_title(doc.path(), doc.recovery_label()),
                                   doc.path());
        ++saved;
      }
    } catch (...) {
    }
  }
  try {
    Gtk::MessageDialog dialog(*this, "Not enough memory", false, Gtk::MESSAGE_ERROR,
                              Gtk::BUTTONS_OK, true);
    std::string detail =
        "The last action was cancelled because there was not enough memory. Your picture was kept.";
    if (saved > 0) {
      detail += " A recovery copy was saved.";
    }
    detail += " Save your work, then close other pictures or programs before trying again.";
    dialog.set_secondary_text(detail);
    dialog.run();
  } catch (...) {
  }
  show_status("Not enough memory");
  busy = false;
}

void MainWindow::start_recovery_save() {
  if (!recovery_slot_ || workspace_.count() < 1) {
    return;
  }
  const bool stroke = active_tool_ != nullptr && active_tool_->is_stroking();
  const bool text = active_tool_ != nullptr && active_tool_->captures_keys();
  const bool floating = document_ptr() != nullptr && document().selection().floating();
  const int active = workspace_.active_index();
  struct Job {
    OraSnapshot snapshot;
    std::string dest;
    std::uint64_t id = 0;
    std::string sig;  // empty for synthetic content: never marked current
    std::string title;  // P-2 (round 11): shown by the recovery prompt
    std::string original_path;  // P-1 (round 12): restored on Recover
  };
  std::vector<Job> jobs;
  const gint64 now = g_get_monotonic_time();
  const bool idle_long = last_edit_us_ == 0 || (now - last_edit_us_) >= 120LL * G_USEC_PER_SEC;
  for (int i = 0; i < workspace_.count(); ++i) {
    Document& doc = workspace_.at(i);
    if (!crash_recovery::recovery_tick_should_run(doc.dirty(), live_effect_preview_, stroke, text,
                                                 floating)) {
      continue;
    }
    // P-6: skip documents whose recovery file is already current. Anything
    // that may paint synthetic content (preview, stroke, text, float) is
    // never skipped and resets the fingerprint.
    const bool synthetic =
        doc.selection().floating() ||
        (i == active && (stroke || text || (effect_preview_ != nullptr && effect_preview_->previewing())));
    const std::string sig = crash_recovery::recovery_signature(doc);
    const std::string dest = crash_recovery::autosave_path_for(doc.recovery_id());
    if (!synthetic) {
      if (recovery_sig_.is_current(doc.recovery_id(), sig, dest)) {
        continue;
      }
    } else {
      recovery_sig_.forget(doc.recovery_id());
    }
    // P-2 (round 9): this runs from the autosave timer. An allocation failure
    // here must not reach the global handler and its "Not enough memory"
    // dialog; log it and let the next tick retry.
    const bool ok = crash_recovery::run_background_step([&]() {
      const bool large = doc.width() > 2048 || doc.height() > 2048;
      OraSnapshot snapshot = capture_ora_snapshot(doc, !large || idle_long);
      if (i == active && effect_preview_ != nullptr && effect_preview_->previewing()) {
        const Layer* pristine = effect_preview_->pristine();
        const int layer_index = effect_preview_->layer_index();
        if (pristine != nullptr && layer_index >= 0 &&
            layer_index < static_cast<int>(snapshot.layers.size())) {
          OraSnapshotLayer& item = snapshot.layers[static_cast<std::size_t>(layer_index)];
          const std::size_t bytes = static_cast<std::size_t>(pristine->stride()) *
                                    static_cast<std::size_t>(pristine->height());
          item.cached_png.clear();
          item.pixels.assign(pristine->pixels(), pristine->pixels() + bytes);
          item.width = pristine->width();
          item.height = pristine->height();
          item.stride = pristine->stride();
          item.identity = 0;  // synthetic content: never use the layer PNG cache
        }
      }
      if (i == active && active_tool_ != nullptr) {
        int overlay_index = active_tool_->preview_layer();
        if (overlay_index < 0) {
          overlay_index = doc.layers().active_index();
        }
        if (overlay_index >= 0 && overlay_index < static_cast<int>(snapshot.layers.size())) {
          OraSnapshotLayer& item = snapshot.layers[static_cast<std::size_t>(overlay_index)];
          ensure_snapshot_pixels(item, doc.layers().at(overlay_index));
          if (active_tool_->paint_recovery_overlay(overlay_index, item.pixels.data(), item.width,
                                                  item.height, item.stride)) {
            item.identity = 0;  // synthetic content: never use the layer PNG cache
          }
        }
      }
      if (doc.selection().floating()) {
        int float_index = doc.selection().source_layer();
        if (float_index < 0 || float_index >= static_cast<int>(snapshot.layers.size())) {
          float_index = doc.layers().active_index();
        }
        if (float_index >= 0 && float_index < static_cast<int>(snapshot.layers.size())) {
          OraSnapshotLayer& item = snapshot.layers[static_cast<std::size_t>(float_index)];
          const Layer& layer = doc.layers().at(float_index);
          ensure_snapshot_pixels(item, layer);
          if (composite_floating_into_buffer(doc.selection(), item.pixels.data(), item.width,
                                            item.height, item.stride, layer.offset_x(),
                                            layer.offset_y())) {
            item.identity = 0;  // synthetic content: never use the layer PNG cache
          }
        }
      }
      jobs.push_back(Job{std::move(snapshot), dest, doc.recovery_id(), synthetic ? std::string() : sig,
                         crash_recovery::sidecar_title(doc.path(), doc.recovery_label()),
                         doc.path()});
    }, "crash-recovery snapshot");
    if (!ok) {
      recovery_sig_.forget(doc.recovery_id());
    }
  }
  if (jobs.empty()) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(recovery_slot_->mu);
    if (recovery_slot_->window == nullptr) {
      return;
    }
    if (recovery_slot_->busy) {
      recovery_slot_->pending = true;
      return;
    }
    recovery_slot_->busy = true;
  }
  auto slot = recovery_slot_;
  try {
    std::thread([slot, jobs = std::move(jobs)]() mutable {
      std::vector<RecoverySlot::Result> results;
      for (Job& job : jobs) {
        bool ok = false;
        try {
          std::string error;
          // On failure any previous recovery file stays in place.
          ok = crash_recovery::prepare_state_dir(error) &&
               save_ora_snapshot(job.dest, job.snapshot, error);
          if (ok) {
            crash_recovery::write_name(job.dest, job.title, job.original_path);
          }
          if (!ok) {
            g_warning("lunduke-paint: recovery write failed (%s); will retry", error.c_str());
          }
        } catch (...) {
          ok = false;
        }
        results.push_back(RecoverySlot::Result{job.id, std::move(job.sig), ok});
      }
      {
        std::lock_guard<std::mutex> lock(slot->mu);
        for (auto& r : results) {
          slot->results.push_back(std::move(r));
        }
      }
      g_idle_add(&MainWindow::recovery_idle_cb, new RecoveryIdle{slot});
    }).detach();
  } catch (...) {
    std::lock_guard<std::mutex> lock(recovery_slot_->mu);
    recovery_slot_->busy = false;
  }
}

bool MainWindow::on_recovery_tick() {
  const bool stroke = active_tool_ != nullptr && active_tool_->is_stroking();
  const bool text = active_tool_ != nullptr && active_tool_->captures_keys();
  const bool floating = document_ptr() != nullptr && document().selection().floating();
  bool any = false;
  for (int i = 0; i < workspace_.count(); ++i) {
    if (crash_recovery::recovery_tick_should_run(workspace_.at(i).dirty(), live_effect_preview_,
                                                stroke, text, floating)) {
      any = true;
      break;
    }
  }
  if (!any) {
    return true;
  }
  if (recovery_slot_) {
    std::lock_guard<std::mutex> lock(recovery_slot_->mu);
    if (recovery_slot_->busy) {
      recovery_slot_->pending = true;
      return true;
    }
  }
  start_recovery_save();
  return true;
}

void MainWindow::on_drag_data_received(const Glib::RefPtr<Gdk::DragContext>& context, int /*x*/,
                                      int /*y*/, const Gtk::SelectionData& data, guint /*info*/,
                                      guint time) {
  bool ok = false;
  for (const auto& uri : data.get_uris()) {
    auto file = Gio::File::create_for_uri(uri);
    if (!file) {
      continue;
    }
    const std::string path = file->get_path();
    if (!path.empty() && open_path(path)) {
      ok = true;
    }
  }
  context->drag_finish(ok, false, time);
}

void MainWindow::action_paste_as_layer() {
  int w = 0;
  int h = 0;
  std::vector<std::uint8_t> rgba;
  if (!read_clipboard_image(w, h, rgba)) {
    return;
  }
  if (!document().paste_as_new_layer(w, h, rgba.data())) {
    return;
  }
  show_status("Pasted as new layer");
}

void MainWindow::action_new_screenshot() {
  ScreenshotKind kind = ScreenshotKind::WholeScreen;
  int delay_sec = 1;
  {
    Gtk::Dialog dialog("New from Screenshot", *this, true);
    dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
    dialog.add_button("C_apture", Gtk::RESPONSE_OK);
    dialog.set_default_response(Gtk::RESPONSE_OK);
    Gtk::RadioButton whole("Whole screen");
    Gtk::RadioButton window("Active window");
    Gtk::RadioButton region("Selected region");
    Gtk::RadioButton::Group group = whole.get_group();
    window.set_group(group);
    region.set_group(group);
    whole.set_active(true);
    Gtk::SpinButton delay;
    delay.set_range(0, 10);
    delay.set_increments(1, 5);
    delay.set_value(1);
    delay.set_digits(0);
    delay.set_activates_default(true);
    auto* box = dialog.get_content_area();
    box->pack_start(whole, Gtk::PACK_SHRINK);
    box->pack_start(window, Gtk::PACK_SHRINK);
    box->pack_start(region, Gtk::PACK_SHRINK);
    box->pack_start(*Gtk::manage(new Gtk::Label("Delay (seconds)")), Gtk::PACK_SHRINK);
    box->pack_start(delay, Gtk::PACK_SHRINK);
    dialog.show_all();
    if (dialog.run() != Gtk::RESPONSE_OK) {
      return;
    }
    if (window.get_active()) {
      kind = ScreenshotKind::ActiveWindow;
    } else if (region.get_active()) {
      kind = ScreenshotKind::Region;
    }
    // Commit text typed into the spin button but not yet activated/tabbed out.
    delay.update();
    delay_sec = delay.get_value_as_int();
    dialog.hide();
  }
  struct SuppressHideDeleteGuard {
    MainWindow& self;
    Glib::RefPtr<Gtk::Application> app;
    explicit SuppressHideDeleteGuard(MainWindow& s) : self(s), app(s.get_application()) {
      ++self.suppress_hide_delete_depth_;
      // The countdown and region picker are non-modal, so mark the window busy
      // for the whole capture: app.quit is ignored and second-instance opens
      // are deferred instead of presenting the hidden window mid-capture.
      ++self.busy_depth_;
      if (app) {
        app->hold();
      }
    }
    ~SuppressHideDeleteGuard() {
      if (app) {
        if (!self.get_application()) {
          app->add_window(self);
        }
        app->release();
      }
      --self.busy_depth_;
      --self.suppress_hide_delete_depth_;
    }
  };
  const SuppressHideDeleteGuard hide_guard(*this);
  hide();
  while (Glib::MainContext::get_default()->pending()) {
    Glib::MainContext::get_default()->iteration(false);
  }
  const int wait_ms = delay_sec * 1000;
  if (wait_ms > 0) {
    Gtk::Dialog countdown("Capturing screenshot", false);
    countdown.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
    Gtk::Label tick;
    countdown.get_content_area()->pack_start(tick, Gtk::PACK_SHRINK);
    countdown.show_all();
    int left = delay_sec;
    bool cancelled = false;
    tick.set_text("Capturing in " + std::to_string(left) + "…");
    countdown.signal_response().connect([&](int response) {
      if (response == Gtk::RESPONSE_CANCEL || response == Gtk::RESPONSE_DELETE_EVENT) {
        cancelled = true;
      }
    });
    while (left > 0 && !cancelled) {
      const gint64 until = g_get_monotonic_time() + 1000000;
      while (g_get_monotonic_time() < until && !cancelled) {
        while (Glib::MainContext::get_default()->pending()) {
          Glib::MainContext::get_default()->iteration(false);
        }
        g_usleep(10000);
      }
      --left;
      if (!cancelled) {
        tick.set_text("Capturing in " + std::to_string(left) + "…");
      }
    }
    countdown.hide();
    while (Glib::MainContext::get_default()->pending()) {
      Glib::MainContext::get_default()->iteration(false);
    }
    if (cancelled) {
      show();
      present();
      show_status("Screenshot cancelled");
      return;
    }
  }
  Rect picked{};
  if (kind == ScreenshotKind::Region) {
    if (!select_screen_region(picked)) {
      show();
      present();
      show_status("Screenshot cancelled");
      return;
    }
  }
  LoadedImage shot = capture_screenshot(kind, 0, picked);
  show();
  present();
  if (!shot.ok()) {
    report_blocked(shot.error.empty() ? "Could not capture the screen" : shot.error.c_str());
    return;
  }
  if (!warn_size(shot.width, shot.height)) {
    return;
  }
  auto doc = Document::create(shot.width, shot.height, Color::transparent(), "Screenshot");
  if (!doc) {
    return;
  }
  doc->layers().active_layer().set_pixels(shot.width, shot.height, shot.rgba.data(), shot.width * 4);
  if (!adopt_document(std::move(doc), false, LivePath::NewDocument)) {
    return;
  }
  show_status("Captured screenshot");
}

void MainWindow::action_save_webp() {
  const SaveBinding binding(*this);
  Gtk::Dialog opts("Save as WebP", *this, true);
  opts.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  opts.add_button("_Save", Gtk::RESPONSE_OK);
  opts.set_default_response(Gtk::RESPONSE_OK);
  auto* content = opts.get_content_area();
  content->set_spacing(6);
  content->set_border_width(8);
  Gtk::CheckButton lossless("Lossless");
  lossless.set_active(webp_lossless_);
  Gtk::Box qrow(Gtk::ORIENTATION_HORIZONTAL, 8);
  Gtk::Label qlabel("Quality:");
  Gtk::SpinButton quality;
  quality.set_range(1, 100);
  quality.set_increments(1, 10);
  quality.set_digits(0);
  quality.set_value(webp_quality_);
  quality.set_activates_default(true);
  qrow.pack_start(qlabel, Gtk::PACK_SHRINK);
  qrow.pack_start(quality, Gtk::PACK_EXPAND_WIDGET);
  auto sync_quality_sens = [&]() {
    const bool lossy = !lossless.get_active();
    qlabel.set_sensitive(lossy);
    quality.set_sensitive(lossy);
  };
  lossless.signal_toggled().connect(sync_quality_sens);
  sync_quality_sens();
  content->pack_start(lossless, Gtk::PACK_SHRINK);
  content->pack_start(qrow, Gtk::PACK_SHRINK);
  opts.show_all();
  if (opts.run() != Gtk::RESPONSE_OK) {
    return;
  }
  quality.update();
  Gtk::FileChooserDialog dialog(*this, "Save as WebP", Gtk::FILE_CHOOSER_ACTION_SAVE);
  dialog.set_do_overwrite_confirmation(true);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Save", Gtk::RESPONSE_ACCEPT);
  dialog.set_default_response(Gtk::RESPONSE_ACCEPT);
  auto filter = Gtk::FileFilter::create();
  filter->set_name("WebP image (*.webp)");
  filter->add_pattern("*.webp");
  dialog.add_filter(filter);
  dialog.set_current_name(export_filename_stem() + ".webp");
  if (dialog.run() != Gtk::RESPONSE_ACCEPT) {
    return;
  }
  const std::string chosen = dialog.get_filename();
  std::string path = chosen;
  if (path.empty()) {
    return;
  }
  if (format_from_path(path) != ImageFormat::Webp) {
    path += ".webp";
  }
  if (path != chosen && !confirm_overwrite_if_exists(path)) {
    return;
  }
  webp_lossless_ = lossless.get_active();
  webp_quality_ = quality.get_value_as_int();
  if (!rebind_save_target()) {
    return;
  }
  if (!save_to_path(path, ImageFormat::Webp, false)) {
    return;
  }
  show_status("Exported WebP");
}

void MainWindow::action_save_ico() {
  const SaveBinding binding(*this);
  Gtk::Dialog sizes_dialog("ICO sizes", *this, true);
  sizes_dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  sizes_dialog.add_button("C_ontinue", Gtk::RESPONSE_OK);
  sizes_dialog.set_default_response(Gtk::RESPONSE_OK);
  sizes_dialog.get_content_area()->set_spacing(4);
  sizes_dialog.get_content_area()->set_border_width(8);
  const int all_sizes[] = {16, 32, 48, 64, 128, 256};
  Gtk::CheckButton checks[6];
  const int src_edge = std::max(document().width(), document().height());
  bool any_default = false;
  for (int i = 0; i < 6; ++i) {
    checks[i].set_label(std::to_string(all_sizes[i]) + "×" + std::to_string(all_sizes[i]));
    const bool on = all_sizes[i] <= src_edge;
    checks[i].set_active(on);
    any_default = any_default || on;
    sizes_dialog.get_content_area()->pack_start(checks[i], Gtk::PACK_SHRINK);
  }
  if (!any_default) {
    checks[0].set_active(true);
  }
  sizes_dialog.show_all();
  if (sizes_dialog.run() != Gtk::RESPONSE_OK) {
    return;
  }
  ico_sizes_.clear();
  for (int i = 0; i < 6; ++i) {
    if (checks[i].get_active()) {
      ico_sizes_.push_back(all_sizes[i]);
    }
  }
  if (ico_sizes_.empty()) {
    report_blocked("Choose at least one icon size");
    return;
  }
  Gtk::FileChooserDialog dialog(*this, "Save as ICO", Gtk::FILE_CHOOSER_ACTION_SAVE);
  dialog.set_do_overwrite_confirmation(true);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Save", Gtk::RESPONSE_ACCEPT);
  dialog.set_default_response(Gtk::RESPONSE_ACCEPT);
  auto filter = Gtk::FileFilter::create();
  filter->set_name("Windows icon (*.ico)");
  filter->add_pattern("*.ico");
  dialog.add_filter(filter);
  dialog.set_current_name(export_filename_stem() + ".ico");
  if (dialog.run() != Gtk::RESPONSE_ACCEPT) {
    return;
  }
  const std::string chosen = dialog.get_filename();
  std::string path = chosen;
  if (path.empty()) {
    return;
  }
  if (format_from_path(path) != ImageFormat::Ico) {
    path += ".ico";
  }
  if (path != chosen && !confirm_overwrite_if_exists(path)) {
    return;
  }
  if (!rebind_save_target()) {
    return;
  }
  if (!save_to_path(path, ImageFormat::Ico, false)) {
    return;
  }
  show_status("Exported ICO");
}

void MainWindow::action_fatbits() {
  canvas_.set_fatbits(!canvas_.fatbits());
  prefs_.fatbits = canvas_.fatbits();
  prefs_.save();
  sync_view_actions();
  show_status(canvas_.fatbits() ? "FatBits preview on" : "FatBits preview off");
}

void MainWindow::action_pixel_perfect() {
  pixel_perfect_ = !pixel_perfect_;
  prefs_.pixel_perfect = pixel_perfect_;
  prefs_.save();
  sync_view_actions();
  show_status(pixel_perfect_ ? "Pixel-perfect pencil on" : "Pixel-perfect pencil off");
}

void MainWindow::action_perspective() {
  if (!commit_live_edits()) {
    return;
  }
  const bool has_sel = !document().selection().empty() && !document().selection().inverted();
  SelectionState before = document().selection().capture();
  const Layer& active = document().layers().active_layer();
  int src_w = active.width();
  int src_h = active.height();
  int origin_x = active.offset_x();
  int origin_y = active.offset_y();
  if (has_sel) {
    if (!prepare_float_for_transform()) {
      return;
    }
    src_w = document().selection().float_w();
    src_h = document().selection().float_h();
    origin_x = document().selection().float_x();
    origin_y = document().selection().float_y();
  } else if (document().active_locked()) {
    report_blocked("Layer is locked");
    return;
  } else if (!document().layers().active_layer().visible()) {
    report_blocked("Active layer is hidden");
    return;
  }
  Gtk::Dialog dialog("Perspective Warp", *this, true);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_OK", Gtk::RESPONSE_OK);
  dialog.set_default_response(Gtk::RESPONSE_OK);
  Gtk::SpinButton spins[8];
  const int defaults[8] = {origin_x, origin_y, origin_x + src_w, origin_y,
                           origin_x + src_w, origin_y + src_h, origin_x, origin_y + src_h};
  auto* grid = Gtk::manage(new Gtk::Grid());
  grid->set_row_spacing(6);
  grid->set_column_spacing(8);
  grid->set_border_width(8);
  const char* labels[8] = {"NW X", "NW Y", "NE X", "NE Y", "SE X", "SE Y", "SW X", "SW Y"};
  for (int i = 0; i < 8; ++i) {
    spins[i].set_range(-kHardMaxSide, kHardMaxSide * 2);
    spins[i].set_increments(1, 10);
    spins[i].set_digits(0);
    spins[i].set_value(defaults[i]);
    spins[i].set_activates_default(true);
    grid->attach(*Gtk::manage(new Gtk::Label(labels[i])), 0, i, 1, 1);
    grid->attach(spins[i], 1, i, 1, 1);
  }
  dialog.get_content_area()->pack_start(*grid, Gtk::PACK_SHRINK);
  dialog.show_all();
  if (dialog.run() != Gtk::RESPONSE_OK) {
    if (has_sel && !before.floating && document().selection().floating()) {
      document().selection().restore(before);
      canvas_.invalidate_all();
    }
    return;
  }
  for (int i = 0; i < 8; ++i) {
    spins[i].update();
  }
  Quad quad;
  for (int i = 0; i < 4; ++i) {
    quad.x[i] = spins[i * 2].get_value();
    quad.y[i] = spins[i * 2 + 1].get_value();
  }
  if (!perspective_quad_valid(quad)) {
    if (has_sel && !before.floating && document().selection().floating()) {
      document().selection().restore(before);
      canvas_.invalidate_all();
    }
    report_blocked("Those corners do not make a usable perspective shape");
    return;
  }
  if (has_sel) {
    Selection& sel = document().selection();
    SampledPixels sampled =
        perspective_warp_nearest(sel.float_pixels(), sel.float_w(), sel.float_h(), sel.float_w() * 4,
                                 sel.float_coverage(), quad);
    if (sampled.width < 1 || sampled.height < 1) {
      document().selection().restore(before);
      report_blocked("Those corners do not make a usable perspective shape");
      return;
    }
    double minx = quad.x[0];
    double miny = quad.y[0];
    for (int i = 1; i < 4; ++i) {
      minx = std::min(minx, quad.x[i]);
      miny = std::min(miny, quad.y[i]);
    }
    sel.transform_float(static_cast<int>(std::floor(minx)), static_cast<int>(std::floor(miny)),
                        sampled.width, sampled.height, std::move(sampled.rgba),
                        std::move(sampled.coverage));
    document().arm_pending_transform("Perspective warp", before);
    canvas_.invalidate_all();
    update_chrome();
    return;
  }
  Layer& layer = document().layers().active_layer();
  SampledPixels sampled = perspective_warp_nearest(layer.pixels(), layer.width(), layer.height(),
                                                   layer.stride(), nullptr, quad);
  if (sampled.width < 1 || sampled.height < 1 || sampled.rgba.empty()) {
    report_blocked("Those corners do not make a usable perspective shape");
    return;
  }
  const int new_ox = static_cast<int>(std::floor(std::min(std::min(quad.x[0], quad.x[1]),
                                                         std::min(quad.x[2], quad.x[3]))));
  const int new_oy = static_cast<int>(std::floor(std::min(std::min(quad.y[0], quad.y[1]),
                                                         std::min(quad.y[2], quad.y[3]))));
  auto cmd = LayerBufferCommand::from_layer(
      "Perspective warp", document().layers().active_index(), layer.width(), layer.height(),
      layer.offset_x(), layer.offset_y(), layer.pixels(), layer.stride(), sampled.width,
      sampled.height, new_ox, new_oy, sampled.rgba.data(), sampled.width * 4);
  document().commit(std::move(cmd));
  canvas_.invalidate_all();
}

void MainWindow::action_palette_load() {
  Gtk::FileChooserDialog dialog(*this, "Load Palette", Gtk::FILE_CHOOSER_ACTION_OPEN);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Open", Gtk::RESPONSE_ACCEPT);
  auto filter = Gtk::FileFilter::create();
  filter->set_name("Palettes (*.gpl, *.pal)");
  // Patterns are case-sensitive on Linux; load_palette_file() is not.
  filter->add_pattern("*.gpl");
  filter->add_pattern("*.pal");
  filter->add_pattern("*.GPL");
  filter->add_pattern("*.PAL");
  filter->add_pattern("*.Gpl");
  filter->add_pattern("*.Pal");
  dialog.add_filter(filter);
  if (dialog.run() != Gtk::RESPONSE_ACCEPT) {
    return;
  }
  PaletteFile pal = load_palette_file(dialog.get_filename());
  if (!pal.ok()) {
    report_blocked(pal.error.c_str());
    return;
  }
  colors_panel_.set_palette(pal.colors);
  show_status("Palette loaded");
}

void MainWindow::action_palette_save() {
  Gtk::FileChooserDialog dialog(*this, "Save Palette", Gtk::FILE_CHOOSER_ACTION_SAVE);
  dialog.set_do_overwrite_confirmation(true);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Save", Gtk::RESPONSE_ACCEPT);
  dialog.set_current_name("palette.gpl");
  if (dialog.run() != Gtk::RESPONSE_ACCEPT) {
    return;
  }
  const std::string chosen = dialog.get_filename();
  std::string path = chosen;
  std::string suffix;
  if (path.size() >= 4) {
    suffix = path.substr(path.size() - 4);
    for (char& ch : suffix) {
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
  }
  std::string error;
  const auto& pal = colors_panel_.palette();
  bool ok = false;
  if (suffix == ".pal") {
    ok = save_pal(path, pal.data(), static_cast<int>(pal.size()), error);
  } else {
    if (suffix != ".gpl") {
      path += ".gpl";
      if (!confirm_overwrite_if_exists(path)) {
        return;
      }
    }
    ok = save_gpl(path, "Lunduke Paint", pal.data(), static_cast<int>(pal.size()), error);
  }
  if (!ok) {
    report_blocked(error.c_str());
    return;
  }
  show_status("Palette saved");
}

void MainWindow::action_palette_extract() {
  if (!commit_live_edits()) {
    return;
  }
  std::vector<std::uint8_t> flat;
  composite_visible(flat);
  std::vector<Color> pal =
      extract_palette(flat.data(), document().width(), document().height(), document().width() * 4);
  if (pal.empty()) {
    report_blocked("No colors to extract");
    return;
  }
  colors_panel_.set_palette(pal);
  show_status("Palette extracted");
}

}  // namespace lundukepaint
