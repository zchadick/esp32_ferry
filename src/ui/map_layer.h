// The map: the pre-rendered basemap (src/ui/map/basemap.c) with live vessel and terminal markers on top,
// and the route lanes above (outbound) and below (inbound) it
#pragma once

#include <lvgl.h>

#include <cstdint>

#include "lanes.h"
#include "map_markers.h"

namespace ui {

// Create the lanes and the map in the column at the left of `parent`, starting `top` px down
void createMap(lv_obj_t* parent, int top);

// Replace the markers (only those inside the map are drawn)
void showMapMarkers(const ferry::MapMarkers& markers);

// Redraw both route lanes as of `now` (UTC ms): crossing boats move on with time, so call it again
// every ferry::LANE_TICK_MS
void showLanes(const ferry::Lanes& lanes, int64_t now);

}  // namespace ui
