#include "ferry_service.h"

#include <algorithm>

namespace ferry {

namespace {
const char* API = "https://www.wsdot.wa.gov/ferries/api";
// A pre-departure refresh is only planned if it is at least this far in the future
constexpr int64_t MIN_LEAD_MS = 5000;
}  // namespace

FerryService::FerryService(Settings settings, HttpGet http, Clock clock, Logger log, TrackSet tracks)
    : settings_(std::move(settings)),
      http_(std::move(http)),
      clock_(std::move(clock)),
      log_(std::move(log)),
      timetable_(http_, clock_, log_),
      tracks_(tracks),
      legs_(http_, log_) {}

bool FerryService::fetch(const std::string& url, const char* name, std::string& body, std::string& error) {
  HttpResponse res = http_(url);
  if (!res.reached) {
    error = std::string("request failed on ") + name;
    noResponse_ = true;
    return false;
  }
  if (!res.ok()) {
    error = "HTTP " + std::to_string(res.status) + " on " + name;
    return false;
  }
  body = std::move(res.body);
  return true;
}

void FerryService::refresh() {
  const std::string key = "?apiaccesscode=" + settings_.apiKey;
  const std::string dep = std::to_string(settings_.departingTerminalId);
  const std::string arr = std::to_string(settings_.arrivingTerminalId);
  // OnlyRemainingTimes is false to get the entire day's schedule
  const std::string scheduleUrl = std::string(API) + "/schedule/rest/scheduletoday/" + dep + "/" + arr + "/false" + key;
  const std::string vesselsUrl = std::string(API) + "/vessels/rest/vessellocations" + key;
  // Sailing space is per departing terminal; filtered to the arriving terminal when the rows are built
  const std::string spaceUrl = std::string(API) + "/terminals/rest/terminalsailingspace/" + dep + key;

  std::string error, scheduleText, vesselsText, spaceText;
  noResponse_ = false;
  Schedule schedule;
  std::vector<VesselLocation> vessels;
  bool ok = fetch(scheduleUrl, "schedule", scheduleText, error) && fetch(vesselsUrl, "vessel locations", vesselsText, error) &&
            parseSchedule(scheduleText, schedule, error) && parseVessels(vesselsText, vessels, error);

  if (!ok) {
    log_(LogLevel::Error, error);
    state_.lastRefreshFailed = true;
    state_.error = error;
    state_.lastRefreshNoResponse = noResponse_;
    // Route lanes: terminals only, "N/A" for the times (the map's markers keep their last positions)
    state_.lanes = unavailableLanes(settings_.departingTerminalId, settings_.arrivingTerminalId, reference_);
    planNextRefresh();
    return;
  }

  // Sailing space is optional: failures are logged but never shown on screen; space fields stay empty
  std::vector<DepartureSpace> space;
  std::string spaceError;
  bool haveSpace = fetch(spaceUrl, "sailing space", spaceText, spaceError) && parseSailingSpace(spaceText, space, spaceError);
  if (!haveSpace) log_(LogLevel::Warn, spaceError);

  // Today's timetable sailings (loaded on the first refresh of each service day). Missing if unavailable:
  // then only WSF's canceled flag marks cancellations.
  std::vector<int64_t> scheduledMs;
  for (const ScheduledSailing& s : schedule.sailings) scheduledMs.push_back(s.departingMs);
  std::optional<std::vector<ExpectedSailing>> expected =
      timetable_.expectedFor(settings_.apiKey, settings_.departingTerminalId, settings_.arrivingTerminalId, scheduledMs);

  BuildInput input;
  input.schedule = &schedule;
  input.vessels = &vessels;
  input.space = haveSpace ? &space : nullptr;
  input.departingTerminalId = settings_.departingTerminalId;
  input.arrivingTerminalId = settings_.arrivingTerminalId;
  input.maxSailings = settings_.maxSailings;
  input.now = clock_();
  input.expected = expected ? &*expected : nullptr;
  BuildResult built = buildSailings(input, delays_, memory_);

  refreshReference();
  for (SailingRow& row : built.sailings) {
    auto abbrev = reference_.abbrevByName.find(row.vesselName);
    row.vesselAbbrev = abbrev != reference_.abbrevByName.end() ? abbrev->second : "";
  }
  state_.map = buildMapMarkers(vessels, built.routeVesselIds, settings_.departingTerminalId, settings_.arrivingTerminalId,
                               reference_);

  // Route lanes: the other direction's schedule (and tomorrow's after the last sailing) plus the feed
  const int64_t lanesNow = clock_();
  laneState_.observe(vessels, lanesNow);
  Legs legs = legs_.update(settings_.apiKey, settings_.departingTerminalId, settings_.arrivingTerminalId, scheduleText, lanesNow);
  LaneInput lanes;
  lanes.vessels = &vessels;
  lanes.legs = &legs;
  lanes.departingTerminalId = settings_.departingTerminalId;
  lanes.arrivingTerminalId = settings_.arrivingTerminalId;
  for (const SailingRow& row : built.sailings) {
    if (row.isCancelled) lanes.canceledDepMs.insert(row.departingTimestamp);
  }
  lanes.delayMs = [this](int vesselId) { return delays_.delayMs(vesselId); };
  lanes.tracks = tracks_;
  lanes.reference = &reference_;
  lanes.state = &laneState_;
  lanes.now = lanesNow;
  state_.lanes = buildLanes(lanes);

  state_.hasData = true;
  state_.lastRefreshFailed = false;
  state_.lastRefreshNoResponse = false;
  state_.error.clear();
  state_.departingTerminalName = built.departingTerminalName;
  state_.arrivingTerminalName = built.arrivingTerminalName;
  state_.sailings = std::move(built.sailings);
  state_.lastUpdatedMs = clock_();
  state_.spaceFeedFailed = !haveSpace;
  state_.timetableFailing = timetable_.isFailing();
  planNextRefresh();
}

void FerryService::refreshReference() {
  const int64_t now = clock_();
  if (referenceLoadedAt_ && now - *referenceLoadedAt_ < REFERENCE_REFRESH_MS) return;
  if (referenceFailedAt_ && now - *referenceFailedAt_ < REFERENCE_RETRY_MS) return;

  const std::string key = "?apiaccesscode=" + settings_.apiKey;
  std::string basicsText, terminalsText, error;
  std::vector<VesselBasic> basics;
  std::vector<TerminalLocation> terminals;
  bool ok = fetch(std::string(API) + "/vessels/rest/vesselbasics" + key, "vessel basics", basicsText, error) &&
            fetch(std::string(API) + "/terminals/rest/terminallocations" + key, "terminal locations", terminalsText, error) &&
            parseVesselBasics(basicsText, basics, error) && parseTerminalLocations(terminalsText, terminals, error);
  if (!ok) {
    referenceFailedAt_ = now;
    log_(LogLevel::Warn, "Map reference data (vessel abbreviations, terminal locations) not updated: " + error);
    return;
  }
  reference_.abbrevById.clear();
  reference_.abbrevByName.clear();
  for (const VesselBasic& b : basics) {
    reference_.abbrevById[b.vesselId] = b.abbrev;
    if (!b.name.empty() && !b.abbrev.empty()) reference_.abbrevByName[b.name] = b.abbrev;
  }
  reference_.terminals = std::move(terminals);
  referenceLoadedAt_ = now;
  referenceFailedAt_.reset();
}

void FerryService::planNextRefresh() {
  const int64_t now = clock_();
  // The regular countdown restarts after every refresh, whatever triggered it
  nextRefreshAt_ = now + settings_.updateIntervalMs;
  // One minute before the next upcoming sailing's scheduled and estimated departures
  for (const SailingRow& row : state_.sailings) {
    if (row.hasDeparted || row.isCancelled) continue;
    for (int64_t departure : {row.departingTimestamp, row.estDeptTimestamp}) {
      int64_t target = departure - PRE_DEPARTURE_MS;
      if (target > now + MIN_LEAD_MS) nextRefreshAt_ = std::min(nextRefreshAt_, target);
    }
  }
}

}  // namespace ferry
