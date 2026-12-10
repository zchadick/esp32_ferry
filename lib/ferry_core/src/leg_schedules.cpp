#include "leg_schedules.h"

#include "pacific_time.h"

namespace ferry {

namespace {
const char* SCHEDULE_API = "https://www.wsdot.wa.gov/ferries/api/schedule/rest/";

std::string legName(int from, int to) { return std::to_string(from) + "-" + std::to_string(to); }
}  // namespace

std::string nextServiceDate(int64_t now) {
  return seattleParts(now).hour < SERVICE_DAY_START_HOUR ? seattleDate(now) : seattleDate(now + DAY_MS);
}

bool LegSchedules::fetch(const std::string& path, const std::string& apiKey, std::vector<LegSailing>& out,
                         std::string& error) {
  HttpResponse res = http_(SCHEDULE_API + path + "?apiaccesscode=" + apiKey);
  // Only the endpoint's name goes in the message: URLs carry the API key
  const std::string endpoint = path.substr(0, path.find('/'));
  if (!res.reached) {
    error = "request failed on " + endpoint;
    return false;
  }
  if (!res.ok()) {
    error = "HTTP " + std::to_string(res.status) + " on " + endpoint;
    return false;
  }
  return parseLegSchedule(res.body, out, error);
}

Legs LegSchedules::update(const std::string& apiKey, int dep, int arr, const std::string& mainScheduleJson, int64_t now) {
  Legs legs;
  std::string error;

  std::vector<LegSailing> main;
  if (parseLegSchedule(mainScheduleJson, main, error)) legs[{dep, arr}].today = std::move(main);
  else legs[{dep, arr}].today.reset();

  std::vector<LegSailing> back;
  if (fetch("scheduletoday/" + std::to_string(arr) + "/" + std::to_string(dep) + "/false", apiKey, back, error)) {
    legs[{arr, dep}].today = std::move(back);
  } else {
    log_(LogLevel::Warn, "Route lanes: schedule " + legName(arr, dep) + " not loaded (" + error + ")");
    legs[{arr, dep}].today.reset();
  }

  // After a leg's last sailing today: tomorrow's schedule (fetched once per date and leg)
  const std::string date = nextServiceDate(now);
  for (auto it = tomorrow_.begin(); it != tomorrow_.end();) {
    it = it->first.rfind(date + ":", 0) == 0 ? std::next(it) : tomorrow_.erase(it);
  }
  for (auto& [key, leg] : legs) {
    if (!leg.today) continue;
    bool anyLeft = false;
    for (const LegSailing& s : *leg.today) anyLeft = anyLeft || s.depMs > now;
    if (anyLeft) continue;
    const std::string cacheKey = date + ":" + legName(key.first, key.second);
    auto cached = tomorrow_.find(cacheKey);
    if (cached == tomorrow_.end()) {
      std::vector<LegSailing> list;
      if (!fetch("schedule/" + date + "/" + std::to_string(key.first) + "/" + std::to_string(key.second), apiKey, list, error)) {
        log_(LogLevel::Warn, "Route lanes: tomorrow's schedule " + legName(key.first, key.second) + " not loaded (" + error + ")");
        continue;
      }
      cached = tomorrow_.emplace(cacheKey, std::move(list)).first;
    }
    leg.tomorrow = cached->second;
  }
  return legs;
}

}  // namespace ferry
