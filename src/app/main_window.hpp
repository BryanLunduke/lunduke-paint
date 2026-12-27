// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_APP_MAIN_WINDOW_HPP
#define LUNDUKEPAINT_APP_MAIN_WINDOW_HPP

#include "app/live_edit.hpp"
#include "app/preferences.hpp"
#include "doc/commands_layers.hpp"
#include "doc/document.hpp"
#include "doc/effect_preview.hpp"
#include "doc/workspace.hpp"
#include "io/crash_recovery.hpp"
#include "io/image_io.hpp"
#include "tools/tool.hpp"
#include "ui/canvas_view.hpp"
#include "ui/colors_panel.hpp"
#include "ui/history_panel.hpp"
#include "ui/layers_panel.hpp"
#include "ui/status_bar.hpp"
#include "ui/pattern_strip.hpp"
#include "raster/custom_brush.hpp"
#include "raster/transform.hpp"
#include "ui/toolbox.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <giomm/menu.h>
#include <giomm/menumodel.h>
#include <giomm/simpleaction.h>
#include <glibmm/ustring.h>
#include <gtkmm/applicationwindow.h>
#include <gtkmm/box.h>
#include <gtkmm/frame.h>
#include <gtkmm/notebook.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/menu.h>
#include <gtkmm/menuitem.h>
#include <gtkmm/selectiondata.h>
#include <sigc++/connection.h>

namespace lundukepaint {

class LivePreviewDialog;
struct RecoveryIdle;

class MainWindow : public Gtk::ApplicationWindow, public ToolHost {
public:
  MainWindow();
  ~MainWindow() override;

  void reset_canvas();
  void new_document(int width, int height, Color background);
  // Plays the startup greeting once on a fresh empty canvas when the
  // preference is on (default off, so a normal launch stays blank).
  void play_intro();
  void show_status(const Glib::ustring& message);
  void action_new();
  void action_open();
  bool open_path(const std::string& path, bool force_replace = false);
  // Opens from outside the window (command line, file manager, a second
  // launch). While a Paint dialog or a save is in progress the path is held
  // and opened after it closes, so the document under that dialog never
  // changes (0.9.5-2).
  void request_open(const std::string& path);
  bool opens_must_wait() const;
  bool suppress_hide_delete() const { return suppress_hide_delete_depth_ > 0; }
  std::size_t deferred_open_count() const { return deferred_opens_.size(); }
  void action_save();
  void action_save_as();
  bool confirm_close();
  Document& document() override { return workspace_.active(); }
  const Document& document() const { return workspace_.active(); }
  Document* document_ptr() { return workspace_.active_ptr(); }
  CanvasView& canvas() { return canvas_; }

  void set_active_tool(const std::string& id);
  Tool* active_tool() const { return active_tool_; }

  int stroke_size() const override { return stroke_size_; }
  void set_stroke_size(int size) override;
  bool brush_antialias() const override { return brush_aa_; }
  void set_brush_antialias(bool enabled) override;
  int fill_tolerance() const override { return fill_tolerance_; }
  void set_fill_tolerance(int tolerance) override;
  int pattern_index() const override { return pattern_index_; }
  void set_pattern_index(int index) override;
  const Pattern& active_pattern() const override;
  int brush_tip() const override { return brush_tip_; }
  int brush_tip_px() const override { return brush_tip_px_; }
  void set_brush_tip(int index) override;
  int spray_radius() const override { return spray_radius_; }
  void set_spray_radius(int radius) override;
  bool grid_snap_enabled() const override { return grid_snap_; }
  int grid_snap_spacing() const override { return 8; }
  const CustomBrush* custom_brush() const override {
    return brush_image_.empty() ? nullptr : &brush_image_;
  }
  void invalidate_canvas(Rect rect) override;
  void return_to_previous_tool() override;
  Color sample_canvas(int x, int y) const override;
  void show_status_hint(const char* message) override;
  bool canvas_to_screen(int canvas_x, int canvas_y, int& screen_x, int& screen_y) override;
  double canvas_zoom() const override { return canvas_.zoom(); }
  Gtk::Window* host_window() override { return this; }
  bool confirm_large_canvas(int width, int height) override;
  bool pixel_perfect() const override { return pixel_perfect_; }

  void update_chrome();
  void update_selection_status();
  void on_undo();
  void on_redo();
  void action_cut();
  void action_copy();
  void action_copy_merged();
  void action_paste();
  void action_delete();
  void action_duplicate();
  void action_select_all();
  void action_deselect();
  void action_invert_selection();
  void action_canvas_size();
  void action_scale();
  void action_crop();
  void action_autocrop();
  void action_rotate_90();
  void action_rotate_180();
  void action_rotate_ccw();
  void action_flip_h();
  void action_flip_v();
  void action_clear();
  void action_quantize();
  void action_zoom_fit();
  void action_toggle_grid();
  void action_snap_grid();
  void action_layer_new();
  void action_layer_duplicate();
  void action_layer_delete();
  void action_layer_raise();
  void action_layer_lower();
  void action_layer_merge_down();
  void action_layer_flatten();
  void action_layer_properties();
  void action_close_tab();
  void action_adjust_brightness();
  void action_adjust_invert();
  void action_adjust_grayscale();
  void action_adjust_hue();
  void action_adjust_posterize();
  void action_effect_blur();
  void action_effect_sharpen();
  void action_effect_emboss();
  void action_effect_trace();
  void action_effect_halftone();
  void action_effect_diffuse();
  void action_effect_shadow();
  void action_effect_wind();
  void action_effect_scanlines();
  void action_repeat_effect();
  void action_view_scanlines();
  void action_save_gif();
  void action_brush_workshop();
  void action_selection_expand();
  void action_selection_shrink();
  void action_selection_border();
  void action_free_rotate();
  void action_selection_brush();
  void action_clear_brush();
  void action_pattern_from_selection();
  void action_preferences();
  void action_shortcuts();
  void action_about();
  void action_print();
  void action_fullscreen();
  void action_revert();
  void action_paste_as_layer();
  void action_new_screenshot();
  void action_save_webp();
  void action_save_ico();
  void action_fatbits();
  void action_pixel_perfect();
  void action_perspective();
  void action_palette_load();
  void action_palette_save();
  void action_palette_extract();

private:
  // Marks a save, a clipboard wait or another nested main loop in progress.
  struct BusyScope {
    explicit BusyScope(MainWindow& window) : window_(window) { ++window_.busy_depth_; }
    ~BusyScope() { --window_.busy_depth_; }
    BusyScope(const BusyScope&) = delete;
    BusyScope& operator=(const BusyScope&) = delete;
    MainWindow& window_;
  };
  // Binds Save / Save As to the document that was active when it started.
  struct SaveBinding {
    explicit SaveBinding(MainWindow& window)
        : busy_(window), window_(window), previous_(window.save_bound_) {
      if (window_.save_bound_ == nullptr) {
        window_.save_bound_ = window_.document_ptr();
      }
    }
    ~SaveBinding() { window_.save_bound_ = previous_; }
    SaveBinding(const SaveBinding&) = delete;
    SaveBinding& operator=(const SaveBinding&) = delete;
    BusyScope busy_;
    MainWindow& window_;
    Document* previous_;
  };
  // Makes the bound document active again if anything switched away while a
  // save dialog was up. False (with a message) when it was closed.
  // `file_written` is true only after the destination was committed. The
  // closed-tab message has to say so instead of "Nothing was written."
  bool rebind_save_target(bool file_written = false);
  bool snapshot_still_current();
  bool drain_deferred_opens();
  void build_ui();
  void build_toolbar();
  Glib::RefPtr<Gio::MenuModel> load_menubar_model();
  void on_toggle_right_dock();
  void bind_document();
  bool adopt_document(std::unique_ptr<Document> document, bool prefer_replace,
                      LivePath path = LivePath::NewDocument);
  bool preserve_live_edits_for_tab_switch();
  bool disrupt_allowed(const char* action);
  void report_blocked(const char* message);
  // Encoded clipboard image: size check before decode (round 10, P-1).
  bool read_clipboard_image(int& w, int& h, std::vector<std::uint8_t>& rgba);
  void clear_document_recovery(const Document& document);
  bool other_documents_dirty(const Document* except) const;
  void attach_active_document();
  void detach_document();
  void rebuild_tabs();
  void update_tab_labels();
  bool active_document_holds_live_work(const Document* document);
  bool confirm_lose_document(Document& document);
  bool close_document_at(int index);
  std::string tab_title(const Document& document) const;
  void choose_color(bool background);
  bool on_key_press(GdkEventKey* event);
  bool on_key_release(GdkEventKey* event);
  bool focus_is_editable() const;
  void update_title();
  bool confirm_lose_changes();
  bool save_to_path(const std::string& path, ImageFormat format, bool flatten_confirmed = false);
  bool flat_export_transparent() const;
  bool save_companion_ora();
  // Stamps an open text box or polygon, then a floating selection. False
  // leaves both the dirty flag and any crash-recovery file alone.
  bool commit_live_edits();
  std::string choose_open_path();
  bool choose_save_path(std::string& path, ImageFormat& format);
  bool layer_has_transparency() const;
  void composite_visible(std::vector<std::uint8_t>& dest) const;
  bool on_delete_event(GdkEventAny* event) override;
  void commit_buffer_change(const char* name, int new_w, int new_h, const std::uint8_t* rgba,
                            int stride);
  void commit_stack_transform(const char* name, const StackXform& xform);
  void start_recovery_save();
  static gboolean recovery_idle_cb(gpointer data);
  bool warn_size(int width, int height);
  void copy_selection_to_clipboard();
  void copy_merged_to_clipboard();
  bool paste_from_clipboard();
  void action_paste_into_new();
  void remember_recent(const std::string& path);
  void rebuild_recent_menu();
  void offer_recovery();
  bool on_recovery_tick();
  void on_drag_data_received(const Glib::RefPtr<Gdk::DragContext>& context, int x, int y,
                             const Gtk::SelectionData& data, guint info, guint time);
  void apply_layer_effect(const char* name,
                          const std::function<void(std::uint8_t*, int, int, int)>& fn);
  void remember_effect(const char* name, const EffectPreview::EffectFn& fn);
  void sync_repeat_item();
  void step_tool_size(int delta);
  void morph_active_selection(SelectionMorph kind, const char* title);
  bool prepare_float_for_transform();
  // Runs a modal adjustment dialog with optional live preview. build_effect
  // returns the effect for the dialog's current values, or nullptr for a no-op.
  bool run_adjust_dialog(LivePreviewDialog& dialog, const char* name,
                         const std::function<EffectPreview::EffectFn()>& build_effect);
  void apply_preferences();
  void sync_view_actions();
  std::string export_filename_stem();
  bool confirm_overwrite_if_exists(const std::string& path);

  Gtk::Box root_{Gtk::ORIENTATION_VERTICAL};
  Gtk::Box toolbar_{Gtk::ORIENTATION_HORIZONTAL};
  Gtk::Notebook tab_bar_;
  Gtk::Box work_area_{Gtk::ORIENTATION_HORIZONTAL};
  Toolbox toolbox_;
  CanvasView canvas_;
  Gtk::Box center_column_{Gtk::ORIENTATION_VERTICAL};
  PatternStrip pattern_strip_;
  Gtk::ScrolledWindow right_scroll_;
  Gtk::Box right_sidebar_{Gtk::ORIENTATION_VERTICAL};
  Gtk::Frame layers_frame_{"Layers"};
  Gtk::Frame history_frame_{"History"};
  Gtk::Frame colors_frame_{"Colors"};
  ColorsPanel colors_panel_;
  LayersPanel layers_panel_;
  HistoryPanel history_panel_;
  StatusBar status_bar_;
  Workspace workspace_;
  Preferences prefs_;
  bool switching_tabs_{false};
  bool blocked_dialog_{false};
  std::vector<std::unique_ptr<Tool>> tools_;
  Tool* active_tool_{nullptr};
  Tool* previous_tool_{nullptr};
  int stroke_size_{1};
  bool brush_aa_{true};
  int fill_tolerance_{0};
  bool grid_snap_{false};
  bool pixel_perfect_{false};
  CustomBrush brush_image_;
  int pattern_index_{0};
  int brush_tip_{3};
  int brush_tip_px_{0};
  // Edit serial captured with the pixels a save is writing. Marking clean is
  // refused when the document moves past it. save_blocks_input_ is set while
  // a GIF progress dialog is pumping the main loop.
  std::uint64_t save_snapshot_serial_{0};
  bool save_snapshot_valid_{false};
  bool save_blocks_input_{false};
  int spray_radius_{16};
  int jpeg_quality_{90};
  int webp_quality_{90};
  bool webp_lossless_{true};
  std::vector<int> ico_sizes_;
  bool intro_played_{false};
  friend struct RecoveryIdle;
  struct RecoverySlot;
  std::shared_ptr<RecoverySlot> recovery_slot_;
  gint64 last_edit_us_{0};
  // recovery_id -> recovery_signature() of the last recovery file written.
  crash_recovery::RecoveryTracker recovery_sig_;
  void on_unhandled_exception();
  void report_out_of_memory();
  bool live_effect_preview_{false};
  EffectPreview* effect_preview_{nullptr};
  std::string last_effect_name_;
  EffectPreview::EffectFn last_effect_;
  Glib::RefPtr<Gio::Menu> menubar_menu_;
  Glib::RefPtr<Gio::SimpleAction> repeat_action_;
  Glib::RefPtr<Gio::SimpleAction> undo_action_;
  Glib::RefPtr<Gio::SimpleAction> redo_action_;
  Glib::RefPtr<Gio::SimpleAction> cut_action_;
  Glib::RefPtr<Gio::SimpleAction> copy_action_;
  Glib::RefPtr<Gio::SimpleAction> copy_merged_action_;
  Glib::RefPtr<Gio::SimpleAction> revert_action_;
  Glib::RefPtr<Gio::SimpleAction> delete_action_;
  Glib::RefPtr<Gio::SimpleAction> duplicate_action_;
  Glib::RefPtr<Gio::SimpleAction> deselect_action_;
  Glib::RefPtr<Gio::SimpleAction> invert_action_;
  Glib::RefPtr<Gio::SimpleAction> crop_action_;
  Glib::RefPtr<Gio::SimpleAction> layer_delete_action_;
  Glib::RefPtr<Gio::SimpleAction> layer_raise_action_;
  Glib::RefPtr<Gio::SimpleAction> layer_lower_action_;
  Glib::RefPtr<Gio::SimpleAction> layer_merge_action_;
  Glib::RefPtr<Gio::SimpleAction> layer_flatten_action_;
  Glib::RefPtr<Gio::SimpleAction> grid_action_;
  Glib::RefPtr<Gio::SimpleAction> fatbits_action_;
  Glib::RefPtr<Gio::SimpleAction> pixel_perfect_action_;
  Glib::RefPtr<Gio::SimpleAction> snap_grid_action_;
  Glib::RefPtr<Gio::SimpleAction> right_dock_action_;
  Glib::RefPtr<Gio::SimpleAction> fullscreen_action_;
  Glib::RefPtr<Gio::SimpleAction> scanlines_action_;
  Gtk::MenuItem* recent_item_{nullptr};
  int clip_w_ = 0;
  int clip_h_ = 0;
  std::vector<std::uint8_t> clip_rgba_;
  std::vector<std::uint8_t> clip_coverage_;
  sigc::connection recovery_timer_;
  sigc::connection recovery_idle_conn_;
  sigc::connection recenter_idle_conn_;
  int busy_depth_{0};
  int suppress_hide_delete_depth_{0};
  Document* save_bound_{nullptr};
  std::vector<std::string> deferred_opens_;
  sigc::connection deferred_open_timer_;
  sigc::connection tab_switch_conn_;
};

}  // namespace lundukepaint

#endif
