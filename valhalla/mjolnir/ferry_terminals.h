#ifndef VALHALLA_MJOLNIR_FERRY_TERMINALS_H_
#define VALHALLA_MJOLNIR_FERRY_TERMINALS_H_

#include <valhalla/mjolnir/osmdata.h>

#include <string>

namespace valhalla {
namespace mjolnir {

/**
 * Many ferry ways stop at a terminal node that no street reaches, so that nothing can board them.
 * Links each of those ends to the nearest walkable way with a straight footway, and opens the ends of
 * all ferries to bicycles and pedestrians: whether the boat takes them is up to the ferry way.
 * To call once the way nodes have their coordinates and are sorted by way.
 *
 * @param ways_file       ways, the new footways are appended
 * @param way_nodes_file  way nodes, those of the new footways are appended
 * @param max_distance    meters, ends further away from any way are left alone
 * @param osmdata         its counts are updated
 * @return the number of ends that were linked
 */
size_t LinkFerryTerminals(const std::string& ways_file,
                          const std::string& way_nodes_file,
                          float max_distance,
                          OSMData& osmdata);

} // namespace mjolnir
} // namespace valhalla

#endif // VALHALLA_MJOLNIR_FERRY_TERMINALS_H_
