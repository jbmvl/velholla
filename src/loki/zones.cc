#include "loki/zones.h"
#include "baldr/tilehierarchy.h"
#include "midgard/aabb2.h"
#include "midgard/constants.h"
#include "midgard/pointll.h"
#include "midgard/util.h"
#include "valhalla/exceptions.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <unordered_set>
#include <vector>

using namespace valhalla::midgard;
using namespace valhalla::baldr;

namespace {

// What a closed zone costs when a location of the request lies in it
constexpr double kEscapeFactor = 100.0;
// Closed zone that holds a location: enough to leave it by the short way, while a higher factor would
// make the search explore the whole region before it dares to enter
constexpr double kInsideFactor = 10.0;
// A location this close to a road, in meters, is on it
constexpr double kOnRoadMeters = 25.0;
// How finely the part of an edge inside of a zone is measured
constexpr double kSampleMeters = 20.0;
constexpr size_t kMaxSamples = 1000;

struct zone_t {
  std::vector<std::vector<PointLL>> lines; // closed rings of a polygon, or the line of a corridor
  bool polygon;
  double radius;                // of the corridor around the line, a circle has a single point
  std::optional<double> factor; // none if the zone is closed
  AABB2<PointLL> bbox;
};

bool segments_cross(const PointLL& a, const PointLL& b, const PointLL& c, const PointLL& d) {
  const auto side = [](const PointLL& p, const PointLL& q, const PointLL& r) {
    return (q.lng() - p.lng()) * (r.lat() - p.lat()) - (q.lat() - p.lat()) * (r.lng() - p.lng());
  };
  return side(a, b, c) * side(a, b, d) <= 0 && side(c, d, a) * side(c, d, b) <= 0 &&
         std::max(a.lng(), b.lng()) >= std::min(c.lng(), d.lng()) &&
         std::max(c.lng(), d.lng()) >= std::min(a.lng(), b.lng()) &&
         std::max(a.lat(), b.lat()) >= std::min(c.lat(), d.lat()) &&
         std::max(c.lat(), d.lat()) >= std::min(a.lat(), b.lat());
}

// Distance in meters, on a plane that touches the earth at p
double distance_to_segment(const PointLL& p, const PointLL& a, const PointLL& b) {
  const double lng_scale = std::cos(p.lat() * kRadPerDegD) * kMetersPerDegreeLat;
  const double ax = (a.lng() - p.lng()) * lng_scale, ay = (a.lat() - p.lat()) * kMetersPerDegreeLat;
  const double bx = (b.lng() - p.lng()) * lng_scale, by = (b.lat() - p.lat()) * kMetersPerDegreeLat;
  const double dx = bx - ax, dy = by - ay;
  const double length_sq = dx * dx + dy * dy;
  const double t = length_sq > 0 ? std::clamp(-(ax * dx + ay * dy) / length_sq, 0.0, 1.0) : 0.0;
  return std::hypot(ax + t * dx, ay + t * dy);
}

bool contains(const zone_t& zone, const PointLL& p) {
  if (!zone.bbox.Contains(p)) {
    return false;
  }
  if (!zone.polygon) {
    const auto& line = zone.lines.front();
    for (size_t i = 0; i < line.size(); ++i) {
      if (distance_to_segment(p, line[i], line[std::min(i + 1, line.size() - 1)]) <= zone.radius) {
        return true;
      }
    }
    return false;
  }
  // even-odd over all rings, so that the inner ones are holes
  bool inside = false;
  for (const auto& ring : zone.lines) {
    for (size_t i = 0; i + 1 < ring.size(); ++i) {
      const auto &a = ring[i], &b = ring[i + 1];
      if ((a.lat() > p.lat()) != (b.lat() > p.lat()) &&
          p.lng() < (b.lng() - a.lng()) * (p.lat() - a.lat()) / (b.lat() - a.lat()) + a.lng()) {
        inside = !inside;
      }
    }
  }
  return inside;
}

bool touches(const zone_t& zone, const std::vector<PointLL>& shape) {
  if (!zone.bbox.Intersects(AABB2<PointLL>(shape))) {
    return false;
  }
  if (contains(zone, shape.front())) {
    return true;
  }
  for (size_t i = 0; i + 1 < shape.size(); ++i) {
    const auto &a = shape[i], &b = shape[i + 1];
    if (contains(zone, b)) {
      return true;
    }
    for (const auto& line : zone.lines) {
      for (size_t j = 0; j < line.size(); ++j) {
        // the nearest point of two segments that do not cross is an end of one of them; those of the
        // edge were looked at above
        if ((j + 1 < line.size() && segments_cross(a, b, line[j], line[j + 1])) ||
            (!zone.polygon && distance_to_segment(line[j], a, b) <= zone.radius)) {
          return true;
        }
      }
    }
  }
  return false;
}

zone_t make_zone(const valhalla::Zone& pbf) {
  zone_t zone{{}, pbf.polygon(), pbf.radius(), {}, {}};
  if (pbf.has_factor_case()) {
    zone.factor = pbf.factor();
  }
  double minx = 180, miny = 90, maxx = -180, maxy = -90;
  for (const auto& pbf_line : pbf.lines()) {
    auto& line = zone.lines.emplace_back();
    for (const auto& coord : pbf_line.coords()) {
      line.emplace_back(coord.lng(), coord.lat());
      minx = std::min(minx, coord.lng());
      maxx = std::max(maxx, coord.lng());
      miny = std::min(miny, coord.lat());
      maxy = std::max(maxy, coord.lat());
    }
    if (zone.polygon && line.front() != line.back()) {
      line.push_back(line.front());
    }
  }
  if (maxx - minx > 180) {
    throw valhalla::valhalla_exception_t{178, "zones cannot cross the antimeridian"};
  }
  if (!zone.polygon) {
    const double lat = zone.radius / kMetersPerDegreeLat;
    // at the latitude where a degree of longitude is the shortest
    const double widest = std::min(89.0, std::max(std::abs(miny), std::abs(maxy)) + lat);
    const double lng = lat / std::cos(widest * kRadPerDegD);
    minx -= lng, maxx += lng, miny -= lat, maxy += lat;
  }
  zone.bbox = {std::max(minx, -180.0), std::max(miny, -90.0), std::min(maxx, 180.0),
               std::min(maxy, 90.0)};
  return zone;
}

struct range_t {
  double start, end, factor;
};

// The parts of a shape that lie in the zones. Where zones overlap the highest factor applies.
std::vector<range_t> measure(const std::vector<PointLL>& shape,
                             const std::vector<const zone_t*>& zones) {
  const double total = length(shape);
  const size_t samples =
      std::clamp<size_t>(static_cast<size_t>(std::ceil(total / kSampleMeters)), 1, kMaxSamples);
  const double step = total / samples;

  std::vector<range_t> ranges;
  size_t segment = 0;
  double before = 0, segment_length = shape[0].Distance(shape[1]);
  for (size_t i = 0; i < samples; ++i) {
    // the middle of the sample
    const double along = (i + 0.5) * step;
    while (segment + 2 < shape.size() && before + segment_length < along) {
      before += segment_length;
      ++segment;
      segment_length = shape[segment].Distance(shape[segment + 1]);
    }
    const double t =
        segment_length > 0 ? std::clamp((along - before) / segment_length, 0.0, 1.0) : 0.0;
    const auto &a = shape[segment], &b = shape[segment + 1];
    const PointLL p(a.lng() + t * (b.lng() - a.lng()), a.lat() + t * (b.lat() - a.lat()));

    double factor = 1;
    for (const auto* zone : zones) {
      if (contains(*zone, p)) {
        factor = std::max(factor, zone->factor.value_or(kEscapeFactor));
      }
    }
    if (factor == 1) {
      continue;
    }
    const double start = static_cast<double>(i) / samples, end = static_cast<double>(i + 1) / samples;
    if (!ranges.empty() && ranges.back().end == start && ranges.back().factor == factor) {
      ranges.back().end = end;
    } else {
      ranges.push_back({start, end, factor});
    }
  }
  return ranges;
}

} // namespace

namespace valhalla {
namespace loki {

void add_zones(GraphReader& reader,
               const sif::cost_ptr_t& costing,
               Options& options,
               uint64_t max_edges) {
  std::vector<PointLL> locations;
  for (const auto* list : {&options.locations(), &options.sources(), &options.targets()}) {
    for (const auto& location : *list) {
      locations.emplace_back(location.ll().lng(), location.ll().lat());
    }
  }
  const auto holds_location = [&locations](const std::vector<PointLL>& shape) {
    return std::any_of(locations.begin(), locations.end(), [&shape](const PointLL& p) {
      for (size_t i = 0; i + 1 < shape.size(); ++i) {
        if (distance_to_segment(p, shape[i], shape[i + 1]) <= kOnRoadMeters) {
          return true;
        }
      }
      return false;
    });
  };

  std::vector<zone_t> zones;
  zones.reserve(options.zones_size());
  for (const auto& pbf : options.zones()) {
    auto& zone = zones.emplace_back(make_zone(pbf));
    if (!zone.factor && std::any_of(locations.begin(), locations.end(),
                                    [&zone](const PointLL& p) { return contains(zone, p); })) {
      zone.factor = kInsideFactor;
    }
  }

  auto& co = *options.mutable_costings()->find(options.costing_type())->second.mutable_options();
  const auto close = [&co](const GraphId& id) {
    auto* edge = co.add_exclude_edges();
    edge->set_id(id);
    edge->set_percent_along(0);
  };

  const auto& tiles = TileHierarchy::levels().back().tiles;
  const auto bin_level = TileHierarchy::levels().back().level;
  std::unordered_set<uint64_t> seen;

  for (size_t z = 0; z < zones.size(); ++z) {
    for (const auto& [tile_id, bins] : tiles.Intersect(zones[z].bbox)) {
      const auto bin_tile = reader.GetGraphTile({static_cast<uint32_t>(tile_id), bin_level, 0});
      if (!bin_tile) {
        continue;
      }
      for (const auto bin : bins) {
        for (const auto& id : bin_tile->GetBin(bin)) {
          if (seen.count(id)) {
            continue;
          }
          auto tile = bin_tile;
          if (id.tile_base() != tile->id() && !reader.GetGraphTile(id, tile)) {
            continue;
          }
          const auto* edge = tile->directededge(id);
          auto shape = tile->edgeinfo(edge).shape();
          if (shape.size() < 2 || !touches(zones[z], shape)) {
            continue;
          }

          graph_tile_ptr opp_tile = tile;
          const DirectedEdge* opp_edge = nullptr;
          const auto opp_id = reader.GetOpposingEdgeId(id, opp_edge, opp_tile);
          // both directions are dealt with at once
          seen.insert(id);
          if (opp_id.is_valid()) {
            seen.insert(opp_id);
          }
          if (seen.size() > max_edges) {
            throw valhalla_exception_t{179, std::to_string(max_edges) + " edges"};
          }
          if (!costing->Allowed(edge, tile, id) &&
              (!opp_edge || !costing->Allowed(opp_edge, opp_tile, opp_id))) {
            continue;
          }

          // the zones before this one do not touch the edge, or it would have been seen
          bool closed = !zones[z].factor;
          std::vector<const zone_t*> touching{&zones[z]};
          for (size_t other = z + 1; other < zones.size(); ++other) {
            if (touches(zones[other], shape)) {
              closed |= !zones[other].factor;
              touching.push_back(&zones[other]);
            }
          }
          // a location on a road that enters the zone further on has to stay on that road
          closed = closed && !holds_location(shape);

          if (!edge->forward()) {
            std::reverse(shape.begin(), shape.end());
          }
          const auto ranges = closed ? std::vector<range_t>{} : measure(shape, touching);
          for (const auto& directed : {id, opp_id}) {
            if (!directed.is_valid()) {
              continue;
            }
            if (closed) {
              close(directed);
            }
            for (const auto& range : ranges) {
              auto* e = co.add_cost_factor_edges();
              e->set_id(directed);
              e->set_factor(range.factor);
              e->set_start(directed == id ? range.start : 1 - range.end);
              e->set_end(directed == id ? range.end : 1 - range.start);
            }
            // without its shortcut the edge itself is used, and that one knows about the zone
            if (closed || !ranges.empty()) {
              if (const auto shortcut = reader.GetShortcut(directed); shortcut.is_valid()) {
                close(shortcut);
              }
            }
          }
        }
      }
    }
  }
}

} // namespace loki
} // namespace valhalla
