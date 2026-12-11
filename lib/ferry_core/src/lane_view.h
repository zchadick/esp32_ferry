// Route lanes on screen: where each part of a lane goes and what its text says (MMM-WaStateFerry's
// page, laneHtml). The departing terminal is always on the left: outbound runs left to right, inbound
// right to left. Share 0 is the origin's dock point and 1.0 the arrival's, each `dockInset` px inside
// its terminal's square. src/ui only draws what this returns.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lanes.h"

namespace ferry {

// Crossing boats move along this often between refreshes
constexpr int64_t LANE_TICK_MS = 15LL * 1000;

struct LaneGeometry {
  int width = 340;
  int squareInset = 24;  // terminal square centers, px from each side
  int squareHalf = 7;    // the line runs between the squares' edges
  int dockInset = 28;    // dock points, px inside each square's center
};

struct LaneTerminalView {
  std::string abbr;
  TerminalKind kind = TerminalKind::Other;
  std::string time;  // "9:40 AM" (actual), "9:40 AM*" (estimated), "N/A", or "" (no time)
  bool actual = false;  // estimates are drawn in italics
};

enum class LaneDirectionMark { None, Right, Left };

struct LaneBoatView {
  double x = 0;  // center
  std::string abbr;
  LaneBoatState state = LaneBoatState::Crossing;
  bool dimmed = false;  // not at its dock yet
  // A boat waiting at its origin gets a small triangle beside it pointing the way it will go
  LaneDirectionMark mark = LaneDirectionMark::None;
  double markX = 0;
};

struct LaneView {
  bool outbound = true;
  double lineStart = 0, lineEnd = 0;  // the dotted line, between the squares
  // The traveled part, filled in the lane's color up to the boat furthest along (empty: none)
  std::optional<double> traveledStart, traveledEnd;
  double leftSquareX = 0, rightSquareX = 0;
  LaneTerminalView left, right;
  std::vector<LaneBoatView> boats;
};

// The terminal's label on the lanes: its WSDOT abbreviation, except SEA for Seattle (P52)
std::string laneTerminalLabel(const LaneEnd& end);

LaneView presentLane(const Lane& lane, bool outbound, int64_t now, const LaneGeometry& geometry = {});

}  // namespace ferry
