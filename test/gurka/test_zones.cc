#include "gurka.h"
#include "valhalla/exceptions.h"

#include <gtest/gtest.h>

using namespace valhalla;

// A-B-C is the short way, A-D-E-C the way around it. The zones are drawn around x, on BC... or y, the
// middle of nowhere.
class Zones : public ::testing::TestWithParam<std::string> {
protected:
  static gurka::map map;

  static void SetUpTestSuite() {
    const std::string ascii_map = R"(
      A----B--1--x-----C----F
      |        y       |
      |                |
      |                |
      D----------------E
    )";
    const gurka::ways ways = {
        {"AB", {{"highway", "secondary"}}}, {"BC", {{"highway", "secondary"}}},
        {"CF", {{"highway", "secondary"}}}, {"AD", {{"highway", "secondary"}}},
        {"DE", {{"highway", "secondary"}}}, {"EC", {{"highway", "secondary"}}},
    };
    const auto layout = gurka::detail::map_to_coordinates(ascii_map, 100, {7.0, 45.0});
    map = gurka::buildtiles(layout, ways, {}, {}, "test/data/zones");
  }

  static std::string at(const std::string& node, double dlng = 0, double dlat = 0) {
    const auto& ll = map.nodes.at(node);
    return "[" + std::to_string(ll.lng() + dlng) + "," + std::to_string(ll.lat() + dlat) + "]";
  }

  static std::string
  feature(const std::string& type, const std::string& coordinates, const std::string& properties) {
    return R"({"type":"Feature","geometry":{"type":")" + type + R"(","coordinates":)" + coordinates +
           R"(},"properties":{)" + properties + "}}";
  }

  static std::string circle(const std::string& node, const std::string& properties) {
    return feature("Point", at(node), properties);
  }

  static valhalla::Api
  route(const std::string& from, const std::string& to, const std::string& zones) {
    const auto& a = map.nodes.at(from);
    const auto& b = map.nodes.at(to);
    const std::string request = R"({"locations":[{"lon":)" + std::to_string(a.lng()) + R"(,"lat":)" +
                                std::to_string(a.lat()) + R"(},{"lon":)" + std::to_string(b.lng()) +
                                R"(,"lat":)" + std::to_string(b.lat()) + R"(}],"costing":")" +
                                GetParam() + R"(","zones":)" + zones + "}";
    return gurka::do_action(Options::route, map, request);
  }
};

gurka::map Zones::map = {};

TEST_P(Zones, None) {
  gurka::assert::raw::expect_path(route("A", "F", "[]"), {"AB", "BC", "CF"});
}

TEST_P(Zones, ClosedCircle) {
  const auto zone = circle("x", R"("radius":50)");
  gurka::assert::raw::expect_path(route("A", "F", "[" + zone + "]"), {"AD", "DE", "EC", "CF"});
  gurka::assert::raw::expect_path(route("F", "A", "[" + zone + "]"), {"CF", "EC", "DE", "AD"});
  gurka::assert::raw::expect_path(route("A", "F",
                                        R"({"type":"FeatureCollection","features":[)" + zone + "]}"),
                                  {"AD", "DE", "EC", "CF"});
}

TEST_P(Zones, CircleOffTheRoad) {
  gurka::assert::raw::expect_path(route("A", "F", "[" + circle("y", R"("radius":50)") + "]"),
                                  {"AB", "BC", "CF"});
  gurka::assert::raw::expect_path(route("A", "F", "[" + circle("y", R"("radius":150)") + "]"),
                                  {"AD", "DE", "EC", "CF"});
}

TEST_P(Zones, ClosedPolygon) {
  // no vertex of the road lies in it
  const auto ring = "[[" + at("x", -0.0005, -0.0005) + "," + at("x", 0.0005, -0.0005) + "," +
                    at("x", 0.0005, 0.0005) + "," + at("x", -0.0005, 0.0005) + "]]";
  gurka::assert::raw::expect_path(route("A", "F", "[" + feature("Polygon", ring, "") + "]"),
                                  {"AD", "DE", "EC", "CF"});
}

TEST_P(Zones, PolygonHole) {
  const auto square = [](const std::string& node, double d) {
    return "[" + at(node, -d, -d) + "," + at(node, d, -d) + "," + at(node, d, d) + "," +
           at(node, -d, d) + "]";
  };
  // everything is in the outer ring and in the hole
  const auto rings = "[" + square("x", 0.1) + "," + square("x", 0.05) + "]";
  gurka::assert::raw::expect_path(route("A", "F", "[" + feature("Polygon", rings, "") + "]"),
                                  {"AB", "BC", "CF"});
}

TEST_P(Zones, ClosedCorridor) {
  // crosses the road between two vertices
  const auto line = "[" + at("x", 0, 0.001) + "," + at("x", 0, -0.001) + "]";
  gurka::assert::raw::expect_path(route("A", "F",
                                        "[" + feature("LineString", line, R"("radius":10)") + "]"),
                                  {"AD", "DE", "EC", "CF"});
}

TEST_P(Zones, Factor) {
  // 100 of the 1700 meters of the short way
  gurka::assert::raw::expect_path(route("A", "F",
                                        "[" + circle("x", R"("radius":50,"factor":1.5)") + "]"),
                                  {"AB", "BC", "CF"});
  gurka::assert::raw::expect_path(route("A", "F",
                                        "[" + circle("x", R"("radius":50,"factor":50)") + "]"),
                                  {"AD", "DE", "EC", "CF"});
}

TEST_P(Zones, LocationInside) {
  // C is in the zone, whose shortest way out is CF
  const auto zone = "[" + circle("C", R"("radius":150)") + "]";
  gurka::assert::raw::expect_path(route("C", "F", zone), {"CF"});
  gurka::assert::raw::expect_path(route("A", "C", zone), {"AB", "BC"});
}

TEST_P(Zones, LocationOnRoadThatEnters) {
  // 1 is outside, on the road that is closed further on
  gurka::assert::raw::expect_path(route("1", "F", "[" + circle("x", R"("radius":50)") + "]"),
                                  {"BC", "AB", "AD", "DE", "EC", "CF"});
}

TEST_P(Zones, Invalid) {
  for (
      const std::string zones :
      {R"("nope")", "[{}]", R"([{"geometry":{"type":"Point","coordinates":[7,45]}}])",
       R"([{"geometry":{"type":"Point","coordinates":[7,45]},"properties":{"radius":-1}}])",
       R"([{"geometry":{"type":"Point","coordinates":["7",45]},"properties":{"radius":1}}])",
       R"([{"geometry":{"type":"Point","coordinates":[7,45]},"properties":{"radius":1,"factor":0.5}}])",
       R"([{"geometry":{"type":"LineString","coordinates":[[7,45]]},"properties":{"radius":1}}])",
       R"([{"geometry":{"type":"Polygon","coordinates":[[[7,45],[7,46]]]}}])",
       R"([{"geometry":{"type":"MultiPoint","coordinates":[[7,45]]}}])"}) {
    try {
      route("A", "F", zones);
      FAIL() << "accepted " << zones;
    } catch (const valhalla::valhalla_exception_t& e) { EXPECT_EQ(e.code, 178) << zones; }
  }
}

INSTANTIATE_TEST_SUITE_P(AllCostings, Zones, ::testing::Values("bicycle", "auto", "pedestrian"));
