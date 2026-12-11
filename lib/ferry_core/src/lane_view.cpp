#include "lane_view.h"

#include <algorithm>

#include "pacific_time.h"

namespace ferry {

namespace {
constexpr double MARK_OFFSET = 15;  // the direction mark's center, px beside the boat's
constexpr int SEATTLE_TERMINAL_ID = 7;

LaneTerminalView terminalView(const LaneEnd& end, const std::optional<LaneTime>& time, bool unavailable) {
  LaneTerminalView t;
  t.abbr = laneTerminalLabel(end);
  t.kind = end.kind;
  if (unavailable) {
    t.time = "N/A";
  } else if (time) {
    t.time = formatSeattleTime(time->ms);
    if (!time->actual) t.time += "*";
    t.actual = time->actual;
  }
  return t;
}
}  // namespace

std::string laneTerminalLabel(const LaneEnd& end) {
  // WSDOT abbreviates Seattle as P52 (Pier 52); SEA reads better on the lanes
  return end.terminalId == SEATTLE_TERMINAL_ID ? "SEA" : end.abbr;
}

LaneView presentLane(const Lane& lane, bool outbound, int64_t now, const LaneGeometry& g) {
  LaneView view;
  view.outbound = outbound;
  view.leftSquareX = g.squareInset;
  view.rightSquareX = g.width - g.squareInset;
  view.lineStart = view.leftSquareX + g.squareHalf;
  view.lineEnd = view.rightSquareX - g.squareHalf;
  const double dockStart = view.leftSquareX + g.dockInset, dockEnd = view.rightSquareX - g.dockInset;
  auto xAt = [&](double share) { return outbound ? dockStart + share * (dockEnd - dockStart) : dockEnd - share * (dockEnd - dockStart); };

  // Each boat's share: crossing boats move on from their fix; arrived ones sit at 1.0, the others at their origin
  double lead = 0;
  for (const LaneBoat& b : lane.boats) {
    const double share = b.state == LaneBoatState::Arrived ? 1 : b.state == LaneBoatState::Crossing ? shareNow(lane.track, b.fix, now) : 0;
    if (b.state == LaneBoatState::Crossing || b.state == LaneBoatState::Arrived) lead = std::max(lead, share);
    LaneBoatView v;
    v.x = xAt(share);
    v.abbr = b.abbr;
    v.state = b.state;
    v.dimmed = b.state == LaneBoatState::NotHere;
    if (b.state == LaneBoatState::Docked || b.state == LaneBoatState::NotHere) {
      v.mark = outbound ? LaneDirectionMark::Right : LaneDirectionMark::Left;
      v.markX = v.x + (outbound ? MARK_OFFSET : -MARK_OFFSET);
    }
    view.boats.push_back(v);
  }
  if (lead > 0) {
    const double leadX = lead >= 1 ? (outbound ? view.lineEnd : view.lineStart) : xAt(lead);
    view.traveledStart = outbound ? view.lineStart : leadX;
    view.traveledEnd = outbound ? leadX : view.lineEnd;
  }

  // Terminals: outbound has its origin on the left, inbound its destination
  const LaneEnd& leftEnd = outbound ? lane.from : lane.to;
  const LaneEnd& rightEnd = outbound ? lane.to : lane.from;
  view.left = terminalView(leftEnd, outbound ? lane.fromTime : lane.toTime, lane.unavailable);
  view.right = terminalView(rightEnd, outbound ? lane.toTime : lane.fromTime, lane.unavailable);
  return view;
}

}  // namespace ferry
