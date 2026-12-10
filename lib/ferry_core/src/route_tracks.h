// Route tracks: the path ferries actually take between two terminals, one per direction, with each
// point's share of the crossing by distance and by typical time (MMM-WaStateFerry
// map_data/route_tracks, see its map_data/README.md "Route tracks"). The tracks the board uses are
// generated into route_tracks_data.cpp by tools/basemap/build.mjs.
// Also the lane math (MMM-WaStateFerry map/routeTracks.js snap and map/laneMath.js): where a boat is
// drawn on its lane, from its last known position.
#pragma once

#include <cstdint>

namespace ferry {

struct RouteTrack {
  int fromId = 0;
  int toId = 0;
  int count = 0;                    // points in each list below
  const float* lat = nullptr;
  const float* lon = nullptr;
  const float* distance = nullptr;  // share of the track's length at each point (0..1)
  const float* time = nullptr;      // typical share of the crossing time at each point (0..1, never decreasing)
  int64_t typicalMs = 0;            // median expected crossing time; 0 when unknown
};

// A list of tracks (static data: the lanes keep pointers into it)
struct TrackSet {
  const RouteTrack* items = nullptr;
  int count = 0;
  // The track from one terminal to another, or null when there is none
  const RouteTrack* find(int fromId, int toId) const;
};

// The tracks built into the firmware (route_tracks_data.cpp)
TrackSet builtInRouteTracks();

struct Snapped {
  double distanceShare = 0;
  double timeShare = 0;
  double offMeters = 0;  // how far the position was from the track
};

// The nearest point on the track's line (not just the nearest track point, which are ~100 m apart)
Snapped snap(const RouteTrack& track, double lat, double lon);

// A crossing boat's last known position as a share of the crossing's typical time, when it was
// reported, and how long the crossing is expected to take
struct LaneFix {
  double timeShare = 0;
  int64_t atMs = 0;
  int64_t expectedMs = 0;  // 0: unknown (the boat stays put between refreshes)
};

// Distance share (0..1) at a time share. `track` null means a leg without a track: distance = time.
// Where several points share one time value, the first is used.
double distanceAtTime(const RouteTrack* track, double timeShare);

// Time share now: the fix moved on by the time since it was reported, never past the arrival dock (1.0)
double timeShareNow(const LaneFix& fix, int64_t now);

// Distance share to draw a crossing boat at, now
double shareNow(const RouteTrack* track, const LaneFix& fix, int64_t now);

}  // namespace ferry
