#include "timetable.h"

#include <algorithm>
#include <map>
#include <set>

#include "pacific_time.h"

namespace ferry {

namespace {
const char* API = "https://www.wsdot.wa.gov/ferries/api/schedule/rest";
// The best-matching timetable must contain at least this share of today's scheduled sailings;
// otherwise today runs a special schedule and the timetable isn't used
constexpr double MIN_MATCH = 0.8;
}  // namespace

std::optional<std::vector<ExpectedSailing>> expectedSailings(const std::vector<TimetableGroup>& groups,
                                                             int departingTerminalId, const std::string& date,
                                                             const std::vector<int64_t>& scheduledMs) {
  if (scheduledMs.empty()) return std::nullopt;
  std::set<int64_t> scheduled(scheduledMs.begin(), scheduledMs.end());
  // A scheduled sailing at the same Seattle clock time is the same sailing (this settles the repeated
  // hour when daylight time ends: WSF's timestamp wins)
  std::map<std::string, int64_t> scheduledByClock;
  for (int64_t ms : scheduledMs) scheduledByClock[seattleClock(ms)] = ms;

  bool haveBest = false;
  size_t bestMatches = 0;
  std::vector<ExpectedSailing> best;

  for (const TimetableGroup& group : groups) {
    bool active = std::any_of(group.activeDateRanges.begin(), group.activeDateRanges.end(), [&](const DateRange& r) {
      return seattleDate(r.fromMs) <= date && date <= seattleDate(r.thruMs);
    });
    if (!active) continue;

    // Journeys are in sailing order; a time earlier than the one before it is after midnight
    std::vector<ExpectedSailing> sailings;
    int dayOffset = 0;
    int previous = -1;
    for (const Journey& journey : group.journeys) {
      auto stop = std::find_if(journey.terminalTimes.begin(), journey.terminalTimes.end(), [&](const TerminalTime& t) {
        return t.terminalId == departingTerminalId && t.depArrIndicator == 1 && !t.isNA;
      });
      if (stop == journey.terminalTimes.end() || !stop->minutesOfDay) continue;
      int minutes = *stop->minutesOfDay;
      if (minutes < previous) dayOffset += 24 * 60;
      previous = minutes;
      int64_t ms = seattleMs(date, minutes + dayOffset);
      auto sameClock = scheduledByClock.find(seattleClock(ms));
      sailings.push_back({sameClock != scheduledByClock.end() ? sameClock->second : ms, journey.vesselId, journey.vesselName});
    }
    if (sailings.empty()) continue;

    // Weekday, weekend/holiday, and special variants can all be active: keep the one closest to today's
    // schedule (most matches, then fewest extra sailings), so holidays need no list
    size_t matches = std::count_if(sailings.begin(), sailings.end(),
                                   [&](const ExpectedSailing& s) { return scheduled.count(s.scheduledMs) > 0; });
    if (!haveBest || matches > bestMatches || (matches == bestMatches && sailings.size() < best.size())) {
      haveBest = true;
      bestMatches = matches;
      best = std::move(sailings);
    }
  }

  if (!haveBest || bestMatches < MIN_MATCH * scheduled.size()) return std::nullopt;
  return best;
}

bool Timetable::getText(const std::string& path, const std::string& apiKey, std::string& body, std::string& error) {
  HttpResponse res = http_(std::string(API) + "/" + path + "?apiaccesscode=" + apiKey);
  std::string name = path.substr(0, path.find('/'));
  if (!res.reached) {
    error = "request failed on " + name;
    return false;
  }
  if (!res.ok()) {
    error = "HTTP " + std::to_string(res.status) + " on " + name;
    return false;
  }
  body = std::move(res.body);
  return true;
}

bool Timetable::load(const std::string& apiKey, int departingTerminalId, int arrivingTerminalId, const std::string& date,
                     Loaded& result, std::string& reason, std::string& error) {
  result.available = false;
  std::string body;

  std::vector<Season> seasons;
  if (!getText("activeseasons", apiKey, body, error) || !parseSeasons(body, seasons, error)) return false;
  auto season = std::find_if(seasons.begin(), seasons.end(), [&](const Season& s) {
    return seattleDate(s.startMs) <= date && date <= seattleDate(s.endMs);
  });
  if (season == seasons.end()) {
    reason = "no active season";
    return true;
  }

  std::vector<RouteInfo> routes;
  std::string routesPath = "routes/" + date + "/" + std::to_string(departingTerminalId) + "/" + std::to_string(arrivingTerminalId);
  if (!getText(routesPath, apiKey, body, error) || !parseRoutes(body, routes, error)) return false;
  if (routes.empty()) {
    reason = "route not found";
    return true;
  }
  const RouteInfo& route = routes[0];
  if (std::count(route.routeAbbrev.begin(), route.routeAbbrev.end(), '-') != 1) {
    reason = "multi-stop route (" + route.routeAbbrev + ")";
    return true;
  }

  std::vector<SchedRoute> schedRoutes;
  if (!getText("schedroutes/" + std::to_string(season->scheduleId), apiKey, body, error) ||
      !parseSchedRoutes(body, schedRoutes, error)) {
    return false;
  }
  auto schedRoute = std::find_if(schedRoutes.begin(), schedRoutes.end(),
                                 [&](const SchedRoute& r) { return r.routeId == route.routeId && !r.contingencyOnly; });
  if (schedRoute == schedRoutes.end()) {
    reason = "no timetable for the route this season";
    return true;
  }

  if (!getText("sailings/" + std::to_string(schedRoute->schedRouteId), apiKey, body, error) ||
      !parseTimetable(body, result.groups, error)) {
    return false;
  }

  // Only two departure terminals, so every departure from ours goes to the arriving terminal
  std::set<int> departureTerminals;
  for (const TimetableGroup& g : result.groups) {
    for (const Journey& j : g.journeys) {
      for (const TerminalTime& t : j.terminalTimes) {
        if (t.depArrIndicator == 1) departureTerminals.insert(t.terminalId);
      }
    }
  }
  if (departureTerminals.size() > 2) {
    result.groups.clear();
    reason = "multi-stop route";
    return true;
  }
  result.available = true;
  return true;
}

std::optional<std::vector<ExpectedSailing>> Timetable::expectedFor(const std::string& apiKey, int departingTerminalId,
                                                                   int arrivingTerminalId,
                                                                   const std::vector<int64_t>& scheduledMs) {
  if (scheduledMs.empty()) return std::nullopt;
  std::string date = seattleDate(*std::min_element(scheduledMs.begin(), scheduledMs.end()));
  std::string key = std::to_string(departingTerminalId) + "-" + std::to_string(arrivingTerminalId) + " " + date;

  if (!loaded_ || loaded_->key != key) {
    bool recentFailure = lastFailure_ && lastFailure_->key == key && clock_() - lastFailure_->at < TIMETABLE_RETRY_MS;
    if (!recentFailure) {
      Loaded result;
      result.key = key;
      std::string reason, error;
      if (load(apiKey, departingTerminalId, arrivingTerminalId, date, result, reason, error)) {
        loaded_ = std::move(result);
        lastFailure_.reset();
        if (!loaded_->available) {
          log_(LogLevel::Info, "Timetable not used for " + date + " (" + reason +
                                   "); cancellations come only from WSF's cancelled flag.");
        }
      } else {
        lastFailure_ = Failure{key, clock_()};
        log_(LogLevel::Warn, "Timetable not loaded (removed sailings won't show as cancelled until it is): " + error);
      }
    }
  }

  if (!loaded_ || loaded_->key != key || !loaded_->available) return std::nullopt;
  return expectedSailings(loaded_->groups, departingTerminalId, date, scheduledMs);
}

}  // namespace ferry
