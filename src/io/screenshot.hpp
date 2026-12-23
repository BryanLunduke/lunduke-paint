// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LUNDUKEPAINT_IO_SCREENSHOT_HPP
#define LUNDUKEPAINT_IO_SCREENSHOT_HPP

#include "io/image_io.hpp"
#include "raster/types.hpp"

namespace lundukepaint {

enum class ScreenshotKind { WholeScreen, ActiveWindow, Region };

// Capture after `delay_ms`. For Region, `region` is in root-window pixels.
// ActiveWindow uses the currently focused top-level when possible.
LoadedImage capture_screenshot(ScreenshotKind kind, int delay_ms, Rect region = {});

// Full-screen rubber-band picker. Escape or a right-click cancels.
bool select_screen_region(Rect& out);

}  // namespace lundukepaint

#endif
