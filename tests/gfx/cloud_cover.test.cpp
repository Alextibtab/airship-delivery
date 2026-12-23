#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.gfx;

using namespace airship::gfx;

namespace {

constexpr std::size_t side = cloud_cover_size;
constexpr auto cells = static_cast<float>(cloud_cover_cells);

// The share of the map's pixels whose number is over what a sky that is
// `cover` cloud lets through.
float share_covered(const std::vector<std::uint8_t> &map, float cover) {
  const float over = 255.0F * (1.0F - cover);
  const auto clouded = std::ranges::count_if(
      map, [&](std::uint8_t rank) { return static_cast<float>(rank) > over; });
  return static_cast<float>(clouded) / static_cast<float>(map.size());
}

} // namespace

TEST_CASE("The map of clouds covers the share of sky it is asked for", "[gfx][cloud_cover]") {
  const std::vector<std::uint8_t> map = make_cloud_cover();
  REQUIRE(map.size() == side * side);
  // The numbers are ranks, so as many pixels are over a number as the
  // number says, to within one step of a byte.
  for (const float cover : {0.1F, 0.25F, 0.5F, 0.8F}) {
    CAPTURE(cover);
    CHECK(share_covered(map, cover) == Catch::Approx(cover).margin(0.006));
  }
  CHECK(share_covered(map, 0.0F) == 0.0F);
  CHECK(share_covered(map, 1.0F) > 0.99F);
  // The same every time.
  CHECK(make_cloud_cover() == map);
}

TEST_CASE("The pattern of clouds repeats, with no seam", "[gfx][cloud_cover]") {
  for (const glm::vec2 cell :
       {glm::vec2{0.3F, 0.7F}, glm::vec2{17.2F, 40.9F}, glm::vec2{63.6F, 3.1F}}) {
    CAPTURE(cell.x, cell.y);
    CHECK(cloud_pattern_at(cell + glm::vec2{cells, 0.0F}) ==
          Catch::Approx(cloud_pattern_at(cell)).margin(1e-4));
    CHECK(cloud_pattern_at(cell + glm::vec2{0.0F, -cells}) ==
          Catch::Approx(cloud_pattern_at(cell)).margin(1e-4));
  }
  // Across the map's edge the pattern changes no faster than inside it: the
  // biggest step between places a fiftieth of a cell apart, along a line
  // that crosses the edge and along one that does not.
  const auto biggest_step = [](float from) {
    float biggest = 0.0F;
    for (int step = 0; step < 200; ++step) {
      const float along = from + 0.02F * static_cast<float>(step);
      biggest = std::max(biggest, std::abs(cloud_pattern_at({along + 0.02F, 21.3F}) -
                                           cloud_pattern_at({along, 21.3F})));
    }
    return biggest;
  };
  CHECK(biggest_step(cells - 2.0F) < 1.5F * biggest_step(30.0F));
}

TEST_CASE("The clouds of the map are lumps with clear sky between, of more than one size",
          "[gfx][cloud_cover]") {
  const std::vector<std::uint8_t> map = make_cloud_cover();
  // At a quarter cover: count the separate clouds (pixels over the number
  // that touch, the map's edges joined), and how big each is.
  constexpr std::uint8_t over = 191;
  std::vector<int> cloud_of(map.size(), -1);
  std::vector<std::size_t> sizes;
  std::vector<std::size_t> waiting;
  for (std::size_t start = 0; start < map.size(); ++start) {
    if (map[start] <= over || cloud_of[start] >= 0) {
      continue;
    }
    const auto cloud = static_cast<int>(sizes.size());
    sizes.push_back(0);
    cloud_of[start] = cloud;
    waiting.push_back(start);
    while (!waiting.empty()) {
      const std::size_t pixel = waiting.back();
      waiting.pop_back();
      ++sizes.back();
      const std::size_t across = pixel % side;
      const std::size_t down = pixel / side;
      for (const std::size_t next :
           {down * side + (across + 1) % side, down * side + (across + side - 1) % side,
            ((down + 1) % side) * side + across, ((down + side - 1) % side) * side + across}) {
        if (map[next] > over && cloud_of[next] < 0) {
          cloud_of[next] = cloud;
          waiting.push_back(next);
        }
      }
    }
  }
  // Hundreds of clouds, not one sheet and not dust.
  INFO("clouds: " << sizes.size());
  CHECK(sizes.size() > 150);
  CHECK(sizes.size() < 2500);
  // Of very different sizes: the largest many times the middle one.
  std::ranges::sort(sizes);
  INFO("largest " << sizes.back() << ", middle " << sizes[sizes.size() / 2]);
  CHECK(sizes.back() > 20 * sizes[sizes.size() / 2]);
  // Gathered into patches: of the map's 64 squares of 8 by 8 cells, some
  // are nearly clear and some are more than half cloud.
  std::array<std::size_t, 64> in_square{};
  for (std::size_t pixel = 0; pixel < map.size(); ++pixel) {
    if (map[pixel] > over) {
      ++in_square.at((pixel / side / (side / 8)) * 8 + (pixel % side) / (side / 8));
    }
  }
  const auto [fewest, most] = std::ranges::minmax(in_square);
  INFO("fewest " << fewest << ", most " << most);
  CHECK(fewest < side * side / 64 / 25);
  CHECK(most > side * side / 64 / 2);
}
