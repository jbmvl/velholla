#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <future>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace valhalla {
namespace skadi {

/**
 * Elevation read from a directory of Terrarium encoded WebP tiles, laid out as {z}/{x}/{y}.webp.
 *
 * A tile that is not in the directory is one the dataset does not have at this zoom: its ancestors
 * are read instead. A tile that is there but does not decode is an error, never a hole.
 */
class terrarium_t {
public:
  /**
   * @param directory  root of the tiles
   * @param zoom       zoom to read
   */
  terrarium_t(const std::string& directory, uint32_t zoom);

  /**
   * Bilinear elevation in meters, the no data value if no tile covers the place.
   */
  double get(double lng, double lat);

private:
  struct tile_t {
    uint32_t size;
    std::vector<float> heights;
  };
  using tile_ptr = std::shared_ptr<const tile_t>;

  // Threads mostly work on different places: tiles are spread over several independent LRU caches
  struct shard_t {
    std::mutex mutex;
    std::list<uint64_t> recent;
    std::unordered_map<uint64_t,
                       std::pair<std::shared_future<tile_ptr>, std::list<uint64_t>::iterator>>
        tiles;
  };

  tile_ptr tile(uint32_t z, int64_t x, int64_t y);
  tile_ptr read(uint32_t z, int64_t x, int64_t y) const;

  std::filesystem::path directory_;
  uint32_t zoom_;
  std::array<shard_t, 16> shards_;
};

} // namespace skadi
} // namespace valhalla
