#include "midgard/constants.h"
#include "midgard/pointll.h"
#include "skadi/sample.h"

#include <boost/property_tree/ptree.hpp>
#include <gtest/gtest.h>
#include <webp/encode.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

using namespace valhalla;

namespace {

const std::string kTiles = "test/data/terrarium";
constexpr int kSize = 64;

// Height of a tile pixel from its position in the world, in pixels of its zoom
using relief_t = std::function<double(int, int)>;

void write_tile(uint32_t z, int x, int y, const relief_t& relief) {
  std::vector<uint8_t> rgb;
  rgb.reserve(kSize * kSize * 3);
  for (int j = 0; j < kSize; ++j) {
    for (int i = 0; i < kSize; ++i) {
      const double v = relief(x * kSize + i, y * kSize + j) + 32768.0;
      rgb.push_back(static_cast<uint8_t>(v / 256));
      rgb.push_back(static_cast<uint8_t>(std::fmod(v, 256)));
      rgb.push_back(static_cast<uint8_t>((v - std::floor(v)) * 256));
    }
  }
  uint8_t* webp = nullptr;
  const size_t size = WebPEncodeLosslessRGB(rgb.data(), kSize, kSize, kSize * 3, &webp);
  ASSERT_GT(size, 0);
  const auto dir = std::filesystem::path(kTiles) / std::to_string(z) / std::to_string(x);
  std::filesystem::create_directories(dir);
  std::ofstream(dir / (std::to_string(y) + ".webp"), std::ios::binary)
      .write(reinterpret_cast<const char*>(webp), size);
  WebPFree(webp);
}

// Coordinates of a position given in pixels of a zoom
midgard::PointLL at(uint32_t z, double px, double py) {
  const double world = std::pow(2., z) * kSize;
  const double lng = px / world * 360. - 180.;
  const double lat = std::atan(std::sinh(midgard::kPiD * (1. - 2. * py / world)));
  return {lng, lat * midgard::kDegPerRadD};
}

boost::property_tree::ptree config(uint32_t zoom) {
  boost::property_tree::ptree pt;
  pt.put("additional_data.elevation_terrarium", kTiles);
  pt.put("additional_data.elevation_terrarium_zoom", zoom);
  pt.put("mjolnir.tile_dir", "");
  return pt;
}

class Terrarium : public ::testing::Test {
protected:
  void SetUp() override {
    std::filesystem::remove_all(kTiles);
  }
};

TEST_F(Terrarium, bilinear_across_tiles) {
  const auto plane = [](int x, int y) {
    return 1000. + 0.5 * (x - 32 * kSize) - 0.25 * (y - 20 * kSize);
  };
  write_tile(6, 32, 20, plane);
  write_tile(6, 33, 20, plane);
  skadi::sample s(config(6));

  // the center of a pixel has its value, in between it is linear, over the edge of the tile too
  EXPECT_NEAR(s.get(at(6, 32 * kSize + 10.5, 20 * kSize + 8.5)),
              plane(32 * kSize + 10, 20 * kSize + 8), 0.02);
  EXPECT_NEAR(s.get(at(6, 32 * kSize + 11., 20 * kSize + 8.5)), 1000. + 5.25 - 2., 0.02);
  EXPECT_NEAR(s.get(at(6, 33 * kSize, 20 * kSize + 8.5)), 1000. + 31.75 - 2., 0.02);
}

TEST_F(Terrarium, parent_where_the_zoom_is_missing) {
  write_tile(6, 32, 20, [](int, int) { return 100.; });
  write_tile(5, 16, 10, [](int, int) { return -12.5; });
  skadi::sample s(config(6));

  EXPECT_NEAR(s.get(at(6, 32.5 * kSize, 20.5 * kSize)), 100., 0.01);
  EXPECT_NEAR(s.get(at(6, 33.5 * kSize, 20.5 * kSize)), -12.5, 0.01);
  // the edge of the dataset is not a cliff
  EXPECT_NEAR(s.get(at(6, 33 * kSize - 0.1, 20.5 * kSize)), 100., 0.01);
  EXPECT_EQ(s.get(at(6, 40.5 * kSize, 20.5 * kSize)), skadi::get_no_data_value());
}

TEST_F(Terrarium, broken_tiles_are_errors) {
  EXPECT_THROW(skadi::sample s(config(6)), std::runtime_error);

  std::filesystem::create_directories(kTiles + "/6/32");
  std::ofstream(kTiles + "/6/32/20.webp") << "not an image";
  skadi::sample s(config(6));
  EXPECT_THROW(s.get(at(6, 32.5 * kSize, 20.5 * kSize)), std::runtime_error);
}

} // namespace

int main(int argc, char* argv[]) {
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
