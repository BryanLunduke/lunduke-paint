// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_DOC_DOCUMENT_HPP
#define LUNDUKEPAINT_DOC_DOCUMENT_HPP

#include "doc/history.hpp"
#include "doc/layer_stack.hpp"
#include "doc/selection.hpp"
#include "io/ora.hpp"
#include "raster/types.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lundukepaint {

class Document {
public:
  static std::unique_ptr<Document> create(int width, int height, Color background,
                                          std::string layer_name = "Background");

  int width() const { return width_; }
  int height() const { return height_; }
  int dpi() const { return dpi_; }

  const std::string& path() const { return path_; }
  void set_path(std::string path) { path_ = std::move(path); }

  // Layered copy kept beside a flat file. Empty when Save does not update one.
  // Updated on every successful Save and Save As after "Flatten and keep .ora".
  const std::string& companion_ora_path() const { return companion_ora_path_; }
  void set_companion_ora_path(std::string path) { companion_ora_path_ = std::move(path); }
  void clear_companion_ora_path() { companion_ora_path_.clear(); }

  bool flat_save_acked(const std::string& key) const;
  void ack_flat_save(const std::string& key);

  double view_zoom() const { return view_zoom_; }
  void set_view_zoom(double zoom) { view_zoom_ = zoom; }

  // A floating selection is unsaved work even before it is stamped, including
  // a paste, move, drag-copy, transform, nudge, or a float that sits entirely
  // in the margin.
  bool dirty() const { return dirty_ || unsaved_overlay_ || selection_.floating(); }
  void set_dirty(bool dirty);
  void mark_clean();
  // An open text box (or any overlay) that is not in the layer stack yet.
  // Save must not mark the document clean while this is set.
  void set_unsaved_overlay(bool on);
  bool unsaved_overlay() const { return unsaved_overlay_; }

  // Stable for this document in this session. Crash recovery writes
  // recovery-<id>.ora so one tab cannot erase another's autosave.
  std::uint64_t recovery_id() const { return recovery_id_; }
  // P-2 (round 14): label of a recovered, never-saved drawing (for example
  // "Drawing from Oct 14, 2026 at 22:46"), written to the autosave sidecar
  // so the label survives another crash.
  const std::string& recovery_label() const { return recovery_label_; }
  void set_recovery_label(std::string label) { recovery_label_ = std::move(label); }

  // Nested OpenRaster stacks. Null when the file has no layer groups.
  // Cleared when layers are added, removed, or reordered.
  void set_ora_stack(OraNode node);
  void clear_ora_stack();
  const OraNode* ora_stack() const;

  // Commits a floating selection onto its source layer, then switches.
  // False when the float's layer is locked: the active layer is left alone.
  bool set_active_layer(int index);

  Color foreground() const { return fg_; }
  Color background() const { return bg_; }
  void set_foreground(Color color);
  void set_background(Color color);
  void swap_colors();
  void reset_colors();

  LayerStack& layers() { return layers_; }
  const LayerStack& layers() const { return layers_; }

  History& history() { return history_; }
  const History& history() const { return history_; }

  Selection& selection() { return selection_; }
  const Selection& selection() const { return selection_; }

  Color canvas_background() const { return canvas_bg_; }

  void commit(std::unique_ptr<Command> command);
  Rect undo();
  Rect redo();
  Rect jump_history(int target);

  void select_all();
  void deselect();
  void invert_selection();
  bool commit_floating(const char* name = "Move selection");
  // True when there is no float, or the float was stamped. False when the
  // source layer is locked; the float stays up and nothing else should proceed.
  bool try_commit_floating(const char* name = "Move selection");
  // Drop a paste/copy, or put a move back on its origin, without stamping.
  // A pending free-rotate is restored to the selection from before the
  // transform, and no history entry is written.
  bool cancel_floating();
  // Free Rotate leaves the pixels unstamped. Undo and Escape cancel it.
  // Placing stamps one history step back to `before`, not to the float.
  void arm_pending_transform(const char* name, SelectionState before);
  bool pending_transform() const { return pending_transform_; }
  void nudge_floating(int dx, int dy);
  // Crop to the selection bounds. Pixels the mask does not cover are cleared
  // so a lasso does not become its bounding rectangle.
  bool crop_to_selection();
  void delete_selection();
  void duplicate_selection();
  void paste_floating(int x, int y, int w, int h, std::vector<std::uint8_t> rgba,
                      std::vector<std::uint8_t> coverage = {});
  // Adds a transparent layer and stamps the clipboard image at (0,0), clipped
  // to the canvas. One undo step.
  bool paste_as_new_layer(int w, int h, const std::uint8_t* rgba);
  // A new document containing only the covered pixels of a copied selection.
  static std::unique_ptr<Document> from_masked_paste(int width, int height,
                                                     const std::uint8_t* rgba,
                                                     const std::uint8_t* coverage);
  void replace_active_buffer(int width, int height, const std::uint8_t* rgba, int stride);
  void replace_layer_pixels(int index, int width, int height, int offset_x, int offset_y,
                            const std::uint8_t* rgba, int stride);
  void replace_stack(int width, int height, std::vector<std::unique_ptr<Layer>> layers,
                     int active_index);

  bool active_locked() const;
  std::vector<LayerSnapshot> snapshot_layers() const;

  bool add_layer();
  bool duplicate_layer();
  bool delete_layer();
  bool raise_layer();
  bool lower_layer();
  bool move_layer(int from, int to);
  bool merge_down();
  bool flatten();
  void set_layer_visible(int index, bool visible);
  void set_layer_locked(int index, bool locked);
  void set_layer_opacity(int index, float opacity);
  void set_layer_blend(int index, BlendMode blend);
  void rename_layer(int index, std::string name);
  void set_layer_offset(int index, int x, int y);

  using ChangedFn = std::function<void()>;
  using InvalidatedFn = std::function<void(Rect)>;
  using BlockedFn = std::function<void(const char*)>;
  // False aborts a history or layer change that would drop live edits.
  using DisruptFn = std::function<bool(const char* action)>;

  void set_on_changed(ChangedFn fn) { on_changed_ = std::move(fn); }
  void set_on_invalidated(InvalidatedFn fn) { on_invalidated_ = std::move(fn); }
  void set_on_selection(ChangedFn fn) { on_selection_ = std::move(fn); }
  void set_on_blocked(BlockedFn fn) { on_blocked_ = std::move(fn); }
  void set_on_disrupt(DisruptFn fn) { on_disrupt_ = std::move(fn); }

  void notify_invalidated(Rect rect);
  void notify_changed();
  void notify_blocked(const char* message);
  // Bumps on every pixel invalidation. A save captures it with the snapshot
  // and refuses to mark clean when a later edit moved it.
  std::uint64_t edit_serial() const { return edit_serial_; }
  // Selection geometry during a drag: status bar only, not the layer/history panels.
  void notify_selection();

private:
  Document(int width, int height, Color background, std::string layer_name);
  void note_history_dirty();
  bool allow_disrupt(const char* action);

  int width_ = kDefaultWidth;
  int height_ = kDefaultHeight;
  int dpi_ = 96;
  std::string path_;
  std::string companion_ora_path_;
  std::vector<std::string> flat_save_acks_;
  double view_zoom_ = 1.0;
  bool dirty_ = false;
  bool unsaved_overlay_ = false;
  std::uint64_t recovery_id_ = 0;
  std::string recovery_label_;
  bool has_ora_stack_ = false;
  OraNode ora_stack_{};
  Color fg_ = Color::black();
  Color bg_ = Color::white();
  Color canvas_bg_ = Color::white();
  LayerStack layers_;
  History history_;
  Selection selection_;
  ChangedFn on_changed_;
  ChangedFn on_selection_;
  BlockedFn on_blocked_;
  DisruptFn on_disrupt_;
  InvalidatedFn on_invalidated_;
  bool pending_transform_ = false;
  std::string pending_name_;
  SelectionState pending_before_{};
  std::uint64_t edit_serial_ = 0;
};

}  // namespace lundukepaint

#endif
