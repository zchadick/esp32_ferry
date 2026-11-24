#include "map_layer.h"

#include <cmath>
#include <cstdint>
#include <string>

#include "fonts/fonts.h"
#include "map/basemap.h"

namespace ui {

namespace {

// Marker colours: MMM-WaStateFerry's defaults
const lv_color_t OTHER_BOAT = lv_color_hex(0x3d3d3d);       // boats not on this route (deliberately faint)
const lv_color_t DOCKED_BOAT = lv_color_hex(0x000000);      // dark, so the terminal square under it reads as "boat docked"
const lv_color_t DOCKED_BOAT_LABEL = lv_color_hex(0x9a9a9a);
const lv_color_t TO_DEPARTING = lv_color_hex(0x7fa7c9);     // route boats heading to the departing terminal
const lv_color_t TO_ARRIVING = lv_color_hex(0xd8c8a0);      // route boats heading to the arriving terminal
const lv_color_t DEPARTING_TERMINAL = lv_color_hex(0x7fa7c9);
const lv_color_t ARRIVING_TERMINAL = lv_color_hex(0xd8c8a0);
const lv_color_t OTHER_TERMINAL = lv_color_hex(0x666666);

constexpr int ARROW_BOX = 22;     // the arrow is drawn inside a box this size, centred on the vessel
constexpr int TERMINAL_SIZE = 11;

const ferry::MapView VIEW = [] {
  ferry::MapView v;
  v.west = BASEMAP_WEST;
  v.north = BASEMAP_NORTH;
  v.k = BASEMAP_K;
  v.scale = BASEMAP_SCALE;
  v.width = BASEMAP_WIDTH;
  v.height = BASEMAP_HEIGHT;
  return v;
}();

lv_obj_t* markerLayer = nullptr;

lv_color_t vesselColor(ferry::VesselState state) {
  switch (state) {
    case ferry::VesselState::ToDeparting: return TO_DEPARTING;
    case ferry::VesselState::ToArriving: return TO_ARRIVING;
    case ferry::VesselState::Docked: return DOCKED_BOAT;
    case ferry::VesselState::Other: break;
  }
  return OTHER_BOAT;
}

lv_color_t terminalColor(ferry::TerminalKind kind) {
  switch (kind) {
    case ferry::TerminalKind::Departing: return DEPARTING_TERMINAL;
    case ferry::TerminalKind::Arriving: return ARRIVING_TERMINAL;
    case ferry::TerminalKind::Other: break;
  }
  return OTHER_TERMINAL;
}

// A navigation arrow pointing along the heading (degrees clockwise from north). The heading is kept in
// the object's user data; the colour is its text colour. The arrow is concave (notched back), and
// LVGL 8's polygon drawing can loop forever on concave shapes at some angles, so it's drawn as two
// triangles (always convex).
void drawArrow(lv_event_t* e) {
  lv_obj_t* obj = lv_event_get_target(e);
  lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
  lv_area_t area;
  lv_obj_get_coords(obj, &area);
  const double cx = (area.x1 + area.x2) / 2.0, cy = (area.y1 + area.y2) / 2.0;
  const double angle = static_cast<double>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(obj))) * M_PI / 180;
  const double c = std::cos(angle), s = std::sin(angle);

  // Pointing north before rotation: tip, right corner, notch, left corner
  const double shape[4][2] = {{0, -9}, {6.5, 7.5}, {0, 3.5}, {-6.5, 7.5}};
  lv_point_t points[4];
  for (int i = 0; i < 4; i++) {
    double x = shape[i][0], y = shape[i][1];
    points[i].x = static_cast<lv_coord_t>(std::lround(cx + x * c - y * s));
    points[i].y = static_cast<lv_coord_t>(std::lround(cy + x * s + y * c));
  }
  lv_draw_rect_dsc_t dsc;
  lv_draw_rect_dsc_init(&dsc);
  dsc.bg_color = lv_obj_get_style_text_color(obj, LV_PART_MAIN);
  dsc.bg_opa = LV_OPA_COVER;
  const lv_point_t right[3] = {points[0], points[1], points[2]};
  const lv_point_t left[3] = {points[0], points[2], points[3]};
  lv_draw_triangle(ctx, &dsc, right);
  lv_draw_triangle(ctx, &dsc, left);
}

lv_obj_t* makeLabel(const std::string& text, lv_color_t color) {
  lv_obj_t* label = lv_label_create(markerLayer);
  lv_obj_set_style_text_font(label, &font_map_label, 0);
  lv_obj_set_style_text_color(label, color, 0);
  lv_label_set_text(label, text.c_str());
  return label;
}

// Places `label` centred above or below a marker centred at (x, y) with the given half-height
void placeLabel(lv_obj_t* label, double x, double y, int halfHeight, bool above) {
  lv_obj_update_layout(label);
  int w = lv_obj_get_width(label), h = lv_obj_get_height(label);
  int top = above ? static_cast<int>(std::lround(y)) - halfHeight - h : static_cast<int>(std::lround(y)) + halfHeight;
  lv_obj_set_pos(label, static_cast<int>(std::lround(x)) - w / 2, top);
}

}  // namespace

void createMap(lv_obj_t* parent) {
  lv_obj_t* image = lv_img_create(parent);
  lv_img_set_src(image, &basemap);
  lv_obj_set_pos(image, 0, 0);

  // Markers go on a transparent layer the size of the map; anything outside it is clipped
  markerLayer = lv_obj_create(parent);
  lv_obj_remove_style_all(markerLayer);
  lv_obj_set_pos(markerLayer, 0, 0);
  lv_obj_set_size(markerLayer, BASEMAP_WIDTH, BASEMAP_HEIGHT);
  lv_obj_clear_flag(markerLayer, LV_OBJ_FLAG_SCROLLABLE);
}

void showMapMarkers(const ferry::MapMarkers& markers) {
  lv_obj_clean(markerLayer);

  // Terminals: a square with the name above
  for (const ferry::TerminalMarker& t : markers.terminals) {
    double x = VIEW.x(t.lon), y = VIEW.y(t.lat);
    if (!VIEW.contains(x, y)) continue;
    lv_color_t color = terminalColor(t.kind);
    lv_obj_t* square = lv_obj_create(markerLayer);
    lv_obj_remove_style_all(square);
    lv_obj_set_size(square, TERMINAL_SIZE, TERMINAL_SIZE);
    lv_obj_set_pos(square, static_cast<int>(std::lround(x)) - TERMINAL_SIZE / 2, static_cast<int>(std::lround(y)) - TERMINAL_SIZE / 2);
    lv_obj_set_style_bg_color(square, color, 0);
    lv_obj_set_style_bg_opa(square, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(square, 2, 0);
    placeLabel(makeLabel(t.label, color), x, y, TERMINAL_SIZE / 2 + 2, true);
  }

  // Vessels (on top): an arrow along the heading, or an anchor when docked; abbreviation below.
  // A docked boat's dark anchor sits on its terminal's square; its label keeps a light colour of its own.
  for (const ferry::VesselMarker& v : markers.vessels) {
    double x = VIEW.x(v.lon), y = VIEW.y(v.lat);
    if (!VIEW.contains(x, y)) continue;
    bool docked = v.state == ferry::VesselState::Docked;
    lv_color_t color = vesselColor(v.state);
    if (docked) {
      lv_obj_t* anchor = lv_label_create(markerLayer);
      lv_obj_set_style_text_font(anchor, &font_map_icon, 0);
      lv_obj_set_style_text_color(anchor, color, 0);
      lv_label_set_text(anchor, ICON_ANCHOR);
      placeLabel(anchor, x, y + lv_font_get_line_height(&font_map_icon) / 2.0, 0, true);
    } else {
      lv_obj_t* arrow = lv_obj_create(markerLayer);
      lv_obj_remove_style_all(arrow);
      lv_obj_set_size(arrow, ARROW_BOX, ARROW_BOX);
      lv_obj_set_pos(arrow, static_cast<int>(std::lround(x)) - ARROW_BOX / 2, static_cast<int>(std::lround(y)) - ARROW_BOX / 2);
      lv_obj_set_style_text_color(arrow, color, 0);
      lv_obj_set_user_data(arrow, reinterpret_cast<void*>(static_cast<intptr_t>(std::lround(v.heading))));
      lv_obj_add_event_cb(arrow, drawArrow, LV_EVENT_DRAW_MAIN, nullptr);
    }
    placeLabel(makeLabel(v.label, docked ? DOCKED_BOAT_LABEL : color), x, y, ARROW_BOX / 2 - 1, false);
  }
}

}  // namespace ui
