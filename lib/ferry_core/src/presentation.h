// What the screen shows for each sailing row: text, colour and style. Pure (no LVGL), so the display
// rules are unit-tested. Ported from MMM-WaStateFerry's template and delayClass/spaceClass.
#pragma once

#include <optional>
#include <string>

#include "sailings.h"

namespace ferry {

// Text colours, matching MMM-WaStateFerry's CSS classes
enum class Tone {
  Normal,  // scheduled time
  Dimmed,  // everything secondary
  Yellow,  // delay 5-30 min; spaces <= 50% left
  Red,     // delay 31-60 min; spaces <= 10% left
  Purple   // delay over 60 min; no spaces left
};

// Estimated-time colour by delay in minutes: none under 5, yellow 5-30, red 31-60, purple over 60
Tone delayTone(std::optional<int> delayMinutes);

// Space colour by share left: purple at 0%, red to 10%, yellow to 50%, none above 50% or without data
Tone spaceTone(std::optional<int> spaceCount, std::optional<int> maxSpaceCount);

struct Cell {
  std::string text;
  Tone tone = Tone::Dimmed;
  bool italic = false;
};

struct RowView {
  Cell scheduled;  // "1:15 PM", right-aligned
  Cell estimate;   // "Est: 1:17 PM", "1:15 PM", "Dep: 12:20 PM" or "N/A"
  Cell spaces;     // count after the car icon, or "N/A"
  Cell vessel;     // vessel name, or "N/A" when cancelled
  bool departed = false;   // whole row dimmed
  bool cancelled = false;  // whole row struck through
};

RowView presentRow(const SailingRow& row);

}  // namespace ferry
