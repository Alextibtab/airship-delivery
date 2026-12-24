#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.terrain;

using namespace airship::terrain;
using Catch::Approx;

namespace {

// A small island, quick to make: the same square of sea as the settings
// begin with, with fewer points in it.
IslandSettings small(std::uint32_t seed = 1) {
  return {.seed = seed, .side = 129};
}

// An island with nothing but its outline and the curve of its height: no
// ridges, no steeper sides, no rounding.
IslandSettings plain(std::uint32_t seed = 1) {
  IslandSettings settings = small(seed);
  settings.soften = 0.0F;
  settings.lopsided = 0.0F;
  settings.relief = 0.0F;
  return settings;
}

float share_of_land(const HeightField &island) {
  const auto land = std::ranges::count_if(island.heights, [](float height) { return height > 0; });
  return static_cast<float>(land) / static_cast<float>(island.heights.size());
}

} // namespace

TEST_CASE("A height field gives the height at any place", "[terrain][height_field]") {
  // Three points a side, 10 m apart: 20 m across, centred on the origin.
  const HeightField field{.side = 3,
                          .spacing = 10.0F,
                          .heights = {0.0F, 1.0F, 2.0F, 10.0F, 11.0F, 12.0F, 20.0F, 21.0F, 22.0F}};
  CHECK(field.size() == 20.0F);
  CHECK(field.at(2, 1) == 12.0F);
  CHECK(field.place_of(0, 0) == glm::vec2{-10.0F, -10.0F});
  CHECK(field.place_of(1, 1) == glm::vec2{0.0F, 0.0F});
  CHECK(field.place_of(2, 0) == glm::vec2{10.0F, -10.0F});
  // At a point it is that point's height, the last ones included.
  for (std::uint32_t south = 0; south < 3; ++south) {
    for (std::uint32_t east = 0; east < 3; ++east) {
      CHECK(field.height_at(field.place_of(east, south)) == Approx(field.at(east, south)));
    }
  }
  // Between points it is blended: east counts 1 a point here, south 10.
  CHECK(field.height_at({-5.0F, -10.0F}) == Approx(0.5F));
  CHECK(field.height_at({0.0F, 5.0F}) == Approx(16.0F));
  CHECK(field.height_at({2.5F, -7.5F}) == Approx(1.25F + 2.5F));
  // Off the grid it is the height of the nearest place on the edge.
  CHECK(field.height_at({500.0F, 0.0F}) == Approx(12.0F));
  CHECK(field.height_at({-500.0F, -500.0F}) == Approx(0.0F));
  CHECK(field.height_at({5.0F, 900.0F}) == Approx(21.5F));
}

TEST_CASE("A height field too small to blend from is refused", "[terrain][height_field]") {
  const HeightField empty{};
  CHECK(empty.size() == 0.0F);
  CHECK_THROWS_AS(empty.height_at({0.0F, 0.0F}), std::invalid_argument);
  // One point has no neighbours to blend with.
  const HeightField one{.side = 1, .spacing = 10.0F, .heights = {5.0F}};
  CHECK(one.size() == 0.0F);
  CHECK_THROWS_AS(one.height_at({0.0F, 0.0F}), std::invalid_argument);
  // Two points a side need four heights.
  const HeightField short_of_one{.side = 2, .spacing = 10.0F, .heights = {1.0F, 2.0F, 3.0F}};
  CHECK_THROWS_AS(short_of_one.height_at({0.0F, 0.0F}), std::invalid_argument);
  // Points no way apart, or a spacing that is not a number, give no place
  // a height.
  HeightField flat{.side = 2, .spacing = 0.0F, .heights = {1.0F, 2.0F, 3.0F, 4.0F}};
  CHECK_THROWS_AS(flat.height_at({0.0F, 0.0F}), std::invalid_argument);
  flat.spacing = std::nanf("");
  CHECK_THROWS_AS(flat.height_at({0.0F, 0.0F}), std::invalid_argument);
  flat.spacing = std::numeric_limits<float>::infinity();
  CHECK_THROWS_AS(flat.height_at({0.0F, 0.0F}), std::invalid_argument);
  // Three points at the largest spacing a float holds are wider than any
  // number.
  const HeightField vast{.side = 3,
                         .spacing = std::numeric_limits<float>::max(),
                         .heights = std::vector<float>(9, 1.0F)};
  CHECK_THROWS_AS(vast.height_at({0.0F, 0.0F}), std::invalid_argument);
}

TEST_CASE("A place far off a height field has its edge's height, and one that is no place is "
          "refused",
          "[terrain][height_field]") {
  // Heights 1 and 2 along the north edge, 3 and 4 along the south.
  const HeightField field{.side = 2, .spacing = 10.0F, .heights = {1.0F, 2.0F, 3.0F, 4.0F}};
  const float endless = std::numeric_limits<float>::infinity();
  CHECK(field.height_at({endless, endless}) == 4.0F);
  CHECK(field.height_at({-endless, -endless}) == 1.0F);
  CHECK(field.height_at({1e30F, -1e30F}) == 2.0F);
  CHECK_THROWS_AS(field.height_at({std::nanf(""), 0.0F}), std::invalid_argument);
  CHECK_THROWS_AS(field.height_at({0.0F, std::nanf("")}), std::invalid_argument);
}

TEST_CASE("Distances to a straight coast are exact, wherever between points it lies",
          "[terrain][island]") {
  // Land east of a line 10.3 points along; points 2 m apart.
  constexpr std::uint32_t side = 40;
  std::vector<float> outline(std::size_t{side} * side);
  for (std::uint32_t south = 0; south < side; ++south) {
    for (std::uint32_t east = 0; east < side; ++east) {
      outline[std::size_t{south} * side + east] = static_cast<float>(east) - 10.3F;
    }
  }
  const std::vector<float> distances = coast_distances(outline, side, 2.0F);
  for (std::uint32_t south = 0; south < side; ++south) {
    for (std::uint32_t east = 0; east < side; ++east) {
      CAPTURE(east, south);
      CHECK(distances[std::size_t{south} * side + east] ==
            Approx(2.0F * (static_cast<float>(east) - 10.3F)).margin(1e-3));
    }
  }
}

TEST_CASE("Distances to a round coast are right to within part of a spacing", "[terrain][island]") {
  // A round island 30.4 points across its radius, off the grid's middle.
  constexpr std::uint32_t side = 101;
  constexpr float spacing = 3.0F;
  constexpr float radius = 30.4F;
  constexpr glm::vec2 middle{47.3F, 52.6F};
  std::vector<float> outline(std::size_t{side} * side);
  for (std::uint32_t south = 0; south < side; ++south) {
    for (std::uint32_t east = 0; east < side; ++east) {
      outline[std::size_t{south} * side + east] =
          radius -
          glm::distance(glm::vec2{static_cast<float>(east), static_cast<float>(south)}, middle);
    }
  }
  const std::vector<float> distances = coast_distances(outline, side, spacing);
  float worst = 0.0F;
  float worst_by_the_coast = 0.0F;
  double total = 0.0;
  for (std::size_t point = 0; point < outline.size(); ++point) {
    // Land is counted from the coast inwards and sea outwards.
    CHECK((distances[point] > 0.0F) == (outline[point] > 0.0F));
    const float off = std::abs(distances[point] - spacing * outline[point]);
    worst = std::max(worst, off);
    if (std::abs(outline[point]) < 3.0F) {
      worst_by_the_coast = std::max(worst_by_the_coast, off);
    }
    total += static_cast<double>(off);
  }
  CAPTURE(worst, worst_by_the_coast, total / static_cast<double>(outline.size()));
  // The coast is drawn as straight pieces a point long, which a circle
  // this size bulges out from by very little: beside it the distances are
  // as good as exact.
  CHECK(worst_by_the_coast < 0.04F * spacing);
  // Far from it a few points hear of a piece that is not quite their
  // nearest, and are out by a part of a spacing in dozens of them.
  CHECK(worst < 0.25F * spacing);
  CHECK(total / static_cast<double>(outline.size()) < 0.01 * static_cast<double>(spacing));
}

TEST_CASE("Where two corners of land meet across a square, its middle says whether they join",
          "[terrain][island]") {
  // Four points: land at the top left and the bottom right, sea at the
  // other two. With the land strong, the square's middle is land, the two
  // corners are one piece of it, and the coast cuts the sea corners off.
  const std::vector<float> joined{3.0F, -1.0F, -1.0F, 3.0F};
  std::vector<float> distances = coast_distances(joined, 2, 1.0F);
  // The coast crosses a quarter of the way from each sea corner. From a
  // land corner the nearest of it is the end of a piece, three quarters
  // off; from a sea corner it is the middle of the piece round it.
  CHECK(distances[0] == Approx(0.75F));
  CHECK(distances[3] == Approx(0.75F));
  CHECK(distances[1] == Approx(-0.25F * std::numbers::sqrt2_v<float> / 2.0F));
  CHECK(distances[2] == Approx(-0.25F * std::numbers::sqrt2_v<float> / 2.0F));
  // With the land weak the middle is sea, the corners are two islets, and
  // the coast cuts those off.
  const std::vector<float> apart{1.0F, -3.0F, -3.0F, 1.0F};
  distances = coast_distances(apart, 2, 1.0F);
  CHECK(distances[0] == Approx(0.25F * std::numbers::sqrt2_v<float> / 2.0F));
  CHECK(distances[3] == Approx(0.25F * std::numbers::sqrt2_v<float> / 2.0F));
  CHECK(distances[1] == Approx(-0.75F));
  CHECK(distances[2] == Approx(-0.75F));
}

TEST_CASE("A point the coast only touches is no way from it", "[terrain][island]") {
  // The outline is nothing at the first point and sea at the other three, so
  // no line between two points goes from land to sea.
  const std::vector<float> touched{0.0F, -1.0F, -1.0F, -1.0F};
  const std::vector<float> distances = coast_distances(touched, 2, 10.0F);
  CHECK(distances[0] == 0.0F);
  CHECK(distances[1] == Approx(-10.0F));
  CHECK(distances[2] == Approx(-10.0F));
  CHECK(distances[3] == Approx(-10.0F * std::numbers::sqrt2_v<float>));
}

TEST_CASE("With no coast every point is as far from one as the grid is wide", "[terrain][island]") {
  const std::vector<float> sea(25, -1.0F);
  for (const float distance : coast_distances(sea, 5, 10.0F)) {
    CHECK(distance == -40.0F);
  }
  const std::vector<float> land(25, 1.0F);
  for (const float distance : coast_distances(land, 5, 10.0F)) {
    CHECK(distance == 40.0F);
  }
  CHECK_THROWS_AS(coast_distances(sea, 6, 10.0F), std::invalid_argument);
  CHECK_THROWS_AS(coast_distances(sea, 1, 10.0F), std::invalid_argument);
}

TEST_CASE("Height is nothing at the coast, rises inland and falls out to sea",
          "[terrain][island]") {
  const IslandSettings settings{};
  CHECK(height_from_coast(0.0F, settings) == 0.0F);
  // The least step from the coast is already above it, or below.
  CHECK(height_from_coast(1e-4F, settings) > 0.0F);
  CHECK(height_from_coast(-1e-4F, settings) < 0.0F);
  float before = 0.0F;
  for (int step = 1; step < 600; ++step) {
    const float inland = 5.0F * static_cast<float>(step);
    const float height = height_from_coast(inland, settings);
    // Ever higher, until it is as near the peak as a number can hold.
    CHECK(height >= before);
    if (inland < 1000.0F) {
      CHECK(height > before);
    }
    CHECK(height_from_coast(-inland, settings) < 0.0F);
    CHECK(height_from_coast(-inland, settings) <= height_from_coast(5.0F - inland, settings));
    before = height;
  }
  // Two thirds of the way (1 - 1/e of it) at the distances the settings
  // name, and all the way far beyond them.
  constexpr float two_thirds = 0.63212F;
  CHECK(height_from_coast(settings.rise, settings) == Approx(two_thirds * settings.peak));
  CHECK(height_from_coast(-settings.drop, settings) == Approx(-two_thirds * settings.floor));
  CHECK(height_from_coast(50'000.0F, settings) == Approx(settings.peak));
  CHECK(height_from_coast(-50'000.0F, settings) == Approx(-settings.floor));
  // A flatter shore is lower close to the coast, on both sides of it.
  IslandSettings steep = settings;
  steep.beach = 1.0F;
  CHECK(height_from_coast(20.0F, settings) < 0.5F * height_from_coast(20.0F, steep));
  CHECK(height_from_coast(-20.0F, settings) > 0.5F * height_from_coast(-20.0F, steep));
}

TEST_CASE("The same settings give the same island and another seed another", "[terrain][island]") {
  const HeightField first = make_island(small(7));
  const HeightField again = make_island(small(7));
  CHECK(first.side == 129);
  CHECK(first.size() == Approx(2400.0F));
  REQUIRE(first.heights.size() == std::size_t{129} * 129);
  CHECK(first.heights == again.heights);
  const HeightField other = make_island(small(8));
  const auto differing =
      std::ranges::count_if(std::views::zip(first.heights, other.heights), [](const auto &pair) {
        return std::get<0>(pair) != std::get<1>(pair);
      });
  CHECK(differing > 129 * 129 * 9 / 10);
}

TEST_CASE("An island is land in the middle of its square with sea all round", "[terrain][island]") {
  // However ragged: all noise, and as much land as can be asked for.
  for (const float ragged : {0.0F, 0.72F, 1.0F}) {
    for (std::uint32_t seed = 1; seed <= 6; ++seed) {
      IslandSettings settings = small(seed);
      settings.ragged = ragged;
      settings.land = 1.0F;
      const HeightField island = make_island(settings);
      CAPTURE(ragged, seed);
      float highest_edge = -1e9F;
      for (std::uint32_t along = 0; along < island.side; ++along) {
        highest_edge = std::max({highest_edge, island.at(along, 0), island.at(along, 128),
                                 island.at(0, along), island.at(128, along)});
      }
      // Not only sea, but sea with some depth to it.
      CHECK(highest_edge < -5.0F);
      CHECK(share_of_land(island) > 0.1F);
    }
  }
}

TEST_CASE("About a third of the square is land, and more when more is asked for",
          "[terrain][island]") {
  for (std::uint32_t seed = 1; seed <= 8; ++seed) {
    CAPTURE(seed);
    const float land = share_of_land(make_island(small(seed)));
    CHECK(land > 0.18F);
    CHECK(land < 0.42F);
    IslandSettings less = small(seed);
    less.land = 0.3F;
    IslandSettings more = small(seed);
    more.land = 0.7F;
    CHECK(share_of_land(make_island(less)) < land - 0.03F);
    CHECK(share_of_land(make_island(more)) > land + 0.03F);
  }
}

TEST_CASE("With no noise in its outline an island is the same rounded square for every seed",
          "[terrain][island]") {
  IslandSettings settings = small(1);
  settings.ragged = 0.0F;
  const std::vector<float> first = island_outline(settings);
  settings.seed = 2;
  CHECK(island_outline(settings) == first);
  // And the same in each of its four quarters.
  const auto at = [&](std::uint32_t east, std::uint32_t south) {
    return first[std::size_t{south} * 129 + east];
  };
  for (std::uint32_t south = 0; south < 129; south += 7) {
    for (std::uint32_t east = 0; east < 129; east += 7) {
      CHECK(at(east, south) == Approx(at(128 - east, south)).margin(1e-5));
      CHECK(at(east, south) == Approx(at(south, east)).margin(1e-5));
    }
  }
  CHECK(at(64, 64) > 0.0F);
}

TEST_CASE("Every point is land or sea as the outline says, whatever is done to the heights",
          "[terrain][island]") {
  for (std::uint32_t seed = 1; seed <= 4; ++seed) {
    IslandSettings settings = small(seed);
    settings.relief = 0.95F;
    settings.lopsided = 1.5F;
    settings.soften = 300.0F;
    const std::vector<float> outline = island_outline(settings);
    const HeightField island = make_island(settings);
    // No land is put under the sea, and no sea floor above it.
    int wrong = 0;
    for (std::size_t point = 0; point < outline.size(); ++point) {
      const float height = island.heights[point];
      wrong += (outline[point] > 0.0F ? height < 0.0F : height > 0.0F) ? 1 : 0;
    }
    CAPTURE(seed);
    CHECK(wrong == 0);
    // Nor is the land sunk to nothing: all but a point or two right on the
    // coast stands above the water.
    const auto land = std::ranges::count_if(outline, [](float number) { return number > 0.0F; });
    const auto above =
        std::ranges::count_if(island.heights, [](float height) { return height > 0.0F; });
    CHECK(above <= land);
    CHECK(above >= land - 2);
  }
}

TEST_CASE("Between points the shore is within a spacing of where the outline has it",
          "[terrain][island]") {
  const IslandSettings settings{};
  const std::vector<float> outline = island_outline(settings);
  const HeightField island = make_island(settings);
  // At the points themselves land is above the sea and sea is not.
  int wrong = 0;
  for (std::size_t point = 0; point < outline.size(); ++point) {
    wrong += (outline[point] > 0.0F) != (island.heights[point] > 0.0F) ? 1 : 0;
  }
  CHECK(wrong == 0);

  // Between them height_at blends, which moves the shore a little. A few
  // lines are walked right across the island, each along a row of points or
  // down a column, and every place where land and sea meet is noted: once by
  // the outline, taken to run straight between two points, and once by
  // height_at, asked at many places between them. Both are in points from
  // the line's start.
  constexpr std::uint32_t steps = 64;
  std::size_t shores = 0;
  float furthest = 0.0F;
  for (const bool eastwards : {true, false}) {
    for (std::uint32_t line = 96; line < settings.side; line += 80) {
      const auto point_on = [&](std::uint32_t along) {
        return eastwards ? std::pair{along, line} : std::pair{line, along};
      };
      std::vector<float> by_outline;
      std::vector<float> by_height;
      for (std::uint32_t along = 0; along + 1 < settings.side; ++along) {
        const auto [east, south] = point_on(along);
        const auto [next_east, next_south] = point_on(along + 1);
        const float here = outline[std::size_t{south} * settings.side + east];
        const float there = outline[std::size_t{next_south} * settings.side + next_east];
        if ((here > 0.0F) != (there > 0.0F)) {
          by_outline.push_back(static_cast<float>(along) + here / (here - there));
        }
        const glm::vec2 from = island.place_of(east, south);
        const glm::vec2 to = island.place_of(next_east, next_south);
        const auto land_at = [&](std::uint32_t step) {
          const float share = static_cast<float>(step) / static_cast<float>(steps);
          return island.height_at(glm::mix(from, to, share)) > 0.0F;
        };
        for (std::uint32_t step = 0; step < steps; ++step) {
          if (land_at(step) != land_at(step + 1)) {
            by_height.push_back(static_cast<float>(along) +
                                (static_cast<float>(step) + 0.5F) / static_cast<float>(steps));
          }
        }
      }
      CAPTURE(eastwards, line, by_outline, by_height);
      REQUIRE(by_height.size() == by_outline.size());
      for (const auto &[outlined, sampled] : std::views::zip(by_outline, by_height)) {
        const float apart = std::abs(outlined - sampled);
        CHECK(apart <= 1.0F);
        furthest = std::max(furthest, apart);
      }
      shores += by_outline.size();
    }
  }
  CAPTURE(shores, furthest);
  CHECK(shores >= 10);
}

TEST_CASE("A plain island's height is the curve of its distance from the coast",
          "[terrain][island]") {
  const IslandSettings settings = plain(3);
  const HeightField island = make_island(settings);
  const std::vector<float> distances =
      coast_distances(island_outline(settings), settings.side, island.spacing);
  for (std::size_t point = 0; point < distances.size(); point += 37) {
    CHECK(island.heights[point] == height_from_coast(distances[point], settings));
  }
  const auto [lowest, highest] = std::ranges::minmax(island.heights);
  CHECK(highest > 0.3F * settings.peak);
  CHECK(highest < settings.peak);
  CHECK(lowest < -0.6F * settings.floor);
  CHECK(lowest > -settings.floor);
}

TEST_CASE("Relief roughens the land and leaves the sea floor alone", "[terrain][island]") {
  IslandSettings settings = plain(5);
  const HeightField smooth = make_island(settings);
  settings.relief = 0.55F;
  const HeightField rough = make_island(settings);
  double smooth_bends = 0.0;
  double rough_bends = 0.0;
  for (std::uint32_t south = 1; south + 1 < smooth.side; ++south) {
    for (std::uint32_t east = 1; east + 1 < smooth.side; ++east) {
      if (smooth.at(east, south) <= 0.0F) {
        // Under the sea the two are the same.
        REQUIRE(rough.at(east, south) == smooth.at(east, south));
        continue;
      }
      // Ridges add or take away no more than their share of the height.
      const float share = rough.at(east, south) / smooth.at(east, south);
      REQUIRE(share >= 0.45F - 1e-4F);
      REQUIRE(share <= 1.55F + 1e-4F);
      const auto bend = [&](const HeightField &island) {
        return static_cast<double>(std::abs(island.at(east - 1, south) +
                                            island.at(east + 1, south) -
                                            2.0F * island.at(east, south)));
      };
      smooth_bends += bend(smooth);
      rough_bends += bend(rough);
    }
  }
  CHECK(rough_bends > 2.0 * smooth_bends);
}

TEST_CASE("Softening rounds off the folds inland", "[terrain][island]") {
  // The sharpest bend in the ground well inland: without softening, a fold
  // where the nearest coast changes from one side to another.
  const auto sharpest = [](float soften) {
    IslandSettings settings = plain(2);
    settings.side = 257;
    settings.soften = soften;
    const HeightField island = make_island(settings);
    const std::vector<float> distances =
        coast_distances(island_outline(settings), settings.side, island.spacing);
    float sharpest_bend = 0.0F;
    for (std::uint32_t south = 1; south + 1 < island.side; ++south) {
      for (std::uint32_t east = 1; east + 1 < island.side; ++east) {
        if (distances[std::size_t{south} * island.side + east] < 150.0F) {
          continue;
        }
        sharpest_bend = std::max({sharpest_bend,
                                  std::abs(island.at(east - 1, south) + island.at(east + 1, south) -
                                           2.0F * island.at(east, south)),
                                  std::abs(island.at(east, south - 1) + island.at(east, south + 1) -
                                           2.0F * island.at(east, south))});
      }
    }
    return sharpest_bend;
  };
  const float folded = sharpest(0.0F);
  const float rounded = sharpest(90.0F);
  CAPTURE(folded, rounded);
  CHECK(rounded < 0.5F * folded);
}

TEST_CASE("Softening far wider than the square still gives an island of real heights",
          "[terrain][island]") {
  const auto all_finite = [](const IslandSettings &settings) {
    return std::ranges::all_of(make_island(settings).heights,
                               [](float height) { return std::isfinite(height); });
  };
  // A thousandth of a millimetre across, softened over 90 m.
  CHECK(all_finite({.size = 1e-6F}));
  // And a place on it can still be asked for its height.
  CHECK(std::isfinite(make_island({.size = 1e-6F}).height_at({0.0F, 0.0F})));
  // The smallest square whose points are still apart, with softening and
  // without: the spacing is the smallest number a float can hold.
  IslandSettings least = small();
  least.size = std::numeric_limits<float>::denorm_min() * static_cast<float>(least.side - 1);
  CHECK(all_finite(least));
  CHECK(std::isfinite(make_island(least).height_at({0.0F, 0.0F})));
  least.soften = 0.0F;
  CHECK(all_finite(least));
}

TEST_CASE("Settings that cannot make an island are refused", "[terrain][island]") {
  const auto refused = [](auto change) {
    IslandSettings settings = small();
    change(settings);
    CHECK_THROWS_AS(make_island(settings), std::invalid_argument);
    CHECK_THROWS_AS(island_outline(settings), std::invalid_argument);
  };
  refused([](IslandSettings &settings) { settings.side = 1; });
  refused([](IslandSettings &settings) { settings.size = 0.0F; });
  // More than nothing, but shared out among the points it rounds to nothing.
  refused(
      [](IslandSettings &settings) { settings.size = std::numeric_limits<float>::denorm_min(); });
  refused([](IslandSettings &settings) { settings.lump = 0.0F; });
  refused([](IslandSettings &settings) { settings.rise = -1.0F; });
  refused([](IslandSettings &settings) { settings.drop = 0.0F; });
  refused([](IslandSettings &settings) { settings.ridge = 0.0F; });
  refused([](IslandSettings &settings) { settings.peak = std::nanf(""); });
  refused(
      [](IslandSettings &settings) { settings.relief = std::numeric_limits<float>::infinity(); });
}
