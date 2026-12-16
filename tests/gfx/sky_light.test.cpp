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

void check_close(glm::vec3 actual, glm::vec3 expected, float margin) {
  CAPTURE(actual.x, actual.y, actual.z, expected.x, expected.y, expected.z);
  CHECK(actual.x == Approx(expected.x).margin(margin));
  CHECK(actual.y == Approx(expected.y).margin(margin));
  CHECK(actual.z == Approx(expected.z).margin(margin));
}

} // namespace

TEST_CASE("Light that is the same from everywhere is one colour at every level",
          "[gfx][sky_light]") {
  const auto device = open_device({.validation = Validation::Required});
  // Each a number a half-float holds exactly.
  const glm::vec3 colour{0.25F, 0.5F, 0.75F};

  {
    const SkyLight sky{*device,
                       Surroundings{.overhead = colour, .horizon = colour, .below = colour}};

    CHECK(sky.numbers().levels == SkyLight::plain_levels);
    CHECK(sky.reflections().size() == SkyLight::plain_size);
    CHECK(sky.sampler() != nullptr);
    for (std::uint32_t level = 0; level < SkyLight::plain_levels; ++level) {
      const CubeImage held = sky.reflections().read_back(level);
      CHECK(held.size == SkyLight::plain_size >> level);
      CHECK(std::ranges::all_of(held.pixels, [&](glm::vec3 pixel) { return pixel == colour; }));
    }
    // A matt surface is that colour whichever way it faces.
    check_close(matt_light_on(sky.numbers().matt, {0.0F, 1.0F, 0.0F}), colour, 0.002F);
    check_close(matt_light_on(sky.numbers().matt, glm::normalize(glm::vec3{1.0F, -2.0F, 0.5F})),
                colour, 0.002F);
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A sky of three colours is held sharp at the first level and blurred after",
          "[gfx][sky_light]") {
  const auto device = open_device({.validation = Validation::Required});
  const Surroundings surroundings{.overhead = {0.10F, 0.25F, 0.70F},
                                  .horizon = {0.60F, 0.65F, 0.70F},
                                  .below = {0.12F, 0.10F, 0.08F}};

  const SkyLight sky{*device, surroundings};

  // The first level is the sky itself: straight up, straight down, and level.
  const CubeImage sharp = sky.reflections().read_back(0);
  check_close(sharp.towards({0.0F, 1.0F, 0.0F}), surroundings.overhead, 0.05F);
  check_close(sharp.towards({0.0F, -1.0F, 0.0F}), surroundings.below, 0.05F);
  check_close(sharp.towards({0.0F, 0.0F, -1.0F}), surroundings.horizon, 0.1F);
  // The last is so blurred that the horizon's red, of which there is little
  // overhead or below, has spread into both. Up is still bluer than down.
  const CubeImage rough = sky.reflections().read_back(SkyLight::plain_levels - 1);
  const glm::vec3 up = rough.towards({0.0F, 1.0F, 0.0F});
  const glm::vec3 down = rough.towards({0.0F, -1.0F, 0.0F});
  CHECK(up.x > surroundings.overhead.x + 0.05F);
  CHECK(down.x > surroundings.below.x + 0.05F);
  CHECK(up.x < surroundings.horizon.x);
  CHECK(up.z > down.z + 0.1F);
  // The numbers for matt surfaces are those of the same sky, worked out apart.
  const MattLight apart = matt_light(
      make_cube(SkyLight::plain_size, [&](glm::vec3 from) { return surroundings.towards(from); }));
  CHECK(sky.numbers().matt == apart);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A sky light can be made from any picture of the surroundings", "[gfx][sky_light]") {
  const auto device = open_device({.validation = Validation::Required});
  const CubeImage picture =
      make_cube(8, [](glm::vec3 from) { return glm::vec3{from.x > 0.0F ? 4.0F : 0.5F}; });

  const SkyLight sky{*device, picture, 3};

  CHECK(sky.numbers().levels == 3);
  CHECK(sky.reflections().size() == 8);
  CHECK(sky.reflections().read_back(0).pixels == picture.pixels);
  CHECK_THROWS_AS((SkyLight{*device, picture, 0}), Error);
  CHECK_THROWS_AS((SkyLight{*device, picture, 5}), Error);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The colours of the surroundings must be light", "[gfx][sky_light]") {
  const auto device = open_device({.validation = Validation::Required});
  const glm::vec3 grey{0.5F};

  for (const float bad :
       {-0.1F, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
    for (int channel = 0; channel < 3; ++channel) {
      glm::vec3 colour = grey;
      colour[channel] = bad;
      CHECK_THROWS_AS(
          (SkyLight{*device, Surroundings{.overhead = colour, .horizon = grey, .below = grey}}),
          Error);
      CHECK_THROWS_AS(
          (SkyLight{*device, Surroundings{.overhead = grey, .horizon = colour, .below = grey}}),
          Error);
      CHECK_THROWS_AS(
          (SkyLight{*device, Surroundings{.overhead = grey, .horizon = grey, .below = colour}}),
          Error);
    }
  }
  // Brighter than white is fine, and so is no light at all.
  CHECK_NOTHROW((SkyLight{*device, Surroundings{.overhead = glm::vec3{30.0F},
                                                .horizon = glm::vec3{30.0F},
                                                .below = glm::vec3{30.0F}}}));
  CHECK_NOTHROW((SkyLight{*device, Surroundings{}}));
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Light too bright for the cube map is taken as the brightest it holds",
          "[gfx][sky_light]") {
  const auto device = open_device({.validation = Validation::Required});
  const glm::vec3 up{0.0F, 1.0F, 0.0F};
  const glm::vec3 brightest{largest_half_float};

  SECTION("for plain surroundings, one colour or three") {
    const SkyLight even{*device, Surroundings::even(glm::vec3{1.0e6F})};
    const SkyLight three{*device, Surroundings{.overhead = glm::vec3{1.0e6F},
                                               .horizon = glm::vec3{2.0F},
                                               .below = glm::vec3{1.0F}}};
    // The reflections stop at the brightest a half-float holds, and the matt
    // light is that of the same surroundings, not of the brighter ones asked
    // for: one part of the lighting does not outrun the other.
    CHECK(even.reflections().read_back(0).towards(up) == brightest);
    check_close(matt_light_on(even.numbers().matt, up) / largest_half_float, glm::vec3{1.0F},
                0.001F);
    CHECK(three.reflections().read_back(0).towards(up).x <= largest_half_float);
    CHECK(three.numbers().matt == SkyLight{*device, Surroundings{.overhead = brightest,
                                                                 .horizon = glm::vec3{2.0F},
                                                                 .below = glm::vec3{1.0F}}}
                                      .numbers()
                                      .matt);
  }
  SECTION("and for a picture") {
    const auto lit_from_above = [](float brightness) {
      return make_cube(
          8, [=](glm::vec3 from) { return glm::vec3{from.y > 0.0F ? brightness : 1.0F}; });
    };
    const SkyLight too_bright{*device, lit_from_above(1.0e6F), 3};
    const SkyLight as_bright_as_held{*device, lit_from_above(largest_half_float), 3};

    CHECK(too_bright.numbers().matt == as_bright_as_held.numbers().matt);
    for (std::uint32_t level = 0; level < 3; ++level) {
      CHECK(too_bright.reflections().read_back(level).pixels ==
            as_bright_as_held.reflections().read_back(level).pixels);
    }
  }
  CHECK(device->validation_message_count() == 0);
}
