// The screen: map on the left, clock and sailing list on the right (800x480).
// Shared by the board and the simulator; it only uses LVGL and the ferry state.
#pragma once

#include <cstdint>
#include <string>

#include "ferry_service.h"

namespace ui {

// Build the screen's widgets (once, after LVGL and the display are set up)
void create();

// Show the latest state. `now` is UTC ms.
void show(const ferry::FerryState& state, int64_t now);

// Keep the clock current: call several times a second (the colon blinks once a second; the date
// only redraws when the minute changes)
void tick(int64_t now);

// The title's ferry icon turns yellow while new data is loading
void setLoading(bool loading);

// Show a status line (e.g. "Connecting to Wi-Fi…") in place of the rows, before the first data arrives
void showStatus(const std::string& text);

}  // namespace ui
