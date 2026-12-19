#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.gfx;

using airship::gfx::CubeImage;
using Catch::Approx;
namespace gfx = airship::gfx;

namespace {

// `count` directions spread evenly over the whole sphere (a Fibonacci spiral),
// each standing for the same share of it. The tests add light up over these,
// which owes nothing to the cube's own arithmetic.
std::vector<glm::vec3> all_round(std::size_t count) {
  std::vector<glm::vec3> directions;
  const float golden_angle = glm::pi<float>() * (3.0F - std::sqrt(5.0F));
  for (std::size_t i = 0; i < count; ++i) {
    const float y = 1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / static_cast<float>(count);
    const float ring = std::sqrt(1.0F - y * y);
    const float turn = golden_angle * static_cast<float>(i);
    directions.emplace_back(ring * std::cos(turn), y, ring * std::sin(turn));
  }
  return directions;
}

// What a white matt surface facing `normal` gives back, worked out the long
// way: all the light from the half of the world it faces, each direction
// counting by how squarely it arrives, and one part in pi given back.
glm::vec3 gathered(const std::function<glm::vec3(glm::vec3)> &light, glm::vec3 normal) {
  const std::vector<glm::vec3> directions = all_round(40000);
  glm::vec3 total{0.0F};
  for (const glm::vec3 from : directions) {
    total += light(from) * std::max(0.0F, glm::dot(normal, from));
  }
  return total * (4.0F / static_cast<float>(directions.size()));
}

void check_close(glm::vec3 actual, glm::vec3 expected, float margin) {
  CAPTURE(actual.x, actual.y, actual.z, expected.x, expected.y, expected.z);
  CHECK(actual.x == Approx(expected.x).margin(margin));
  CHECK(actual.y == Approx(expected.y).margin(margin));
  CHECK(actual.z == Approx(expected.z).margin(margin));
}

const std::array<glm::vec3, 7> some_normals{
    glm::vec3{1.0F, 0.0F, 0.0F},
    glm::vec3{0.0F, 1.0F, 0.0F},
    glm::vec3{0.0F, 0.0F, 1.0F},
    glm::vec3{0.0F, -1.0F, 0.0F},
    glm::normalize(glm::vec3{1.0F, 1.0F, 1.0F}),
    glm::normalize(glm::vec3{-2.0F, 0.5F, 1.0F}),
    glm::normalize(glm::vec3{0.3F, -0.8F, -0.5F}),
};

} // namespace

TEST_CASE("A cube's faces look along the six axes, in the GPU's order", "[gfx][environment]") {
  // The middle of each face.
  check_close(gfx::cube_direction(0, 0.5F, 0.5F), {1.0F, 0.0F, 0.0F}, 1e-6F);
  check_close(gfx::cube_direction(1, 0.5F, 0.5F), {-1.0F, 0.0F, 0.0F}, 1e-6F);
  check_close(gfx::cube_direction(2, 0.5F, 0.5F), {0.0F, 1.0F, 0.0F}, 1e-6F);
  check_close(gfx::cube_direction(3, 0.5F, 0.5F), {0.0F, -1.0F, 0.0F}, 1e-6F);
  check_close(gfx::cube_direction(4, 0.5F, 0.5F), {0.0F, 0.0F, 1.0F}, 1e-6F);
  check_close(gfx::cube_direction(5, 0.5F, 0.5F), {0.0F, 0.0F, -1.0F}, 1e-6F);

  // Which way across and down each face run, from the table in the Vulkan
  // specification ("Cube Map Face Selection"): the right-hand edge's middle,
  // then the bottom edge's.
  const float h = std::sqrt(0.5F);
  check_close(gfx::cube_direction(0, 1.0F, 0.5F), {h, 0.0F, -h}, 1e-6F);
  check_close(gfx::cube_direction(0, 0.5F, 1.0F), {h, -h, 0.0F}, 1e-6F);
  check_close(gfx::cube_direction(1, 1.0F, 0.5F), {-h, 0.0F, h}, 1e-6F);
  check_close(gfx::cube_direction(1, 0.5F, 1.0F), {-h, -h, 0.0F}, 1e-6F);
  check_close(gfx::cube_direction(2, 1.0F, 0.5F), {h, h, 0.0F}, 1e-6F);
  check_close(gfx::cube_direction(2, 0.5F, 1.0F), {0.0F, h, h}, 1e-6F);
  check_close(gfx::cube_direction(3, 1.0F, 0.5F), {h, -h, 0.0F}, 1e-6F);
  check_close(gfx::cube_direction(3, 0.5F, 1.0F), {0.0F, -h, -h}, 1e-6F);
  check_close(gfx::cube_direction(4, 1.0F, 0.5F), {h, 0.0F, h}, 1e-6F);
  check_close(gfx::cube_direction(4, 0.5F, 1.0F), {0.0F, -h, h}, 1e-6F);
  check_close(gfx::cube_direction(5, 1.0F, 0.5F), {-h, 0.0F, -h}, 1e-6F);
  check_close(gfx::cube_direction(5, 0.5F, 1.0F), {0.0F, -h, -h}, 1e-6F);

  CHECK_THROWS_AS(gfx::cube_direction(6, 0.5F, 0.5F), gfx::Error);
}

TEST_CASE("A cube image is read back along the direction it was filled from",
          "[gfx][environment]") {
  // Every pixel its own value: which face, and where on it.
  CubeImage cube{.size = 4, .pixels = {}};
  for (std::size_t face = 0; face < CubeImage::faces; ++face) {
    for (std::uint32_t y = 0; y < cube.size; ++y) {
      for (std::uint32_t x = 0; x < cube.size; ++x) {
        cube.pixels.emplace_back(static_cast<float>(face), static_cast<float>(x),
                                 static_cast<float>(y));
      }
    }
  }
  for (std::size_t face = 0; face < CubeImage::faces; ++face) {
    for (std::uint32_t y = 0; y < cube.size; ++y) {
      for (std::uint32_t x = 0; x < cube.size; ++x) {
        const glm::vec3 through_its_middle = gfx::cube_direction(
            face, (static_cast<float>(x) + 0.5F) / 4.0F, (static_cast<float>(y) + 0.5F) / 4.0F);
        check_close(cube.towards(through_its_middle), cube.at(face, x, y), 1e-4F);
        // The direction's length does not matter.
        check_close(cube.towards(through_its_middle * 7.5F), cube.at(face, x, y), 1e-4F);
      }
    }
  }
  // Half way between two pixels is half way between their values.
  check_close(cube.towards(gfx::cube_direction(2, 0.5F, 0.375F)), {2.0F, 1.5F, 1.0F}, 1e-4F);

  // Very long and very short directions are directions still.
  check_close(cube.towards(gfx::cube_direction(3, 0.375F, 0.625F) * 1.0e30F), cube.at(3, 1, 2),
              1e-4F);
  check_close(cube.towards(gfx::cube_direction(3, 0.375F, 0.625F) * 1.0e-30F), cube.at(3, 1, 2),
              1e-4F);

  CHECK_THROWS_AS(CubeImage{}.towards({0.0F, 1.0F, 0.0F}), gfx::Error);
  CHECK_THROWS_AS(cube.towards(glm::vec3{0.0F}), gfx::Error);
  // Not an ordinary number, in any one of the three places.
  for (const float odd :
       {std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN()}) {
    CHECK_THROWS_AS(cube.towards({odd, 1.0F, 0.5F}), gfx::Error);
    CHECK_THROWS_AS(cube.towards({1.0F, odd, 0.5F}), gfx::Error);
    CHECK_THROWS_AS(cube.towards({1.0F, 0.5F, odd}), gfx::Error);
  }
}

TEST_CASE("A cube filled from a rule gives the rule back", "[gfx][environment]") {
  const auto rule = [](glm::vec3 direction) { return direction * 0.5F + 0.5F; };
  const CubeImage cube = gfx::make_cube(32, rule);

  CHECK(cube.size == 32);
  CHECK(cube.pixels.size() == std::size_t{6} * 32 * 32);
  // Close and not exact: between pixels the cube blends, and at the very edge
  // of a face it does not look round the corner.
  for (const glm::vec3 direction : all_round(500)) {
    check_close(cube.towards(direction), rule(direction), 0.03F);
  }
  CHECK_THROWS_AS(gfx::make_cube(0, rule), gfx::Error);
}

TEST_CASE("The plainest surroundings are three colours blended by height", "[gfx][environment]") {
  const gfx::Surroundings sky{
      .overhead = {0.1F, 0.3F, 0.9F}, .horizon = {0.8F, 0.8F, 0.7F}, .below = {0.2F, 0.15F, 0.1F}};

  check_close(sky.towards({0.0F, 1.0F, 0.0F}), sky.overhead, 1e-6F);
  check_close(sky.towards({0.0F, -3.0F, 0.0F}), sky.below, 1e-6F);
  check_close(sky.towards({1.0F, 0.0F, 0.0F}), sky.horizon, 1e-6F);
  check_close(sky.towards({0.0F, 0.0F, -40.0F}), sky.horizon, 1e-6F);
  // The same at every bearing, and blue grows the whole way up.
  check_close(sky.towards({1.0F, 1.0F, 0.0F}), sky.towards({0.0F, 2.0F, -2.0F}), 1e-6F);
  float blue = sky.below.z;
  for (int step = -9; step <= 10; ++step) {
    const float height = static_cast<float>(step) / 10.0F;
    const glm::vec3 light = sky.towards({std::sqrt(1.0F - height * height), height, 0.0F});
    if (step > 0) {
      CHECK(light.z > blue);
    }
    blue = light.z;
  }
  CHECK_THROWS_AS(sky.towards(glm::vec3{0.0F}), gfx::Error);
  for (const float odd :
       {std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN()}) {
    CHECK_THROWS_AS(sky.towards({odd, 1.0F, 0.5F}), gfx::Error);
    CHECK_THROWS_AS(sky.towards({1.0F, odd, 0.5F}), gfx::Error);
    CHECK_THROWS_AS(sky.towards({1.0F, 0.5F, odd}), gfx::Error);
  }
  // Very long and very short directions are directions still: their lengths
  // squared do not fit in a float.
  check_close(sky.towards({0.0F, 1.0e20F, 0.0F}), sky.overhead, 1e-6F);
  check_close(sky.towards({0.0F, 1.0e-30F, 0.0F}), sky.overhead, 1e-6F);
  check_close(sky.towards({0.0F, -1.0e-30F, 0.0F}), sky.below, 1e-6F);
  check_close(sky.towards({1.0e25F, 0.0F, -1.0e25F}), sky.horizon, 1e-6F);
  check_close(sky.towards({3.0e-25F, 4.0e-25F, 0.0F}), sky.towards({3.0F, 4.0F, 0.0F}), 1e-6F);

  // One colour all round is light that is the same from everywhere.
  const gfx::Surroundings even{
      .overhead = glm::vec3{0.4F}, .horizon = glm::vec3{0.4F}, .below = glm::vec3{0.4F}};
  for (const glm::vec3 direction : all_round(50)) {
    check_close(even.towards(direction), glm::vec3{0.4F}, 1e-6F);
  }
}

TEST_CASE("In even surroundings a matt surface is their colour whichever way it faces",
          "[gfx][environment]") {
  const glm::vec3 colour{0.25F, 0.28F, 0.35F};
  const gfx::MattLight light =
      gfx::matt_light(gfx::make_cube(16, [&](glm::vec3) { return colour; }));

  for (const glm::vec3 normal : some_normals) {
    check_close(gfx::matt_light_on(light, normal), colour, 0.002F);
  }
  // However few pixels the cube has, down to one a face: each pixel counts
  // for exactly its share of the sphere.
  for (const std::uint32_t size : {1U, 2U, 3U}) {
    CAPTURE(size);
    const gfx::MattLight coarse =
        gfx::matt_light(gfx::make_cube(size, [&](glm::vec3) { return colour; }));
    for (const glm::vec3 normal : some_normals) {
      check_close(gfx::matt_light_on(coarse, normal), colour, 1e-4F);
    }
  }
}

TEST_CASE("The nine numbers are exact for light they can describe exactly", "[gfx][environment]") {
  // Worked out by hand. A matt surface answers to light that is even all
  // round in full, to light that varies as the height in two parts of three,
  // and to the part of height squared that is left after its average of a
  // third is taken away in one part of four.
  SECTION("light that grows with height") {
    const gfx::MattLight light = gfx::matt_light(gfx::make_cube(
        32, [](glm::vec3 from) { return glm::vec3{1.0F + from.y, 0.5F - 0.5F * from.x, 2.0F}; }));
    for (const glm::vec3 normal : some_normals) {
      check_close(gfx::matt_light_on(light, normal),
                  {1.0F + normal.y * 2.0F / 3.0F, 0.5F - normal.x / 3.0F, 2.0F}, 0.004F);
    }
  }
  SECTION("light that is brightest between two axes") {
    const gfx::MattLight light = gfx::matt_light(gfx::make_cube(32, [](glm::vec3 from) {
      return glm::vec3{1.0F + from.x * from.y, 1.0F + from.y * from.z, 1.0F + from.x * from.z};
    }));
    for (const glm::vec3 normal : some_normals) {
      check_close(gfx::matt_light_on(light, normal),
                  {1.0F + normal.x * normal.y / 4.0F, 1.0F + normal.y * normal.z / 4.0F,
                   1.0F + normal.x * normal.z / 4.0F},
                  0.004F);
    }
  }
  SECTION("light from both ends of one axis alike") {
    const gfx::MattLight light =
        gfx::matt_light(gfx::make_cube(32, [](glm::vec3 from) { return from * from; }));
    for (const glm::vec3 normal : some_normals) {
      check_close(gfx::matt_light_on(light, normal),
                  glm::vec3{1.0F / 3.0F} + (normal * normal - glm::vec3{1.0F / 3.0F}) / 4.0F,
                  0.004F);
    }
  }
  SECTION("light from above and below alike") {
    const gfx::MattLight light = gfx::matt_light(
        gfx::make_cube(32, [](glm::vec3 from) { return glm::vec3{from.y * from.y}; }));
    for (const glm::vec3 normal : some_normals) {
      const float expected = 1.0F / 3.0F + (normal.y * normal.y - 1.0F / 3.0F) / 4.0F;
      check_close(gfx::matt_light_on(light, normal), glm::vec3{expected}, 0.004F);
    }
  }
}

TEST_CASE("The nine numbers agree with adding the light up the long way", "[gfx][environment]") {
  const gfx::Surroundings sky{.overhead = {0.10F, 0.25F, 0.70F},
                              .horizon = {0.60F, 0.65F, 0.70F},
                              .below = {0.12F, 0.10F, 0.08F}};
  const auto rule = [&](glm::vec3 from) { return sky.towards(from); };
  const gfx::MattLight light = gfx::matt_light(gfx::make_cube(32, rule));

  // Close and not exact: nine numbers cannot hold the sky's sharp change of
  // colour at the horizon.
  for (const glm::vec3 normal : some_normals) {
    check_close(gfx::matt_light_on(light, normal), gathered(rule, normal), 0.02F);
  }
  // A surface facing up is lit by the sky, and one facing down by the ground.
  CHECK(gfx::matt_light_on(light, {0.0F, 1.0F, 0.0F}).z >
        gfx::matt_light_on(light, {0.0F, -1.0F, 0.0F}).z * 3.0F);

  CHECK_THROWS_AS(gfx::matt_light(CubeImage{}), gfx::Error);
}

TEST_CASE("Matt light never comes out less than nothing", "[gfx][environment]") {
  // One bright patch in the dark, which nine numbers describe badly.
  const gfx::MattLight light = gfx::matt_light(
      gfx::make_cube(32, [](glm::vec3 from) { return glm::vec3{from.y > 0.95F ? 50.0F : 0.0F}; }));

  for (const glm::vec3 normal : all_round(200)) {
    const glm::vec3 lit = gfx::matt_light_on(light, normal);
    CHECK(lit.x >= 0.0F);
    CHECK(lit.y >= 0.0F);
    CHECK(lit.z >= 0.0F);
  }
}

TEST_CASE("The surroundings are blurred more for each step of roughness", "[gfx][environment]") {
  // Bright above, dark below, with a hard edge between: the hardest thing to
  // blur and the easiest to see blurred.
  const CubeImage sharp =
      gfx::make_cube(32, [](glm::vec3 from) { return glm::vec3{from.y > 0.0F ? 1.0F : 0.0F}; });
  const std::vector<CubeImage> levels = gfx::blurred_by_roughness(sharp, 5);

  REQUIRE(levels.size() == 5);
  SECTION("each level is half the size of the one before, and the first is the picture itself") {
    CHECK(levels[0].pixels == sharp.pixels);
    for (std::size_t level = 0; level < levels.size(); ++level) {
      CHECK(levels[level].size == 32U >> level);
      CHECK(levels[level].pixels.size() ==
            std::size_t{6} * levels[level].size * levels[level].size);
    }
  }
  SECTION("a little above the edge gets darker, and a little below it lighter") {
    const glm::vec3 above = glm::normalize(glm::vec3{1.0F, 0.25F, 0.3F});
    const glm::vec3 below = glm::normalize(glm::vec3{1.0F, -0.25F, 0.3F});
    for (std::size_t level = 1; level < levels.size(); ++level) {
      CAPTURE(level);
      CHECK(levels[level].towards(above).x < levels[level - 1].towards(above).x + 1e-3F);
      CHECK(levels[level].towards(below).x > levels[level - 1].towards(below).x - 1e-3F);
    }
    CHECK(levels[4].towards(above).x < 0.9F);
    CHECK(levels[4].towards(below).x > 0.1F);
    // But up is still brighter than down, however rough.
    CHECK(levels[4].towards({0.0F, 1.0F, 0.0F}).x > levels[4].towards({0.0F, -1.0F, 0.0F}).x);
  }
  SECTION("blurring only mixes: nothing is brighter or darker than the picture was") {
    for (const CubeImage &level : levels) {
      for (const glm::vec3 pixel : level.pixels) {
        CHECK(pixel.x >= 0.0F);
        CHECK(pixel.x <= 1.0F + 1e-5F);
      }
    }
  }
  SECTION("what is the same all round stays so") {
    const CubeImage even =
        gfx::make_cube(16, [](glm::vec3) { return glm::vec3{0.3F, 0.5F, 0.7F}; });
    for (const CubeImage &level : gfx::blurred_by_roughness(even, 5)) {
      for (const glm::vec3 pixel : level.pixels) {
        check_close(pixel, {0.3F, 0.5F, 0.7F}, 1e-4F);
      }
    }
  }
  SECTION("a cube cannot be halved more times than it has pixels") {
    CHECK(gfx::blurred_by_roughness(sharp, 6).back().size == 1);
    CHECK_THROWS_AS(gfx::blurred_by_roughness(sharp, 7), gfx::Error);
    CHECK_THROWS_AS(gfx::blurred_by_roughness(sharp, 0), gfx::Error);
    // More levels than a number has binary digits, where halving it that
    // many times is not even defined.
    CHECK_THROWS_AS(gfx::blurred_by_roughness(sharp, 32), gfx::Error);
    CHECK_THROWS_AS(gfx::blurred_by_roughness(sharp, 33), gfx::Error);
    CHECK_THROWS_AS(gfx::blurred_by_roughness(sharp, 64), gfx::Error);
    CHECK_THROWS_AS(gfx::blurred_by_roughness(sharp, std::numeric_limits<std::uint32_t>::max()),
                    gfx::Error);
    CHECK_THROWS_AS(gfx::blurred_by_roughness(CubeImage{}, 3), gfx::Error);
  }
}

TEST_CASE("Each blurred copy is the picture as a surface that rough reflects it",
          "[gfx][environment]") {
  // The same answer reached the other way round. The code picks facets and
  // asks where each would have to be lit from. Here every direction light
  // could come from is taken in turn, and counted by how many facets would
  // send it on: the number that face half way between it and the reflection,
  // from the formula in docs/notes/materials.md, times how squarely it
  // arrives.
  const CubeImage sharp =
      gfx::make_cube(32, [](glm::vec3 from) { return glm::vec3{from.y > 0.0F ? 1.0F : 0.0F}; });
  const std::vector<CubeImage> levels = gfx::blurred_by_roughness(sharp, 5);
  const std::vector<glm::vec3> directions = all_round(60000);

  for (std::size_t level = 1; level < levels.size(); ++level) {
    const float roughness = static_cast<float>(level) / 4.0F;
    const float alpha = roughness * roughness;
    const std::uint32_t size = levels[level].size;
    // One column of the face that looks along +X, from its top to its bottom:
    // from well above the edge between light and dark to well below it.
    for (std::uint32_t y = 0; y < size; ++y) {
      const glm::vec3 mirror =
          gfx::cube_direction(0, 0.5F / static_cast<float>(size),
                              (static_cast<float>(y) + 0.5F) / static_cast<float>(size));
      float total = 0.0F;
      float weight = 0.0F;
      for (const glm::vec3 from : directions) {
        const float facing = glm::dot(mirror, from);
        if (facing <= 0.0F) {
          continue;
        }
        const float half_way = glm::dot(mirror, glm::normalize(mirror + from));
        const float spread = half_way * half_way * (alpha * alpha - 1.0F) + 1.0F;
        const float facets = alpha * alpha / (glm::pi<float>() * spread * spread);
        total += sharp.towards(from).x * facets * facing;
        weight += facets * facing;
      }
      CAPTURE(level, y);
      CHECK(levels[level].at(0, 0, y).x == Approx(total / weight).margin(0.03F));
    }
  }
}

TEST_CASE("Plain surroundings are blurred the quick way to the same answer", "[gfx][environment]") {
  const gfx::Surroundings sky{.overhead = {0.10F, 0.25F, 0.70F},
                              .horizon = {0.60F, 0.65F, 0.70F},
                              .below = {0.12F, 0.10F, 0.08F}};
  const auto rule = [&](glm::vec3 from) { return sky.towards(from); };

  const std::vector<CubeImage> quick = gfx::blurred_by_roughness(sky, 32, 5);
  const std::vector<CubeImage> slow = gfx::blurred_by_roughness(gfx::make_cube(32, rule), 5);

  REQUIRE(quick.size() == slow.size());
  CHECK(quick[0].pixels == slow[0].pixels);
  for (std::size_t level = 1; level < quick.size(); ++level) {
    CAPTURE(level);
    REQUIRE(quick[level].size == slow[level].size);
    // Close and not the same: the slow way reads a picture of the sky, which
    // is a little blurred already, and the quick way the sky itself.
    float furthest = 0.0F;
    for (std::size_t pixel = 0; pixel < quick[level].pixels.size(); ++pixel) {
      furthest =
          std::max(furthest, glm::distance(quick[level].pixels[pixel], slow[level].pixels[pixel]));
    }
    CHECK(furthest < 0.02F);
  }
  // It is the same all the way round, as the sky is.
  check_close(quick[2].towards({1.0F, 0.4F, 0.0F}), quick[2].towards({0.0F, 0.4F, -1.0F}), 0.01F);
  // And still bluer above than below, however rough.
  CHECK(quick[4].towards({0.0F, 1.0F, 0.0F}).z > quick[4].towards({0.0F, -1.0F, 0.0F}).z + 0.1F);

  CHECK(gfx::blurred_by_roughness(sky, 32, 6).back().size == 1);
  CHECK_THROWS_AS(gfx::blurred_by_roughness(sky, 32, 0), gfx::Error);
  CHECK_THROWS_AS(gfx::blurred_by_roughness(sky, 32, 7), gfx::Error);
  CHECK_THROWS_AS(gfx::blurred_by_roughness(sky, 0, 1), gfx::Error);
  CHECK_THROWS_AS(gfx::blurred_by_roughness(sky, 32, 40), gfx::Error);
}

TEST_CASE("The roughest copy is close to what a matt surface would gather", "[gfx][environment]") {
  // At a roughness of 1 the facets point every way, and the blurred picture
  // is nearly the light gathered from a whole half of the world. Not the same
  // sum, so not the same answer, but near it; a mistake in the blur's
  // directions would put it far off.
  const gfx::Surroundings sky{.overhead = {0.10F, 0.25F, 0.70F},
                              .horizon = {0.60F, 0.65F, 0.70F},
                              .below = {0.12F, 0.10F, 0.08F}};
  const auto rule = [&](glm::vec3 from) { return sky.towards(from); };
  const std::vector<CubeImage> levels = gfx::blurred_by_roughness(gfx::make_cube(32, rule), 5);

  for (const glm::vec3 normal : some_normals) {
    check_close(levels.back().towards(normal), gathered(rule, normal), 0.08F);
  }
}
