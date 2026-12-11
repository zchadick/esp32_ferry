#include "ui.h"

#include <lvgl.h>

#include <string>
#include <vector>

#include "fonts/fonts.h"
#include "lane_view.h"
#include "logo.h"
#include "map/basemap.h"
#include "map_layer.h"
#include "pacific_time.h"
#include "presentation.h"

namespace ui {

namespace {

// ---- Layout (800x480) ----
constexpr int SCREEN_W = 800;
constexpr int MAP_W = BASEMAP_WIDTH;     // left: route lanes and map (src/ui/map, built by tools/basemap)
constexpr int PANEL_X = MAP_W + 16;      // right: clock, title, rows, footer
constexpr int PANEL_W = SCREEN_W - 12 - PANEL_X;
constexpr int TITLE_Y = 84;
// The map column (lanes and map, 391 px tall) starts so that the top lane's terminal names sit
// 3 px above the title's top (4 px above their squares), and INBOUND is on the footer's baseline
constexpr int MAP_COLUMN_Y = 83;
// The optional logo (CONFIG_LOGO_FILE): above the map column, left-aligned with the lanes'
// terminal names, centered in a box up to 70 px tall (tools/logo/logo.py scales it to fit)
constexpr int LOGO_X = 17;
constexpr int LOGO_BOX_Y = 6;
constexpr int LOGO_BOX_H = 70;
constexpr int ROWS_Y = 138;
constexpr int ROW_PITCH = 38;
constexpr int MAX_ROWS = 8;              // departed (last 30 min) + upcoming

// Columns, as x offsets within the panel
constexpr int COL_SCHEDULED_W = 104;     // right-aligned; fits "12:30 PM"
constexpr int COL_ESTIMATE_X = 114;
constexpr int COL_ESTIMATE_W = 156;      // fits "Dep: 12:30 PM"
constexpr int COL_ICON_X = 274;
constexpr int COL_COUNT_X = 304;
constexpr int COL_COUNT_W = 46;
constexpr int COL_VESSEL_X = 352;        // three-letter vessel abbreviation

// ---- Colors (MMM-WaStateFerry's palette, brightened a little for an LCD) ----
const lv_color_t BACKGROUND = lv_color_hex(0x000000);
const lv_color_t NORMAL = lv_color_hex(0xdddddd);
const lv_color_t DIMMED = lv_color_hex(0x999999);
const lv_color_t FAINT = lv_color_hex(0x666666);
const lv_color_t YELLOW = lv_color_hex(0xffcc00);
const lv_color_t RED = lv_color_hex(0xff6b6b);
const lv_color_t PURPLE = lv_color_hex(0xc77dff);
constexpr lv_opa_t DEPARTED_OPA = LV_OPA_60;  // past sailings: lighter than MMM-WaStateFerry, readable on the LCD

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
lv_obj_t* wifiNotice = nullptr;  // the board's MAC address while Wi-Fi has a problem
std::vector<RowWidgets> rows;
ferry::Lanes shownLanes;      // redrawn every ferry::LANE_TICK_MS so crossing boats move along
bool haveLanes = false;
int64_t lanesDrawnAt = 0;
int64_t shownMinute = -1;
int64_t shownSecond = -1;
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

void setCell(lv_obj_t* label, const ferry::Cell& cell, bool canceled) {
  lv_label_set_text(label, cell.text.c_str());
  lv_obj_set_style_text_color(label, colorFor(cell.tone), 0);
  lv_obj_set_style_text_font(label, cell.italic ? &font_row_italic : &font_row, 0);
  lv_obj_set_style_text_decor(label, canceled ? LV_TEXT_DECOR_STRIKETHROUGH : LV_TEXT_DECOR_NONE, 0);
}

void showRow(RowWidgets& r, const ferry::RowView& view, int fadePercent) {
  setCell(r.scheduled, view.scheduled, view.canceled);
  setCell(r.estimate, view.estimate, view.canceled);
  setCell(r.count, view.spaces, view.canceled);
  setCell(r.vessel, view.vessel, view.canceled);
  // The car icon takes the count's color, never italic
  lv_obj_set_style_text_color(r.icon, colorFor(view.spaces.tone), 0);
  lv_obj_set_style_text_decor(r.icon, view.canceled ? LV_TEXT_DECOR_STRIKETHROUGH : LV_TEXT_DECOR_NONE, 0);
  // Departed rows are dimmed as a whole
  // Departed rows are dimmed as a whole, and the last rows of a full list fade out
  int opa = (view.departed ? DEPARTED_OPA : LV_OPA_COVER) * fadePercent / 100;
  lv_obj_set_style_opa(r.container, static_cast<lv_opa_t>(opa), 0);
  lv_obj_clear_flag(r.container, LV_OBJ_FLAG_HIDDEN);
}

// The Wi-Fi notice sits on the footer's line while the footer is empty (before the first data), else
// just above it. Called again whenever either text changes, so it stays right-aligned.
void placeWifiNotice() {
  const bool footerEmpty = lv_label_get_text(footer)[0] == '\0';
  lv_obj_align(wifiNotice, LV_ALIGN_BOTTOM_RIGHT, -12, footerEmpty ? -8 : -32);
}

void showMessage(const std::string& text) {
  lv_label_set_text(message, text.c_str());
  lv_obj_clear_flag(message, LV_OBJ_FLAG_HIDDEN);
}

// While new data loads, the title's ferry icon turns yellow. (MMM-WaStateFerry pulses it; on the
// board, redrawing it continuously during a refresh made the whole screen jitter.)
void showLoadingColor(bool on) { lv_obj_set_style_text_color(titleIcon, on ? YELLOW : NORMAL, 0); }

}  // namespace

void create() {
  lv_obj_t* screen = lv_scr_act();
  lv_obj_set_style_bg_color(screen, BACKGROUND, 0);
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

  createMap(screen, MAP_COLUMN_Y);

  if (const lv_img_dsc_t* logo = uiLogo()) {
    lv_obj_t* image = lv_img_create(screen);
    lv_img_set_src(image, logo);
    lv_obj_set_pos(image, LOGO_X, LOGO_BOX_Y + (LOGO_BOX_H - static_cast<int>(logo->header.h)) / 2);
  }

  // Clock and date, top right
  clockTime = makeLabel(screen, &font_clock, NORMAL);
  lv_label_set_recolor(clockTime, true);  // the colon blinks by turning background-colored
  lv_obj_align(clockTime, LV_ALIGN_TOP_RIGHT, -12, 14);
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

  // On a black background: with data, it covers the end of the faded 8th row
  wifiNotice = makeLabel(screen, &font_small, NORMAL);
  lv_obj_set_style_bg_color(wifiNotice, BACKGROUND, 0);
  lv_obj_set_style_bg_opa(wifiNotice, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_left(wifiNotice, 8, 0);
  placeWifiNotice();
}

void tick(int64_t now) {
  if (haveLanes && now - lanesDrawnAt >= ferry::LANE_TICK_MS) {
    lanesDrawnAt = now;
    showLanes(shownLanes, now);
  }

  int64_t second = now / 1000;
  if (second == shownSecond) return;
  shownSecond = second;

  // The colon shows on even seconds and is drawn in the background color on odd ones, so the
  // time never shifts sideways
  std::string time = ferry::formatSeattleTime(now);
  size_t colon = time.find(':');
  if (second % 2 != 0 && colon != std::string::npos) time.replace(colon, 1, "#000000 :#");
  lv_label_set_text(clockTime, time.c_str());

  int64_t minute = now / ferry::MINUTE_MS;
  if (minute == shownMinute) return;
  shownMinute = minute;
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
    placeWifiNotice();
    showMessage(state.lastRefreshFailed ? "Error: " + state.error : "Loading ferry schedule\xE2\x80\xA6");
    return;
  }

  showMapMarkers(state.map);
  if (state.lanes) {
    shownLanes = *state.lanes;
    haveLanes = true;
    lanesDrawnAt = now;
    showLanes(shownLanes, now);
  }
  lv_obj_clear_flag(titleIcon, LV_OBJ_FLAG_HIDDEN);
  std::string titleText = state.departingTerminalName + " #666666 " ICON_ARROW "# " + state.arrivingTerminalName;
  lv_label_set_text(title, titleText.c_str());

  if (state.sailings.empty()) showMessage("No upcoming sailings today.");
  size_t count = std::min(state.sailings.size(), rows.size());
  for (size_t i = 0; i < count; i++) showRow(rows[i], ferry::presentRow(state.sailings[i]), ferry::rowFadePercent(i));

  std::string updated = "last updated on " + ferry::formatLastUpdated(state.lastUpdatedMs);
  if (state.lastRefreshFailed) updated += " (latest update failed)";
  lv_label_set_text(footer, updated.c_str());
  placeWifiNotice();
}

void showStatus(const std::string& text) { showMessage(text); }

void showWifiNotice(const std::string& text) {
  lv_label_set_text(wifiNotice, text.c_str());
  placeWifiNotice();
}

void setLoading(bool on) {
  if (on == loading) return;
  loading = on;
  showLoadingColor(on);
}

void showCover(int64_t color) {
  static lv_obj_t* cover = nullptr;
  static int64_t shown = -1;
  if (color == shown) return;
  shown = color;
  if (cover == nullptr) {
    cover = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(cover);
    lv_obj_set_size(cover, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(cover, LV_OPA_COVER, 0);
    lv_obj_clear_flag(cover, LV_OBJ_FLAG_CLICKABLE);
  }
  if (color < 0) {
    lv_obj_add_flag(cover, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_set_style_bg_color(cover, lv_color_hex(static_cast<uint32_t>(color)), 0);
  lv_obj_clear_flag(cover, LV_OBJ_FLAG_HIDDEN);
}

}  // namespace ui
