#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import glm;
import airship.gfx;

using namespace airship::gfx;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;

namespace {

// Where a view's matrix puts a place in the world, in pixels of a picture
// `size` across and down, and the depth it gives it.
glm::vec3 on_screen(const glm::mat4 &view_projection, glm::vec3 place, glm::uvec2 size) {
  const glm::vec4 clip = view_projection * glm::vec4{place, 1.0F};
  return {(clip.x / clip.w + 1.0F) / 2.0F * static_cast<float>(size.x),
          (clip.y / clip.w + 1.0F) / 2.0F * static_cast<float>(size.y), clip.z / clip.w};
}

// A camera at the origin looking down -z, 90 degrees up and down and across,
// in the renderer's way: y down on screen, depth 1 at `nearest` and 0 far away.
glm::mat4 looking_ahead(float nearest) {
  glm::mat4 projection{0.0F};
  projection[0][0] = 1.0F;
  projection[1][1] = -1.0F;
  projection[2][3] = -1.0F;
  projection[3][2] = nearest;
  return projection;
}

} // namespace

TEST_CASE("A Halton number is its index's digits turned round about the point", "[gfx][jitter]") {
  // In base 2: 1 is 0.1, 10 is 0.01, 11 is 0.11, 100 is 0.001, and so on.
  const std::array in_two{0.0F, 0.5F, 0.25F, 0.75F, 0.125F, 0.625F, 0.375F, 0.875F, 0.0625F};
  for (std::uint32_t index = 0; index < in_two.size(); index++) {
    CAPTURE(index);
    CHECK(halton(index, 2) == in_two[index]);
  }
  // In base 3: 1, 2, 10, 11, 12, 20, 21, 22 become thirds and then ninths.
  const std::array in_three{0.0,     1.0 / 3, 2.0 / 3, 1.0 / 9, 4.0 / 9,
                            7.0 / 9, 2.0 / 9, 5.0 / 9, 8.0 / 9};
  for (std::uint32_t index = 0; index < in_three.size(); index++) {
    CAPTURE(index);
    CHECK_THAT(halton(index, 3), WithinAbs(in_three[index], 1e-6));
  }
  // The largest index there is: every one of its 32 digits in base 2 is 1,
  // which is as near 1 as a float can say without being it or over.
  CHECK(halton(std::numeric_limits<std::uint32_t>::max(), 2) <= 1.0F);
  CHECK(halton(std::numeric_limits<std::uint32_t>::max(), 2) > 0.999F);
}

TEST_CASE("A Halton sequence needs a base", "[gfx][jitter]") {
  CHECK_THROWS_WITH(halton(1, 0), ContainsSubstring("base of 2 or more"));
  CHECK_THROWS_WITH(halton(1, 1), ContainsSubstring("base of 2 or more"));
}

TEST_CASE("A frame's picture is moved by a spot inside one pixel", "[gfx][jitter]") {
  // Halton numbers 1 and 2, in base 2 across and base 3 down, less a half.
  CHECK_THAT(jitter_offset(0, 8).x, WithinAbs(0.0, 1e-6));
  CHECK_THAT(jitter_offset(0, 8).y, WithinAbs(1.0 / 3 - 0.5, 1e-6));
  CHECK_THAT(jitter_offset(1, 8).x, WithinAbs(-0.25, 1e-6));
  CHECK_THAT(jitter_offset(1, 8).y, WithinAbs(2.0 / 3 - 0.5, 1e-6));

  for (const std::uint32_t cycle : {1U, 8U, 16U}) {
    CAPTURE(cycle);
    glm::vec2 sum{0.0F};
    for (std::uint32_t frame = 0; frame < cycle; frame++) {
      CAPTURE(frame);
      const glm::vec2 spot = jitter_offset(frame, cycle);
      CHECK(spot.x >= -0.5F);
      CHECK(spot.x < 0.5F);
      CHECK(spot.y >= -0.5F);
      CHECK(spot.y < 0.5F);
      // The same spots come round again, however long the game has run.
      CHECK(jitter_offset(frame + cycle, cycle) == spot);
      CHECK(jitter_offset(frame + std::uint64_t{cycle} * 1'000'000'007ULL, cycle) == spot);
      // No two frames of a cycle share a column or a row of the pixel.
      for (std::uint32_t earlier = 0; earlier < frame; earlier++) {
        CHECK(jitter_offset(earlier, cycle).x != spot.x);
        CHECK(jitter_offset(earlier, cycle).y != spot.y);
      }
      sum += spot;
    }
    // Averaged over a cycle of any length, the picture is where it would have
    // been drawn without moving, to within a fifth of a pixel. (One frame
    // alone is the first spot, a sixth of a pixel up.)
    CHECK(std::abs(sum.x / static_cast<float>(cycle)) < 0.2F);
    CHECK(std::abs(sum.y / static_cast<float>(cycle)) < 0.2F);
  }
}

TEST_CASE("The spots a picture is drawn from need a cycle", "[gfx][jitter]") {
  CHECK_THROWS_WITH(jitter_offset(0, 0), ContainsSubstring("at least one frame"));
}

TEST_CASE("The longest cycle of spots still keeps every promise", "[gfx][jitter]") {
  REQUIRE(longest_jitter_cycle == 1024);
  // Every spot is inside the pixel, and no two share a column or a row: a
  // set holds each number once, so it ends up with as many as there are frames.
  std::set<float> across;
  std::set<float> down;
  for (std::uint32_t frame = 0; frame < longest_jitter_cycle; frame++) {
    const glm::vec2 spot = jitter_offset(frame, longest_jitter_cycle);
    REQUIRE(spot.x >= -0.5F);
    REQUIRE(spot.x < 0.5F);
    REQUIRE(spot.y >= -0.5F);
    REQUIRE(spot.y < 0.5F);
    across.insert(spot.x);
    down.insert(spot.y);
  }
  CHECK(across.size() == longest_jitter_cycle);
  CHECK(down.size() == longest_jitter_cycle);
  // The last frame's spot is Halton number 1024: 2 to the 10th, which in base
  // 2 is a 1 and ten 0s, so a 2048th; less a half.
  CHECK(jitter_offset(1023, longest_jitter_cycle).x == 1.0F / 2048.0F - 0.5F);
  // One frame more is refused, and so is the most a number can say.
  CHECK_THROWS_WITH(jitter_offset(0, 1025), ContainsSubstring("at most 1024"));
  CHECK_THROWS_WITH(jitter_offset(0, std::numeric_limits<std::uint32_t>::max()),
                    ContainsSubstring("at most 1024"));
}

TEST_CASE("A moved view draws everything the same distance aside, near or far", "[gfx][jitter]") {
  const glm::uvec2 size{1280, 720};
  const glm::mat4 view = looking_ahead(0.1F);
  const glm::vec2 pixels{0.25F, -0.375F};
  const glm::mat4 moved = jittered(view, pixels, size);
  // Straight ahead, off to one side near the camera, and a long way off.
  for (const glm::vec3 place : {glm::vec3{0.0F, 0.0F, -1.0F}, glm::vec3{0.4F, -0.2F, -0.5F},
                                glm::vec3{-300.0F, 90.0F, -900.0F}}) {
    CAPTURE(place.x, place.y, place.z);
    const glm::vec3 before = on_screen(view, place, size);
    const glm::vec3 after = on_screen(moved, place, size);
    CHECK_THAT(after.x - before.x, WithinAbs(0.25, 1e-3));
    CHECK_THAT(after.y - before.y, WithinAbs(-0.375, 1e-3));
    CHECK(after.z == before.z);
  }
  // The place straight ahead is the middle of the picture: 640, 360.
  CHECK_THAT(on_screen(moved, {0.0F, 0.0F, -1.0F}, size).x, WithinAbs(640.25, 1e-3));
  CHECK_THAT(on_screen(moved, {0.0F, 0.0F, -1.0F}, size).y, WithinAbs(359.625, 1e-3));
}

TEST_CASE("A view moved by nothing is the view", "[gfx][jitter]") {
  const glm::mat4 view = looking_ahead(0.1F);
  CHECK(jittered(view, {0.0F, 0.0F}, {1280, 720}) == view);
}

TEST_CASE("A view cannot be moved across a picture with no pixels", "[gfx][jitter]") {
  const glm::mat4 view = looking_ahead(0.1F);
  CHECK_THROWS_WITH(jittered(view, {0.5F, 0.5F}, {0, 720}), ContainsSubstring("0 by 720"));
  CHECK_THROWS_WITH(jittered(view, {0.5F, 0.5F}, {1280, 0}), ContainsSubstring("1280 by 0"));
}
