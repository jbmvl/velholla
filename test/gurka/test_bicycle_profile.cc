#include "gurka.h"
#include "test.h"

#include <gtest/gtest.h>

using namespace valhalla;

// Riding profile: which way up (or down) a pass does each kind of rider take?
class BicycleProfile : public ::testing::Test {
protected:
  static gurka::map map;

  static void SetUpTestSuite() {
    constexpr double gridsize = 100;

    // A-B-C-D-E is a hairpin road, B-E a trail that cuts it. A-M-Z is the main road, A-Q-Z the quiet
    // one, A-T-Z the track, all from A to Z.
    const std::string ascii_map = R"(
      A--B-----------------C
      |\ |                 |
      | \|                 |
      |  E-----------------D
      |  |
      M  F      Q        T
      |
      Z
    )";

    const gurka::ways ways = {
        {"AB", {{"highway", "secondary"}}},
        {"BCDE", {{"highway", "secondary"}}},
        {"BE", {{"highway", "path"}, {"bicycle", "yes"}}},
        {"EF", {{"highway", "secondary"}}},
        {"AMZ", {{"highway", "primary"}}},
        {"AQZ", {{"highway", "unclassified"}}},
        {"ATZ", {{"highway", "track"}, {"surface", "compacted"}}},
    };
    // all three have the same length, only what they are decides
    auto layout = gurka::detail::map_to_coordinates(ascii_map, gridsize);
    const auto a = layout["A"];
    layout["Z"] = {a.lng(), a.lat() - 0.02};
    layout["M"] = {a.lng() - 0.005, a.lat() - 0.01};
    layout["Q"] = {a.lng() + 0.005, a.lat() - 0.01};
    layout["T"] = {a.lng() - 0.0051, a.lat() - 0.0101};
    map = gurka::buildtiles(layout, ways, {}, {}, "test/data/bicycle_profile");
  }

  static valhalla::Api route(const std::string& from,
                             const std::string& to,
                             std::unordered_map<std::string, std::string> o) {
    std::unordered_map<std::string, std::string> options;
    for (const auto& kv : o)
      options["/costing_options/bicycle/" + kv.first] = kv.second;
    return gurka::do_action(valhalla::Options::route, map, {from, to}, "bicycle", options);
  }
};

gurka::map BicycleProfile::map = {};

TEST_F(BicycleProfile, StressModelCutsTheHairpin) {
  gurka::assert::raw::expect_path(route("A", "F", {{"bicycle_type", "road"}, {"use_roads", "0.9"}}),
                                  {"AB", "BE", "EF"});
}

TEST_F(BicycleProfile, NoTrailsStaysOnTheHairpin) {
  gurka::assert::raw::expect_path(route("A", "F", {{"bicycle_type", "road"}, {"use_trails", "0"}}),
                                  {"AB", "BCDE", "EF"});
}

TEST_F(BicycleProfile, TrailsTakeTheTrail) {
  gurka::assert::raw::expect_path(route("A", "F", {{"bicycle_type", "cross"}, {"use_trails", "1"}}),
                                  {"AB", "BE", "EF"});
}

TEST_F(BicycleProfile, TrailIsNotForbidden) {
  auto result =
      gurka::do_action(valhalla::Options::route, map, {"B", "E"}, "bicycle",
                       {{"/costing_options/bicycle/use_trails", "0"},
                        {"/exclude_locations/0/lon", std::to_string(map.nodes["C"].lng())},
                        {"/exclude_locations/0/lat", std::to_string(map.nodes["C"].lat())}});
  gurka::assert::raw::expect_path(result, {"BE"});
}

TEST_F(BicycleProfile, MainRoads) {
  gurka::assert::raw::expect_path(route("A", "Z", {{"use_main_roads", "1"}, {"use_unpaved", "0"}}),
                                  {"AMZ"});
}

TEST_F(BicycleProfile, QuietRoads) {
  gurka::assert::raw::expect_path(route("A", "Z", {{"use_main_roads", "0"}, {"use_unpaved", "0"}}),
                                  {"AQZ"});
}

TEST_F(BicycleProfile, Unpaved) {
  gurka::assert::raw::expect_path(route("A", "Z",
                                        {{"bicycle_type", "cross"},
                                         {"use_main_roads", "0"},
                                         {"use_unpaved", "1"}}),
                                  {"ATZ"});
}

// AMZ and AQZ are the same kind of road, only the second is on a signed bicycle route
TEST(BicycleNetwork, PrefersSignedRoutes) {
  const std::string ascii_map = R"(
      M-----N
      |     |
      A     Z
      |     |
      |     |
      Q-----R
  )";
  const gurka::ways ways = {{"AMNZ", {{"highway", "tertiary"}}}, {"AQRZ", {{"highway", "tertiary"}}}};
  const gurka::relations relations = {
      {{{gurka::way_member, "AQRZ"}}, {{"type", "route"}, {"route", "bicycle"}, {"network", "rcn"}}}};
  const auto layout = gurka::detail::map_to_coordinates(ascii_map, 100);
  auto map = gurka::buildtiles(layout, ways, {}, relations, "test/data/bicycle_network");
  for (const std::string profile :
       {"/costing_options/bicycle/use_roads", "/costing_options/bicycle/use_main_roads"}) {
    const auto route = [&](const std::string& network) {
      return gurka::do_action(valhalla::Options::route, map, {"A", "Z"}, "bicycle",
                              {{profile, "0.5"},
                               {"/costing_options/bicycle/use_bike_network", network}});
    };
    gurka::assert::raw::expect_path(route("0"), {"AMNZ"}, profile);
    gurka::assert::raw::expect_path(route("1"), {"AQRZ"}, profile);
  }
}

// AZ goes straight over a wall, AQZ around it
TEST(BicycleMaxSlope, AvoidsTheWall) {
  const std::string ascii_map = R"(
      A-------Z
      |       |
      Q-------R
  )";
  const gurka::ways ways = {{"AZ", {{"highway", "tertiary"}}}, {"AQRZ", {{"highway", "tertiary"}}}};
  const auto layout = gurka::detail::map_to_coordinates(ascii_map, 100);
  auto map = gurka::buildtiles(layout, ways, {}, {}, "test/data/bicycle_max_slope");
  test::customize_edges(map.config, [](const baldr::GraphId&, baldr::DirectedEdge& edge) {
    // only AZ is that short
    if (edge.length() < 1000) {
      edge.set_max_up_slope(edge.forward() ? 20.0f : 0.0f);
      edge.set_max_down_slope(edge.forward() ? 0.0f : -20.0f);
    }
  });
  const auto route = [&](const std::string& from, const std::string& to, const std::string& slope) {
    return gurka::do_action(valhalla::Options::route, map, {from, to}, "bicycle",
                            {{"/costing_options/bicycle/use_main_roads", "0.5"},
                             {"/costing_options/bicycle/max_slope", slope}});
  };
  gurka::assert::raw::expect_path(route("A", "Z", "25"), {"AZ"});
  gurka::assert::raw::expect_path(route("A", "Z", "10"), {"AQRZ"});
  gurka::assert::raw::expect_path(route("Z", "A", "10"), {"AQRZ"});
}
