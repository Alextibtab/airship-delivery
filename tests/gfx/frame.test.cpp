#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;

TEST_CASE("The frame constants are laid out as the shader declares them", "[gfx][frame]") {
  // The shader declares the same struct and reads these bytes as they are.
  // A matrix, fifteen groups of four floats, a matrix for each of the sun's
  // maps, five groups more, and a last matrix.
  STATIC_CHECK(most_cascades == 4);
  // Then the point lights' count, the second light (two groups of four),
  // and two groups of four for each point light.
  // Then the surroundings' tint, the reach of the air in front, and the
  // camera's matrix turned round. And last, three groups of four for the
  // clouds' shade.
  STATIC_CHECK(sizeof(FrameConstants) == (16 + 15 * 4 + 4 * 16 + 5 * 4 + 16 + 4 + 8 +
                                          most_point_lights * 8 + 4 + 4 + 16 + 12) *
                                             sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, cloud_drift) ==
               (220 + most_point_lights * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, cloud_shade) ==
               (212 + most_point_lights * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, from_screen) ==
               (196 + most_point_lights * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, air_in_front) ==
               (192 + most_point_lights * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, surroundings_tint) ==
               (188 + most_point_lights * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, light_count) == 176 * sizeof(float));
  // Under a sky the GPU copies the nine numbers of matt light straight into
  // the frame's values, to the place FrameUniforms says they are at.
  CHECK(FrameUniforms::matt_light_offset() == offsetof(FrameConstants, matt_light));
  STATIC_CHECK(sizeof(FrameConstants::matt_light) == 9 * sizeof(glm::vec4));
  STATIC_CHECK(offsetof(FrameConstants, towards_second) == 180 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, second_colour) == 184 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, light_places) == 188 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, light_colours) ==
               (188 + most_point_lights * 4) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, view_before) == 160 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, bump_strength) == 72 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, world_to_map) == 76 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, shadow) == 140 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, ahead) == 144 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, map_pixel) == 148 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, map_from) == 152 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, map_to) == 156 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, matt_light) == 32 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, roughest_level) == 68 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, eye) == 24 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, time) == 28 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, towards_sun) == 16 * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, sun_colour) == 20 * sizeof(float));
  STATIC_CHECK(std::is_trivially_copyable_v<FrameConstants>);
}

TEST_CASE("The sun's direction is made one unit long for the shader", "[gfx][frame]") {
  const Sun sun{
      .towards = {0.0F, 3.0F, 4.0F},
      .colour = {0.5F, 0.6F, 0.7F},
  };

  const FrameConstants constants = FrameConstants::from(
      {.view_projection = glm::mat4{2.0F}, .eye = {7.0F, 8.0F, 9.0F}, .time = 12.5F}, sun);
  CHECK(constants.eye == glm::vec4{7.0F, 8.0F, 9.0F, 0.0F});
  CHECK(constants.time == glm::vec4{12.5F, 0.0F, 0.0F, 0.0F});

  CHECK(constants.view_projection == glm::mat4{2.0F});
  CHECK(glm::distance(constants.towards_sun, glm::vec4{0.0F, 0.6F, 0.8F, 0.0F}) < 1e-6F);
  CHECK(constants.sun_colour == glm::vec4{0.5F, 0.6F, 0.7F, 0.0F});
}

TEST_CASE("The sun's direction may be very long or very short", "[gfx][frame]") {
  // Squared as floats, the first of these is infinite and the second is zero.
  // Neither is a direction with no length.
  const float longest = std::numeric_limits<float>::max();
  const float shortest = std::numeric_limits<float>::denorm_min();
  const auto towards = [](glm::vec3 direction) {
    return FrameConstants::from({}, Sun{.towards = direction}).towards_sun;
  };

  CHECK(towards({1e20F, 0.0F, 0.0F}) == glm::vec4{1.0F, 0.0F, 0.0F, 0.0F});
  CHECK(towards({0.0F, -1e-30F, 0.0F}) == glm::vec4{0.0F, -1.0F, 0.0F, 0.0F});
  CHECK(towards({0.0F, 0.0F, shortest}) == glm::vec4{0.0F, 0.0F, 1.0F, 0.0F});
  const float half = std::sqrt(0.5F);
  CHECK(glm::distance(towards({longest, 0.0F, -longest}), glm::vec4{half, 0.0F, -half, 0.0F}) <
        1e-6F);
}

TEST_CASE("Sky angles are a compass bearing and a height above the horizon", "[gfx][frame]") {
  const auto quarter = glm::half_pi<float>();
  const auto points = [](SkyAngles angles, glm::vec3 expected) {
    return glm::distance(direction_towards(angles), expected) < 1e-6F;
  };

  // North is -Z, the way the camera looks by default, and east is +X.
  CHECK(points({.bearing = 0.0F, .elevation = 0.0F}, {0.0F, 0.0F, -1.0F}));
  CHECK(points({.bearing = quarter, .elevation = 0.0F}, {1.0F, 0.0F, 0.0F}));
  CHECK(points({.bearing = 2.0F * quarter, .elevation = 0.0F}, {0.0F, 0.0F, 1.0F}));
  CHECK(points({.bearing = 3.0F * quarter, .elevation = 0.0F}, {-1.0F, 0.0F, 0.0F}));
  // Overhead, whatever the bearing.
  CHECK(points({.bearing = 1.0F, .elevation = quarter}, {0.0F, 1.0F, 0.0F}));
  // Half way up in the north-east.
  const float half = std::sqrt(0.5F);
  CHECK(points({.bearing = quarter / 2.0F, .elevation = quarter / 2.0F}, {0.5F, half, -0.5F}));
}

TEST_CASE("A direction's sky angles lead back to it", "[gfx][frame]") {
  // Of any length: only the direction counts.
  const SkyAngles west = sky_angles({-3.0F, 0.0F, 0.0F});
  CHECK(std::abs(west.bearing - 3.0F * glm::half_pi<float>()) < 1e-6F);
  CHECK(std::abs(west.elevation) < 1e-6F);

  // The sun the game starts with is in the south-east, a little over half
  // way up.
  const Sun sun;
  const SkyAngles angles = sky_angles(sun.towards);
  CHECK(std::abs(glm::degrees(angles.bearing) - 145.0F) < 0.1F);
  CHECK(std::abs(glm::degrees(angles.elevation) - 52.7F) < 0.1F);
  CHECK(glm::distance(direction_towards(angles), glm::normalize(sun.towards)) < 1e-6F);

  // The last two are a hair off straight up and straight down. Made one unit
  // long, their height rounds to exactly 1, so the height must not be taken
  // from that.
  for (const glm::vec3 direction :
       {glm::vec3{0.2F, -0.9F, 0.4F}, glm::vec3{-5.0F, 0.1F, -2.0F}, glm::vec3{0.0F, 0.0F, -1.0F},
        glm::vec3{1.0F, 10000.0F, 0.0F}, glm::vec3{-3.0F, -20000.0F, 4.0F}}) {
    const SkyAngles there = sky_angles(direction);
    CHECK(there.bearing >= 0.0F);
    CHECK(there.bearing < glm::two_pi<float>());
    CHECK(glm::distance(direction_towards(there), glm::normalize(direction)) < 1e-6F);
  }

  // Very long and very short directions are directions like any other.
  const SkyAngles far_east = sky_angles({1e20F, 0.0F, 0.0F});
  CHECK(std::abs(far_east.bearing - glm::half_pi<float>()) < 1e-6F);
  CHECK(std::abs(far_east.elevation) < 1e-6F);
  const SkyAngles barely_up = sky_angles({0.0F, 1e-30F, -1e-30F});
  CHECK(std::abs(barely_up.bearing) < 1e-6F);
  CHECK(std::abs(barely_up.elevation - glm::quarter_pi<float>()) < 1e-6F);

  // Straight up has no bearing; 0 is given.
  const SkyAngles overhead = sky_angles({0.0F, 2.0F, 0.0F});
  CHECK(overhead.bearing == 0.0F);
  CHECK(std::abs(overhead.elevation - glm::half_pi<float>()) < 1e-6F);

  CHECK_THROWS_WITH(sky_angles({0.0F, 0.0F, 0.0F}), ContainsSubstring("no length"));
}

TEST_CASE("A sun with no direction is refused", "[gfx][frame]") {
  CHECK_THROWS_WITH(FrameConstants::from({}, Sun{.towards = {0.0F, 0.0F, 0.0F}}),
                    ContainsSubstring("needs a direction"));
  const float not_a_number = std::numeric_limits<float>::quiet_NaN();
  CHECK_THROWS_AS(FrameConstants::from({}, Sun{.towards = {not_a_number, 1.0F, 0.0F}}), Error);
  const float endless = std::numeric_limits<float>::infinity();
  CHECK_THROWS_AS(FrameConstants::from({}, Sun{.towards = {0.0F, endless, 0.0F}}), Error);
}

TEST_CASE("The frame constants hold the way back from the screen", "[gfx][frame]") {
  // A camera's matrix: any that can be turned round will do.
  glm::mat4 camera{0.0F};
  camera[0][0] = 0.7F;
  camera[1][1] = -1.3F;
  camera[2][3] = -1.0F;
  camera[3][2] = 0.1F;
  camera[3][0] = 4.0F;
  const FrameConstants constants = FrameConstants::from({.view_projection = camera}, Sun{});
  // The way back gives places as they are from the camera (the tests below).
  // No place was given for the camera here, so it is taken to stand at the
  // world's middle, and a place taken to the screen and back is where it was.
  const glm::vec4 place{3.0F, -2.0F, -40.0F, 1.0F};
  const glm::vec4 back = constants.from_screen * (constants.view_projection * place);
  CHECK(glm::distance(back / back.w, place) < 1e-3F);
}

namespace {

// A camera's matrix as the game makes one, in 32-bit numbers: a lens as
// perspective_projection in airship.scene writes it (depth is the near
// plane's distance, 10 cm, over the place's), a camera turned to look down
// and aside, and the camera's place.
glm::mat4 camera_at(glm::vec3 eye) {
  glm::mat4 lens{0.0F};
  lens[0][0] = 0.97F;
  lens[1][1] = -1.73F;
  lens[2][3] = -1.0F;
  lens[3][2] = 0.1F;
  const glm::mat4 turn =
      glm::rotate(glm::rotate(glm::mat4{1.0F}, 0.3F, glm::vec3{1.0F, 0.0F, 0.0F}), -1.1F,
                  glm::vec3{0.0F, 1.0F, 0.0F});
  return lens * turn * glm::translate(glm::mat4{1.0F}, -eye);
}

// The way a place on the screen looks, a length of 1: what the way back from
// the screen gives for a depth of 0, as the shaders take it.
glm::vec3 line_of_sight(const glm::mat4 &from_screen, glm::vec2 screen) {
  return glm::normalize(glm::vec3{from_screen * glm::vec4{screen, 0.0F, 1.0F}});
}

} // namespace

TEST_CASE("The way back from the screen gives places as they are from the camera", "[gfx][frame]") {
  const glm::vec3 eye{300.0F, 40.0F, -20.0F};
  const glm::vec3 from_camera{3.0F, -2.0F, -40.0F};
  const glm::mat4 camera = camera_at(eye);
  const glm::mat4 back = from_screen_about(camera, eye);
  const glm::vec4 place = back * (camera * glm::vec4{eye + from_camera, 1.0F});
  CHECK(glm::distance(glm::vec3{place} / place.w, from_camera) < 1e-3F);
  // The frame's constants hold the same matrix.
  CHECK(FrameConstants::from({.view_projection = camera, .eye = eye}, Sun{}).from_screen == back);
}

TEST_CASE("A pixel's line of sight is the same wherever in the world the camera stands",
          "[gfx][frame]") {
  // What issue #381 was: 5 km up, the lines of sight were several pixels
  // out, because they were found by taking the camera's place from a place
  // 20 cm in front of it. A pixel of a picture 2160 high with this lens is
  // 0.00054 of a radian; a hundredth of one is asked for here, from 5 km up
  // and from 100 km out, at the picture's middle, its corners and between.
  const float pixel = 2.0F / (1.73F * 2160.0F);
  const glm::mat4 at_the_middle = from_screen_about(camera_at(glm::vec3{0.0F}), glm::vec3{0.0F});
  for (const glm::vec3 eye : {glm::vec3{-267.23932F, 5378.4863F, -1684.3765F},
                              glm::vec3{100'000.0F, 10'000.0F, -100'000.0F}}) {
    const glm::mat4 far_out = from_screen_about(camera_at(eye), eye);
    for (const glm::vec2 screen :
         {glm::vec2{0.0F, 0.0F}, glm::vec2{-1.0F, -1.0F}, glm::vec2{1.0F, 1.0F},
          glm::vec2{0.37F, -0.81F}, glm::vec2{-0.0003F, 0.0005F}}) {
      CAPTURE(eye.y, screen.x, screen.y);
      const float apart = glm::length(
          glm::cross(line_of_sight(far_out, screen), line_of_sight(at_the_middle, screen)));
      CHECK(apart < 0.01F * pixel);
    }
  }
}

TEST_CASE("Far from the world's middle, a place near the camera comes back to within centimetres",
          "[gfx][frame]") {
  // The matrix the game makes has the camera's place in it, rounded to what
  // 32 bits hold: 100 km out, to the nearest 8 mm. That much is lost before
  // the way back is made, and no more may be lost in making it. The place is
  // taken to the screen in 64-bit numbers here, so that the test's own sums
  // lose nothing.
  const glm::vec3 eye{100'000.0F, 10'000.0F, -100'000.0F};
  // In front of this camera, as its positive `w` below says: a place behind
  // it would come back as well, at a depth below nothing that no pass reads.
  const glm::dvec3 from_camera{30.0, -12.0, -250.0};
  const glm::mat4 camera = camera_at(eye);
  const glm::dvec4 on_screen = glm::dmat4{camera} * glm::dvec4{glm::dvec3{eye} + from_camera, 1.0};
  REQUIRE(on_screen.w > 0.0);
  const glm::dvec4 place = glm::dmat4{from_screen_about(camera, eye)} * (on_screen / on_screen.w);
  CHECK(glm::distance(glm::dvec3{place} / place.w, from_camera) < 0.05);
}

TEST_CASE("The frame constants say the camera has not moved unless told", "[gfx][frame]") {
  glm::mat4 looking{1.0F};
  looking[3] = {1.0F, 2.0F, 3.0F, 4.0F};
  const FrameConstants constants = FrameConstants::from({.view_projection = looking}, Sun{});
  CHECK(constants.view_projection == looking);
  // Where everything was a frame ago is where it is: the renderer says
  // otherwise when it knows.
  CHECK(constants.view_before == looking);
}

TEST_CASE("The frame constants say whether to colour the maps' stretches", "[gfx][frame]") {
  // In the time's last number, which the shader reads as on above a half.
  CHECK(FrameConstants::from({}, Sun{}).time.w == 0.0F);
  CHECK(FrameConstants::from({.colour_stretches = true}, Sun{}).time.w == 1.0F);
  // And the view's own time is still in the first.
  CHECK(FrameConstants::from({.time = 2.5F, .colour_stretches = true}, Sun{}).time.x == 2.5F);
}

TEST_CASE("The frame constants carry how strongly bumps are applied", "[gfx][frame]") {
  // As each material was made, unless the view says otherwise.
  CHECK(FrameConstants::from({}, Sun{}).bump_strength == glm::vec4{1.0F, 0.0F, 0.0F, 0.0F});
  CHECK(FrameConstants{}.bump_strength == glm::vec4{1.0F, 0.0F, 0.0F, 0.0F});
  CHECK(FrameConstants::from({.bump_strength = 2.5F}, Sun{}).bump_strength ==
        glm::vec4{2.5F, 0.0F, 0.0F, 0.0F});
  // None at all is allowed: it draws every surface flat.
  CHECK(FrameConstants::from({.bump_strength = 0.0F}, Sun{}).bump_strength.x == 0.0F);

  // Below nothing would turn every bump into a dent, and a number that is
  // not one would light every surface with more of the same.
  CHECK_THROWS_WITH(FrameConstants::from({.bump_strength = -0.5F}, Sun{}),
                    ContainsSubstring("bumps"));
  CHECK_THROWS_AS(
      FrameConstants::from({.bump_strength = std::numeric_limits<float>::quiet_NaN()}, Sun{}),
      Error);
  CHECK_THROWS_AS(
      FrameConstants::from({.bump_strength = std::numeric_limits<float>::infinity()}, Sun{}),
      Error);
}

TEST_CASE("The frame constants carry what the shader needs to know of the sky", "[gfx][frame]") {
  SkyNumbers sky{.matt = {}, .levels = 5};
  for (std::size_t i = 0; i < sky.matt.size(); ++i) {
    const auto n = static_cast<float>(i);
    sky.matt[i] = {n, n + 0.25F, n + 0.5F};
  }

  const FrameConstants constants = FrameConstants::from({}, Sun{}, sky);

  for (std::size_t i = 0; i < sky.matt.size(); ++i) {
    CHECK(glm::vec3{constants.matt_light[i]} == sky.matt[i]);
    CHECK(constants.matt_light[i].w == 0.0F);
  }
  // The roughest of five copies is number 4, counting from 0.
  CHECK(constants.roughest_level == glm::vec4{4.0F, 0.0F, 0.0F, 0.0F});

  // With no sky given there is no light from it, and one copy, number 0.
  const FrameConstants none = FrameConstants::from({}, Sun{});
  CHECK(none.matt_light == std::array<glm::vec4, 9>{});
  CHECK(none.roughest_level.x == 0.0F);
  CHECK(FrameConstants::from({}, Sun{}, SkyNumbers{.matt = {}, .levels = 0}).roughest_level.x ==
        0.0F);
}

TEST_CASE("The frame's values live in one small buffer", "[gfx][frame]") {
  const auto device = open_device({.validation = Validation::Required});
  const vk::raii::DescriptorSetLayout layout = create_frame_layout(*device);
  const SkyLight sky{*device, Surroundings{}};
  const SkyLight another_sky{*device, Surroundings{.overhead = glm::vec3{1.0F},
                                                   .horizon = glm::vec3{1.0F},
                                                   .below = glm::vec3{1.0F}}};
  // The sun's map, which every frame's values point at.
  const vk::raii::DescriptorSetLayout material_layout = create_material_layout(*device);
  const SunMap shadows{
      *device,
      {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "shadow.spv"),
       .pixels = 16,
       .frame_layout = *layout,
       .material_layout = *material_layout}};
  const PlainAir no_air{*device};
  const PlainShade no_shade{*device};
  const auto before = memory_usage(*device).allocations;

  {
    FrameUniforms frame{*device,          *layout,         sky,
                        shadows.source(), no_air.source(), no_shade.source()};
    CHECK(memory_usage(*device).allocations == before + 1);
    // Pointed at another sky, with nothing made or freed.
    frame.show(another_sky);
    CHECK(memory_usage(*device).allocations == before + 1);

    // Written every frame, with nothing made or freed.
    frame.write({.view_projection = glm::mat4{2.0F}});
    frame.write({.view_projection = glm::mat4{3.0F}});
    CHECK(memory_usage(*device).allocations == before + 1);
  }

  CHECK(memory_usage(*device).allocations == before);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Without air the sun lights the scene as it is given", "[gfx][frame][sky]") {
  const Sun sun{};
  const Sun lit = sun_on_scene(sun, {0.0F, 100.0F, 0.0F});
  CHECK(lit.colour == sun.colour);
  CHECK(lit.towards == sun.towards);
}

TEST_CASE("With air the sun's light on the scene is what gets through it", "[gfx][frame][sky]") {
  Sun sun{};
  sun.air = Atmosphere{};
  sun.colour = glm::vec3{1.0F};
  // Straight overhead, seen from the ground: as worked out by hand for the
  // atmosphere's tests (tests/gfx/atmosphere.test.cpp), 94.0% of red light
  // and 76.2% of blue.
  sun.towards = {0.0F, 1.0F, 0.0F};
  const Sun overhead = sun_on_scene(sun, {0.0F, 0.0F, 0.0F});
  CHECK_THAT(overhead.colour.r, Catch::Matchers::WithinAbs(0.940, 0.001));
  CHECK_THAT(overhead.colour.b, Catch::Matchers::WithinAbs(0.762, 0.001));
  // Its direction is not changed.
  CHECK(overhead.towards == sun.towards);

  // Low in the sky it is redder: far more of its blue is lost than of its
  // red.
  sun.towards = direction_towards({.bearing = 0.0F, .elevation = glm::radians(5.0F)});
  const Sun low = sun_on_scene(sun, {0.0F, 0.0F, 0.0F});
  CHECK(low.colour.r / low.colour.b > 2.0F * (overhead.colour.r / overhead.colour.b));
  CHECK(low.colour.g < overhead.colour.g);

  // Below the horizon none gets through.
  sun.towards = direction_towards({.bearing = 0.0F, .elevation = glm::radians(-5.0F)});
  CHECK(sun_on_scene(sun, {0.0F, 0.0F, 0.0F}).colour == glm::vec3{0.0F});
}

TEST_CASE("The style says how much the air colours the sunlight", "[gfx][frame][sky]") {
  Sun sun{};
  sun.air = Atmosphere{};
  sun.colour = glm::vec3{1.0F};
  sun.towards = {0.0F, 1.0F, 0.0F};
  const glm::vec3 through = sun_on_scene(sun, {}).colour;
  sun.style.air_on_sunlight = 0.0F;
  CHECK(sun_on_scene(sun, {}).colour == glm::vec3{1.0F});
  // Halfway: half the light the air takes out.
  sun.style.air_on_sunlight = 0.5F;
  const glm::vec3 half = sun_on_scene(sun, {}).colour;
  for (int part = 0; part < 3; ++part) {
    CHECK_THAT(half[part], Catch::Matchers::WithinAbs((1.0 + double{through[part]}) / 2.0, 1e-6));
  }
}

TEST_CASE("A very long direction to the sun lights the scene as a short one does",
          "[gfx][frame][sky]") {
  Sun sun{};
  sun.air = Atmosphere{};
  sun.towards = {0.0F, 1.0F, -1.0F};
  const glm::vec3 short_one = sun_on_scene(sun, {}).colour;
  // Squared in floats, this length would be infinite and its direction lost.
  sun.towards = {0.0F, 1e30F, -1e30F};
  CHECK(sun_on_scene(sun, {}).colour == short_one);
  sun.towards = glm::vec3{0.0F};
  CHECK_THROWS_WITH(sun_on_scene(sun, {}), Catch::Matchers::ContainsSubstring("no length"));
}

TEST_CASE("Air that cannot be worked out is refused before the sunlight is", "[gfx][frame][sky]") {
  Sun sun{};
  sun.air = Atmosphere{};
  sun.air->top_radius = std::numeric_limits<float>::quiet_NaN();
  sun.towards = {0.0F, 1.0F, 0.0F};
  CHECK_THROWS_WITH(sun_on_scene(sun, {}), Catch::Matchers::ContainsSubstring("ordinary number"));
}

TEST_CASE("The style keeps the light from sinking below a chosen height", "[gfx][frame][sky]") {
  Sun sun{};
  sun.air = Atmosphere{};
  sun.towards =
      direction_towards({.bearing = glm::radians(90.0F), .elevation = glm::radians(2.0F)});
  sun.style.lowest_light = glm::radians(10.0F);
  const Sun lit = sun_on_scene(sun, {});
  // On the same bearing, raised to 10 degrees.
  const SkyAngles angles = sky_angles(lit.towards);
  CHECK_THAT(angles.bearing, Catch::Matchers::WithinAbs(glm::radians(90.0), 1e-5));
  CHECK_THAT(angles.elevation, Catch::Matchers::WithinAbs(glm::radians(10.0), 1e-5));
  // Its colour is still the setting sun's: what gets through at 2 degrees.
  sun.style.lowest_light = 0.0F;
  CHECK(lit.colour == sun_on_scene(sun, {}).colour);
  // A sun already higher is left where it is.
  sun.towards = direction_towards({.bearing = 0.0F, .elevation = glm::radians(30.0F)});
  sun.style.lowest_light = glm::radians(10.0F);
  CHECK(sun_on_scene(sun, {}).towards == sun.towards);
}

TEST_CASE("A lowest light of nothing leaves a set sun where it is", "[gfx][frame][sky]") {
  Sun sun{};
  sun.air = Atmosphere{};
  sun.style.air_on_sunlight = 0.0F;
  sun.towards = direction_towards({.bearing = 0.0F, .elevation = glm::radians(-30.0F)});
  CHECK(sun_on_scene(sun, {}).towards == sun.towards);
}

TEST_CASE("The frame carries up to the most point lights there can be", "[gfx][frame][lights]") {
  std::vector<PointLight> lights(most_point_lights + 4);
  for (std::size_t i = 0; i < lights.size(); ++i) {
    lights[i].place = {static_cast<float>(i), 1.0F, 2.0F};
  }
  // A light with no reach or size and a colour below nothing is held to ones
  // the shader can use.
  lights[0].reach = 0.0F;
  lights[0].size = 0.0F;
  lights[0].colour = {-1.0F, 0.5F, 1.0F};
  const FrameConstants constants = FrameConstants::from({.lights = lights}, Sun{});
  CHECK(constants.light_count.x == static_cast<float>(most_point_lights));
  CHECK(constants.light_places.back() == glm::vec4{most_point_lights - 1, 1.0F, 2.0F, 10.0F});
  CHECK(constants.light_places[0].w > 0.0F);
  CHECK(constants.light_colours[0] == glm::vec4{0.0F, 0.5F, 1.0F, constants.light_colours[0].w});
  CHECK(constants.light_colours[0].w > 0.0F);
  CHECK(FrameConstants::from({}, Sun{}).light_count.x == 0.0F);
}

TEST_CASE("The moon lights the scene through the air as the sun does", "[gfx][frame][night]") {
  Sun sun{};
  CHECK(moon_on_scene(sun, {}).colour == glm::vec3{0.0F});
  sun.air = Atmosphere{};
  CHECK(moon_on_scene(sun, {}).colour == glm::vec3{0.0F});
  Moon moon{};
  moon.towards = {0.0F, 1.0F, 0.0F};
  moon.colour = glm::vec3{1.0F};
  // With all of the air's colouring, as a camera has it.
  moon.air_colour = 1.0F;
  sun.moon = moon;
  // Overhead from the ground: the hand-worked 94.0% of red and 76.2% of
  // blue (tests/gfx/atmosphere.test.cpp).
  const Moonlight overhead = moon_on_scene(sun, {});
  CHECK_THAT(overhead.colour.r, Catch::Matchers::WithinAbs(0.940, 0.001));
  CHECK_THAT(overhead.colour.b, Catch::Matchers::WithinAbs(0.762, 0.001));
  CHECK(overhead.towards == glm::vec3{0.0F, 1.0F, 0.0F});
  // With none of the air's colouring, as the eye has it by moonlight, the
  // air dims every colour alike: by how bright what gets through looks,
  // 0.2126 red + 0.7152 green + 0.0722 blue of it.
  sun.moon->air_colour = 0.0F;
  const glm::vec3 grey = moon_on_scene(sun, {}).colour;
  const float expected =
      (0.2126F * overhead.colour.r) + (0.7152F * overhead.colour.g) + (0.0722F * overhead.colour.b);
  for (int part = 0; part < 3; ++part) {
    CHECK_THAT(grey[part], Catch::Matchers::WithinAbs(static_cast<double>(expected), 1e-5));
  }
  sun.moon->air_on_moonlight = 0.0F;
  CHECK(moon_on_scene(sun, {}).colour == glm::vec3{1.0F});
}

TEST_CASE("The stars fade in between two heights of the sun", "[gfx][frame][night]") {
  Stars stars{};
  stars.gone_above = glm::radians(-2.0F);
  stars.full_below = glm::radians(-12.0F);
  CHECK(stars_shown(stars, glm::radians(10.0F)) == 0.0F);
  CHECK(stars_shown(stars, glm::radians(-2.0F)) == 0.0F);
  CHECK(stars_shown(stars, glm::radians(-12.0F)) == 1.0F);
  CHECK(stars_shown(stars, glm::radians(-40.0F)) == 1.0F);
  // Halfway, half: the smooth step's middle.
  CHECK_THAT(stars_shown(stars, glm::radians(-7.0F)), Catch::Matchers::WithinAbs(0.5, 1e-5));
}

TEST_CASE("The frame's values say where the clouds' shade lies", "[gfx][frame][cloud-shade]") {
  const glm::vec3 eye{1234.5F, 300.0F, -987.25F};
  Sun sun{};
  sun.clouds = CloudLayer{.base = 900.0F, .height = 1500.0F, .cover = 0.3F};
  const ShadePlace layer = shade_place(sun, eye);
  // The middle of the picture is over the camera, exactly.
  CHECK(layer.shade.x == eye.x);
  CHECK(layer.shade.y == eye.z);
  CHECK(layer.shade.z == 1.0F / cloud_shade_across);
  // Past its edges, the share of the sky that is not cloud.
  CHECK(layer.shade.w == 0.7F);
  CHECK(layer.heights.x == 900.0F);
  CHECK(layer.heights.y == 2400.0F);
  CHECK(layer.heights.z == cloud_shade_across / static_cast<float>(cloud_shade_size));

  // One cloud as well: the lowest base and the highest top of the two.
  sun.cloud = Cloud{.centre = {0.0F, 3000.0F, 0.0F}, .size = {2000.0F, 1000.0F, 2000.0F}};
  const ShadePlace both = shade_place(sun, eye);
  CHECK(both.heights.x == 900.0F);
  CHECK(both.heights.y == 3500.0F);
  CHECK(both.shade.w == 0.7F);
  // One alone leaves the sky past the picture clear.
  sun.clouds.reset();
  const ShadePlace one = shade_place(sun, eye);
  CHECK(one.heights.x == 2500.0F);
  CHECK(one.heights.y == 3500.0F);
  CHECK(one.shade.w == 1.0F);

  // Clouds put partly under the ground have their base at the ground, which
  // is where the picture begins to count them, and ones wholly under it a
  // base just below their top.
  Sun sunk{};
  sunk.clouds = CloudLayer{.base = -500.0F, .height = 1000.0F};
  CHECK(shade_place(sunk, eye).heights.x == 0.0F);
  CHECK(shade_place(sunk, eye).heights.y == 500.0F);
  sunk.clouds = CloudLayer{.base = -3000.0F, .height = 1500.0F};
  CHECK(shade_place(sunk, eye).heights.x == -1501.0F);
  CHECK(shade_place(sunk, eye).heights.y == -1500.0F);
  sunk.clouds.reset();
  sunk.cloud = Cloud{.centre = {0.0F, 100.0F, 0.0F}, .size = {2000.0F, 1000.0F, 2000.0F}};
  CHECK(shade_place(sunk, eye).heights.x == 0.0F);
  CHECK(shade_place(sunk, eye).heights.y == 600.0F);

  // With no clouds their heights are above anything there is, so that every
  // place counts as below them, and all of the sun gets through past the
  // picture.
  const ShadePlace none = shade_place(Sun{}, eye);
  CHECK(none.heights.x > 1e7F);
  CHECK(none.heights.y > none.heights.x);
  CHECK(none.heights.z == layer.heights.z);
  CHECK(none.shade == glm::vec4{eye.x, eye.z, 1.0F / cloud_shade_across, 1.0F});
  // What the frame's values hold before any frame is made is the same
  // picture, over the middle of the world.
  CHECK(FrameConstants{}.cloud_shade == glm::vec4{0.0F, 0.0F, 1.0F / cloud_shade_across, 1.0F});
  CHECK(FrameConstants{}.cloud_heights == shade_place(Sun{}, glm::vec3{0.0F}).heights);
  // A camera whose place is not a number has the picture there too.
  const float no_number = std::numeric_limits<float>::quiet_NaN();
  CHECK(shade_place(sun, {no_number, 300.0F, 5.0F}).shade.x == 0.0F);
  CHECK(shade_place(sun, {no_number, 300.0F, 5.0F}).shade.y == 0.0F);
  CHECK(shade_place(sun, {5.0F, 300.0F, std::numeric_limits<float>::infinity()}).shade.x == 0.0F);

  // And a frame's values are given these.
  const FrameConstants constants = FrameConstants::from({.eye = eye}, sun);
  CHECK(constants.cloud_shade == one.shade);
  CHECK(constants.cloud_heights == one.heights);
}

TEST_CASE("The clouds' shade goes with the layer as the wind carries it",
          "[gfx][frame][cloud-shade]") {
  const glm::vec3 eye{1234.5F, 300.0F, -987.25F};
  // A quarter turn from north is east, and half a turn south.
  const float quarter = std::numbers::pi_v<float> / 2.0F;
  Sun sun{};
  sun.clouds = CloudLayer{.towards = quarter, .speed = 8.0F};
  CHECK_THAT(drift_of(*sun.clouds).x, Catch::Matchers::WithinAbs(8.0, 0.01));
  CHECK_THAT(drift_of(*sun.clouds).y, Catch::Matchers::WithinAbs(0.0, 1e-5));
  // Nothing at the start, and 8 m for each second after it.
  CHECK(shade_place(sun, eye).drift == glm::vec4{0.0F});
  CHECK_THAT(shade_place(sun, eye, 100.0F).drift.x, Catch::Matchers::WithinAbs(800.0, 0.01));
  CHECK_THAT(shade_place(sun, eye, 100.0F).drift.y, Catch::Matchers::WithinAbs(0.0, 1e-3));
  // Whole widths of the picture are taken off: 5010 s is 40 km and 80 m.
  CHECK_THAT(shade_place(sun, eye, 5010.0F).drift.x, Catch::Matchers::WithinAbs(80.0, 0.01));
  // Southwards is +Z, and a wind blowing the other way is not left negative.
  sun.clouds->towards = 2.0F * quarter;
  CHECK_THAT(shade_place(sun, eye, 10.0F).drift.y, Catch::Matchers::WithinAbs(80.0, 0.01));
  sun.clouds->towards = 0.0F;
  CHECK_THAT(shade_place(sun, eye, 10.0F).drift.y,
             Catch::Matchers::WithinAbs(double{cloud_shade_across} - 80.0, 0.01));
  // A wind asked to blow backwards does not blow, as for the clouds
  // themselves, and numbers that are not numbers move nothing.
  sun.clouds->speed = -5.0F;
  CHECK(shade_place(sun, eye, 10.0F).drift == glm::vec4{0.0F});
  sun.clouds->speed = std::numeric_limits<float>::quiet_NaN();
  CHECK(shade_place(sun, eye, 10.0F).drift == glm::vec4{0.0F});
  sun.clouds->speed = 8.0F;
  CHECK(shade_place(sun, eye, std::numeric_limits<float>::infinity()).drift == glm::vec4{0.0F});
  // One cloud alone stays where it is put, and so does no cloud at all.
  sun.clouds.reset();
  sun.cloud = Cloud{};
  CHECK(shade_place(sun, eye, 100.0F).drift == glm::vec4{0.0F});
  CHECK(shade_place(Sun{}, eye, 100.0F).drift == glm::vec4{0.0F});

  // And a frame's values are given it, by the frame's time.
  sun.clouds = CloudLayer{.towards = quarter, .speed = 8.0F};
  const FrameConstants constants = FrameConstants::from({.eye = eye, .time = 100.0F}, sun);
  CHECK(constants.cloud_drift == shade_place(sun, eye, 100.0F).drift);
}

TEST_CASE("The clouds' shade is drawn whole and then a strip a frame", "[gfx][cloud-shade]") {
  const Sun cloudy{.towards = {1.0F, 1.0F, 0.0F}, .clouds = CloudLayer{}};
  const glm::vec3 eye{100.0F, 200.0F, 300.0F};
  ShadeWatch watch;
  CHECK(watch.next(cloudy, eye) == std::nullopt);
  // Twice round, and on into a third time.
  for (std::uint32_t frame = 0; frame < 2 * cloud_shade_parts + 3; ++frame) {
    CAPTURE(frame);
    CHECK(watch.next(cloudy, eye) == frame % cloud_shade_parts);
  }
}

TEST_CASE("The clouds' shade is drawn whole when what is there is no longer right",
          "[gfx][cloud-shade]") {
  Sun sun{.towards = {1.0F, 1.0F, 0.0F}, .clouds = CloudLayer{}};
  glm::vec3 eye{0.0F, 200.0F, 0.0F};
  ShadeWatch watch;
  static_cast<void>(watch.next(sun, eye));
  // Part of the way round, so that starting again from strip 0 can be told
  // from going on.
  for (std::uint32_t part = 0; part < 3; ++part) {
    REQUIRE(watch.next(sun, eye) == part);
  }

  SECTION("when clouds come or go") {
    sun.clouds.reset();
    CHECK(watch.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 0);
    sun.cloud = Cloud{};
    CHECK(watch.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 0);
    sun.clouds = CloudLayer{};
    CHECK(watch.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 0);
    sun.cloud.reset();
    CHECK(watch.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 0);
  }
  SECTION("when the clouds are made different") {
    sun.clouds->seed = 2.0F;
    CHECK(watch.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 0);
    sun.clouds->cover = 0.8F;
    CHECK(watch.next(sun, eye) == std::nullopt);
    sun.cloud = Cloud{};
    static_cast<void>(watch.next(sun, eye));
    CHECK(watch.next(sun, eye) == 0);
    sun.cloud->centre.x += 1.0F;
    CHECK(watch.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 0);
  }
  SECTION("when the clock is put far forward, and not as it runs") {
    // An 8 m/s wind to the east: a sixtieth of a second at a time the clouds
    // have moved a few centimetres, and round the end of the picture's width
    // (40 km, at 5000 s) no further than that.
    sun.clouds->towards = std::numbers::pi_v<float> / 2.0F;
    sun.clouds->speed = 8.0F;
    float seconds = 4999.9F;
    CHECK(watch.next(sun, eye, seconds) == std::nullopt);
    for (std::uint32_t frame = 0; frame < 24; ++frame) {
      seconds += 1.0F / 60.0F;
      CAPTURE(frame);
      CHECK(watch.next(sun, eye, seconds) == frame % cloud_shade_parts);
    }
    // Twenty minutes on, the camera is under clouds 9.6 km from those.
    CHECK(watch.next(sun, eye, seconds + 1200.0F) == std::nullopt);
    CHECK(watch.next(sun, eye, seconds + 1200.0F) == 0);
  }
  SECTION("when the camera jumps, and not when it flies") {
    // Quicker than anything flies, and up, which moves no shade.
    eye += glm::vec3{50.0F, 9000.0F, -50.0F};
    CHECK(watch.next(sun, eye) == 3);
    eye.z += 5100.0F;
    CHECK(watch.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 0);
    eye.x -= 4900.0F;
    CHECK(watch.next(sun, eye) == 1);
  }
  SECTION("while the sun races, and not while it creeps") {
    // The tallest cloud's shade moves by a metre or so, a small part of a
    // pixel.
    sun.towards.x += 0.0005F;
    CHECK(watch.next(sun, eye) == 3);
    // By 24 m, frame after frame: whole every time.
    for (int frame = 0; frame < 3; ++frame) {
      sun.towards.x += 0.01F;
      CHECK(watch.next(sun, eye) == std::nullopt);
    }
    // Standing still again, or only given as a longer line the same way, it
    // is back to strips.
    CHECK(watch.next(sun, eye) == 0);
    sun.towards *= 3.0F;
    CHECK(watch.next(sun, eye) == 1);
    // The moon taking over from the sun is a jump like any other.
    sun.towards = {-1.0F, 0.5F, 0.0F};
    CHECK(watch.next(sun, eye) == std::nullopt);
  }
  SECTION("and under one cloud alone, with no layer") {
    sun.clouds.reset();
    sun.cloud = Cloud{};
    static_cast<void>(watch.next(sun, eye));
    CHECK(watch.next(sun, eye) == 0);
    sun.towards.x += 0.01F;
    CHECK(watch.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 0);
  }
  SECTION("but with no clouds a racing sun changes nothing") {
    sun.clouds.reset();
    static_cast<void>(watch.next(sun, eye));
    sun.towards = {-1.0F, 0.5F, 0.0F};
    CHECK(watch.next(sun, eye) == 0);
  }
}
