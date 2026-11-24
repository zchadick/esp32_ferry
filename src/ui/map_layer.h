// The map: the pre-rendered basemap (src/ui/map/basemap.c) with live vessel and terminal markers on top
#pragma once

#include <lvgl.h>

#include "map_markers.h"

namespace ui {

// Create the map at the top-left of `parent`
void createMap(lv_obj_t* parent);

// Replace the markers (only those inside the map are drawn)
void showMapMarkers(const ferry::MapMarkers& markers);

}  // namespace ui
