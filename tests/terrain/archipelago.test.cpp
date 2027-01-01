#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.terrain;

using namespace airship::terrain;
using Catch::Approx;

namespace {

// How far from its middle an island's square reaches, whichever way it is
// turned.
float reach(const PlacedIsland &island) {
  return 0.5F * std::numbers::sqrt2_v<float> * island.settings.size;
}

} // namespace

TEST_CASE("The same settings scatter the same islands and another seed others",
          "[terrain][archipelago]") {
  const auto same = [](const PlacedIsland &a, const PlacedIsland &b) {
    return a.at == b.at && a.turned == b.turned && a.settings.seed == b.settings.seed &&
           a.settings.size == b.settings.size;
  };
  const std::vector<PlacedIsland> first = scatter_islands({.seed = 3});
  const std::vector<PlacedIsland> again = scatter_islands({.seed = 3});
  const std::vector<PlacedIsland> other = scatter_islands({.seed = 4});
  REQUIRE(first.size() == 7);
  CHECK(std::ranges::equal(first, again, same));
  CHECK_FALSE(std::ranges::equal(first, other, same));
  // No two of one scattering are the same island.
  std::set<std::uint32_t> seeds;
  for (const PlacedIsland &island : first) {
    seeds.insert(island.settings.seed);
  }
  CHECK(seeds.size() == first.size());
}

TEST_CASE("Scattered islands stand inside their sea and clear of each other",
          "[terrain][archipelago]") {
  for (const std::uint32_t seed : {1U, 2U, 3U, 4U, 5U}) {
    CAPTURE(seed);
    const ArchipelagoSettings settings{.seed = seed, .middle = {500.0F, -1900.0F}};
    const std::vector<PlacedIsland> islands = scatter_islands(settings);
    CHECK(islands.size() >= 4);
    for (std::size_t one = 0; one < islands.size(); ++one) {
      const PlacedIsland &island = islands[one];
      const glm::vec2 from_middle = glm::abs(island.at - settings.middle);
      CHECK(std::max(from_middle.x, from_middle.y) + reach(island) <= 0.5F * settings.size);
      CHECK(island.settings.size >= settings.smallest - settings.spacing);
      CHECK(island.settings.size <= settings.largest + settings.spacing);
      for (std::size_t other = one + 1; other < islands.size(); ++other) {
        CHECK(glm::distance(island.at, islands[other].at) > reach(island) + reach(islands[other]));
      }
    }
  }
}

TEST_CASE("An island's points are as far apart whatever its size, and a small island is a low one",
          "[terrain][archipelago]") {
  const ArchipelagoSettings settings{.seed = 2};
  for (const PlacedIsland &island : scatter_islands(settings)) {
    CAPTURE(island.settings.size);
    REQUIRE(island.settings.side >= 2);
    CHECK(island.settings.size / static_cast<float>(island.settings.side - 1) ==
          Approx(settings.spacing));
    const float scale = island.settings.size / settings.island.size;
    CHECK(island.settings.peak == Approx(scale * settings.island.peak));
    CHECK(island.settings.ridge == Approx(scale * settings.island.ridge));
    // What is a share of the square is left alone.
    CHECK(island.settings.lump == settings.island.lump);
    // And it is one make_island takes.
    CHECK_NOTHROW(island_outline(island.settings));
  }
}

TEST_CASE("Scattered islands keep clear of the ones already there", "[terrain][archipelago]") {
  const PlacedIsland home{.settings = {.size = 2400.0F}, .at = {0.0F, 0.0F}};
  const ArchipelagoSettings settings{.seed = 1, .size = 9000.0F};
  const std::vector<PlacedIsland> islands = scatter_islands(settings, std::span{&home, 1});
  REQUIRE_FALSE(islands.empty());
  for (const PlacedIsland &island : islands) {
    CHECK(glm::distance(island.at, home.at) > reach(island) + reach(home));
  }
}

TEST_CASE("A sea too small for the islands asked for gives fewer, and none is no error",
          "[terrain][archipelago]") {
  // Room for one island of this size and no more.
  const ArchipelagoSettings crowded{
      .size = 3000.0F, .count = 12, .smallest = 1800.0F, .largest = 1900.0F};
  CHECK(scatter_islands(crowded).size() == 1);
  CHECK(scatter_islands({.count = 0}).empty());
  CHECK(scatter_islands({.count = -3}).empty());
}

TEST_CASE("Islands cannot be scattered with numbers that make none", "[terrain][archipelago]") {
  const float not_a_number = std::numeric_limits<float>::quiet_NaN();
  CHECK_THROWS_AS(scatter_islands({.size = 0.0F}), std::invalid_argument);
  CHECK_THROWS_AS(scatter_islands({.size = not_a_number}), std::invalid_argument);
  CHECK_THROWS_AS(scatter_islands({.spacing = 0.0F}), std::invalid_argument);
  CHECK_THROWS_AS(scatter_islands({.smallest = -1.0F}), std::invalid_argument);
  CHECK_THROWS_AS(scatter_islands({.smallest = 900.0F, .largest = 800.0F}), std::invalid_argument);
  CHECK_THROWS_AS(scatter_islands({.size = 1000.0F, .largest = 2000.0F}), std::invalid_argument);
  CHECK_THROWS_AS(scatter_islands({.apart = not_a_number}), std::invalid_argument);
}

TEST_CASE("A placed island's height is asked by where it stands and how it is turned",
          "[terrain][archipelago]") {
  // Three points a side, 10 m apart, flat but for a hill on the middle of
  // its east edge.
  HeightField made{.side = 3, .spacing = 10.0F, .heights = std::vector<float>(9, -5.0F)};
  made.heights[1 * 3 + 2] = 40.0F;
  const glm::vec2 stands{1000.0F, -2000.0F};
  // Not turned: the hill is 10 m east of where the island stands.
  const PlacedIsland straight{.at = stands};
  CHECK(height_at(straight, made, stands + glm::vec2{10.0F, 0.0F}) == Approx(40.0F));
  CHECK(height_at(straight, made, stands) == Approx(-5.0F));
  // Turned a quarter turn to the left, its east edge is to the north, which
  // is less south.
  const PlacedIsland turned{.at = stands, .turned = glm::half_pi<float>()};
  CHECK(height_at(turned, made, stands + glm::vec2{0.0F, -10.0F}) == Approx(40.0F).margin(1e-3));
  CHECK(height_at(turned, made, stands + glm::vec2{10.0F, 0.0F}) == Approx(-5.0F).margin(1e-3));
  // Far off its square it is the edge's height: sea floor.
  CHECK(height_at(straight, made, stands + glm::vec2{0.0F, 5000.0F}) == Approx(-5.0F));
}
