// Shared test helpers: WSDOT-style JSON built from short descriptions, a stand-in API, a settable clock,
// and a log recorder. Mirrors the helpers in MMM-WaStateFerry's JavaScript tests.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "pacific_time.h"
#include "platform.h"

namespace fx {

using ferry::utcMs;

constexpr int64_t MIN = 60LL * 1000;

// "/Date(<ms>-0700)/"
inline std::string wsdot(int64_t ms, const char* offset = "-0700") {
  return "/Date(" + std::to_string(ms) + offset + ")/";
}
inline std::string str(const std::string& s) { return "\"" + s + "\""; }
inline std::string dateOrNull(int64_t ms) { return ms ? str(wsdot(ms)) : "null"; }

inline std::string vesselName(int id) {
  return id == 25 ? "Puyallup" : id == 37 ? "Wenatchee" : "Vessel " + std::to_string(id);
}

template <typename T, typename F>
std::string jsonArray(const std::vector<T>& items, F toJson) {
  std::string out = "[";
  for (size_t i = 0; i < items.size(); i++) out += (i ? "," : "") + toJson(items[i]);
  return out + "]";
}

// ---- scheduletoday ----
struct S {
  int64_t at;
  int vessel;
};
inline std::string scheduleJson(const std::vector<S>& sailings, const std::string& dep = "Bainbridge Island",
                                const std::string& arr = "Seattle") {
  return "{\"TerminalCombos\":[{\"DepartingTerminalName\":" + str(dep) + ",\"ArrivingTerminalName\":" + str(arr) +
         ",\"Times\":" + jsonArray(sailings, [](const S& s) {
           return "{\"DepartingTime\":" + str(wsdot(s.at)) + ",\"ArrivingTime\":null,\"VesselID\":" + std::to_string(s.vessel) +
                  ",\"VesselName\":" + str(vesselName(s.vessel)) + "}";
         }) +
         "}]}";
}

// ---- vessellocations ----
struct V {
  int id;
  bool atDock;
  int from = 3;
  int64_t scheduled = 0;  // 0 = null
  int64_t left = 0;       // 0 = null
};
inline std::string vesselsJson(const std::vector<V>& vessels) {
  return jsonArray(vessels, [](const V& v) {
    return "{\"VesselID\":" + std::to_string(v.id) + ",\"VesselName\":" + str(vesselName(v.id)) +
           ",\"AtDock\":" + (v.atDock ? "true" : "false") + ",\"DepartingTerminalID\":" + std::to_string(v.from) +
           ",\"ScheduledDeparture\":" + dateOrNull(v.scheduled) + ",\"LeftDock\":" + dateOrNull(v.left) + "}";
  });
}

// ---- terminalsailingspace ----
struct Sp {
  int64_t at;
  int count = 197;
  bool cancelled = false;
};
inline std::string spaceJson(const std::vector<Sp>& departures, int arrivingTerminal = 7) {
  return "{\"DepartingSpaces\":" + jsonArray(departures, [&](const Sp& d) {
           std::string t = std::to_string(arrivingTerminal);
           return "{\"Departure\":" + str(wsdot(d.at)) + ",\"IsCancelled\":" + (d.cancelled ? "true" : "false") +
                  ",\"SpaceForArrivalTerminals\":[{\"TerminalID\":" + t + ",\"ArrivalTerminalIDs\":[" + t +
                  "],\"DriveUpSpaceCount\":" + std::to_string(d.count) + ",\"MaxSpaceCount\":197}]}";
         }) +
         "}";
}

// ---- Stand-in API: responses by endpoint name (the URL path after "/rest/", matched by prefix) ----
struct FakeApi {
  std::map<std::string, ferry::HttpResponse> responses;
  std::vector<std::string> calls;  // endpoint paths requested, e.g. "routes/2026-10-31/3/7"
  bool failAll = false;            // every request gets HTTP 500

  void set(const std::string& prefix, const std::string& body, int status = 200) {
    responses[prefix] = ferry::HttpResponse{true, status, body};
  }

  ferry::HttpGet get() {
    return [this](const std::string& url) {
      size_t start = url.find("/rest/");
      std::string name = start == std::string::npos ? url : url.substr(start + 6);
      name = name.substr(0, name.find('?'));
      calls.push_back(name);
      if (failAll) return ferry::HttpResponse{true, 500, "nope"};
      // Longest matching prefix wins ("schedroutes/" over "routes/" can't clash, but be safe)
      const ferry::HttpResponse* best = nullptr;
      size_t bestLength = 0;
      for (const auto& [prefix, response] : responses) {
        if (name.rfind(prefix, 0) == 0 && prefix.size() > bestLength) {
          best = &response;
          bestLength = prefix.size();
        }
      }
      return best ? *best : ferry::HttpResponse{true, 404, "[]"};
    };
  }

  int count(const std::string& prefix) const {
    int n = 0;
    for (const std::string& c : calls) n += c.rfind(prefix, 0) == 0;
    return n;
  }
};

struct FakeClock {
  int64_t now = 0;
  ferry::Clock get() {
    return [this] { return now; };
  }
};

struct LogRecorder {
  std::vector<std::string> info, warn, error;
  ferry::Logger get() {
    return [this](ferry::LogLevel level, const std::string& message) {
      if (level == ferry::LogLevel::Info) info.push_back(message);
      if (level == ferry::LogLevel::Warn) warn.push_back(message);
      if (level == ferry::LogLevel::Error) error.push_back(message);
    };
  }
};

}  // namespace fx
