#include "mjolnir/ferry_terminals.h"
#include "baldr/graphconstants.h"
#include "midgard/constants.h"
#include "midgard/logging.h"
#include "midgard/sequence.h"
#include "mjolnir/osmway.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <vector>

using namespace valhalla::baldr;
using namespace valhalla::midgard;

namespace {

constexpr double kCellSize = 0.01; // degrees
constexpr float kWalkSpeed = 4.0f; // kph
constexpr size_t kNone = std::numeric_limits<size_t>::max();

// The end of one or more ferry ways
struct Terminal {
  size_t way_node; // one of its occurrences
  uint64_t osmid;
  uint64_t way_id;
  PointLL ll;
  bool connected = false;
  size_t nearest = kNone;
  float distance = std::numeric_limits<float>::max();
};

int64_t cell(int64_t x, int64_t y) {
  return y * 100000 + x;
}
int64_t cell_index(double degrees) {
  return static_cast<int64_t>(std::floor(degrees / kCellSize));
}

} // namespace

namespace valhalla {
namespace mjolnir {

size_t LinkFerryTerminals(const std::string& ways_file,
                          const std::string& way_nodes_file,
                          const float max_distance,
                          OSMData& osmdata) {
  sequence<OSMWay> ways(ways_file, false);
  sequence<OSMWayNode> way_nodes(way_nodes_file, false);

  // The ends of the ferries, from the first node of each way to that of the next
  std::vector<Terminal> terminals;
  std::unordered_map<uint64_t, size_t> by_id;
  const size_t count = way_nodes.size();
  for (size_t i = 0; i < count;) {
    const OSMWay way = *ways[(*way_nodes[i]).way_index];
    if (way.ferry() && !way.area()) {
      for (const size_t end : {i, i + way.node_count() - 1}) {
        const OSMNode node = (*way_nodes[end]).node;
        if (node.latlng().IsValid() && by_id.emplace(node.osmid_, terminals.size()).second) {
          terminals.push_back({end, node.osmid_, way.way_id(), node.latlng()});
        }
      }
    }
    i += way.node_count();
  }

  // Which terminals to look at from anywhere in a cell
  std::unordered_map<int64_t, std::vector<size_t>> grid;
  for (size_t t = 0; t < terminals.size(); ++t) {
    const auto& ll = terminals[t].ll;
    const double dy = max_distance / kMetersPerDegreeLat;
    const double dx = dy / std::max(0.01, std::cos(ll.lat() * kRadPerDegD));
    for (auto y = cell_index(ll.lat() - dy); y <= cell_index(ll.lat() + dy); ++y) {
      for (auto x = cell_index(ll.lng() - dx); x <= cell_index(ll.lng() + dx); ++x) {
        grid[cell(x, y)].push_back(t);
      }
    }
  }

  // The nearest node a pedestrian can reach, unless there is one at the terminal already
  for (size_t i = 0; i < count && !terminals.empty();) {
    const OSMWay way = *ways[(*way_nodes[i]).way_index];
    const bool walkable = !way.ferry() && !way.rail() && !way.area() && way.pedestrian_forward() &&
                          way.pedestrian_backward();
    for (const size_t end = i + way.node_count(); i < end; ++i) {
      auto element = way_nodes[i];
      OSMWayNode way_node = *element;
      const auto ll = way_node.node.latlng();
      if (!ll.IsValid()) {
        continue;
      }
      const auto found = grid.find(cell(cell_index(ll.lng()), cell_index(ll.lat())));
      if (found == grid.cend()) {
        continue;
      }
      for (const auto t : found->second) {
        auto& terminal = terminals[t];
        if (terminal.osmid == way_node.node.osmid_) {
          terminal.connected = terminal.connected || walkable;
          // every occurrence of a node has to agree on its access
          way_node.node.set_access(way_node.node.access() | kBicycleAccess | kPedestrianAccess);
          element = way_node;
        } else if (walkable && !terminal.connected) {
          const float distance = terminal.ll.Distance(ll);
          if (distance <= max_distance && distance < terminal.distance) {
            terminal.distance = distance;
            terminal.nearest = i;
          }
        }
      }
    }
  }

  size_t linked = 0, unreachable = 0;
  for (const auto& terminal : terminals) {
    if (terminal.connected) {
      continue;
    }
    if (terminal.nearest == kNone) {
      ++unreachable;
      continue;
    }
    // the footway splits the way it starts from
    auto element = way_nodes[terminal.nearest];
    OSMWayNode street = *element;
    if (!street.node.intersection_) {
      street.node.set_intersection(true);
      element = street;
      ++osmdata.node_count;
      ++osmdata.edge_count;
    }

    // it takes the id of the ferry way, for want of its own
    OSMWay footway(terminal.way_id);
    footway.set_node_count(2);
    footway.set_road_class(RoadClass::kServiceOther);
    footway.set_use(Use::kFootway);
    footway.set_surface(Surface::kPavedSmooth);
    footway.set_speed(kWalkSpeed);
    footway.set_pedestrian_forward(true);
    footway.set_pedestrian_backward(true);

    const auto way_index = static_cast<uint32_t>(ways.size());
    OSMWayNode from{street.node, way_index, 0};
    OSMWayNode to{(*way_nodes[terminal.way_node]).node, way_index, 1};
    from.node.flat_loop_ = to.node.flat_loop_ = false;
    way_nodes.push_back(from);
    way_nodes.push_back(to);
    ways.push_back(footway);
    ++osmdata.osm_way_count;
    osmdata.osm_way_node_count += 2;
    ++osmdata.edge_count;
    ++linked;
  }
  LOG_INFO("Linked " + std::to_string(linked) + " of " + std::to_string(terminals.size()) +
           " ferry terminals to the nearest way, " + std::to_string(unreachable) +
           " are too far from any");
  return linked;
}

} // namespace mjolnir
} // namespace valhalla
