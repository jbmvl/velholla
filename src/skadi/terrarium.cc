#include "terrarium.h"
#include "midgard/constants.h"
#include "skadi/sample.h"

#ifdef ENABLE_WEBP
#include <webp/decode.h>
#endif

#include <cmath>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>

namespace {

// How many zooms up to look for a tile the dataset does not have
constexpr uint32_t kMaxOverzoom = 4;
// Decoded tiles kept by each shard, 1 MB each for 512 pixels
constexpr size_t kTilesPerShard = 24;
// Limit of the web mercator square
constexpr double kMaxLatitude = 85.0511;

} // namespace

namespace valhalla {
namespace skadi {

terrarium_t::terrarium_t(const std::string& directory, uint32_t zoom)
    : directory_(directory), zoom_(zoom) {
#ifndef ENABLE_WEBP
  throw std::runtime_error("Terrarium elevation tiles need a build with ENABLE_WEBP");
#endif
  if (!std::filesystem::is_directory(directory_)) {
    throw std::runtime_error("No Terrarium elevation tiles in " + directory);
  }
  if (zoom_ > 20) {
    throw std::runtime_error("Terrarium elevation zoom must be at most 20");
  }
}

terrarium_t::tile_ptr terrarium_t::read(uint32_t z, int64_t x, int64_t y) const {
  const auto path =
      directory_ / std::to_string(z) / std::to_string(x) / (std::to_string(y) + ".webp");
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    if (std::filesystem::exists(path)) {
      throw std::runtime_error("Unreadable elevation tile " + path.string());
    }
    return nullptr;
  }
#ifdef ENABLE_WEBP
  const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
  int width = 0, height = 0;
  std::unique_ptr<uint8_t, decltype(&WebPFree)> rgb(WebPDecodeRGB(bytes.data(), bytes.size(), &width,
                                                                  &height),
                                                    WebPFree);
  if (!rgb || width != height) {
    throw std::runtime_error("Corrupt elevation tile " + path.string());
  }
  auto tile = std::make_shared<tile_t>();
  tile->size = width;
  tile->heights.resize(static_cast<size_t>(width) * height);
  const uint8_t* pixel = rgb.get();
  for (auto& h : tile->heights) {
    h = pixel[0] * 256.f + pixel[1] + pixel[2] / 256.f - 32768.f;
    pixel += 3;
  }
  return tile;
#else
  return nullptr;
#endif
}

terrarium_t::tile_ptr terrarium_t::tile(uint32_t z, int64_t x, int64_t y) {
  const int64_t n = int64_t(1) << z;
  if (y < 0 || y >= n) {
    return nullptr;
  }
  x = ((x % n) + n) % n;
  const uint64_t key = (uint64_t(z) << 50) | (uint64_t(x) << 25) | uint64_t(y);
  auto& shard = shards_[(x + 3 * y) % shards_.size()];

  std::promise<tile_ptr> promise;
  std::shared_future<tile_ptr> future;
  bool mine = false;
  {
    std::lock_guard<std::mutex> lock(shard.mutex);
    auto found = shard.tiles.find(key);
    if (found != shard.tiles.end()) {
      shard.recent.splice(shard.recent.begin(), shard.recent, found->second.second);
      future = found->second.first;
    } else {
      mine = true;
      future = promise.get_future().share();
      shard.recent.push_front(key);
      shard.tiles.emplace(key, std::make_pair(future, shard.recent.begin()));
      if (shard.recent.size() > kTilesPerShard) {
        shard.tiles.erase(shard.recent.back());
        shard.recent.pop_back();
      }
    }
  }
  if (mine) {
    // Decoded outside of the lock, the threads that want the same tile wait on the future
    try {
      promise.set_value(read(z, x, y));
    } catch (...) { promise.set_exception(std::current_exception()); }
  }
  return future.get();
}

double terrarium_t::get(double lng, double lat) {
  if (!(std::abs(lng) <= 180.0) || !(std::abs(lat) <= kMaxLatitude)) {
    return get_no_data_value();
  }
  const double s = std::sin(lat * midgard::kRadPerDegD);
  const double u = (lng + 180.0) / 360.0;
  const double v = 0.5 - std::log((1.0 + s) / (1.0 - s)) / (4.0 * midgard::kPiD);

  for (uint32_t cut = 0; cut <= kMaxOverzoom && cut <= zoom_; ++cut) {
    const uint32_t z = zoom_ - cut;
    const double n = static_cast<double>(int64_t(1) << z);
    const auto center = tile(z, std::floor(u * n), std::floor(v * n));
    if (!center) {
      continue;
    }

    // Pixel i has its center at i + 0.5
    const int64_t size = center->size;
    const double px = u * n * size - 0.5, py = v * n * size - 0.5;
    const int64_t x0 = std::floor(px), y0 = std::floor(py);
    const double fx = px - x0, fy = py - y0;

    std::array<std::optional<float>, 4> h;
    std::optional<float> known;
    for (int i = 0; i < 4; ++i) {
      const int64_t x = x0 + (i & 1), y = y0 + (i >> 1);
      const int64_t tx = std::floor(double(x) / size), ty = std::floor(double(y) / size);
      const auto t = tile(z, tx, ty);
      if (t && t->size == center->size) {
        h[i] = t->heights[(y - ty * size) * size + (x - tx * size)];
        known = known ? known : h[i];
      }
    }
    // A neighbor out of the dataset takes a known value, not a cliff
    const double a = h[0].value_or(*known), b = h[1].value_or(*known);
    const double c = h[2].value_or(*known), d = h[3].value_or(*known);
    const double top = a + (b - a) * fx, bottom = c + (d - c) * fx;
    return top + (bottom - top) * fy;
  }
  return get_no_data_value();
}

} // namespace skadi
} // namespace valhalla
