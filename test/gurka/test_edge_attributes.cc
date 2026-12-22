#include "baldr/rapidjson_utils.h"
#include "gurka.h"

#include <gtest/gtest.h>

using namespace valhalla;

class EdgeAttributes : public ::testing::Test {
protected:
  static gurka::map map;

  static void SetUpTestSuite() {
    const std::string ascii_map = R"(
      A----B----C----D
    )";
    const gurka::ways ways = {
        {"AB", {{"highway", "secondary"}, {"name", "Main"}, {"osm_id", "101"}}},
        {"BC", {{"highway", "track"}, {"surface", "gravel"}, {"bridge", "yes"}, {"osm_id", "102"}}},
        {"CD", {{"highway", "residential"}, {"osm_id", "103"}}},
    };
    const auto layout = gurka::detail::map_to_coordinates(ascii_map, 100);
    map = gurka::buildtiles(layout, ways, {}, {}, VALHALLA_BUILD_DIR "test/data/edge_attributes");
  }

  static rapidjson::Document route(const std::unordered_map<std::string, std::string>& options) {
    std::string json;
    gurka::do_action(Options::route, map, {"A", "C", "D"}, "bicycle", options, {}, &json);
    rapidjson::Document doc;
    doc.Parse(json.c_str());
    return doc;
  }
};
gurka::map EdgeAttributes::map = {};

TEST_F(EdgeAttributes, OnRequestOnly) {
  const auto doc = route({});
  EXPECT_FALSE(doc["trip"]["legs"][0].HasMember("edges"));
}

TEST_F(EdgeAttributes, DescribesEveryLeg) {
  const auto doc = route({{"/edge_attributes", "1"}});
  const auto& legs = doc["trip"]["legs"];
  ASSERT_EQ(legs.Size(), 2);

  const auto& edges = legs[0]["edges"];
  ASSERT_EQ(edges.Size(), 2);
  EXPECT_EQ(edges[0]["way_id"].GetUint64(), 101);
  EXPECT_STREQ(edges[0]["road_class"].GetString(), "secondary");
  EXPECT_STREQ(edges[0]["use"].GetString(), "road");
  EXPECT_STREQ(edges[0]["names"][0].GetString(), "Main");
  EXPECT_FALSE(edges[0].HasMember("bridge"));
  EXPECT_EQ(edges[1]["way_id"].GetUint64(), 102);
  EXPECT_STREQ(edges[1]["use"].GetString(), "track");
  EXPECT_STREQ(edges[1]["surface"].GetString(), "gravel");
  EXPECT_TRUE(edges[1]["bridge"].GetBool());

  // contiguous along the shape and in time, up to the totals of the leg
  EXPECT_EQ(edges[0]["begin_shape_index"].GetUint(), 0);
  EXPECT_EQ(edges[0]["end_shape_index"].GetUint(), edges[1]["begin_shape_index"].GetUint());
  EXPECT_GT(edges[0]["elapsed_time"].GetDouble(), 0);
  EXPECT_LT(edges[0]["elapsed_time"].GetDouble(), edges[1]["elapsed_time"].GetDouble());
  EXPECT_NEAR(edges[1]["elapsed_time"].GetDouble(), legs[0]["summary"]["time"].GetDouble(), 0.01);
  EXPECT_NEAR(edges[0]["length"].GetDouble() + edges[1]["length"].GetDouble(),
              legs[0]["summary"]["length"].GetDouble(), 0.002);

  // the time starts over with each leg
  ASSERT_EQ(legs[1]["edges"].Size(), 1);
  EXPECT_NEAR(legs[1]["edges"][0]["elapsed_time"].GetDouble(), legs[1]["summary"]["time"].GetDouble(),
              0.01);
}
