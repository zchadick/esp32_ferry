#include "route_tracks.h"

#include <algorithm>
#include <cmath>

namespace ferry {

namespace {
constexpr double M_PER_DEG_LAT = 110540;
constexpr double M_PER_DEG_LON_EQUATOR = 111320;
constexpr double PI = 3.14159265358979323846;
}  // namespace

const RouteTrack* TrackSet::find(int fromId, int toId) const {
  for (int i = 0; i < count; i++) {
    if (items[i].fromId == fromId && items[i].toId == toId && items[i].count >= 2) return &items[i];
  }
  return nullptr;
}

Snapped snap(const RouteTrack& track, double lat, double lon) {
  const double kx = M_PER_DEG_LON_EQUATOR * std::cos(lat * PI / 180);
  double bestDistSq = -1, bestS = 0;
  int bestI = 1;
  for (int i = 1; i < track.count; i++) {
    const double ax = (track.lon[i - 1] - lon) * kx, ay = (track.lat[i - 1] - lat) * M_PER_DEG_LAT;
    const double bx = (track.lon[i] - lon) * kx, by = (track.lat[i] - lat) * M_PER_DEG_LAT;
    const double dx = bx - ax, dy = by - ay;
    const double lengthSq = dx * dx + dy * dy;
    const double s = lengthSq == 0 ? 0 : std::min(1.0, std::max(0.0, -(ax * dx + ay * dy) / lengthSq));
    const double px = ax + s * dx, py = ay + s * dy;
    const double distSq = px * px + py * py;
    if (bestDistSq < 0 || distSq < bestDistSq) {
      bestDistSq = distSq;
      bestI = i;
      bestS = s;
    }
  }
  auto lerp = [&](const float* list) { return list[bestI - 1] + bestS * (list[bestI] - list[bestI - 1]); };
  return {lerp(track.distance), lerp(track.time), std::sqrt(std::max(0.0, bestDistSq))};
}

double distanceAtTime(const RouteTrack* track, double timeShare) {
  if (!(timeShare > 0)) return 0;  // also NaN
  if (timeShare >= 1) return 1;
  if (track == nullptr || track->count < 2) return timeShare;
  const float* t = track->time;
  const float* d = track->distance;
  int i = 1;
  while (i < track->count - 1 && t[i] < timeShare) i++;
  const double span = t[i] - t[i - 1];
  const double s = span > 0 ? (timeShare - t[i - 1]) / span : 0;
  return std::min(1.0, std::max(0.0, d[i - 1] + s * (d[i] - d[i - 1])));
}

double timeShareNow(const LaneFix& fix, int64_t now) {
  const double elapsed = static_cast<double>(std::max<int64_t>(0, now - fix.atMs));
  const double moved = fix.expectedMs > 0 ? elapsed / static_cast<double>(fix.expectedMs) : 0;
  return std::min(1.0, std::max(0.0, fix.timeShare + moved));
}

double shareNow(const RouteTrack* track, const LaneFix& fix, int64_t now) { return distanceAtTime(track, timeShareNow(fix, now)); }

}  // namespace ferry
