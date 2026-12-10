#include "lanes.h"

#include <algorithm>

namespace ferry {

namespace {

// One sailing from a terminal, from any leg's schedule
struct FromSailing {
  int64_t depMs = 0;
  int vesselId = 0;
  bool via = false;
  int from = 0, to = 0;
};

// A boat's next departure from a terminal
struct NextSailing {
  int64_t depMs = 0;
  int to = 0;
  bool via = false;
};

bool goesTo(const std::optional<NextSailing>& sailing, int to) { return sailing && sailing->to == to && !sailing->via; }
bool isDockedAt(const VesselLocation& v, int terminal) { return v.atDock && v.departingTerminalId == terminal; }
bool isCrossing(const VesselLocation& v, int from, int to) {
  return !v.atDock && v.departingTerminalId == from && v.arrivingTerminalId == to && v.leftDock.has_value();
}

struct LegInfo {
  const RouteTrack* track = nullptr;
  int64_t typicalMs = 0;  // 0: unknown
};

struct BoatWithTimes {
  LaneBoat boat;
  std::optional<LaneTime> fromTime, toTime;
};

class Builder {
 public:
  explicit Builder(const LaneInput& in) : in_(in), dep_(in.departingTerminalId), arr_(in.arrivingTerminalId) {
    if (in.vessels) {
      // Only boats on the configured route: docked at one of its terminals, or crossing between them
      auto onRoute = [&](int terminal) { return terminal == dep_ || terminal == arr_; };
      for (const VesselLocation& v : *in.vessels) {
        if (v.vesselId == 0 || !v.inService || !onRoute(v.departingTerminalId)) continue;
        if (!v.atDock && !onRoute(v.arrivingTerminalId)) continue;
        inService_.push_back(&v);
      }
    }
    for (const VesselLocation* v : inService_) byId_[v->vesselId] = v;
  }

  Lanes build() {
    Lanes lanes;
    lanes.outbound = outbound();
    lanes.inbound = inbound();
    return lanes;
  }

 private:
  std::string abbrOf(int vesselId) const {
    if (in_.reference) {
      auto it = in_.reference->abbrevById.find(vesselId);
      if (it != in_.reference->abbrevById.end() && !it->second.empty()) return it->second;
    }
    auto v = byId_.find(vesselId);
    return v != byId_.end() ? v->second->vesselName : "";
  }

  int64_t delayOf(int vesselId) const { return in_.delayMs ? in_.delayMs(vesselId) : 0; }

  bool canceled(const FromSailing& s) const { return s.from == dep_ && s.to == arr_ && in_.canceledDepMs.count(s.depMs) > 0; }

  std::vector<FromSailing> sailingsFrom(int terminal) const {
    std::vector<FromSailing> list;
    if (!in_.legs) return list;
    for (const auto& [key, leg] : *in_.legs) {
      if (key.first != terminal) continue;
      for (const auto* part : {&leg.today, &leg.tomorrow}) {
        if (!*part) continue;
        for (const LegSailing& s : **part) list.push_back({s.depMs, s.vesselId, s.via, key.first, key.second});
      }
    }
    std::stable_sort(list.begin(), list.end(), [](const FromSailing& a, const FromSailing& b) { return a.depMs < b.depMs; });
    return list;
  }

  // A vessel's next departure from a terminal after a time; where one sailing is listed for several legs
  // (multi-stop), its first stop is the leg not marked "Via"
  std::optional<NextSailing> nextFrom(int vesselId, int terminal, int64_t afterMs) const {
    std::vector<FromSailing> list;
    for (const FromSailing& s : sailingsFrom(terminal)) {
      if (s.vesselId == vesselId && s.depMs > afterMs && !canceled(s)) list.push_back(s);
    }
    if (list.empty()) return std::nullopt;
    const int64_t first = list[0].depMs;
    const FromSailing* direct = nullptr;
    for (const FromSailing& s : list) {
      if (s.depMs == first && !s.via) {
        direct = &s;
        break;
      }
    }
    if (!direct) direct = &list[0];
    return NextSailing{first, direct->to, direct->via};
  }

  // A docked boat's next sailing: the feed's own (where it's going next, when) if it has one, else the
  // schedules (ignored when stale, e.g. a boat tied up overnight, or when WSF removed that sailing from
  // the schedule, which is how it cancels; matched on time only, since WSF swaps vessels)
  std::optional<NextSailing> nextFromDock(const VesselLocation& v, int terminal) const {
    const std::optional<int64_t>& feedMs = v.scheduledDeparture;
    if (feedMs && *feedMs > in_.now - STALE_FEED_SAILING_MS && v.arrivingTerminalId != 0 && v.departingTerminalId == terminal) {
      const LegSchedule* leg = nullptr;
      if (in_.legs) {
        auto it = in_.legs->find({terminal, v.arrivingTerminalId});
        if (it != in_.legs->end()) leg = &it->second;
      }
      bool listedKnown = leg != nullptr && leg->today.has_value();
      int listed = 0;
      bool via = false;
      if (listedKnown) {
        for (const auto* part : {&leg->today, &leg->tomorrow}) {
          if (!*part) continue;
          for (const LegSailing& s : **part) {
            if (s.depMs != *feedMs) continue;
            listed++;
            via = via || s.via;
          }
        }
      }
      const bool removed = listedKnown && listed == 0;
      const bool isCanceled = removed || (terminal == dep_ && v.arrivingTerminalId == arr_ && in_.canceledDepMs.count(*feedMs) > 0);
      if (!isCanceled) return NextSailing{*feedMs, v.arrivingTerminalId, via};
    }
    return nextFrom(v.vesselId, terminal, in_.now - LATE_DEPARTURE_MS);
  }

  LegInfo legFor(int from, int to) const {
    LegInfo leg;
    leg.track = in_.tracks.find(from, to);
    leg.typicalMs = leg.track ? leg.track->typicalMs : 0;
    return leg;
  }

  BoatWithTimes crossingBoat(const VesselLocation& v, const LegInfo& leg) const {
    const int64_t leftMs = v.leftDock.value_or(0);
    const std::optional<int64_t>& etaMs = v.eta;
    const int64_t atMs = v.timeStamp.value_or(in_.now);
    const int64_t expectedMs = etaMs && *etaMs > leftMs ? *etaMs - leftMs : leg.typicalMs;
    double timeShare;
    if (leg.track && v.latitude && v.longitude) {
      timeShare = snap(*leg.track, *v.latitude, *v.longitude).timeShare;
    } else {
      timeShare = expectedMs > 0 ? std::min(1.0, std::max(0.0, static_cast<double>(atMs - leftMs) / static_cast<double>(expectedMs)))
                                 : 0.5;
    }
    BoatWithTimes b;
    b.boat = {v.vesselId, abbrOf(v.vesselId), LaneBoatState::Crossing, {timeShare, atMs, expectedMs > 0 ? expectedMs : 0}};
    b.fromTime = LaneTime{leftMs, true};
    if (etaMs) b.toTime = LaneTime{*etaMs, false};
    else if (expectedMs > 0) b.toTime = LaneTime{leftMs + expectedMs, false};
    return b;
  }

  BoatWithTimes waitingBoat(const VesselLocation& v, const NextSailing& sailing, const LegInfo& leg, LaneBoatState state) const {
    const int64_t estDep = std::max(sailing.depMs + delayOf(v.vesselId), state == LaneBoatState::Docked ? in_.now : sailing.depMs);
    BoatWithTimes b;
    b.boat = {v.vesselId, abbrOf(v.vesselId), state, {}};
    b.fromTime = LaneTime{estDep, false};
    if (leg.typicalMs > 0) b.toTime = LaneTime{estDep + leg.typicalMs, false};
    return b;
  }

  std::vector<BoatWithTimes> arrivedBoats(int from, int to) const {
    std::vector<BoatWithTimes> list;
    if (!in_.state) return list;
    for (const auto& [id, a] : in_.state->arrivals()) {
      auto v = byId_.find(id);
      if (a.from == from && a.to == to && v != byId_.end() && isDockedAt(*v->second, to)) {
        BoatWithTimes b;
        b.boat = {id, abbrOf(id), LaneBoatState::Arrived, {}};
        b.fromTime = LaneTime{a.leftMs, true};
        b.toTime = LaneTime{a.arrivedMs, true};
        list.push_back(b);
      }
    }
    return list;
  }

  LaneEnd end(int id, TerminalKind kind) const { return laneEnd(id, kind, in_.reference); }

 public:
  static LaneEnd laneEnd(int id, TerminalKind kind, const ReferenceData* reference) {
    LaneEnd e{id, std::to_string(id), kind};
    if (reference) {
      for (const TerminalLocation& t : reference->terminals) {
        if (t.terminalId != id) continue;
        if (!t.abbrev.empty()) e.abbr = t.abbrev;
        else if (!t.name.empty()) e.abbr = t.name;
        break;
      }
    }
    return e;
  }

 private:
  static Lane finishLane(LaneEnd from, LaneEnd to, const LegInfo& leg, const std::vector<BoatWithTimes>& boats) {
    // Furthest along first: arrived, then crossing by share, then waiting
    auto rank = [](const LaneBoat& b) {
      return b.state == LaneBoatState::Arrived ? 2.0 : b.state == LaneBoatState::Crossing ? 1 + b.fix.timeShare / 2 : 0.0;
    };
    Lane lane;
    lane.from = std::move(from);
    lane.to = std::move(to);
    lane.track = leg.track;
    const BoatWithTimes* lead = nullptr;
    for (const BoatWithTimes& b : boats) {
      lane.boats.push_back(b.boat);
      if (!lead || rank(b.boat) > rank(lead->boat)) lead = &b;
    }
    if (lead) {
      lane.fromTime = lead->fromTime;
      lane.toTime = lead->toTime;
    }
    return lane;
  }

  // ---- Outbound: departing → arriving
  Lane outbound() const {
    const LegInfo leg = legFor(dep_, arr_);
    std::vector<BoatWithTimes> boats;
    for (const VesselLocation* v : inService_) {
      if (isCrossing(*v, dep_, arr_)) boats.push_back(crossingBoat(*v, leg));
    }
    for (BoatWithTimes& b : arrivedBoats(dep_, arr_)) boats.push_back(std::move(b));

    // The next boat to leave the departing terminal for the arriving terminal: each boat's next departure from there
    const VesselLocation* nextBoat = nullptr;
    std::optional<NextSailing> nextSailing;
    for (const VesselLocation* v : inService_) {
      std::optional<NextSailing> sailing;
      if (isDockedAt(*v, dep_)) {
        sailing = nextFromDock(*v, dep_);
      } else if (!v->atDock && v->arrivingTerminalId == dep_ && v->leftDock) {
        sailing = nextFrom(v->vesselId, dep_, *v->leftDock);
      } else if (v->atDock) {
        std::optional<NextSailing> before = nextFromDock(*v, v->departingTerminalId);
        if (goesTo(before, dep_)) sailing = nextFrom(v->vesselId, dep_, before->depMs);
      }
      if (goesTo(sailing, arr_) && (!nextSailing || sailing->depMs < nextSailing->depMs)) {
        nextBoat = v;
        nextSailing = sailing;
      }
    }
    const bool busy = !boats.empty();
    if (nextBoat && isDockedAt(*nextBoat, dep_)) {
      boats.push_back(waitingBoat(*nextBoat, *nextSailing, leg, LaneBoatState::Docked));
    } else if (nextBoat && !busy) {
      boats.push_back(waitingBoat(*nextBoat, *nextSailing, leg, LaneBoatState::NotHere));
    }
    return finishLane(end(dep_, TerminalKind::Departing), end(arr_, TerminalKind::Arriving), leg, boats);
  }

  // ---- Inbound: boats heading to the departing terminal whose next departure from there goes to the arriving terminal
  Lane inbound() const {
    struct Candidate {
      const VesselLocation* v;
      int origin;
      bool crossing;
      NextSailing sailing;  // docked: its sailing to the departing terminal
      int64_t reachMs;
    };
    std::vector<Candidate> candidates;
    for (const VesselLocation* v : inService_) {
      if (!v->atDock && v->arrivingTerminalId == dep_ && v->departingTerminalId != 0 && v->leftDock) {
        std::optional<NextSailing> after = nextFrom(v->vesselId, dep_, *v->leftDock);
        if (goesTo(after, arr_)) candidates.push_back({v, v->departingTerminalId, true, {}, v->eta.value_or(*v->leftDock)});
      } else if (v->atDock && v->departingTerminalId != 0 && v->departingTerminalId != dep_) {
        std::optional<NextSailing> leave = nextFromDock(*v, v->departingTerminalId);
        if (!goesTo(leave, dep_)) continue;
        std::optional<NextSailing> after = nextFrom(v->vesselId, dep_, leave->depMs);
        if (goesTo(after, arr_)) candidates.push_back({v, v->departingTerminalId, false, *leave, leave->depMs});
      }
    }
    // The lane's origin: of the boats coming, the one reaching the departing terminal first (crossing before docked)
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
      return a.crossing == b.crossing ? a.reachMs < b.reachMs : a.crossing;
    });
    int origin = arr_;
    if (!candidates.empty()) {
      origin = candidates[0].origin;
    } else if (in_.state) {
      for (const auto& [id, a] : in_.state->arrivals()) {
        auto v = byId_.find(id);
        if (a.to == dep_ && v != byId_.end() && isDockedAt(*v->second, dep_)) {
          origin = a.from;
          break;
        }
      }
    }

    const LegInfo leg = legFor(origin, dep_);
    std::vector<BoatWithTimes> boats;
    for (const Candidate& c : candidates) {
      if (c.origin == origin && c.crossing) boats.push_back(crossingBoat(*c.v, leg));
    }
    for (BoatWithTimes& b : arrivedBoats(origin, dep_)) boats.push_back(std::move(b));
    const Candidate* firstDocked = nullptr;
    for (const Candidate& c : candidates) {
      if (c.origin == origin && !c.crossing && (!firstDocked || c.reachMs < firstDocked->reachMs)) firstDocked = &c;
    }
    if (firstDocked) boats.push_back(waitingBoat(*firstDocked->v, firstDocked->sailing, leg, LaneBoatState::Docked));
    return finishLane(end(origin, origin == arr_ ? TerminalKind::Arriving : TerminalKind::Other), end(dep_, TerminalKind::Departing),
                      leg, boats);
  }

  const LaneInput& in_;
  const int dep_, arr_;
  std::vector<const VesselLocation*> inService_;
  std::map<int, const VesselLocation*> byId_;
};

}  // namespace

void LaneState::observe(const std::vector<VesselLocation>& vessels, int64_t now) {
  std::map<int, Crossing> next;
  for (const VesselLocation& v : vessels) {
    if (v.vesselId == 0) continue;
    if (!v.atDock && v.departingTerminalId != 0 && v.arrivingTerminalId != 0 && v.leftDock) {
      next[v.vesselId] = {v.departingTerminalId, v.arrivingTerminalId, *v.leftDock};
      arrivals_.erase(v.vesselId);
    } else if (v.atDock) {
      auto was = crossing_.find(v.vesselId);
      if (was != crossing_.end() && v.departingTerminalId == was->second.to) {
        arrivals_[v.vesselId] = {was->second.from, was->second.to, was->second.leftMs, v.timeStamp.value_or(now)};
      }
    }
  }
  crossing_ = std::move(next);
  for (auto it = arrivals_.begin(); it != arrivals_.end();) {
    it = now - it->second.arrivedMs >= ARRIVAL_HOLD_MS ? arrivals_.erase(it) : std::next(it);
  }
}

Lanes buildLanes(const LaneInput& input) { return Builder(input).build(); }

Lanes unavailableLanes(int dep, int arr, const ReferenceData& reference) {
  Lanes lanes;
  lanes.outbound.from = Builder::laneEnd(dep, TerminalKind::Departing, &reference);
  lanes.outbound.to = Builder::laneEnd(arr, TerminalKind::Arriving, &reference);
  lanes.outbound.unavailable = true;
  lanes.inbound.from = Builder::laneEnd(arr, TerminalKind::Arriving, &reference);
  lanes.inbound.to = Builder::laneEnd(dep, TerminalKind::Departing, &reference);
  lanes.inbound.unavailable = true;
  return lanes;
}

}  // namespace ferry
