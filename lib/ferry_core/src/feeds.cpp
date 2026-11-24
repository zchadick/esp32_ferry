#include "feeds.h"

#include <ArduinoJson.h>

#include "wsdot_date.h"

namespace ferry {

namespace {

bool deserialize(const std::string& json, JsonDocument& doc, const JsonDocument& filter, std::string& error) {
  DeserializationError result = deserializeJson(doc, json.data(), json.size(), DeserializationOption::Filter(filter));
  if (result) {
    error = std::string("invalid JSON (") + result.c_str() + ")";
    return false;
  }
  return true;
}

std::optional<int> optionalInt(JsonVariantConst value) {
  if (value.is<int>()) return value.as<int>();
  return std::nullopt;
}

}  // namespace

bool parseSchedule(const std::string& json, Schedule& out, std::string& error) {
  out = Schedule{};
  JsonDocument filter;
  JsonObject combo = filter["TerminalCombos"][0].to<JsonObject>();
  combo["DepartingTerminalName"] = true;
  combo["ArrivingTerminalName"] = true;
  JsonObject time = combo["Times"][0].to<JsonObject>();
  time["DepartingTime"] = true;
  time["VesselID"] = true;
  time["VesselName"] = true;

  JsonDocument doc;
  if (!deserialize(json, doc, filter, error)) return false;

  // A response without route combos has no sailings (not an error)
  JsonArrayConst combos = doc["TerminalCombos"];
  if (combos.isNull() || combos.size() == 0) return true;
  JsonObjectConst first = combos[0];
  out.departingTerminalName = first["DepartingTerminalName"] | "";
  out.arrivingTerminalName = first["ArrivingTerminalName"] | "";
  for (JsonObjectConst t : first["Times"].as<JsonArrayConst>()) {
    std::optional<int64_t> departing = parseWsdotDate(t["DepartingTime"] | "");
    if (!departing) continue;
    out.sailings.push_back({*departing, t["VesselID"] | 0, t["VesselName"] | ""});
  }
  return true;
}

bool parseVessels(const std::string& json, std::vector<VesselLocation>& out, std::string& error) {
  out.clear();
  JsonDocument filter;
  JsonObject v = filter[0].to<JsonObject>();
  for (const char* key : {"VesselID", "VesselName", "DepartingTerminalID", "AtDock", "ScheduledDeparture", "LeftDock"}) {
    v[key] = true;
  }

  JsonDocument doc;
  if (!deserialize(json, doc, filter, error)) return false;
  for (JsonObjectConst item : doc.as<JsonArrayConst>()) {
    VesselLocation vessel;
    vessel.vesselId = item["VesselID"] | 0;
    vessel.vesselName = item["VesselName"] | "";
    vessel.departingTerminalId = item["DepartingTerminalID"] | 0;
    vessel.atDock = item["AtDock"] | false;
    vessel.scheduledDeparture = parseWsdotDate(item["ScheduledDeparture"] | "");
    vessel.leftDock = parseWsdotDate(item["LeftDock"] | "");
    out.push_back(std::move(vessel));
  }
  return true;
}

bool parseSailingSpace(const std::string& json, std::vector<DepartureSpace>& out, std::string& error) {
  out.clear();
  JsonDocument filter;
  JsonObject dep = filter["DepartingSpaces"][0].to<JsonObject>();
  dep["Departure"] = true;
  dep["IsCancelled"] = true;
  JsonObject arrival = dep["SpaceForArrivalTerminals"][0].to<JsonObject>();
  for (const char* key : {"TerminalID", "ArrivalTerminalIDs", "DriveUpSpaceCount", "MaxSpaceCount"}) arrival[key] = true;

  JsonDocument doc;
  if (!deserialize(json, doc, filter, error)) return false;
  for (JsonObjectConst item : doc["DepartingSpaces"].as<JsonArrayConst>()) {
    std::optional<int64_t> departure = parseWsdotDate(item["Departure"] | "");
    JsonArrayConst arrivals = item["SpaceForArrivalTerminals"];
    if (!departure || arrivals.isNull()) continue;
    DepartureSpace space;
    space.departureMs = *departure;
    // Only a real `true` counts as cancelled
    space.isCancelled = item["IsCancelled"].is<bool>() && item["IsCancelled"].as<bool>();
    for (JsonObjectConst a : arrivals) {
      ArrivalSpace entry;
      entry.terminalId = a["TerminalID"] | 0;
      for (JsonVariantConst id : a["ArrivalTerminalIDs"].as<JsonArrayConst>()) entry.arrivalTerminalIds.push_back(id | 0);
      entry.driveUpSpaceCount = optionalInt(a["DriveUpSpaceCount"]);
      entry.maxSpaceCount = optionalInt(a["MaxSpaceCount"]);
      space.arrivals.push_back(std::move(entry));
    }
    out.push_back(std::move(space));
  }
  return true;
}

bool parseSeasons(const std::string& json, std::vector<Season>& out, std::string& error) {
  out.clear();
  JsonDocument filter;
  JsonObject s = filter[0].to<JsonObject>();
  for (const char* key : {"ScheduleID", "ScheduleStart", "ScheduleEnd"}) s[key] = true;

  JsonDocument doc;
  if (!deserialize(json, doc, filter, error)) return false;
  for (JsonObjectConst item : doc.as<JsonArrayConst>()) {
    std::optional<int64_t> start = parseWsdotDate(item["ScheduleStart"] | "");
    std::optional<int64_t> end = parseWsdotDate(item["ScheduleEnd"] | "");
    if (!start || !end) continue;
    out.push_back({item["ScheduleID"] | 0, *start, *end});
  }
  return true;
}

bool parseRoutes(const std::string& json, std::vector<RouteInfo>& out, std::string& error) {
  out.clear();
  JsonDocument filter;
  JsonObject r = filter[0].to<JsonObject>();
  r["RouteID"] = true;
  r["RouteAbbrev"] = true;

  JsonDocument doc;
  if (!deserialize(json, doc, filter, error)) return false;
  for (JsonObjectConst item : doc.as<JsonArrayConst>()) {
    out.push_back({item["RouteID"] | 0, item["RouteAbbrev"] | ""});
  }
  return true;
}

bool parseSchedRoutes(const std::string& json, std::vector<SchedRoute>& out, std::string& error) {
  out.clear();
  JsonDocument filter;
  JsonObject r = filter[0].to<JsonObject>();
  for (const char* key : {"RouteID", "SchedRouteID", "ContingencyOnly"}) r[key] = true;

  JsonDocument doc;
  if (!deserialize(json, doc, filter, error)) return false;
  for (JsonObjectConst item : doc.as<JsonArrayConst>()) {
    out.push_back({item["RouteID"] | 0, item["SchedRouteID"] | 0, item["ContingencyOnly"] | false});
  }
  return true;
}

bool parseTimetable(const std::string& json, std::vector<TimetableGroup>& out, std::string& error) {
  out.clear();
  JsonDocument filter;
  JsonObject g = filter[0].to<JsonObject>();
  JsonObject range = g["ActiveDateRanges"][0].to<JsonObject>();
  range["DateFrom"] = true;
  range["DateThru"] = true;
  JsonObject journey = g["Journs"][0].to<JsonObject>();
  journey["VesselID"] = true;
  journey["VesselName"] = true;
  JsonObject stop = journey["TerminalTimes"][0].to<JsonObject>();
  for (const char* key : {"TerminalID", "Time", "DepArrIndicator", "IsNA"}) stop[key] = true;

  JsonDocument doc;
  if (!deserialize(json, doc, filter, error)) return false;
  for (JsonObjectConst item : doc.as<JsonArrayConst>()) {
    TimetableGroup group;
    for (JsonObjectConst r : item["ActiveDateRanges"].as<JsonArrayConst>()) {
      std::optional<int64_t> from = parseWsdotDate(r["DateFrom"] | "");
      std::optional<int64_t> thru = parseWsdotDate(r["DateThru"] | "");
      if (from && thru) group.activeDateRanges.push_back({*from, *thru});
    }
    for (JsonObjectConst j : item["Journs"].as<JsonArrayConst>()) {
      Journey entry;
      entry.vesselId = j["VesselID"] | 0;
      entry.vesselName = j["VesselName"] | "";
      for (JsonObjectConst t : j["TerminalTimes"].as<JsonArrayConst>()) {
        entry.terminalTimes.push_back({t["TerminalID"] | 0, minutesOfDay(t["Time"] | ""), t["DepArrIndicator"] | 0, t["IsNA"] | false});
      }
      group.journeys.push_back(std::move(entry));
    }
    out.push_back(std::move(group));
  }
  return true;
}

}  // namespace ferry
