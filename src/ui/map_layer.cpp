#include "map_layer.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "fonts/fonts.h"
#include "lane_view.h"
#include "map/basemap.h"

namespace ui {

namespace {

// Marker colors: MMM-WaStateFerry's defaults
const lv_color_t OTHER_BOAT = lv_color_hex(0x3d3d3d);       // boats not on this route (deliberately faint)
const lv_color_t DOCKED_BOAT = lv_color_hex(0x000000);      // dark, so the terminal square under it reads as "boat docked"
const lv_color_t DOCKED_BOAT_LABEL = lv_color_hex(0x9a9a9a);
const lv_color_t TO_DEPARTING = lv_color_hex(0x7fa7c9);     // route boats heading to the departing terminal
const lv_color_t TO_ARRIVING = lv_color_hex(0xd8c8a0);      // route boats heading to the arriving terminal
const lv_color_t DEPARTING_TERMINAL = lv_color_hex(0x7fa7c9);
const lv_color_t ARRIVING_TERMINAL = lv_color_hex(0xd8c8a0);
const lv_color_t OTHER_TERMINAL = lv_color_hex(0x666666);

constexpr int ARROW_BOX = 22;     // the arrow is drawn inside a box this size, centerd on the vessel
constexpr int TERMINAL_SIZE = 11;

// Route lanes (MMM-WaStateFerry's page styles): a lane's line runs at LANE_LINE_Y; terminal
// abbreviations and boat names above it, times and the lane's name below
constexpr int LANE_HEIGHT = BASEMAP_LANE_HEIGHT;
constexpr int LANE_LINE_Y = 24;
constexpr int LANE_TIME_Y = 32;     // top of the times under the terminal squares
constexpr int LANE_LABEL_Y = 38;    // top of OUTBOUND / INBOUND
constexpr int LANE_EDGE = 17;       // terminal text aligns to the squares' outer edges
constexpr int LANE_DOCK_INSET = 34; // dock points, px inside the squares' centers (MMM-WaStateFerry: 28,
                                    // with smaller text; here boat names would touch terminal names)
const lv_color_t LANE_REMAINING = lv_color_hex(0x4a4a4a);  // the dotted line still to go
constexpr lv_opa_t LANE_TRAVELED_OPA = 115;                // 45%: the line traveled, in the lane's color
const lv_color_t LANE_DOCKED = lv_color_hex(0xcccccc);     // anchors and direction marks
const lv_color_t LANE_ACTUAL = lv_color_hex(0xdddddd);
const lv_color_t LANE_ESTIMATED = lv_color_hex(0x999999);
const lv_color_t LANE_FAINT = lv_color_hex(0x777777);      // "(estimated)" tags, "N/A", the lane's name
constexpr lv_opa_t LANE_NOT_HERE_OPA = 89;                 // 35%: the next boat, not at its dock yet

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
lv_obj_t* outboundLane = nullptr;
lv_obj_t* inboundLane = nullptr;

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
// the object's user data; the color is its text color. The arrow is concave (notched back), and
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

lv_obj_t* makeLabel(const std::string& text, lv_color_t color, lv_obj_t* parent = markerLayer) {
  lv_obj_t* label = lv_label_create(parent);
  lv_obj_set_style_text_font(label, &font_map_label, 0);
  lv_obj_set_style_text_color(label, color, 0);
  lv_label_set_text(label, text.c_str());
  return label;
}

// Places `label` centerd above or below a marker centerd at (x, y) with the given half-height
void placeLabel(lv_obj_t* label, double x, double y, int halfHeight, bool above) {
  lv_obj_update_layout(label);
  int w = lv_obj_get_width(label), h = lv_obj_get_height(label);
  int top = above ? static_cast<int>(std::lround(y)) - halfHeight - h : static_cast<int>(std::lround(y)) + halfHeight;
  lv_obj_set_pos(label, static_cast<int>(std::lround(x)) - w / 2, top);
}

// A transparent box that clips what's drawn in it
lv_obj_t* makeLayer(lv_obj_t* parent, int y, int height) {
  lv_obj_t* layer = lv_obj_create(parent);
  lv_obj_remove_style_all(layer);
  lv_obj_set_pos(layer, 0, y);
  lv_obj_set_size(layer, BASEMAP_WIDTH, height);
  lv_obj_clear_flag(layer, LV_OBJ_FLAG_SCROLLABLE);
  return layer;
}

// ---- Route lanes ----

// A small triangle pointing the way a waiting boat will go (left or right, from the user data)
void drawDirectionMark(lv_event_t* e) {
  lv_obj_t* obj = lv_event_get_target(e);
  lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
  lv_area_t a;
  lv_obj_get_coords(obj, &a);
  const bool right = lv_obj_get_user_data(obj) != nullptr;
  const lv_coord_t cy = (a.y1 + a.y2) / 2;
  lv_point_t points[3];
  if (right) {
    points[0] = {a.x1, static_cast<lv_coord_t>(cy - 4)};
    points[1] = {a.x2, cy};
    points[2] = {a.x1, static_cast<lv_coord_t>(cy + 4)};
  } else {
    points[0] = {a.x2, static_cast<lv_coord_t>(cy - 4)};
    points[1] = {a.x1, cy};
    points[2] = {a.x2, static_cast<lv_coord_t>(cy + 4)};
  }
  lv_draw_rect_dsc_t dsc;
  lv_draw_rect_dsc_init(&dsc);
  dsc.bg_color = lv_obj_get_style_text_color(obj, LV_PART_MAIN);
  dsc.bg_opa = LV_OPA_COVER;
  lv_draw_triangle(ctx, &dsc, points);
}

lv_obj_t* makeLine(lv_obj_t* lane, double x1, double x2, int width, lv_color_t color, lv_opa_t opa, bool dotted) {
  // lv_line keeps a pointer to its points, so each line owns them (freed with the line)
  lv_point_t* points = static_cast<lv_point_t*>(lv_mem_alloc(2 * sizeof(lv_point_t)));
  points[0] = {static_cast<lv_coord_t>(std::lround(x1)), LANE_LINE_Y};
  points[1] = {static_cast<lv_coord_t>(std::lround(x2)), LANE_LINE_Y};
  lv_obj_t* line = lv_line_create(lane);
  lv_line_set_points(line, points, 2);
  lv_obj_add_event_cb(line, [](lv_event_t* e) { lv_mem_free(lv_event_get_user_data(e)); }, LV_EVENT_DELETE, points);
  lv_obj_set_style_line_width(line, width, 0);
  lv_obj_set_style_line_color(line, color, 0);
  lv_obj_set_style_line_opa(line, opa, 0);
  if (dotted) {
    lv_obj_set_style_line_dash_width(line, 2, 0);
    lv_obj_set_style_line_dash_gap(line, 3, 0);
  }
  return line;
}

// A terminal: abbreviation above its square, its time below, both aligned to the lane's outer edge
void drawLaneTerminal(lv_obj_t* lane, const ferry::LaneTerminalView& t, double squareX, bool left) {
  const lv_color_t color = terminalColor(t.kind);
  lv_obj_t* square = lv_obj_create(lane);
  lv_obj_remove_style_all(square);
  lv_obj_set_size(square, TERMINAL_SIZE, TERMINAL_SIZE);
  lv_obj_set_pos(square, static_cast<int>(std::lround(squareX)) - TERMINAL_SIZE / 2, LANE_LINE_Y - TERMINAL_SIZE / 2);
  lv_obj_set_style_bg_color(square, color, 0);
  lv_obj_set_style_bg_opa(square, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(square, 2, 0);

  lv_obj_t* abbr = makeLabel(t.abbr, color, lane);
  lv_obj_update_layout(abbr);
  const int abbrTop = LANE_LINE_Y - TERMINAL_SIZE / 2 - 1 - lv_obj_get_height(abbr) + 4;  // the font's line has room below the baseline
  lv_obj_set_pos(abbr, left ? LANE_EDGE : BASEMAP_WIDTH - LANE_EDGE - lv_obj_get_width(abbr), abbrTop);

  if (t.time.empty()) return;
  const bool na = t.tag.empty();
  const lv_font_t* timeFont = t.actual || na ? &font_map_label : &font_lane_italic;
  lv_obj_t* time = makeLabel(t.time, na ? LANE_FAINT : t.actual ? LANE_ACTUAL : LANE_ESTIMATED, lane);
  lv_obj_set_style_text_font(time, timeFont, 0);
  lv_obj_update_layout(time);
  const int timeW = lv_obj_get_width(time);
  if (na) {
    lv_obj_set_pos(time, left ? LANE_EDGE : BASEMAP_WIDTH - LANE_EDGE - timeW, LANE_TIME_Y);
    return;
  }
  lv_obj_t* tag = makeLabel(t.tag, LANE_FAINT, lane);
  lv_obj_set_style_text_font(tag, &font_lane_small, 0);
  lv_obj_update_layout(tag);
  const int tagW = lv_obj_get_width(tag);
  constexpr int GAP = 3;
  const int x = left ? LANE_EDGE : BASEMAP_WIDTH - LANE_EDGE - (timeW + GAP + tagW);
  lv_obj_set_pos(time, x, LANE_TIME_Y);
  // The tag sits on the time's baseline
  const int baseline = LANE_TIME_Y + timeFont->line_height - timeFont->base_line;
  lv_obj_set_pos(tag, x + timeW + GAP, baseline - (font_lane_small.line_height - font_lane_small.base_line));
}

void drawLane(lv_obj_t* lane, const ferry::Lane& data, bool outbound, int64_t now) {
  lv_obj_clean(lane);
  ferry::LaneGeometry geometry;
  geometry.width = BASEMAP_WIDTH;
  geometry.dockInset = LANE_DOCK_INSET;
  const ferry::LaneView view = ferry::presentLane(data, outbound, now, geometry);
  const lv_color_t laneColor = outbound ? TO_ARRIVING : TO_DEPARTING;

  makeLine(lane, view.lineStart, view.lineEnd, 2, LANE_REMAINING, LV_OPA_COVER, true);
  if (view.traveledStart && view.traveledEnd) makeLine(lane, *view.traveledStart, *view.traveledEnd, 3, laneColor, LANE_TRAVELED_OPA, false);

  drawLaneTerminal(lane, view.left, view.leftSquareX, true);
  drawLaneTerminal(lane, view.right, view.rightSquareX, false);

  lv_obj_t* name = makeLabel(outbound ? "OUTBOUND" : "INBOUND", LANE_FAINT, lane);
  lv_obj_set_style_text_font(name, &font_lane_small, 0);
  lv_obj_set_style_text_letter_space(name, 1, 0);
  lv_obj_update_layout(name);
  lv_obj_set_pos(name, (BASEMAP_WIDTH - lv_obj_get_width(name)) / 2, LANE_LABEL_Y);

  // Boats: name above the icon. Crossing: an arrow along the lane. At a dock: a light anchor; one
  // waiting at its origin gets a small mark showing the way it will go; not here yet: dimmed.
  for (const ferry::LaneBoatView& b : view.boats) {
    const int x = static_cast<int>(std::lround(b.x));
    std::vector<lv_obj_t*> parts;
    if (b.mark != ferry::LaneDirectionMark::None) {
      lv_obj_t* mark = lv_obj_create(lane);
      lv_obj_remove_style_all(mark);
      lv_obj_set_size(mark, 7, 9);
      lv_obj_set_pos(mark, static_cast<int>(std::lround(b.markX)) - 3, LANE_LINE_Y - 4);
      lv_obj_set_style_text_color(mark, LANE_DOCKED, 0);
      lv_obj_set_user_data(mark, b.mark == ferry::LaneDirectionMark::Right ? reinterpret_cast<void*>(1) : nullptr);
      lv_obj_add_event_cb(mark, drawDirectionMark, LV_EVENT_DRAW_MAIN, nullptr);
      parts.push_back(mark);
    }
    if (b.state == ferry::LaneBoatState::Crossing) {
      lv_obj_t* arrow = lv_obj_create(lane);
      lv_obj_remove_style_all(arrow);
      lv_obj_set_size(arrow, ARROW_BOX, ARROW_BOX);
      lv_obj_set_pos(arrow, x - ARROW_BOX / 2, LANE_LINE_Y - ARROW_BOX / 2);
      lv_obj_set_style_text_color(arrow, laneColor, 0);
      lv_obj_set_user_data(arrow, reinterpret_cast<void*>(static_cast<intptr_t>(outbound ? 90 : 270)));
      lv_obj_add_event_cb(arrow, drawArrow, LV_EVENT_DRAW_MAIN, nullptr);
      parts.push_back(arrow);
    } else {
      lv_obj_t* anchor = makeLabel(ICON_ANCHOR, LANE_DOCKED, lane);
      lv_obj_set_style_text_font(anchor, &font_map_icon, 0);
      lv_obj_update_layout(anchor);
      lv_obj_set_pos(anchor, x - lv_obj_get_width(anchor) / 2, LANE_LINE_Y - lv_font_get_line_height(&font_map_icon) / 2);
      parts.push_back(anchor);
    }
    lv_obj_t* label = makeLabel(b.abbr, DOCKED_BOAT_LABEL, lane);
    lv_obj_update_layout(label);
    lv_obj_set_pos(label, x - lv_obj_get_width(label) / 2, LANE_LINE_Y - 10 - lv_obj_get_height(label) + 4);
    parts.push_back(label);
    if (b.dimmed) {
      for (lv_obj_t* part : parts) lv_obj_set_style_opa(part, LANE_NOT_HERE_OPA, 0);
    }
  }
}

}  // namespace

void createMap(lv_obj_t* parent) {
  outboundLane = makeLayer(parent, 0, LANE_HEIGHT);
  inboundLane = makeLayer(parent, LANE_HEIGHT + BASEMAP_HEIGHT, LANE_HEIGHT);

  lv_obj_t* image = lv_img_create(parent);
  lv_img_set_src(image, &basemap);
  lv_obj_set_pos(image, 0, LANE_HEIGHT);

  // Markers go on a transparent layer the size of the map; anything outside it is clipped
  markerLayer = lv_obj_create(parent);
  lv_obj_remove_style_all(markerLayer);
  lv_obj_set_pos(markerLayer, 0, LANE_HEIGHT);
  lv_obj_set_size(markerLayer, BASEMAP_WIDTH, BASEMAP_HEIGHT);
  lv_obj_clear_flag(markerLayer, LV_OBJ_FLAG_SCROLLABLE);
}

void showLanes(const ferry::Lanes& lanes, int64_t now) {
  drawLane(outboundLane, lanes.outbound, true, now);
  drawLane(inboundLane, lanes.inbound, false, now);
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
  // A docked boat's dark anchor sits on its terminal's square; its label keeps a light color of its own.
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
