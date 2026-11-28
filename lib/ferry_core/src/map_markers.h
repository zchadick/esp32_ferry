// Map markers: the live vessel feed and reference data turned into vessel and terminal markers
// (ported from MMM-WaStateFerry map/vesselPositions.js), and the map projection that places them.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "feeds.h"

namespace ferry {

// Vessel abbreviations and terminal positions (refreshed daily; see FerryService)
struct ReferenceData {
  std::map<int, std::string> abbrevById;
  std::map<std::string, std::string> abbrevByName;  // the sailing rows only know the vessel's name
  std::vector<TerminalLocation> terminals;
};

enum class VesselState {
  ToDeparting,  // route boat heading to the departing terminal
  ToArriving,   // route boat heading to the arriving terminal
  Docked,       // route boat at a dock
  Other         // any other boat, or a route boat on some other trip
};

struct VesselMarker {
  int id = 0;
  std::string label;  // abbreviation, else the vessel name
  double lat = 0, lon = 0;
  double heading = 0;  // degrees clockwise from north
  VesselState state = VesselState::Other;
};

enum class TerminalKind { Departing, Arriving, Other };

struct TerminalMarker {
  int id = 0;
  std::string label;
  double lat = 0, lon = 0;
  TerminalKind kind = TerminalKind::Other;
};

struct MapMarkers {
  std::vector<VesselMarker> vessels;     // in service, with a position
  std::vector<TerminalMarker> terminals;
};

VesselState vesselState(const VesselLocation& vessel, const std::set<int>& routeVesselIds, int departingTerminalId,
                        int arrivingTerminalId);

MapMarkers buildMapMarkers(const std::vector<VesselLocation>& vessels, const std::set<int>& routeVesselIds,
                           int departingTerminalId, int arrivingTerminalId, const ReferenceData& reference);

// The planar projection the basemap was drawn with (MMM-WaStateFerry map/mapBuilder.js computeView):
// longitude scaled by cos(mid-latitude), `scale` pixels per scaled degree
struct MapView {
  double west = 0, north = 0, k = 1, scale = 1;
  int width = 0, height = 0;

  double x(double lon) const { return (lon - west) * k * scale; }
  double y(double lat) const { return (north - lat) * scale; }
  bool contains(double px, double py) const { return px >= 0 && px <= width && py >= 0 && py <= height; }
};

}  // namespace ferry
