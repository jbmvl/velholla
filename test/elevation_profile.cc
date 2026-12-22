#include "baldr/graphconstants.h"
#include "proto/trip.pb.h"
#include "tyr/serializers.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

using namespace valhalla;

namespace {

constexpr float kSigma = 50.f;

// Appends an edge to the leg, its elevation given by the distance along the leg
void add_edge(TripLeg& leg,
              double begin,
              double length,
              const std::function<double(double)>& relief,
              TripLeg::Use use = TripLeg::kRoadUse,
              bool bridge = false) {
  auto* edge = leg.add_node()->mutable_edge();
  edge->set_use(use);
  edge->set_bridge(bridge);
  const int n = std::ceil(length / 32.);
  edge->set_elevation_sampling_interval(length / n);
  for (int i = 0; i <= n; ++i) {
    edge->add_elevation(relief(begin + i * length / n));
  }
}

double steepest(const std::vector<float>& z, double interval) {
  double steepest = 0;
  // the last posting is closer
  for (size_t i = 1; i + 1 < z.size(); ++i) {
    steepest = std::max(steepest, std::abs(z[i] - z[i - 1]) / interval);
  }
  return steepest;
}

double climb(const std::vector<float>& z) {
  double climb = 0;
  for (size_t i = 1; i < z.size(); ++i) {
    climb += std::max(0.f, z[i] - z[i - 1]);
  }
  return climb;
}

TEST(ElevationProfile, a_ramp_stays_as_it_is) {
  TripLeg leg;
  const auto ramp = [](double d) { return 500. + 0.08 * d; };
  add_edge(leg, 0, 1000, ramp);
  add_edge(leg, 1000, 1015, ramp);
  const auto z = tyr::get_smoothed_elevation(leg, 30.f, kSigma);
  ASSERT_EQ(z.size(), tyr::get_elevation(leg, 30.f).size());
  for (size_t i = 0; i < z.size(); ++i) {
    EXPECT_NEAR(z[i], ramp(std::min(i * 30., 2015.)), 0.05) << i;
  }
}

TEST(ElevationProfile, noise_adds_no_climb) {
  TripLeg leg;
  const auto noisy = [](double d) { return 500. + 0.05 * d + 1.5 * std::sin(d / 12.); };
  for (int i = 0; i < 10; ++i) {
    add_edge(leg, i * 320., 320., noisy);
  }
  EXPECT_GT(climb(tyr::get_elevation(leg, 20.f)), 170.);
  EXPECT_NEAR(climb(tyr::get_smoothed_elevation(leg, 20.f, kSigma)), 160., 3.);
}

TEST(ElevationProfile, bridges_over_a_ravine) {
  TripLeg leg;
  // 60 m deep, under two edges of the same bridge
  const auto ravine = [](double d) { return d > 990 && d < 1210 ? 440. : 500.; };
  add_edge(leg, 0, 980, ravine);
  add_edge(leg, 980, 120, ravine, TripLeg::kRoadUse, true);
  add_edge(leg, 1100, 120, ravine, TripLeg::kRoadUse, true);
  add_edge(leg, 1220, 980, ravine);
  for (const auto z : tyr::get_smoothed_elevation(leg, 20.f, kSigma)) {
    EXPECT_NEAR(z, 500., 0.5);
  }
}

TEST(ElevationProfile, grades_by_kind_of_way) {
  // a 200 m wall over 200 m
  const auto wall = [](double d) { return 500. + std::clamp(d - 1500., 0., 200.); };
  TripLeg road, path;
  add_edge(road, 0, 3200, wall);
  add_edge(path, 0, 3200, wall, TripLeg::kPathUse);
  const auto on_road = tyr::get_smoothed_elevation(road, 10.f, kSigma);
  const auto on_path = tyr::get_smoothed_elevation(path, 10.f, kSigma);
  EXPECT_LE(steepest(on_road, 10.), 0.2 + 1e-3);
  EXPECT_LE(steepest(on_path, 10.), 0.5 + 1e-3);
  EXPECT_GT(steepest(on_path, 10.), 0.45);
  EXPECT_NEAR(on_road.front(), 500., 0.1);
  EXPECT_NEAR(on_road.back(), 700., 0.1);
}

TEST(ElevationProfile, no_elevation) {
  TripLeg leg;
  add_edge(leg, 0, 500, [](double) { return baldr::kNoElevationData; });
  for (const auto z : tyr::get_smoothed_elevation(leg, 30.f, kSigma)) {
    EXPECT_EQ(z, baldr::kNoElevationData);
  }
}

} // namespace

int main(int argc, char* argv[]) {
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
