#include "map_markers.h"

namespace ferry {

VesselState vesselState(const VesselLocation& vessel, const std::set<int>& routeVesselIds, int departingTerminalId,
                        int arrivingTerminalId) {
  if (routeVesselIds.count(vessel.vesselId) == 0) return VesselState::Other;
  if (vessel.atDock) return VesselState::Docked;
  if (vessel.arrivingTerminalId == departingTerminalId) return VesselState::ToDeparting;
  if (vessel.arrivingTerminalId == arrivingTerminalId) return VesselState::ToArriving;
  return VesselState::Other;
}

MapMarkers buildMapMarkers(const std::vector<VesselLocation>& vessels, const std::set<int>& routeVesselIds,
                           int departingTerminalId, int arrivingTerminalId, const ReferenceData& reference) {
  MapMarkers markers;
  for (const VesselLocation& v : vessels) {
    if (!v.inService || !v.latitude || !v.longitude) continue;
    VesselMarker m;
    m.id = v.vesselId;
    // Abbreviation from vesselbasics; fall back to the name if it isn't known yet
    auto abbrev = reference.abbrevById.find(v.vesselId);
    m.label = abbrev != reference.abbrevById.end() && !abbrev->second.empty() ? abbrev->second : v.vesselName;
    m.lat = *v.latitude;
    m.lon = *v.longitude;
    m.heading = v.heading;
    m.state = vesselState(v, routeVesselIds, departingTerminalId, arrivingTerminalId);
    markers.vessels.push_back(std::move(m));
  }
  for (const TerminalLocation& t : reference.terminals) {
    TerminalKind kind = t.terminalId == departingTerminalId  ? TerminalKind::Departing
                        : t.terminalId == arrivingTerminalId ? TerminalKind::Arriving
                                                             : TerminalKind::Other;
    markers.terminals.push_back({t.terminalId, t.name, t.latitude, t.longitude, kind});
  }
  return markers;
}

}  // namespace ferry
