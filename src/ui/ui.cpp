#include "ui.h"

#include <lvgl.h>

#include <string>
#include <vector>

#include "fonts/fonts.h"
#include "pacific_time.h"
#include "presentation.h"

namespace ui {

namespace {

// ---- Layout (800x480) ----
constexpr int SCREEN_W = 800;
constexpr int MAP_W = 340;               // left: map (step 4)
constexpr int PANEL_X = MAP_W + 16;      // right: clock, title, rows, footer
constexpr int PANEL_W = SCREEN_W - 12 - PANEL_X;
constexpr int TITLE_Y = 84;
constexpr int ROWS_Y = 138;
constexpr int ROW_PITCH = 38;
constexpr int MAX_ROWS = 8;              // departed (last 30 min) + upcoming

// Columns, as x offsets within the panel
constexpr int COL_SCHEDULED_W = 88;      // right-aligned
constexpr int COL_ESTIMATE_X = 100;
constexpr int COL_ESTIMATE_W = 136;
constexpr int COL_ICON_X = 240;
constexpr int COL_COUNT_X = 270;
constexpr int COL_COUNT_W = 42;
constexpr int COL_VESSEL_X = 314;

// ---- Colours (MMM-WaStateFerry's palette, brightened a little for an LCD) ----
const lv_color_t BACKGROUND = lv_color_hex(0x000000);
const lv_color_t NORMAL = lv_color_hex(0xdddddd);
const lv_color_t DIMMED = lv_color_hex(0x999999);
const lv_color_t FAINT = lv_color_hex(0x666666);
const lv_color_t YELLOW = lv_color_hex(0xffcc00);
const lv_color_t RED = lv_color_hex(0xff6b6b);
const lv_color_t PURPLE = lv_color_hex(0xc77dff);
constexpr lv_opa_t DEPARTED_OPA = LV_OPA_40;

lv_color_t colorFor(ferry::Tone tone) {
  switch (tone) {
    case ferry::Tone::Normal: return NORMAL;
    case ferry::Tone::Yellow: return YELLOW;
    case ferry::Tone::Red: return RED;
    case ferry::Tone::Purple: return PURPLE;
    case ferry::Tone::Dimmed: break;
  }
  return DIMMED;
}

struct RowWidgets {
  lv_obj_t* container;
  lv_obj_t* scheduled;
  lv_obj_t* estimate;
  lv_obj_t* icon;
  lv_obj_t* count;
  lv_obj_t* vessel;
};

lv_obj_t* clockTime = nullptr;
lv_obj_t* clockDate = nullptr;
lv_obj_t* titleIcon = nullptr;
lv_obj_t* title = nullptr;
lv_obj_t* message = nullptr;
lv_obj_t* footer = nullptr;
std::vector<RowWidgets> rows;
int64_t shownMinute = -1;
bool loading = false;

lv_obj_t* makeLabel(lv_obj_t* parent, const lv_font_t* font, lv_color_t color) {
  lv_obj_t* label = lv_label_create(parent);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_color(label, color, 0);
  lv_label_set_text(label, "");
  return label;
}

// A one-line label with a fixed width; long text is cut with "..."
lv_obj_t* makeCell(lv_obj_t* parent, int x, int width, lv_text_align_t align) {
  lv_obj_t* label = makeLabel(parent, &font_row, DIMMED);
  lv_obj_set_pos(label, x, 0);
  lv_obj_set_size(label, width, lv_font_get_line_height(&font_row));
  lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(label, align, 0);
  return label;
}

RowWidgets makeRow(lv_obj_t* screen, int index) {
  RowWidgets r;
  r.container = lv_obj_create(screen);
  lv_obj_remove_style_all(r.container);
  lv_obj_set_pos(r.container, PANEL_X, ROWS_Y + index * ROW_PITCH);
  lv_obj_set_size(r.container, PANEL_W, ROW_PITCH);
  lv_obj_clear_flag(r.container, LV_OBJ_FLAG_SCROLLABLE);
  r.scheduled = makeCell(r.container, 0, COL_SCHEDULED_W, LV_TEXT_ALIGN_RIGHT);
  r.estimate = makeCell(r.container, COL_ESTIMATE_X, COL_ESTIMATE_W, LV_TEXT_ALIGN_LEFT);
  r.icon = makeLabel(r.container, &font_row, DIMMED);
  lv_obj_set_pos(r.icon, COL_ICON_X, 0);
  lv_label_set_text(r.icon, ICON_CAR);
  r.count = makeCell(r.container, COL_COUNT_X, COL_COUNT_W, LV_TEXT_ALIGN_LEFT);
  r.vessel = makeCell(r.container, COL_VESSEL_X, PANEL_W - COL_VESSEL_X, LV_TEXT_ALIGN_LEFT);
  lv_obj_add_flag(r.container, LV_OBJ_FLAG_HIDDEN);
  return r;
}

void setCell(lv_obj_t* label, const ferry::Cell& cell, bool cancelled) {
  lv_label_set_text(label, cell.text.c_str());
  lv_obj_set_style_text_color(label, colorFor(cell.tone), 0);
  lv_obj_set_style_text_font(label, cell.italic ? &font_row_italic : &font_row, 0);
  lv_obj_set_style_text_decor(label, cancelled ? LV_TEXT_DECOR_STRIKETHROUGH : LV_TEXT_DECOR_NONE, 0);
}

void showRow(RowWidgets& r, const ferry::RowView& view) {
  setCell(r.scheduled, view.scheduled, view.cancelled);
  setCell(r.estimate, view.estimate, view.cancelled);
  setCell(r.count, view.spaces, view.cancelled);
  setCell(r.vessel, view.vessel, view.cancelled);
  // The car icon takes the count's colour, never italic
  lv_obj_set_style_text_color(r.icon, colorFor(view.spaces.tone), 0);
  lv_obj_set_style_text_decor(r.icon, view.cancelled ? LV_TEXT_DECOR_STRIKETHROUGH : LV_TEXT_DECOR_NONE, 0);
  // Departed rows are dimmed as a whole
  lv_obj_set_style_opa(r.container, view.departed ? DEPARTED_OPA : LV_OPA_COVER, 0);
  lv_obj_clear_flag(r.container, LV_OBJ_FLAG_HIDDEN);
}

void showMessage(const std::string& text) {
  lv_label_set_text(message, text.c_str());
  lv_obj_clear_flag(message, LV_OBJ_FLAG_HIDDEN);
}

void pulse(void* icon, int32_t opa) { lv_obj_set_style_opa(static_cast<lv_obj_t*>(icon), static_cast<lv_opa_t>(opa), 0); }

}  // namespace

void create() {
  lv_obj_t* screen = lv_scr_act();
  lv_obj_set_style_bg_color(screen, BACKGROUND, 0);
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

  // Map placeholder (step 4)
  lv_obj_t* map = lv_obj_create(screen);
  lv_obj_remove_style_all(map);
  lv_obj_set_size(map, MAP_W, 480);
  lv_obj_set_style_bg_color(map, lv_color_hex(0x1f3a52), 0);
  lv_obj_set_style_bg_opa(map, LV_OPA_COVER, 0);
  lv_obj_t* mapLabel = makeLabel(map, &font_small, DIMMED);
  lv_label_set_text(mapLabel, "map (step 4)");
  lv_obj_center(mapLabel);

  // Clock and date, top right
  clockTime = makeLabel(screen, &font_clock, NORMAL);
  lv_obj_align(clockTime, LV_ALIGN_TOP_RIGHT, -12, 2);
  clockDate = makeLabel(screen, &font_small, DIMMED);
  lv_obj_align(clockDate, LV_ALIGN_TOP_RIGHT, -12, 52);

  // Title: ferry icon, then "Departing → Arriving" (the arrow dimmed)
  titleIcon = makeLabel(screen, &font_title, NORMAL);
  lv_obj_set_pos(titleIcon, PANEL_X, TITLE_Y);
  lv_label_set_text(titleIcon, ICON_FERRY);
  title = makeLabel(screen, &font_title, NORMAL);
  lv_obj_set_pos(title, PANEL_X + 44, TITLE_Y);
  lv_obj_set_width(title, PANEL_W - 44);
  lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
  lv_label_set_recolor(title, true);

  for (int i = 0; i < MAX_ROWS; i++) rows.push_back(makeRow(screen, i));

  // Loading, error, or "no sailings" text, in place of the rows
  message = makeLabel(screen, &font_small, DIMMED);
  lv_obj_set_pos(message, PANEL_X, ROWS_Y);
  lv_obj_set_width(message, PANEL_W);
  lv_label_set_long_mode(message, LV_LABEL_LONG_WRAP);
  showMessage("Loading ferry schedule\xE2\x80\xA6");

  footer = makeLabel(screen, &font_small, DIMMED);
  lv_obj_align(footer, LV_ALIGN_BOTTOM_RIGHT, -12, -8);
}

void tick(int64_t now) {
  int64_t minute = now / ferry::MINUTE_MS;
  if (minute == shownMinute) return;
  shownMinute = minute;
  lv_label_set_text(clockTime, ferry::formatSeattleTime(now).c_str());
  lv_label_set_text(clockDate, ferry::formatSeattleDate(now).c_str());
}

void show(const ferry::FerryState& state, int64_t now) {
  tick(now);
  lv_obj_add_flag(message, LV_OBJ_FLAG_HIDDEN);
  for (RowWidgets& r : rows) lv_obj_add_flag(r.container, LV_OBJ_FLAG_HIDDEN);

  if (!state.hasData) {
    lv_label_set_text(title, "");
    lv_obj_add_flag(titleIcon, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(footer, "");
    showMessage(state.lastRefreshFailed ? "Error: " + state.error : "Loading ferry schedule\xE2\x80\xA6");
    return;
  }

  lv_obj_clear_flag(titleIcon, LV_OBJ_FLAG_HIDDEN);
  std::string titleText = state.departingTerminalName + " #666666 " ICON_ARROW "# " + state.arrivingTerminalName;
  lv_label_set_text(title, titleText.c_str());

  if (state.sailings.empty()) showMessage("No upcoming sailings today.");
  size_t count = std::min(state.sailings.size(), rows.size());
  for (size_t i = 0; i < count; i++) showRow(rows[i], ferry::presentRow(state.sailings[i]));

  std::string updated = "last updated on " + ferry::formatLastUpdated(state.lastUpdatedMs);
  if (state.lastRefreshFailed) updated += " (latest update failed)";
  lv_label_set_text(footer, updated.c_str());
}

void setLoading(bool on) {
  if (on == loading) return;
  loading = on;
  lv_anim_del(titleIcon, pulse);
  if (!on) {
    lv_obj_set_style_opa(titleIcon, LV_OPA_COVER, 0);
    return;
  }
  // Fades to 25% and back every 2 seconds, like MMM-WaStateFerry
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, titleIcon);
  lv_anim_set_exec_cb(&a, pulse);
  lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_20);
  lv_anim_set_time(&a, 1000);
  lv_anim_set_playback_time(&a, 1000);
  lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
  lv_anim_start(&a);
}

}  // namespace ui
