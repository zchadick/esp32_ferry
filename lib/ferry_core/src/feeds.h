// The WSF API responses this monitor uses, parsed into plain structs.
// Each parser keeps only the fields the monitor needs (ArduinoJson filters), which keeps memory use low.
// All times are UTC milliseconds.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ferry {

// ---- scheduletoday ----
struct ScheduledSailing {
  int64_t departingMs = 0;
  int vesselId = 0;
  std::string vesselName;
};

struct Schedule {
  std::string departingTerminalName;
  std::string arrivingTerminalName;
  std::vector<ScheduledSailing> sailings;
};

// ---- vessellocations ----
struct VesselLocation {
  int vesselId = 0;
  std::string vesselName;
  int departingTerminalId = 0;
  bool atDock = false;
  std::optional<int64_t> scheduledDeparture;
  std::optional<int64_t> leftDock;
  // For the map
  int arrivingTerminalId = 0;  // 0 when not set
  bool inService = false;
  std::optional<double> latitude;
  std::optional<double> longitude;
  double heading = 0;  // degrees clockwise from north
  // For the route lanes
  std::optional<int64_t> eta;        // WSF's estimated arrival while crossing
  std::optional<int64_t> timeStamp;  // when this position was reported
};

// ---- vesselbasics (vessel abbreviations, for map labels and the sailing rows) ----
struct VesselBasic {
  int vesselId = 0;
  std::string abbrev;
  std::string name;
};

// ---- terminallocations (terminal positions, for the map) ----
struct TerminalLocation {
  int terminalId = 0;
  std::string name;  // trimmed
  double latitude = 0;
  double longitude = 0;
  std::string abbrev;  // e.g. "P52" (Seattle), trimmed; labels the route lanes
};

// ---- scheduletoday / schedule for one leg, for the route lanes ----
struct LegSailing {
  int64_t depMs = 0;
  int vesselId = 0;
  bool via = false;  // WSF notes "Via <terminal>": it stops somewhere else first
};

// ---- terminalsailingspace (one departing terminal) ----
struct ArrivalSpace {
  int terminalId = 0;
  std::vector<int> arrivalTerminalIds;
  std::optional<int> driveUpSpaceCount;
  std::optional<int> maxSpaceCount;
};

struct DepartureSpace {
  int64_t departureMs = 0;
  bool isCancelled = false;
  std::vector<ArrivalSpace> arrivals;
};

// ---- schedule API: activeseasons, routes, schedroutes, sailings (the season's timetable) ----
struct Season {
  int scheduleId = 0;
  int64_t startMs = 0;
  int64_t endMs = 0;
};

struct RouteInfo {
  int routeId = 0;
  std::string routeAbbrev;
};

struct SchedRoute {
  int routeId = 0;
  int schedRouteId = 0;
  bool contingencyOnly = false;
};

struct TerminalTime {
  int terminalId = 0;
  std::optional<int> minutesOfDay;  // null if the time is missing
  int depArrIndicator = 0;          // 1 = departure
  bool isNA = false;
};

struct Journey {
  int vesselId = 0;
  std::string vesselName;
  std::vector<TerminalTime> terminalTimes;
};

struct DateRange {
  int64_t fromMs = 0;
  int64_t thruMs = 0;
};

struct TimetableGroup {
  std::vector<DateRange> activeDateRanges;
  std::vector<Journey> journeys;
};

// Each parser returns false (and leaves `out` empty) if the text isn't JSON of the expected shape.
// `error` gets a short reason.
bool parseSchedule(const std::string& json, Schedule& out, std::string& error);
bool parseVessels(const std::string& json, std::vector<VesselLocation>& out, std::string& error);
bool parseSailingSpace(const std::string& json, std::vector<DepartureSpace>& out, std::string& error);
bool parseSeasons(const std::string& json, std::vector<Season>& out, std::string& error);
bool parseRoutes(const std::string& json, std::vector<RouteInfo>& out, std::string& error);
bool parseSchedRoutes(const std::string& json, std::vector<SchedRoute>& out, std::string& error);
bool parseTimetable(const std::string& json, std::vector<TimetableGroup>& out, std::string& error);
bool parseVesselBasics(const std::string& json, std::vector<VesselBasic>& out, std::string& error);
// One direction's sailings for the route lanes, sorted by departure, with "Via" sailings marked
// (MMM-WaStateFerry map/legSchedules.js parseSchedule). A response without route combos has none.
bool parseLegSchedule(const std::string& json, std::vector<LegSailing>& out, std::string& error);
// Terminals without a numeric position are left out
bool parseTerminalLocations(const std::string& json, std::vector<TerminalLocation>& out, std::string& error);

}  // namespace ferry
