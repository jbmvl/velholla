#include "baldr/graphconstants.h"
#include "tyr/serializers.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace valhalla;

namespace {

// Spacing of the profile the corrections work on, whatever the interval asked for
constexpr double kGrid = 10.0;
// The abutment of a bridge or the portal of a tunnel often shares its elevation posting with the
// ravine or the slope next to it
constexpr double kStructureMargin = 20.0;
// Steepest grade kept, by kind of way: mountain trails really are steep
constexpr double kMaxRoadGrade = 0.2;
constexpr double kMaxTrailGrade = 0.5;

struct profile_t {
  std::vector<double> z; // every kGrid, the last one at the end of the leg
  double length = 0.0;

  double distance(size_t i) const {
    return std::min(i * kGrid, length);
  }

  double at(double d) const {
    if (d <= 0.0)
      return z.front();
    if (d >= length)
      return z.back();
    const size_t i = std::min(static_cast<size_t>(d / kGrid), z.size() - 2);
    const double span = distance(i + 1) - distance(i);
    return span > 0.0 ? z[i] + (z[i + 1] - z[i]) * (d - distance(i)) / span : z[i];
  }
};

struct stretch_t {
  double end;
  bool structure;
  double max_grade;
};

bool is_trail(TripLeg::Use use) {
  switch (use) {
    case TripLeg::kTrackUse:
    case TripLeg::kFootwayUse:
    case TripLeg::kStepsUse:
    case TripLeg::kPathUse:
    case TripLeg::kBridlewayUse:
    case TripLeg::kMountainBikeUse:
      return true;
    default:
      return false;
  }
}

// The terrain under a bridge is the ravine and over a tunnel the mountain: a straight line between
// both ends, before smoothing so that the wrong relief does not spill over the approaches.
void bridge_structures(profile_t& profile, const std::vector<stretch_t>& stretches) {
  double begin = 0.0;
  for (size_t s = 0; s < stretches.size(); ++s) {
    if (stretches[s].structure) {
      while (s + 1 < stretches.size() && stretches[s + 1].structure) {
        ++s;
      }
      const double from = begin - kStructureMargin, to = stretches[s].end + kStructureMargin;
      const double z_from = profile.at(from), z_to = profile.at(to);
      for (size_t i = std::max(0.0, std::ceil(from / kGrid));
           i < profile.z.size() && profile.distance(i) <= to; ++i) {
        profile.z[i] = z_from + (z_to - z_from) * (profile.distance(i) - from) / (to - from);
      }
    }
    begin = stretches[s].end;
  }
}

// Gaussian, with the profile mirrored through its end points: a ramp stays straight at both ends of
// the leg and the elevation of its first and last points does not slide.
void smooth(profile_t& profile, double sigma) {
  auto& z = profile.z;
  const int64_t n = z.size();
  // The last step is shorter than the others: carry the slope on to the full step, and come back to
  // the end of the leg afterwards
  const double last_step = profile.length - (n - 2) * kGrid;
  if (last_step >= 1.0) {
    z[n - 1] = z[n - 2] + (z[n - 1] - z[n - 2]) * kGrid / last_step;
  } else if (n > 2) {
    z[n - 1] = 2 * z[n - 2] - z[n - 3];
  }
  const double s = sigma / kGrid;
  const int64_t radius = std::min<int64_t>(std::ceil(3 * s), n - 1);
  std::vector<double> weights(radius + 1);
  double sum = 0.0;
  for (int64_t i = 0; i <= radius; ++i) {
    weights[i] = std::exp(-(i * i) / (2 * s * s));
    sum += i ? 2 * weights[i] : weights[i];
  }
  const auto value = [&](int64_t i) {
    return i < 0 ? 2 * z.front() - z[-i] : i >= n ? 2 * z.back() - z[2 * (n - 1) - i] : z[i];
  };
  std::vector<double> out(n);
  for (int64_t k = 0; k < n; ++k) {
    double v = weights[0] * z[k];
    for (int64_t i = 1; i <= radius; ++i) {
      v += weights[i] * (value(k - i) + value(k + i));
    }
    out[k] = v / sum;
  }
  out[n - 1] = out[n - 2] + (out[n - 1] - out[n - 2]) * last_step / kGrid;
  profile.z = std::move(out);
}

// Mean of the highest profile below and the lowest profile above that keep to the grades: the
// profile itself where it already does, elsewhere the excess is spread over the distance it needs.
void cap_grades(profile_t& profile, const std::vector<stretch_t>& stretches) {
  const size_t n = profile.z.size();
  std::vector<double> rise(n - 1);
  for (size_t i = 0, s = 0; i + 1 < n; ++i) {
    while (s + 1 < stretches.size() && stretches[s].end <= profile.distance(i)) {
      ++s;
    }
    rise[i] = stretches[s].max_grade * (profile.distance(i + 1) - profile.distance(i));
  }
  auto below = profile.z, above = profile.z;
  for (size_t i = 1; i < n; ++i) {
    below[i] = std::min(below[i], below[i - 1] + rise[i - 1]);
    above[i] = std::max(above[i], above[i - 1] - rise[i - 1]);
  }
  for (size_t i = n - 1; i-- > 0;) {
    below[i] = std::min(below[i], below[i + 1] + rise[i]);
    above[i] = std::max(above[i], above[i + 1] - rise[i]);
  }
  for (size_t i = 0; i < n; ++i) {
    profile.z[i] = (below[i] + above[i]) / 2;
  }
}

} // namespace

namespace valhalla {
namespace tyr {

std::vector<float>
get_smoothed_elevation(const TripLeg& leg, const float interval, const float sigma) {
  std::vector<stretch_t> stretches;
  double length = 0.0;
  for (const auto& node : leg.node()) {
    const auto& edge = node.edge();
    if (edge.elevation_size() < 2) {
      continue;
    }
    length += static_cast<double>(edge.elevation_sampling_interval()) * (edge.elevation_size() - 1);
    const bool ferry = edge.use() == TripLeg::kFerryUse || edge.use() == TripLeg::kRailFerryUse;
    stretches.push_back({length, edge.bridge() || edge.tunnel() || ferry,
                         is_trail(edge.use()) ? kMaxTrailGrade : kMaxRoadGrade});
  }

  const auto raw = get_elevation(leg, kGrid);
  // Without elevation all along there is nothing to correct
  if (length <= 0.0 || raw.size() < 2 ||
      std::find(raw.begin(), raw.end(), baldr::kNoElevationData) != raw.end()) {
    return get_elevation(leg, interval);
  }

  profile_t profile{{raw.begin(), raw.end()}, length};
  bridge_structures(profile, stretches);
  smooth(profile, sigma);
  cap_grades(profile, stretches);

  // As get_elevation does: every interval, then the end of the leg
  std::vector<float> elevation;
  for (size_t i = 0; i * static_cast<double>(interval) < length; ++i) {
    elevation.push_back(profile.at(i * static_cast<double>(interval)));
  }
  elevation.push_back(profile.z.back());
  return elevation;
}

} // namespace tyr
} // namespace valhalla
