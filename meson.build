project(
  'lunduke-paint',
  'cpp',
  version: '1.1.0',
  license: 'GPL-3.0-or-later',
  meson_version: '>=0.56.0',
  default_options: [
    'cpp_std=c++17',
    'warning_level=2',
    'werror=false',
  ],
)

# GTK, Pango, and fontconfig keep allocations for the life of the process.
# LeakSanitizer treats those as failures and aborts the UI tests. Address and
# undefined-behavior errors still abort.
add_test_setup('default', env: ['LSAN_OPTIONS=detect_leaks=0'], is_default: true)

# warning_level=2 => -Wall -Wextra
gtkmm_dep = dependency('gtkmm-3.0', version: '>=3.24')
cairomm_dep = dependency('cairomm-1.0')
gdkpixbuf_dep = dependency('gdk-pixbuf-2.0')
glib_dep = dependency('glib-2.0')
libarchive_dep = dependency('libarchive')
pugixml_dep = dependency('pugixml')
zlib_dep = dependency('zlib')
pangocairo_dep = dependency('pangocairo')
libwebp_dep = dependency('libwebp')
x11_dep = dependency('x11')

gnome = import('gnome')
lunduke_paint_resources = gnome.compile_resources(
  'lunduke-paint-resources',
  'data/lunduke-paint.gresource.xml',
  source_dir: 'data',
  c_name: 'lunduke_paint',
)

lunduke_paint_inc = include_directories('src')

lunduke_paint_core_sources = files(
  'src/doc/document.cpp',
  'src/doc/workspace.cpp',
  'src/doc/layer.cpp',
  'src/doc/layer_stack.cpp',
  'src/doc/history.cpp',
  'src/doc/commands_pixels.cpp',
  'src/doc/commands_image.cpp',
  'src/doc/effect_preview.cpp',
  'src/doc/selection.cpp',
  'src/raster/fill.cpp',
  'src/raster/gradient.cpp',
  'src/raster/custom_brush.cpp',
  'src/raster/palette.cpp',
  'src/raster/stroke.cpp',
  'src/raster/brush_tip.cpp',
  'src/raster/transform.cpp',
  'src/raster/shapes.cpp',
  'src/raster/blend.cpp',
  'src/raster/text.cpp',
  'src/raster/text_box.cpp',
  'src/raster/effects.cpp',
  'src/raster/pattern.cpp',
  'src/raster/pixel_perfect.cpp',
  'src/raster/upscale.cpp',
  'src/raster/perspective.cpp',
  'src/raster/bitmap_font.cpp',
  'src/raster/annotate.cpp',
  'src/doc/commands_layers.cpp',
  'src/io/image_io.cpp',
  'src/io/gif.cpp',
  'src/io/ora.cpp',
  'src/io/crash_recovery.cpp',
  'src/io/palette_io.cpp',
  'src/io/webp.cpp',
  'src/io/ico.cpp',
)

lunduke_paint_core = static_library(
  'lunduke_paint_core',
  lunduke_paint_core_sources,
  include_directories: lunduke_paint_inc,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep, pangocairo_dep, zlib_dep, libwebp_dep],
)

lunduke_paint_app_sources = files(
  'src/app/application.cpp',
  'src/app/live_edit.cpp',
  'src/app/main_window.cpp',
  'src/app/save_dialog.cpp',
  'src/app/actions.cpp',
  'src/app/preferences.cpp',
  'src/app/recent_files.cpp',
  'src/io/screenshot.cpp',
  'src/ui/canvas_view.cpp',
  'src/ui/intro_howdy.cpp',
  'src/ui/toolbox.cpp',
  'src/ui/pattern_strip.cpp',
  'src/ui/tool_options_bar.cpp',
  'src/ui/colors_panel.cpp',
  'src/ui/layers_panel.cpp',
  'src/ui/history_panel.cpp',
  'src/ui/status_bar.cpp',
  'src/ui/dialogs_new.cpp',
  'src/tools/tool.cpp',
  'src/tools/tool_pencil.cpp',
  'src/tools/tool_brush.cpp',
  'src/tools/tool_eraser.cpp',
  'src/tools/tool_picker.cpp',
  'src/tools/tool_fill.cpp',
  'src/tools/tool_rect_select.cpp',
  'src/tools/tool_line.cpp',
  'src/tools/tool_rectangle.cpp',
  'src/tools/tool_ellipse.cpp',
  'src/tools/tool_spray.cpp',
  'src/tools/tool_rounded_rect.cpp',
  'src/tools/tool_polyline.cpp',
  'src/tools/tool_polygon.cpp',
  'src/tools/tool_curve.cpp',
  'src/tools/tool_lasso.cpp',
  'src/tools/tool_ellipse_select.cpp',
  'src/tools/tool_text.cpp',
  'src/tools/tool_magic_wand.cpp',
  'src/tools/tool_freeform.cpp',
  'src/tools/tool_hand.cpp',
  'src/tools/tool_annotate.cpp',
  'src/tools/selection_xform.cpp',
  'src/ui/dialogs_image.cpp',
  'src/ui/dialogs_adjust.cpp',
  'src/ui/dialogs_prefs.cpp',
)

executable(
  'lunduke-paint',
  files('src/main.cpp'),
  lunduke_paint_app_sources,
  lunduke_paint_resources,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, x11_dep],
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  install: true,
)

test_dummy = executable(
  'test_dummy',
  files('tests/test_dummy.cpp'),
  install: false,
)
test('dummy', test_dummy)

test_fill = executable(
  'test_fill',
  files('tests/test_fill.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  install: false,
)
test('fill', test_fill)

test_history = executable(
  'test_history',
  files('tests/test_history.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  install: false,
)
test('history', test_history)

test_selection = executable(
  'test_selection',
  files('tests/test_selection.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  install: false,
)
test('selection', test_selection)

test_transform = executable(
  'test_transform',
  files('tests/test_transform.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  install: false,
)
test('transform', test_transform)

test_canvas_center = executable(
  'test_canvas_center',
  files('tests/test_canvas_center.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  install: false,
)
test('canvas_center', test_canvas_center)

test_blend = executable(
  'test_blend',
  files('tests/test_blend.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  install: false,
)
test('blend', test_blend)

# Not part of meson test: timings for the viewport expose, Normal blend, and
# zoomed-out OpenRaster composite. Run build/bench_viewport by hand.
bench_viewport = executable(
  'bench_viewport',
  files('tests/bench_viewport.cpp', 'src/ui/canvas_view.cpp', 'src/ui/intro_howdy.cpp',
        'src/tools/selection_xform.cpp', 'src/tools/tool.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, glib_dep, x11_dep],
  install: false,
)

test_ora = executable(
  'test_ora',
  files('tests/test_ora.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, libarchive_dep, pugixml_dep],
  install: false,
)
test('ora', test_ora)

test_stroke = executable(
  'test_stroke',
  files('tests/test_stroke.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  install: false,
)
test('stroke', test_stroke)

test_effects = executable(
  'test_effects',
  files('tests/test_effects.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  install: false,
)
test('effects', test_effects)

test_round2 = executable(
  'test_round2',
  files('tests/test_round2.cpp', 'src/ui/colors_panel.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, gdkpixbuf_dep, glib_dep],
  install: false,
)
test('round2', test_round2)

test_review_r16 = executable(
  'test_review_r16',
  files('tests/test_review_r16.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep],
  install: false,
)
test('review_r16', test_review_r16, timeout: 120)

test_review_r17 = executable(
  'test_review_r17',
  files('tests/test_review_r17.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep],
  install: false,
)
test('review_r17', test_review_r17, timeout: 120)

test_review_r17_ui = executable(
  'test_review_r17_ui',
  files('tests/test_review_r17_ui.cpp'),
  lunduke_paint_app_sources,
  lunduke_paint_resources,
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, glib_dep, x11_dep],
  install: false,
)
test('review_r17_ui', test_review_r17_ui, timeout: 120)

test_crash_recovery = executable(
  'test_crash_recovery',
  files('tests/test_crash_recovery.cpp', 'src/app/preferences.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, gtkmm_dep, libarchive_dep, pugixml_dep],
  install: false,
)
test('crash_recovery', test_crash_recovery)

test_effect_preview = executable(
  'test_effect_preview',
  files('tests/test_effect_preview.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  install: false,
)
test('effect_preview', test_effect_preview)

# Non-GUI half of the startup greeting: bundled path length and the one-second
# stroke-progress maths. Cairo only, no display or font needed.
test_intro_howdy = executable(
  'test_intro_howdy',
  files('tests/test_intro_howdy.cpp', 'src/ui/intro_howdy.cpp'),
  include_directories: lunduke_paint_inc,
  dependencies: [pangocairo_dep, glib_dep],
  install: false,
)
test('intro_howdy', test_intro_howdy)

# Widget-level checks that need an X display. Exit 77 when there is none,
# unless LUNDUKEPAINT_REQUIRE_DISPLAY is set (packaging/build-deb.sh), in which
# case a missing display fails the test. The package script starts Xvfb itself.
test_widgets = executable(
  'test_widgets',
  files('tests/test_widgets.cpp', 'src/ui/canvas_view.cpp', 'src/ui/toolbox.cpp',
  'src/ui/status_bar.cpp', 'src/ui/pattern_strip.cpp', 'src/ui/layers_panel.cpp',
        'src/ui/intro_howdy.cpp', 'src/tools/tool.cpp', 'src/tools/selection_xform.cpp'),
  lunduke_paint_resources,
  include_directories: lunduke_paint_inc,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep],
  link_with: lunduke_paint_core,
  install: false,
)
test('widgets', test_widgets)

test_copy_merged = executable(
  'test_copy_merged',
  files('tests/test_copy_merged.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep],
  install: false,
)
test('copy_merged', test_copy_merged)

test_lcos11 = executable(
  'test_lcos11',
  files('tests/test_lcos11.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libwebp_dep],
  install: false,
)
test('lcos11', test_lcos11)

test_text_box = executable(
  'test_text_box',
  files('tests/test_text_box.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep, pangocairo_dep],
  install: false,
)
test('text_box', test_text_box)

test_shortcuts = executable(
  'test_shortcuts',
  files('tests/test_shortcuts.cpp'),
  include_directories: lunduke_paint_inc,
  install: false,
)
test('shortcuts', test_shortcuts)

test_save_target = executable(
  'test_save_target',
  files('tests/test_save_target.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep, zlib_dep],
  install: false,
)
test('save_target', test_save_target)

# Real Save As chooser: OpenRaster filter + typed bft.png must write a PNG.
test_save_as = executable(
  'test_save_as',
  files('tests/test_save_as.cpp', 'src/app/save_dialog.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep, zlib_dep],
  install: false,
)
test('save_as', test_save_as)

# Round-3 review: stroke width, autocrop, live edits, per-tab recovery,
# selection undo, locked floats, save policy, shortcuts, and save errors.
# Widget hosting of the rail options is in test_widgets (skips without a display).
test_review_r3 = executable(
  'test_review_r3',
  files(
    'tests/test_review_r3.cpp',
    'src/tools/tool.cpp',
    'src/tools/tool_line.cpp',
    'src/tools/tool_eraser.cpp',
    'src/tools/tool_polygon.cpp',
    'src/tools/tool_polyline.cpp',
    'src/tools/tool_curve.cpp',
    'src/tools/tool_text.cpp',
    'src/tools/selection_xform.cpp',
  ),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, glib_dep, x11_dep],
  cpp_args: ['-DREVIEW_R3_SOURCE="@0@"'.format(meson.project_source_root())],
  install: false,
)
test('review_r3', test_review_r3)

# Round-4 review: every live-edit path against every kind of live state, plus
# the options that must follow one shared value.
test_review_r4 = executable(
  'test_review_r4',
  files(
    'tests/test_review_r4.cpp',
    'src/app/live_edit.cpp',
    'src/tools/tool.cpp',
    'src/tools/tool_pencil.cpp',
    'src/tools/tool_line.cpp',
    'src/tools/tool_rectangle.cpp',
    'src/tools/tool_ellipse.cpp',
    'src/tools/tool_rounded_rect.cpp',
    'src/tools/tool_polygon.cpp',
    'src/tools/tool_text.cpp',
    'src/tools/tool_fill.cpp',
    'src/tools/tool_magic_wand.cpp',
    'src/tools/tool_rect_select.cpp',
    'src/tools/tool_lasso.cpp',
    'src/tools/tool_ellipse_select.cpp',
    'src/tools/selection_xform.cpp',
  ),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, glib_dep, x11_dep],
  install: false,
)
test('review_r4', test_review_r4)

# Round-5 review: float dirty/undo for every origin, masked transforms and
# paste, close-save that waits for a file name, blank text, Escape on a float.
test_review_r5 = executable(
  'test_review_r5',
  files(
    'tests/test_review_r5.cpp',
    'src/app/live_edit.cpp',
    'src/tools/tool.cpp',
    'src/tools/tool_text.cpp',
    'src/tools/selection_xform.cpp',
  ),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, glib_dep, x11_dep],
  install: false,
)
test('review_r5', test_review_r5)

# Round-6 review: FG/BG click policy, toolbox catalog, patterns, free zoom-to-fit,
# scaled composite, region blur, undo patches and the byte cap, mnemonics.
test_review_r6 = executable(
  'test_review_r6',
  files('tests/test_review_r6.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep],
  cpp_args: ['-DREVIEW_R6_SOURCE="@0@"'.format(meson.project_source_root())],
  install: false,
)
test('review_r6', test_review_r6)

# Round-7 review: file modes, companion .ora naming, honest undo budget,
# and one flatten warning per target. No display.
test_review_r7 = executable(
  'test_review_r7',
  files('tests/test_review_r7.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep, zlib_dep],
  install: false,
)
test('review_r7', test_review_r7)

# Round-8 review: recovery cache, decode bombs, undo byte cap, idle recovery.
test_review_r8 = executable(
  'test_review_r8',
  files('tests/test_review_r8.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep, zlib_dep],
  install: false,
)
test('review_r8', test_review_r8)

# Round-9 review: recovery marker only after a successful write, background
# autosave never raises the out-of-memory dialog.
test_review_r9 = executable(
  'test_review_r9',
  files('tests/test_review_r9.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep, zlib_dep],
  install: false,
)
test('review_r9', test_review_r9)

# Round 10: clipboard image size is read from the header before decoding.
test_review_r10 = executable(
  'test_review_r10',
  files('tests/test_review_r10.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep, zlib_dep],
  install: false,
)
test('review_r10', test_review_r10)

# Round 11: recovery prompt keeps work unless Discard is confirmed; it shows
# document names and times from the sidecar instead of internal file names.
test_review_r11 = executable(
  'test_review_r11',
  files('tests/test_review_r11.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep],
  install: false,
)
test('review_r11', test_review_r11)

# Round 12: recovered documents keep their name and original path; legacy
# autosaves get a dated label; long titles are cut on UTF-8 boundaries.
test_review_r12 = executable(
  'test_review_r12',
  files('tests/test_review_r12.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep],
  install: false,
)
test('review_r12', test_review_r12)

# Round 13: Recover keeps the autosave until a fresh one or a save; Discard
# then Cancel returns to the prompt; save errors name the file.
test_review_r13 = executable(
  'test_review_r13',
  files('tests/test_review_r13.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep],
  install: false,
)
test('review_r13', test_review_r13)

# Round 14: .ora decoded-pixel budget (P-1); legacy recovery label (P-2).
test_review_r14 = executable(
  'test_review_r14',
  files('tests/test_review_r14.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep],
  cpp_args: ['-DREVIEW_R14_SOURCE="@0@"'.format(meson.project_source_root())],
  install: false,
)
test('review_r14', test_review_r14)

# Round 15: save through a symlink keeps the link (P-1); stale save temps
# from a crashed save are removed (P-3).
test_review_r15 = executable(
  'test_review_r15',
  files('tests/test_review_r15.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep],
  install: false,
)
test('review_r15', test_review_r15)

# Round 15 P-4, on a display: opened files reach Gtk::RecentManager.
test_review_r15_ui = executable(
  'test_review_r15_ui',
  files('tests/test_review_r15_ui.cpp'),
  lunduke_paint_app_sources,
  lunduke_paint_resources,
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, glib_dep, x11_dep],
  install: false,
)
test('review_r15_ui', test_review_r15_ui, timeout: 120)

# Round-7 review, on a display: window minimum, dialog Enter, JPEG quality row,
# history notice. Fails (does not skip) when LUNDUKEPAINT_REQUIRE_DISPLAY is set.
test_review_r7_ui = executable(
  'test_review_r7_ui',
  files('tests/test_review_r7_ui.cpp'),
  lunduke_paint_app_sources,
  lunduke_paint_resources,
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, glib_dep, x11_dep],
  install: false,
)
test('review_r7_ui', test_review_r7_ui)

# The shipped binary must not contain a workspace path or a test-only hook.
test_release_binary = executable(
  'test_release_binary',
  files('tests/test_release_binary.cpp'),
  install: false,
)
# Round 15 P-2: only release-type builds strip the workspace path, so other
# build types report SKIP (exit 77) instead of a red suite on a clean checkout.
test(
  'release_binary',
  test_release_binary,
  args: [join_paths(meson.current_build_dir(), 'lunduke-paint'), get_option('buildtype')],
)

install_data(
  'data/org.lunduke.LundukePaint.desktop',
  install_dir: join_paths(get_option('datadir'), 'applications'),
)

install_data(
  'data/org.lunduke.LundukePaint.metainfo.xml',
  install_dir: join_paths(get_option('datadir'), 'metainfo'),
)

# App icon: hicolor PNGs are authoritative (no scalable SVG — GTK prefers SVG over PNG).
app_icon_sizes = ['16', '22', '24', '32', '48', '64', '96', '128', '256', '512']
foreach size : app_icon_sizes
  install_data(
    'data/icons/hicolor/' + size + 'x' + size + '/apps/org.lunduke.LundukePaint.png',
    install_dir: join_paths(get_option('datadir'), 'icons/hicolor/' + size + 'x' + size + '/apps'),
  )
endforeach

install_data(
  'data/mime/org.lunduke.LundukePaint.xml',
  install_dir: join_paths(get_option('datadir'), 'mime/packages'),
)

action_svgs = [
  'tool-select-rectangle-symbolic.svg',
  'tool-magicwand-symbolic.svg',
  'tool-select-lasso-freeform-symbolic.svg',
  'tool-select-ellipse-symbolic.svg',
  'tool-pencil-symbolic.svg',
  'tool-paintbrush-symbolic.svg',
  'tool-eraser-symbolic.svg',
  'tool-paintbucket-symbolic.svg',
  'tool-colorpicker-symbolic.svg',
  'tool-line-symbolic.svg',
  'tool-rectangle-symbolic.svg',
  'tool-ellipse-symbolic.svg',
  'tool-spray-symbolic.svg',
  'tool-rectangle-rounded-symbolic.svg',
  'tool-polyline-symbolic.svg',
  'tool-select-lasso-polygon-symbolic.svg',
  'tool-curve-symbolic.svg',
  'tool-text-symbolic.svg',
  'tool-freeformshape-symbolic.svg',
  'tool-hand-symbolic.svg',
  'tool-rectangle-filled-symbolic.svg',
  'tool-ellipse-filled-symbolic.svg',
  'tool-rectangle-rounded-filled-symbolic.svg',
  'tool-freeformshape-filled-symbolic.svg',
  'tool-polygon-filled-symbolic.svg',
  'layer-delete-symbolic.svg',
  'layer-rename-symbolic.svg',
  'layer-add-symbolic.svg',
  'tool-pixelate-symbolic.svg',
  'tool-stamp-symbolic.svg',
  'tool-speech-bubble-symbolic.svg',
  'tool-speech-bubble-filled-symbolic.svg',
]
foreach svg : action_svgs
  install_data(
    'data/icons/hicolor/scalable/actions/' + svg,
    install_dir: join_paths(get_option('datadir'), 'icons/hicolor/scalable/actions'),
  )
endforeach

# LCOS#136: minimum window height fits 1366x768 with a panel, every tool.
test_min_height = executable(
  'test_min_height',
  files('tests/test_min_height.cpp'),
  lunduke_paint_app_sources,
  lunduke_paint_resources,
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, glib_dep, x11_dep],
  install: false,
)
test('min_height', test_min_height)

# 0.9.5-2 pre-1.0 fixes: GIF / read-only formats go to Save As, header-first
# large-image size.
test_review_095_2 = executable(
  'test_review_095_2',
  files('tests/test_review_095_2.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep],
  install: false,
)
test('review_095_2', test_review_095_2)

# 0.9.5-2, on a display: tab bar, held outside opens and Save As binding,
# GIF Save / close prompt, large-image warning before decode.
test_review_095_2_ui = executable(
  'test_review_095_2_ui',
  files('tests/test_review_095_2_ui.cpp'),
  lunduke_paint_app_sources,
  lunduke_paint_resources,
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, glib_dep, x11_dep],
  install: false,
)
test('review_095_2_ui', test_review_095_2_ui, timeout: 120)

# 1.1.0-5 QA round 1 regression tests (WebP/ICO round-trip, Scale2x/3x max side,
# perspective convexity/bounds, pixel font height cap, 0444 read-only refusal).
test_qa_110_5 = executable(
  'test_qa_110_5',
  files('tests/test_qa_110_5.cpp'),
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gdkpixbuf_dep, glib_dep, libarchive_dep, pugixml_dep],
  install: false,
)
test('qa_110_5', test_qa_110_5)

# 1.1.0-6 QA round 2 regression tests (bounded WebP/ICO reads, animated WebP
# error, misnamed PNG fallback, offset-layer no-op invalidation, FatBits cache).
test_qa_110_6 = executable(
  'test_qa_110_6',
  files('tests/test_qa_110_6.cpp', 'src/ui/canvas_view.cpp', 'src/ui/toolbox.cpp',
        'src/ui/status_bar.cpp', 'src/ui/pattern_strip.cpp', 'src/ui/layers_panel.cpp',
        'src/ui/intro_howdy.cpp', 'src/tools/tool.cpp', 'src/tools/selection_xform.cpp'),
  lunduke_paint_resources,
  include_directories: lunduke_paint_inc,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, glib_dep, libarchive_dep, pugixml_dep],
  link_with: lunduke_paint_core,
  install: false,
)
test('qa_110_6', test_qa_110_6, timeout: 120)

# 1.1.0-7 QA round 3 regression tests (Speech Bubble tail/cancel/lock, Text
# Pixel/Outline & Shift+Enter, Pixelate/Stamp spinbuttons, hidden-layer block,
# case-insensitive Open filters, ColorsPanel preset re-selection).
test_qa_110_7 = executable(
  'test_qa_110_7',
  files('tests/test_qa_110_7.cpp'),
  lunduke_paint_app_sources,
  lunduke_paint_resources,
  include_directories: lunduke_paint_inc,
  link_with: lunduke_paint_core,
  dependencies: [gtkmm_dep, cairomm_dep, gdkpixbuf_dep, pangocairo_dep, glib_dep, x11_dep],
  install: false,
)
test('qa_110_7', test_qa_110_7, timeout: 120)
