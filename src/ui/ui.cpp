// Placeholder layout for the simulator step: plain text rows. Replaced by the real design in step 3.
#include "ui.h"

#include <lvgl.h>

#include <string>

#include "pacific_time.h"

namespace ui {

namespace {
constexpr int MAP_WIDTH = 360;
lv_obj_t* title = nullptr;
lv_obj_t* list = nullptr;
lv_obj_t* footer = nullptr;

std::string rowText(const ferry::SailingRow& r) {
  std::string text = ferry::formatSeattleTime(r.departingTimestamp) + "   ";
  if (r.isCancelled) {
    text += "Cancelled";
  } else if (r.hasDeparted) {
    text += "Dep: " + ferry::formatSeattleTime(r.departedTimestamp);
  } else {
    text += "Est: " + ferry::formatSeattleTime(r.estDeptTimestamp);
  }
  text += "   " + (r.driveUpSpaceCount ? std::to_string(*r.driveUpSpaceCount) : std::string("-"));
  text += "   " + r.vesselName;
  return text;
}
}  // namespace

void create() {
  lv_obj_t* screen = lv_scr_act();
  lv_obj_set_style_bg_color(screen, lv_color_black(), 0);

  lv_obj_t* map = lv_obj_create(screen);
  lv_obj_set_size(map, MAP_WIDTH, 480);
  lv_obj_set_pos(map, 0, 0);
  lv_obj_set_style_bg_color(map, lv_color_hex(0x1f3a52), 0);
  lv_obj_set_style_border_width(map, 0, 0);
  lv_obj_set_style_radius(map, 0, 0);
  lv_obj_t* mapLabel = lv_label_create(map);
  lv_label_set_text(mapLabel, "map (step 4)");
  lv_obj_center(mapLabel);

  title = lv_label_create(screen);
  lv_obj_set_pos(title, MAP_WIDTH + 16, 12);
  lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
  lv_obj_set_style_text_color(title, lv_color_hex(0xaaaaaa), 0);
  lv_label_set_text(title, "Loading...");

  list = lv_label_create(screen);
  lv_obj_set_pos(list, MAP_WIDTH + 16, 64);
  lv_obj_set_style_text_color(list, lv_color_white(), 0);
  lv_obj_set_style_text_line_space(list, 14, 0);
  lv_label_set_text(list, "");

  footer = lv_label_create(screen);
  lv_obj_set_style_text_font(footer, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(footer, lv_color_hex(0x888888), 0);
  lv_obj_align(footer, LV_ALIGN_BOTTOM_RIGHT, -12, -8);
  lv_label_set_text(footer, "");
}

void show(const ferry::FerryState& state, int64_t now) {
  (void)now;
  if (!state.hasData) {
    lv_label_set_text(title, state.lastRefreshFailed ? "Update failed" : "Loading...");
    lv_label_set_text(list, state.error.c_str());
    return;
  }
  lv_label_set_text(title, (state.departingTerminalName + " > " + state.arrivingTerminalName).c_str());
  std::string text;
  for (const ferry::SailingRow& r : state.sailings) text += rowText(r) + "\n";
  lv_label_set_text(list, text.c_str());
  std::string updated = "last updated " + ferry::formatSeattleTime(state.lastUpdatedMs);
  if (state.lastRefreshFailed) updated += " (latest update failed)";
  lv_label_set_text(footer, updated.c_str());
}

}  // namespace ui
