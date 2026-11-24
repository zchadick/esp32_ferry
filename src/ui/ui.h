// The screen: map on the left, sailing list on the right (800x480).
// Shared by the board and the simulator; it only uses LVGL and the ferry state.
#pragma once

#include <cstdint>

#include "ferry_service.h"

namespace ui {

// Build the screen's widgets (once, after LVGL and the display are set up)
void create();

// Show the latest state. `now` is UTC ms (for the "last updated" footer).
void show(const ferry::FerryState& state, int64_t now);

}  // namespace ui
