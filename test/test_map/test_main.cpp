// Map markers (ported from MMM-WaStateFerry tests/mapMarkers.test.js), reference data loading,
// and the map projection
#include <unity.h>

#include <algorithm>
#include <cmath>

#include "../fixtures.h"
#include "ferry_service.h"
#include "map_markers.h"

using namespace ferry;
using fx::MIN;

void setUp() {}
void tearDown() {}

// ---------- Marker data ----------

VesselLocation vessel(int id = 25, const char* name = "Puyallup") {
  VesselLocation v;
  v.vesselId = id;
  v.vesselName = name;
  v.inService = true;
  v.latitude = 47.61;
  v.longitude = -122.43;
  v.heading = 100;
  v.arrivingTerminalId = 7;
  return v;
}

ReferenceData reference() {
  ReferenceData r;
  r.abbrevById = {{25, "PUY"}, {37, "WEN"}, {15, "ISS"}};
  r.terminals = {{3, "Bainbridge Island", 47.622339, -122.509617, ""}, {7, "Seattle", 47.602501, -122.340472, ""}, {12, "Kingston", 47.796, -122.496, ""}};
  return r;
}

MapMarkers build(const std::vector<VesselLocation>& vessels) { return buildMapMarkers(vessels, {25, 37}, 3, 7, reference()); }

void test_vessel_states() {
  VesselLocation toArriving = vessel(25);
  VesselLocation toDeparting = vessel(37, "Wenatchee");
  toDeparting.arrivingTerminalId = 3;
  VesselLocation docked = vessel(37, "Wenatchee");
  docked.atDock = true;
  docked.arrivingTerminalId = 0;
  VesselLocation other = vessel(15, "Issaquah");
  other.arrivingTerminalId = 4;
  VesselLocation otherTrip = vessel(25);  // a route boat running some other trip
  otherTrip.arrivingTerminalId = 4;

  MapMarkers m = build({toArriving, toDeparting, docked, other, otherTrip});
  VesselState expected[] = {VesselState::ToArriving, VesselState::ToDeparting, VesselState::Docked, VesselState::Other, VesselState::Other};
  TEST_ASSERT_EQUAL_size_t(5, m.vessels.size());
  for (size_t i = 0; i < 5; i++) TEST_ASSERT_EQUAL_INT(static_cast<int>(expected[i]), static_cast<int>(m.vessels[i].state));
}

void test_out_of_service_and_positionless_vessels_not_shown() {
  VesselLocation outOfService = vessel(37);
  outOfService.inService = false;
  VesselLocation noPosition = vessel(15);
  noPosition.latitude.reset();
  MapMarkers m = build({vessel(), outOfService, noPosition});
  TEST_ASSERT_EQUAL_size_t(1, m.vessels.size());
  TEST_ASSERT_EQUAL_INT(25, m.vessels[0].id);
}

void test_vessel_labels_are_abbreviations_falling_back_to_name() {
  MapMarkers m = build({vessel(), vessel(99, "Newboat")});
  TEST_ASSERT_EQUAL_STRING("PUY", m.vessels[0].label.c_str());
  TEST_ASSERT_EQUAL_STRING("Newboat", m.vessels[1].label.c_str());
  TEST_ASSERT_EQUAL_DOUBLE(100, m.vessels[0].heading);
}

void test_terminals_marked_departing_arriving_or_other() {
  MapMarkers m = build({});
  TEST_ASSERT_EQUAL_size_t(3, m.terminals.size());
  TEST_ASSERT_EQUAL_STRING("Bainbridge Island", m.terminals[0].label.c_str());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(TerminalKind::Departing), static_cast<int>(m.terminals[0].kind));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(TerminalKind::Arriving), static_cast<int>(m.terminals[1].kind));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(TerminalKind::Other), static_cast<int>(m.terminals[2].kind));
}

// ---------- Parsing ----------

void test_parse_vessel_map_fields() {
  std::vector<VesselLocation> vessels;
  std::string error;
  TEST_ASSERT_TRUE(parseVessels(R"([{"VesselID":25,"VesselName":"Puyallup","InService":true,"AtDock":false,
    "Latitude":47.6,"Longitude":-122.4,"Heading":271,"ArrivingTerminalID":7},
    {"VesselID":37,"InService":false,"Latitude":null,"Longitude":-122,"Heading":null,"ArrivingTerminalID":null}])",
                                vessels, error));
  TEST_ASSERT_EQUAL_size_t(2, vessels.size());
  TEST_ASSERT_TRUE(vessels[0].inService);
  // ArduinoJson stores short decimals as float: positions come back within ~1 m, plenty for the map
  TEST_ASSERT_DOUBLE_WITHIN(1e-5, 47.6, *vessels[0].latitude);
  TEST_ASSERT_EQUAL_DOUBLE(271, vessels[0].heading);
  TEST_ASSERT_EQUAL_INT(7, vessels[0].arrivingTerminalId);
  TEST_ASSERT_FALSE(vessels[1].latitude.has_value());
  TEST_ASSERT_EQUAL_DOUBLE(0, vessels[1].heading);
  TEST_ASSERT_EQUAL_INT(0, vessels[1].arrivingTerminalId);
}

void test_parse_reference_data_trims_names_and_skips_positionless_terminals() {
  std::vector<VesselBasic> basics;
  std::vector<TerminalLocation> terminals;
  std::string error;
  TEST_ASSERT_TRUE(parseVesselBasics(
      R"([{"VesselID":25,"VesselAbbrev":"PUY","VesselName":"Puyallup"},{"VesselID":37,"VesselAbbrev":"WEN","VesselName":"Wenatchee"}])",
      basics, error));
  TEST_ASSERT_EQUAL_STRING("WEN", basics[1].abbrev.c_str());
  TEST_ASSERT_EQUAL_STRING("Wenatchee", basics[1].name.c_str());
  TEST_ASSERT_TRUE(parseTerminalLocations(R"([{"TerminalID":7,"TerminalName":"Seattle ","Latitude":47.6025,"Longitude":-122.3405},
    {"TerminalID":99,"TerminalName":"Nowhere","Latitude":null,"Longitude":null}])", terminals, error));
  TEST_ASSERT_EQUAL_size_t(1, terminals.size());
  TEST_ASSERT_EQUAL_STRING("Seattle", terminals[0].name.c_str());
}

// ---------- Reference data through the refresh cycle ----------

struct Monitor {
  fx::FakeApi api;
  fx::FakeClock clock{utcMs(2026, 10, 23, 17, 0)};
  fx::LogRecorder log;
  FerryService service{Settings{"test", 3, 7, 5, 5 * MIN}, api.get(), clock.get(), log.get()};

  Monitor() {
    api.set("scheduletoday", fx::scheduleJson({{clock.now + 60 * MIN, 25}}));
    api.set("vessellocations", R"([{"VesselID":25,"VesselName":"Puyallup","InService":true,"AtDock":false,
      "Latitude":47.61,"Longitude":-122.43,"Heading":100,"ArrivingTerminalID":7}])");
    api.set("terminalsailingspace", fx::spaceJson({}));
    api.set("vesselbasics", R"([{"VesselID":25,"VesselAbbrev":"PUY","VesselName":"Puyallup"}])");
    api.set("terminallocations", R"([{"TerminalID":7,"TerminalName":"Seattle ","Latitude":47.6025,"Longitude":-122.3405}])");
  }
  void refreshAt(int64_t offset) {
    clock.now += offset;
    service.refresh();
  }
};

void test_reference_data_loads_with_first_refresh_then_daily() {
  Monitor m;
  m.refreshAt(0);
  const MapMarkers& map = m.service.state().map;
  TEST_ASSERT_EQUAL_size_t(1, map.vessels.size());
  TEST_ASSERT_EQUAL_STRING("PUY", map.vessels[0].label.c_str());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(VesselState::ToArriving), static_cast<int>(map.vessels[0].state));
  TEST_ASSERT_EQUAL_size_t(1, map.terminals.size());
  TEST_ASSERT_EQUAL_STRING("Seattle", map.terminals[0].label.c_str());
  // The sailing rows get the abbreviation too (looked up by vessel name)
  TEST_ASSERT_EQUAL_size_t(1, m.service.state().sailings.size());
  TEST_ASSERT_EQUAL_STRING("PUY", m.service.state().sailings[0].vesselAbbrev.c_str());

  m.refreshAt(5 * MIN);
  TEST_ASSERT_EQUAL_INT_MESSAGE(1, m.api.count("vesselbasics"), "not reloaded on every refresh");
  m.refreshAt(REFERENCE_REFRESH_MS);
  TEST_ASSERT_EQUAL_INT_MESSAGE(2, m.api.count("vesselbasics"), "reloaded a day later");
}

void test_failed_reference_load_keeps_previous_data_and_retries_after_an_hour() {
  Monitor m;
  m.refreshAt(0);
  m.api.set("terminallocations", "down", 503);
  m.refreshAt(REFERENCE_REFRESH_MS);
  // (the stand-in API has no timetable, so that's warned about too)
  TEST_ASSERT_EQUAL_INT(1, std::count_if(m.log.warn.begin(), m.log.warn.end(),
                                         [](const std::string& w) { return w.find("Map reference data") == 0; }));
  TEST_ASSERT_EQUAL_STRING_MESSAGE("Seattle", m.service.state().map.terminals[0].label.c_str(), "previous data kept");
  TEST_ASSERT_EQUAL_STRING("PUY", m.service.state().map.vessels[0].label.c_str());

  m.refreshAt(5 * MIN);
  TEST_ASSERT_EQUAL_INT_MESSAGE(2, m.api.count("terminallocations"), "no retry within the hour");
  m.api.set("terminallocations", R"([{"TerminalID":3,"TerminalName":"Bainbridge Island","Latitude":47.62,"Longitude":-122.51}])");
  m.refreshAt(REFERENCE_RETRY_MS);
  TEST_ASSERT_EQUAL_INT(3, m.api.count("terminallocations"));
  TEST_ASSERT_EQUAL_STRING("Bainbridge Island", m.service.state().map.terminals[0].label.c_str());
}

void test_vessels_shown_with_names_until_reference_data_loads() {
  Monitor m;
  m.api.set("vesselbasics", "down", 500);
  m.refreshAt(0);
  TEST_ASSERT_EQUAL_STRING("Puyallup", m.service.state().map.vessels[0].label.c_str());
  TEST_ASSERT_EQUAL_size_t(0, m.service.state().map.terminals.size());
}

// ---------- Projection ----------

void test_projection_matches_mmm_compute_view() {
  // The MMM-WaStateFerry README area at 400 px wide (mapBuilder.js computeView)
  MapView view;
  view.west = -122.61430;
  view.north = 47.73102;
  double south = 47.56501, east = -122.29558;
  view.k = std::cos((view.north + south) / 2 * M_PI / 180);
  view.scale = 400 / ((east - view.west) * view.k);
  view.width = 400;
  view.height = static_cast<int>(std::lround((view.north - south) * view.scale));
  TEST_ASSERT_EQUAL_INT(309, view.height);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 0, view.x(view.west));
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 400, view.x(east));
  TEST_ASSERT_DOUBLE_WITHIN(0.5, view.height, view.y(south));
  // Seattle's terminal is inside, near the right edge
  TEST_ASSERT_TRUE(view.contains(view.x(-122.340472), view.y(47.602501)));
  TEST_ASSERT_FALSE(view.contains(view.x(-122.2), view.y(47.6)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_vessel_states);
  RUN_TEST(test_out_of_service_and_positionless_vessels_not_shown);
  RUN_TEST(test_vessel_labels_are_abbreviations_falling_back_to_name);
  RUN_TEST(test_terminals_marked_departing_arriving_or_other);
  RUN_TEST(test_parse_vessel_map_fields);
  RUN_TEST(test_parse_reference_data_trims_names_and_skips_positionless_terminals);
  RUN_TEST(test_reference_data_loads_with_first_refresh_then_daily);
  RUN_TEST(test_failed_reference_load_keeps_previous_data_and_retries_after_an_hour);
  RUN_TEST(test_vessels_shown_with_names_until_reference_data_loads);
  RUN_TEST(test_projection_matches_mmm_compute_view);
  return UNITY_END();
}
