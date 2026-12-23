// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_APP_ACTIONS_HPP
#define LUNDUKEPAINT_APP_ACTIONS_HPP

namespace lundukepaint {
namespace actions {

constexpr const char* kAppId = "org.lunduke.LundukePaint";
constexpr const char* kVersion = "1.1.0";
constexpr const char* kProductName = "Lunduke Paint";


constexpr const char* kNew = "new";
constexpr const char* kOpen = "open";
constexpr const char* kSave = "save";
constexpr const char* kSaveAs = "save-as";
constexpr const char* kQuit = "quit";
constexpr const char* kCloseTab = "close-tab";

constexpr const char* kUndo = "undo";
constexpr const char* kRedo = "redo";
constexpr const char* kToggleRightDock = "toggle-right-dock";
constexpr const char* kZoomIn = "zoom-in";
constexpr const char* kZoomOut = "zoom-out";
constexpr const char* kZoom100 = "zoom-100";
constexpr const char* kZoomFit = "zoom-fit";
constexpr const char* kToggleGrid = "toggle-grid";
constexpr const char* kSnapGrid = "snap-grid";

constexpr const char* kCut = "cut";
constexpr const char* kCopy = "copy";
constexpr const char* kCopyMerged = "copy-merged";
constexpr const char* kPaste = "paste";
constexpr const char* kPasteIntoNew = "paste-into-new";
constexpr const char* kPasteAsLayer = "paste-as-layer";
constexpr const char* kDelete = "delete";
constexpr const char* kDuplicate = "duplicate";
constexpr const char* kSelectAll = "select-all";
constexpr const char* kDeselect = "deselect";
constexpr const char* kInvertSelection = "invert-selection";

constexpr const char* kCanvasSize = "canvas-size";
constexpr const char* kScale = "scale";
constexpr const char* kCrop = "crop";
constexpr const char* kAutocrop = "autocrop";
constexpr const char* kRotate90 = "rotate-90";
constexpr const char* kRotate180 = "rotate-180";
constexpr const char* kRotateCcw = "rotate-ccw";
constexpr const char* kFlipH = "flip-h";
constexpr const char* kFlipV = "flip-v";
constexpr const char* kClear = "clear";
constexpr const char* kQuantize = "quantize";

constexpr const char* kLayerNew = "layer-new";
constexpr const char* kLayerDuplicate = "layer-duplicate";
constexpr const char* kLayerDelete = "layer-delete";
constexpr const char* kLayerRaise = "layer-raise";
constexpr const char* kLayerLower = "layer-lower";
constexpr const char* kLayerMergeDown = "layer-merge-down";
constexpr const char* kLayerFlatten = "layer-flatten";
constexpr const char* kLayerProperties = "layer-properties";

constexpr const char* kAdjustBrightness = "adjust-brightness";
constexpr const char* kAdjustInvert = "adjust-invert";
constexpr const char* kAdjustGrayscale = "adjust-grayscale";
constexpr const char* kAdjustHue = "adjust-hue";
constexpr const char* kAdjustPosterize = "adjust-posterize";

constexpr const char* kEffectBlur = "effect-blur";
constexpr const char* kEffectSharpen = "effect-sharpen";
constexpr const char* kEffectEmboss = "effect-emboss";
constexpr const char* kEffectTrace = "effect-trace";
constexpr const char* kEffectHalftone = "effect-halftone";
constexpr const char* kEffectDiffuse = "effect-diffuse";
constexpr const char* kEffectShadow = "effect-shadow";
constexpr const char* kEffectWind = "effect-wind";
constexpr const char* kEffectScanlines = "effect-scanlines";
constexpr const char* kRepeatEffect = "repeat-effect";
constexpr const char* kViewScanlines = "view-scanlines";
constexpr const char* kSaveGif = "save-gif";
constexpr const char* kBrushWorkshop = "brush-workshop";
constexpr const char* kSelectionExpand = "selection-expand";
constexpr const char* kSelectionShrink = "selection-shrink";
constexpr const char* kSelectionBorder = "selection-border";
constexpr const char* kFreeRotate = "free-rotate";
constexpr const char* kSelectionBrush = "selection-brush";
constexpr const char* kClearBrush = "clear-brush";
constexpr const char* kPatternFromSelection = "pattern-from-selection";

constexpr const char* kPreferences = "preferences";
constexpr const char* kShortcuts = "shortcuts";
constexpr const char* kAbout = "about";
constexpr const char* kPrint = "print";
constexpr const char* kFullscreen = "fullscreen";
constexpr const char* kRevert = "revert";
constexpr const char* kClearRecent = "clear-recent";
constexpr const char* kNewScreenshot = "new-screenshot";
constexpr const char* kSaveWebp = "save-webp";
constexpr const char* kSaveIco = "save-ico";
constexpr const char* kFatbits = "fatbits";
constexpr const char* kPixelPerfect = "pixel-perfect";
constexpr const char* kPerspective = "perspective";
constexpr const char* kPaletteLoad = "palette-load";
constexpr const char* kPaletteSave = "palette-save";
constexpr const char* kPaletteExtract = "palette-extract";
constexpr const char* kPaletteRestore = "palette-restore";


}  // namespace actions
}  // namespace lundukepaint

#endif
