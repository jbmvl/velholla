#include "baldr/rapidjson_utils.h"
#include "gurka.h"

#include <gtest/gtest.h>

using namespace valhalla;

// A lake with a ferry across (BE) and a long road around it, and an island (J) that only a ferry
// reaches. Neither ferry is tagged for bicycles.
class AllowedFerries : public ::testing::Test {
protected:
  static gurka::map map;

  static void SetUpTestSuite() {
    const std::string ascii_map = R"(
      A---B--------E---F
          |        |
          |        |
          |        |
          C--------D---H------J---K
    )";
    const gurka::ways ways = {
        {"AB", {{"highway", "secondary"}}},
        {"BC", {{"highway", "secondary"}}},
        {"CD", {{"highway", "secondary"}}},
        {"DE", {{"highway", "secondary"}}},
        {"EF", {{"highway", "secondary"}}},
        {"DH", {{"highway", "secondary"}}},
        {"JK", {{"highway", "secondary"}}},
        {"BE",
         {{"route", "ferry"},
          {"name", "Lake"},
          {"motor_vehicle", "yes"},
          {"bicycle", "no"},
          {"osm_id", "201"}}},
        {"HJ",
         {{"route", "ferry"},
          {"name", "Island"},
          {"motor_vehicle", "yes"},
          {"bicycle", "no"},
          {"osm_id", "202"}}},
    };
    const auto layout = gurka::detail::map_to_coordinates(ascii_map, 300);
    map = gurka::buildtiles(layout, ways, {}, {}, VALHALLA_BUILD_DIR "test/data/allowed_ferries");
  }

  static rapidjson::Document route(const std::vector<std::string>& points,
                                   const std::string& ferries) {
    std::string request = R"({"costing":"bicycle","edge_attributes":true,"locations":[)";
    for (size_t i = 0; i < points.size(); ++i) {
      const auto& ll = map.nodes.at(points[i]);
      request += (i ? "," : "") + std::string("{\"lat\":") + std::to_string(ll.lat()) +
                 ",\"lon\":" + std::to_string(ll.lng()) + "}";
    }
    request += R"(],"costing_options":{"bicycle":{"use_ferry":0)" +
               (ferries.empty() ? "" : ",\"allowed_ferries\":" + ferries) + "}}}";
    std::string json;
    gurka::do_action(Options::route, map, request, {}, &json);
    rapidjson::Document doc;
    doc.Parse(json.c_str());
    return doc;
  }
};
gurka::map AllowedFerries::map = {};

TEST_F(AllowedFerries, ClosedUnlessListed) {
  const auto around = route({"A", "F"}, "[]");
  EXPECT_FALSE(around["trip"]["legs"][0].HasMember("ferries"));

  const auto across = route({"A", "F"}, "[201]");
  const auto& leg = across["trip"]["legs"][0];
  ASSERT_TRUE(leg.HasMember("ferries"));
  ASSERT_EQ(leg["ferries"].Size(), 1);
  const auto& ferry = leg["ferries"][0];
  EXPECT_EQ(ferry["way_ids"][0].GetUint64(), 201);
  EXPECT_STREQ(ferry["names"][0].GetString(), "Lake");
  EXPECT_TRUE(ferry["listed"].GetBool());
  EXPECT_NEAR(ferry["length"].GetDouble(), 2.7, 0.05);
  EXPECT_GT(ferry["time"].GetDouble(), 0);
  EXPECT_LT(ferry["begin_shape_index"].GetUint(), ferry["end_shape_index"].GetUint());
}

TEST_F(AllowedFerries, TheOnlyWayIsMarked) {
  for (const auto& points :
       {std::vector<std::string>{"A", "K"}, std::vector<std::string>{"K", "A"}}) {
    const auto doc = route(points, "[]");
    const auto& ferries = doc["trip"]["legs"][0]["ferries"];
    ASSERT_EQ(ferries.Size(), 1);
    EXPECT_EQ(ferries[0]["way_ids"][0].GetUint64(), 202);
    EXPECT_FALSE(ferries[0]["listed"].GetBool());
  }
}

// a leg that had to open the ferries does not open them for the next one
TEST_F(AllowedFerries, EachLegOnItsOwn) {
  const auto doc = route({"K", "A", "F"}, "[]");
  EXPECT_TRUE(doc["trip"]["legs"][0].HasMember("ferries"));
  EXPECT_FALSE(doc["trip"]["legs"][1].HasMember("ferries"));
}

// a point in the middle of the lake goes to the shore, not onto the ferry
// The quay Q is only linked to the road by a footway, and a footway cuts the corner between M and P
TEST(AllowedFerriesQuay, WalksToAListedFerryOnly) {
  const std::string ascii_map = R"(
    M---N-Q------R---S
    |   |            |
    P---O            |
        |            |
        T------------U
  )";
  const gurka::ways ways = {
      {"MN", {{"highway", "secondary"}}},
      {"NO", {{"highway", "secondary"}}},
      {"OP", {{"highway", "secondary"}}},
      {"OT", {{"highway", "secondary"}}},
      {"TU", {{"highway", "secondary"}}},
      {"US", {{"highway", "secondary"}}},
      {"RS", {{"highway", "secondary"}}},
      {"MP", {{"highway", "footway"}, {"bicycle", "no"}}},
      {"NQ", {{"highway", "footway"}, {"bicycle", "no"}}},
      {"QR", {{"route", "ferry"}, {"bicycle", "yes"}, {"osm_id", "301"}}},
  };
  auto layout = gurka::detail::map_to_coordinates(ascii_map, 100);
  // the way around the lake is much longer than drawn
  for (const auto* node : {"T", "U"}) {
    layout[node].set_y(layout[node].lat() - 0.1);
  }
  auto map = gurka::buildtiles(layout, ways, {}, {}, VALHALLA_BUILD_DIR "test/data/ferry_quay");
  const auto path = [&](const std::string& from, const std::string& to, const std::string& ferries) {
    const std::string request =
        R"({"costing":"bicycle","locations":[{"lat":)" + std::to_string(map.nodes.at(from).lat()) +
        R"(,"lon":)" + std::to_string(map.nodes.at(from).lng()) + R"(},{"lat":)" +
        std::to_string(map.nodes.at(to).lat()) + R"(,"lon":)" +
        std::to_string(map.nodes.at(to).lng()) +
        R"(}],"costing_options":{"bicycle":{"allowed_ferries":)" + ferries + "}}}";
    return gurka::detail::get_paths(gurka::do_action(Options::route, map, request)).front();
  };
  using names = std::vector<std::string>;
  EXPECT_EQ(path("M", "S", "[301]"), (names{"MN", "NQ", "QR", "RS"}));
  EXPECT_EQ(path("M", "S", "[]"), (names{"MN", "NO", "OT", "TU", "US"}));
  EXPECT_EQ(path("M", "P", "[301]"), (names{"MN", "NO", "OP"}));
}

TEST_F(AllowedFerries, NeverStartsOnAFerry) {
  std::string json;
  const auto b = map.nodes.at("B"), e = map.nodes.at("E"), f = map.nodes.at("F");
  const std::string request =
      R"({"costing":"bicycle","edge_attributes":true,"locations":[{"lat":)" +
      std::to_string(b.lat()) + ",\"lon\":" + std::to_string(b.lng() * 0.4 + e.lng() * 0.6) +
      "},{\"lat\":" + std::to_string(f.lat()) + ",\"lon\":" + std::to_string(f.lng()) +
      R"(}],"costing_options":{"bicycle":{"allowed_ferries":[201]}}})";
  gurka::do_action(Options::route, map, request, {}, &json);
  rapidjson::Document doc;
  doc.Parse(json.c_str());
  EXPECT_FALSE(doc["trip"]["legs"][0].HasMember("ferries"));
}

// The ferry ends at two terminal nodes on no other way, Q even closed to bicycles.
TEST(AllowedFerriesQuay, LinksLoneTerminals) {
  const std::string ascii_map = R"(
    M---N---Z        R---S
    |       |            |
    |       |  Q       W |
    |       |            |
    T--------------------U
  )";
  const gurka::ways ways = {
      {"MNZ", {{"highway", "secondary"}}}, {"MT", {{"highway", "secondary"}}},
      {"TU", {{"highway", "secondary"}}},  {"US", {{"highway", "secondary"}}},
      {"RS", {{"highway", "secondary"}}},  {"QW", {{"route", "ferry"}, {"osm_id", "301"}}},
  };
  const gurka::nodes nodes = {{"Q", {{"amenity", "ferry_terminal"}, {"bicycle", "no"}}}};
  auto layout = gurka::detail::map_to_coordinates(ascii_map, 20);
  for (const auto* node : {"T", "U"}) {
    layout[node].set_y(layout[node].lat() - 0.1);
  }
  const auto ferries = [&](const std::string& distance) {
    auto map =
        gurka::buildtiles(layout, ways, nodes, {}, VALHALLA_BUILD_DIR "test/data/ferry_terminals",
                          {{"mjolnir.data_processing.ferry_terminal_link_distance", distance}});
    std::string json;
    const std::string request =
        R"({"costing":"bicycle","edge_attributes":true,"locations":[{"lat":)" +
        std::to_string(map.nodes.at("M").lat()) + R"(,"lon":)" +
        std::to_string(map.nodes.at("M").lng()) + R"(},{"lat":)" +
        std::to_string(map.nodes.at("S").lat()) + R"(,"lon":)" +
        std::to_string(map.nodes.at("S").lng()) +
        R"(}],"costing_options":{"bicycle":{"allowed_ferries":[301]}}})";
    gurka::do_action(Options::route, map, request, {}, &json);
    rapidjson::Document doc;
    doc.Parse(json.c_str());
    return doc["trip"]["legs"][0].HasMember("ferries");
  };
  EXPECT_FALSE(ferries("0"));
  EXPECT_FALSE(ferries("20"));
  EXPECT_TRUE(ferries("150"));
}

// The nearest way to L is a quay that has no other link than the ferries
TEST(AllowedFerriesQuay, ClosedFerriesDoNotConnect) {
  const std::string ascii_map = R"(
    A---B---C--------Q
        |            P L
        |
        D---E---F---G
  )";
  const gurka::ways ways = {
      {"ABC", {{"highway", "secondary"}}},
      {"BD", {{"highway", "secondary"}}},
      {"DEFG", {{"highway", "secondary"}}},
      {"CQ", {{"route", "ferry"}, {"bicycle", "yes"}, {"osm_id", "401"}}},
      {"QP", {{"highway", "path"}, {"bicycle", "yes"}}},
  };
  const auto layout = gurka::detail::map_to_coordinates(ascii_map, 20);
  auto map = gurka::buildtiles(layout, ways, {}, {}, VALHALLA_BUILD_DIR "test/data/ferry_quay",
                               {{"loki.service_defaults.minimum_reachability", "4"}});
  const auto last_way = [&](const std::string& ferries) {
    const auto& a = map.nodes.at("A");
    const auto& l = map.nodes.at("L");
    const std::string request =
        R"({"costing":"bicycle","locations":[{"lat":)" + std::to_string(a.lat()) + R"(,"lon":)" +
        std::to_string(a.lng()) + R"(},{"lat":)" + std::to_string(l.lat()) + R"(,"lon":)" +
        std::to_string(l.lng()) + R"(}],"costing_options":{"bicycle":{"allowed_ferries":[)" +
        ferries + "]}}}";
    const auto api = gurka::do_action(Options::route, map, request);
    return gurka::detail::get_paths(api).front().back();
  };
  EXPECT_EQ(last_way("401"), "QP");
  EXPECT_EQ(last_way("999"), "DEFG");
}
