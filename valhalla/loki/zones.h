#ifndef VALHALLA_LOKI_ZONES_H_
#define VALHALLA_LOKI_ZONES_H_

#include <valhalla/baldr/graphreader.h>
#include <valhalla/proto/options.pb.h>
#include <valhalla/sif/dynamiccost.h>

#include <cstdint>

namespace valhalla {
namespace loki {

/**
 * Turns the zones of the request into excluded edges and cost factors on parts of edges, both added
 * to the options of the requested costing.
 *
 * A zone without a factor is closed. One that holds a location of the request cannot be: it is made
 * very expensive instead, so that the route leaves or reaches the location the shortest way.
 *
 * @param reader     GraphReader instance
 * @param costing    the costing of the request, edges it could never use are left out
 * @param options    the request options
 * @param max_edges  the max number of edges the config allows to look at
 */
void add_zones(baldr::GraphReader& reader,
               const sif::cost_ptr_t& costing,
               valhalla::Options& options,
               uint64_t max_edges);

} // namespace loki
} // namespace valhalla

#endif // VALHALLA_LOKI_ZONES_H_
