#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Approx;

namespace {

// A patch of `side` points a side whose height at each point is `first` plus
// the point's number, counted along the rows.
SeaBedSource::Patch counted(std::uint32_t side, float first) {
  SeaBedSource::Patch patch{.side = side, .spacing = 2.0F};
  for (std::uint32_t point = 0; point < side * side; ++point) {
    patch.heights.push_back(first + static_cast<float>(point));
  }
  return patch;
}

} // namespace

TEST_CASE("Patches are laid out in rows with a pixel between them", "[gfx][sea_bed]") {
  // Nothing is one pixel.
  const SeaBedLayout none = lay_out_sea_bed({});
  CHECK(none.corners.empty());
  CHECK(none.extent.width == 1);
  CHECK(none.extent.height == 1);

  // 1000 and 1000 fit one row of 2048 with a pixel between; the third
  // starts a new row under them, and the fourth goes beside it.
  const std::array<std::uint32_t, 4> sides{1000, 1000, 600, 300};
  const SeaBedLayout layout = lay_out_sea_bed(sides);
  REQUIRE(layout.corners.size() == 4);
  CHECK(layout.corners[0] == glm::uvec2{0, 0});
  CHECK(layout.corners[1] == glm::uvec2{1001, 0});
  CHECK(layout.corners[2] == glm::uvec2{0, 1001});
  CHECK(layout.corners[3] == glm::uvec2{601, 1001});
  CHECK(layout.extent.width == sea_bed_across);
  CHECK(layout.extent.height == 1601);

  // Too wide, and too many to fit.
  const std::array<std::uint32_t, 1> wide{sea_bed_across + 1};
  CHECK_THROWS_AS(lay_out_sea_bed(wide), Error);
  const std::array<std::uint32_t, 3> tall{2000, 2000, 2000};
  CHECK_THROWS_AS(lay_out_sea_bed(tall), Error);
}

TEST_CASE("A place over a patch is found in the picture, and one beside it is not",
          "[gfx][sea_bed]") {
  // Eleven points 2 m apart: 20 m a side, its middle at (100, -40), turned
  // a quarter of the way round.
  SeaBedSource::Patch patch = counted(11, 0.0F);
  patch.at = {100.0F, -40.0F};
  const vk::Extent2D picture{.width = 2048, .height = 64};
  const glm::uvec2 corner{30, 7};

  SECTION("not turned, a point of the grid is the middle of its pixel") {
    const SeaBedPatch told = sea_bed_patch(patch, corner, picture);
    // Column 3, row 8: 6 m east and 16 m south of the north-west corner.
    const auto asked = in_sea_bed(told, {90.0F + 6.0F, -50.0F + 16.0F});
    REQUIRE(asked.has_value());
    const glm::vec2 found = asked.value_or(glm::vec2{-1.0F});
    CHECK(found.x == Approx((30.0F + 3.0F + 0.5F) / 2048.0F));
    CHECK(found.y == Approx((7.0F + 8.0F + 0.5F) / 64.0F));
    // The corners are in, and a step past an edge is out.
    CHECK(in_sea_bed(told, {90.0F, -50.0F}));
    CHECK(in_sea_bed(told, {110.0F, -30.0F}));
    CHECK_FALSE(in_sea_bed(told, {110.5F, -40.0F}));
    CHECK_FALSE(in_sea_bed(told, {100.0F, -50.5F}));
  }

  SECTION("turned, it is where an item placed the same way would have it") {
    patch.turned = glm::radians(90.0F);
    const SeaBedPatch told = sea_bed_patch(patch, corner, picture);
    const glm::mat4 placement =
        glm::rotate(glm::translate(glm::mat4{1.0F}, glm::vec3{patch.at.x, 0.0F, patch.at.y}),
                    patch.turned, glm::vec3{0.0F, 1.0F, 0.0F});
    // The grid's own place for column 9, row 2.
    const glm::vec4 own{-10.0F + 18.0F, 0.0F, -10.0F + 4.0F, 1.0F};
    const glm::vec3 world{placement * own};
    const auto asked = in_sea_bed(told, {world.x, world.z});
    REQUIRE(asked.has_value());
    const glm::vec2 found = asked.value_or(glm::vec2{-1.0F});
    CHECK(found.x == Approx((30.0F + 9.0F + 0.5F) / 2048.0F));
    CHECK(found.y == Approx((7.0F + 2.0F + 0.5F) / 64.0F));
  }
}

TEST_CASE("The ground under the sea reaches the GPU patch by patch", "[gfx][sea_bed]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    SeaBedSource source;
    source.patches.push_back(counted(3, 10.0F));
    source.patches.push_back(counted(2, -5.0F));
    // Heights are kept within a kilometre, and what is not a number is no
    // ground.
    source.patches[1].heights[0] = -5000.0F;
    source.patches[1].heights[3] = std::numeric_limits<float>::quiet_NaN();
    const SeaBed bed{*device, source};
    CHECK(bed.extent().width == sea_bed_across);
    CHECK(bed.extent().height == 3);
    REQUIRE(bed.patches().size() == 2);

    const std::vector<float> heights = bed.read_back();
    REQUIRE(heights.size() == std::size_t{sea_bed_across} * 3);
    const auto at = [&](std::uint32_t column, std::uint32_t row) {
      return heights[std::size_t{row} * sea_bed_across + column];
    };
    // The first patch from the corner, a row at a time.
    CHECK(at(0, 0) == 10.0F);
    CHECK(at(2, 0) == 12.0F);
    CHECK(at(0, 2) == 16.0F);
    CHECK(at(2, 2) == 18.0F);
    // A pixel of no ground, then the second patch.
    CHECK(at(3, 0) == no_sea_bed);
    CHECK(at(4, 0) == no_sea_bed);
    CHECK(at(5, 0) == -4.0F);
    CHECK(at(4, 1) == -3.0F);
    CHECK(at(5, 1) == no_sea_bed);
    // And none anywhere else.
    CHECK(at(4, 2) == no_sea_bed);
    CHECK(at(sea_bed_across - 1, 2) == no_sea_bed);
  }
  {
    // No patches: one pixel of no ground.
    const SeaBed none{*device, SeaBedSource{}};
    CHECK(none.patches().empty());
    CHECK(none.read_back() == std::vector<float>{no_sea_bed});
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A patch of ground that cannot be a grid is refused", "[gfx][sea_bed]") {
  const auto device = open_device({.validation = Validation::Required});
  SeaBedSource one_point;
  one_point.patches.push_back({.side = 1, .heights = {0.0F}});
  CHECK_THROWS_AS((SeaBed{*device, one_point}), Error);
  SeaBedSource short_of_heights;
  short_of_heights.patches.push_back({.side = 3, .heights = {0.0F, 1.0F}});
  CHECK_THROWS_AS((SeaBed{*device, short_of_heights}), Error);
  SeaBedSource no_spacing;
  no_spacing.patches.push_back(counted(2, 0.0F));
  no_spacing.patches[0].spacing = 0.0F;
  CHECK_THROWS_AS((SeaBed{*device, no_spacing}), Error);
  SeaBedSource too_many;
  too_many.patches.assign(most_sea_bed_patches + 1, counted(2, 0.0F));
  CHECK_THROWS_AS((SeaBed{*device, too_many}), Error);
}

TEST_CASE("A frame's values hold the patches of ground they are told of", "[gfx][sea_bed]") {
  FrameConstants constants;
  CHECK(constants.sea_bed.x == 0.0F);
  const std::array<SeaBedPatch, 2> patches{
      SeaBedPatch{
          .across = glm::vec4{1.0F}, .down = glm::vec4{2.0F}, .in_picture = glm::vec4{3.0F}},
      SeaBedPatch{
          .across = glm::vec4{4.0F}, .down = glm::vec4{5.0F}, .in_picture = glm::vec4{6.0F}}};
  constants.show_sea_bed(patches);
  CHECK(constants.sea_bed.x == 2.0F);
  CHECK(constants.sea_bed_patches[0] == glm::vec4{1.0F});
  CHECK(constants.sea_bed_patches[2] == glm::vec4{3.0F});
  CHECK(constants.sea_bed_patches[4] == glm::vec4{5.0F});
  // Told of fewer, it forgets the rest.
  constants.show_sea_bed(std::span{patches}.first(1));
  CHECK(constants.sea_bed.x == 1.0F);
  CHECK(constants.sea_bed_patches[3] == glm::vec4{0.0F});
  const std::vector<SeaBedPatch> too_many(most_sea_bed_patches + 1);
  CHECK_THROWS_AS(constants.show_sea_bed(too_many), Error);
}
