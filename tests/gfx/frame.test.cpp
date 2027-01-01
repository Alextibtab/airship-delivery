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
  // Then the reach of the air in front, and the camera's matrix turned
  // round. Then two groups of four for the clouds'
  // shade, and three for how the air dims what is seen through it. Then the
  // sea's waves: one group of four, and two for each train. Then one group
  // for whether shadows are found by rays, and one for how far the wind has
  // carried the clouds' shade. Then the ground under the sea: one group,
  // and three for each patch. Last one group for each splash.
  STATIC_CHECK(sizeof(FrameConstants) ==
               (16 + 15 * 4 + 4 * 16 + 5 * 4 + 16 + 4 + 8 + most_point_lights * 8 + 4 + 16 + 8 +
                12 + 4 + most_sea_waves * 8 + 4 + 4 + 4 + most_sea_bed_patches * 12 +
                most_sea_splashes * 4) *
                   sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, air_takes) ==
               (216 + most_point_lights * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, haze_takes) ==
               (220 + most_point_lights * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, ozone_takes) ==
               (224 + most_point_lights * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, sea_waves_around) ==
               (228 + most_point_lights * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, sea_waves) ==
               (232 + most_point_lights * 8) * sizeof(float));
  // The shader's own list has thirty-two places (shaders/frame-inputs.slang).
  STATIC_CHECK(most_sea_waves == 16);
  STATIC_CHECK(offsetof(FrameConstants, shadow_rays) ==
               (232 + most_point_lights * 8 + most_sea_waves * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, cloud_drift) ==
               (236 + most_point_lights * 8 + most_sea_waves * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, cloud_shade) ==
               (208 + most_point_lights * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, from_screen) ==
               (192 + most_point_lights * 8) * sizeof(float));
  STATIC_CHECK(offsetof(FrameConstants, air_in_front) ==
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

TEST_CASE("The frame constants carry how the air thins, or air that takes nothing",
          "[gfx][frame][air]") {
  // No sky: nothing is taken, and the heights are not nothing, since the
  // shader divides by them.
  const FrameConstants none = FrameConstants::from({}, Sun{});
  CHECK(none.air_takes == glm::vec4{0.0F, 0.0F, 0.0F, 1.0F});
  CHECK(none.haze_takes == glm::vec4{0.0F, 1.0F, 1.0F, 6360.0F});
  CHECK(none.ozone_takes == glm::vec4{0.0F});
  // The sky's air, as it is given.
  const Atmosphere air{};
  const FrameConstants sent = FrameConstants::from({}, Sun{.air = air});
  CHECK(sent.air_takes == glm::vec4{air.rayleigh_scattering, air.rayleigh_height});
  CHECK(sent.haze_takes == glm::vec4{air.mie_scattering + air.mie_absorption, air.mie_height,
                                     air.ozone_half_width, air.ground_radius});
  CHECK(sent.ozone_takes == glm::vec4{air.ozone_absorption, air.ozone_centre});
}

namespace {

// What gets through the air along a straight line, added up the slow way: in
// two hundred thousand steps, each with the air as it is at the step's
// middle, whose height is measured from a round planet's ground with no
// short cut. The world's own heights, at the two ends, are measured from the
// flat ground that touches the planet under the camera.
glm::dvec3 stepped_through(const Atmosphere &air, float from_height, float to_height,
                           float distance) {
  constexpr int steps = 200'000;
  // In doubles, so that the sum is the thing to trust.
  const auto from = static_cast<double>(from_height) / 1000.0;
  const auto to = static_cast<double>(to_height) / 1000.0;
  const auto km = static_cast<double>(distance) / 1000.0;
  const auto centre = static_cast<double>(air.ozone_centre);
  const auto half_width = static_cast<double>(air.ozone_half_width);
  const auto rayleigh_height = static_cast<double>(air.rayleigh_height);
  const auto mie_height = static_cast<double>(air.mie_height);
  const auto ground = static_cast<double>(air.ground_radius);
  const double haze =
      static_cast<double>(air.mie_scattering) + static_cast<double>(air.mie_absorption);
  // The camera is straight above the planet's centre, and the line goes
  // this far up and this far sideways.
  const double up = to - from;
  const double sideways = std::sqrt(std::max(km * km - up * up, 0.0));
  glm::dvec3 taken{0.0};
  for (int step = 0; step < steps; ++step) {
    const double along = (step + 0.5) / steps;
    const double height = std::hypot(ground + from + up * along, sideways * along) - ground;
    const double ozone = std::max(0.0, 1.0 - std::abs(height - centre) / half_width);
    taken += glm::dvec3{air.rayleigh_scattering} * std::exp(-height / rayleigh_height) +
             glm::dvec3{haze * std::exp(-height / mie_height)} +
             glm::dvec3{air.ozone_absorption} * ozone;
  }
  taken *= km / steps;
  return glm::exp(-taken);
}

} // namespace

TEST_CASE("A thin layer of ozone takes only from the lines of sight that pass through it",
          "[gfx][frame][air]") {
  using Catch::Matchers::WithinAbs;
  // Nothing in the air but ozone, in a layer 20 m thick with its middle 25
  // km up: the thinnest an atmosphere may have. Each colour is taken ten
  // times less than the one before, so that a sum that is out by much or by
  // little both show.
  Atmosphere thin{};
  thin.rayleigh_scattering = glm::vec3{0.0F};
  thin.mie_scattering = 0.0F;
  thin.mie_absorption = 0.0F;
  thin.ozone_absorption = {1.0F, 0.1F, 0.01F};
  thin.ozone_half_width = 0.01F;

  // A line that never enters the layer loses exactly nothing, however long
  // it is: one that starts above it and rises, and one that stays under it.
  // Added up as the difference of long sums from the camera, the first of
  // these came to a third of a kilometre of ozone that was not there.
  CHECK(air_lets_through(thin, 50'000.0F, 50'000.0F, 750'000.0F) == glm::vec3{1.0F});
  CHECK(air_lets_through(thin, 50'000.0F, 80'000.0F, 600'000.0F) == glm::vec3{1.0F});
  CHECK(air_lets_through(thin, 0.0F, 0.0F, 100'000.0F) == glm::vec3{1.0F});
  CHECK(air_lets_through(thin, 1400.0F, 0.0F, 45'000.0F) == glm::vec3{1.0F});

  // Up through it, down through it, level from the ground until the ground
  // has curved away 28 km beneath, along its middle, and in from above to
  // end inside it (over those 20 km the ground curves away 31 m, so the far
  // end is 1 m above the layer's middle).
  struct Sight {
    float from;
    float to;
    float distance;
  };
  const std::array sights{
      Sight{.from = 20'000.0F, .to = 30'000.0F, .distance = 100'000.0F},
      Sight{.from = 30'000.0F, .to = 20'000.0F, .distance = 60'000.0F},
      Sight{.from = 0.0F, .to = 0.0F, .distance = 600'000.0F},
      Sight{.from = 25'000.0F, .to = 25'000.0F, .distance = 100'000.0F},
      Sight{.from = 26'000.0F, .to = 24'970.0F, .distance = 20'000.0F},
  };
  for (const Sight &sight : sights) {
    CAPTURE(sight.from, sight.to, sight.distance);
    const glm::vec3 worked_out = air_lets_through(thin, sight.from, sight.to, sight.distance);
    const glm::dvec3 stepped = stepped_through(thin, sight.from, sight.to, sight.distance);
    CHECK(worked_out.r < 0.999F);
    for (int colour = 0; colour < 3; ++colour) {
      CAPTURE(colour);
      CHECK_THAT(worked_out[colour], WithinAbs(stepped[colour], 2e-3));
    }
  }
}

TEST_CASE("What gets through the air is the sum along the line of sight, without the steps",
          "[gfx][frame][air]") {
  using Catch::Matchers::WithinAbs;
  const Atmosphere air{};
  struct Sight {
    float from;
    float to;
    float distance;
  };
  // A few metres. Down to the sea from high up, as the far water is seen:
  // near, at the horizon a round planet would have, and far past it, where
  // the line has dipped towards the planet's ground and climbed away again.
  // Level, and nearly level. Steeply up, and straight up and down. And into,
  // along and out of the ozone's layer, whose middle is 25 km up.
  const std::array sights{
      Sight{.from = 10.0F, .to = 0.0F, .distance = 30.0F},
      Sight{.from = 1400.0F, .to = 0.0F, .distance = 6000.0F},
      Sight{.from = 1400.0F, .to = 0.0F, .distance = 20'000.0F},
      Sight{.from = 1400.0F, .to = 0.0F, .distance = 45'000.0F},
      Sight{.from = 0.0F, .to = 0.0F, .distance = 30'000.0F},
      Sight{.from = 0.0F, .to = 0.0F, .distance = 90'000.0F},
      Sight{.from = 2.0F, .to = 300.0F, .distance = 2500.0F},
      Sight{.from = 1400.0F, .to = 0.0F, .distance = 60'000.0F},
      Sight{.from = 1400.0F, .to = 0.0F, .distance = 134'000.0F},
      Sight{.from = 1400.0F, .to = 0.0F, .distance = 400'000.0F},
      Sight{.from = 1400.0F, .to = 0.0F, .distance = 800'000.0F},
      Sight{.from = 500.0F, .to = 500.0F, .distance = 10'000.0F},
      Sight{.from = 500.0F, .to = 500.5F, .distance = 10'000.0F},
      Sight{.from = 0.0F, .to = 0.0F, .distance = 250'000.0F},
      Sight{.from = 0.0F, .to = 9000.0F, .distance = 30'000.0F},
      Sight{.from = 3000.0F, .to = 0.0F, .distance = 3000.0F},
      Sight{.from = 0.0F, .to = 20'000.0F, .distance = 20'000.0F},
      Sight{.from = 5000.0F, .to = 18'000.0F, .distance = 100'000.0F},
      Sight{.from = 20'000.0F, .to = 30'000.0F, .distance = 200'000.0F},
      Sight{.from = 26'000.0F, .to = 26'004.0F, .distance = 300'000.0F},
      Sight{.from = 8000.0F, .to = 45'000.0F, .distance = 150'000.0F},
  };
  for (const Sight &sight : sights) {
    CAPTURE(sight.from, sight.to, sight.distance);
    const glm::vec3 worked_out = air_lets_through(air, sight.from, sight.to, sight.distance);
    const glm::dvec3 stepped = stepped_through(air, sight.from, sight.to, sight.distance);
    for (int colour = 0; colour < 3; ++colour) {
      CAPTURE(colour);
      CHECK_THAT(worked_out[colour], WithinAbs(stepped[colour], 5e-4));
    }
  }
  // Nothing in between hides nothing.
  CHECK(air_lets_through(air, 1400.0F, 0.0F, 0.0F) == glm::vec3{1.0F});
  CHECK(air_lets_through(air, 1400.0F, 0.0F, -5.0F) == glm::vec3{1.0F});
  // Below the ground counts as the ground.
  CHECK(air_lets_through(air, -50.0F, -3.0F, 5000.0F) ==
        air_lets_through(air, 0.0F, 0.0F, 5000.0F));
  // The air takes more of the blue than of the red.
  const glm::vec3 at_ten = air_lets_through(air, 1400.0F, 0.0F, 10'000.0F);
  CHECK(at_ten.r > at_ten.g);
  CHECK(at_ten.g > at_ten.b);
  // Looking along the sea from 1,400 m, each kilometre further hides more:
  // nothing levels off where a table would end.
  float before = 1.0F;
  for (int km = 1; km <= 300; ++km) {
    const float through = air_lets_through(air, 1400.0F, 0.0F, static_cast<float>(km) * 1000.0F).r;
    CHECK(through < before);
    before = through;
  }
  // But not without end, as it would over a flat planet. The furthest sea
  // is seen along a level line, which climbs out of the air: some of the red
  // still gets through, the same however much further the sea goes on, and
  // the same as along a level line that never meets the sea at all. That is
  // what lets the far sea take the colour of the sky at the horizon.
  const glm::vec3 far_sea = air_lets_through(air, 1400.0F, 0.0F, 4'000'000.0F);
  const glm::vec3 further = air_lets_through(air, 1400.0F, 0.0F, 8'000'000.0F);
  const glm::vec3 level = air_lets_through(air, 1400.0F, 1400.0F, 4'000'000.0F);
  CHECK(far_sea.r > 0.1F);
  CHECK(far_sea.r < 0.3F);
  CHECK_THAT(further.r, WithinAbs(double{far_sea.r}, 0.005));
  CHECK_THAT(level.r, WithinAbs(double{far_sea.r}, 0.005));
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

TEST_CASE("The sea's waves are sent as a way, a tightness, a rise and an angle",
          "[gfx][frame][waves]") {
  const std::array waves{
      // Going south-east, however long its way is written.
      SeaWave{.towards = {3.0F, 3.0F}, .length = 20.0F, .rise = 0.75F, .angle = 1.5F},
      // No wave at all: no length, no rise, no way, and numbers that are not
      // numbers or would give one.
      SeaWave{.length = 0.0F},
      SeaWave{.rise = 0.0F},
      SeaWave{.towards = {0.0F, 0.0F}},
      SeaWave{.length = std::numeric_limits<float>::quiet_NaN()},
      SeaWave{.rise = std::numeric_limits<float>::infinity()},
      SeaWave{.angle = std::numeric_limits<float>::quiet_NaN()},
      // And a length so short that two pi over it is too large for a float.
      SeaWave{.length = 1e-39F},
      // Going west, with a rise below nothing: a trough where a crest was.
      SeaWave{.towards = {-1.0F, 0.0F}, .length = 5.0F, .rise = -0.1F, .angle = 0.25F},
  };
  const FrameConstants sent =
      FrameConstants::from({.sea_waves = waves, .sea_waves_around = {40.0F, -70.0F}}, Sun{});
  CHECK(sent.sea_waves_around == glm::vec4{40.0F, -70.0F, 2.0F, 0.0F});
  const float half = std::sqrt(0.5F);
  CHECK(glm::distance(sent.sea_waves[0],
                      glm::vec4{half, half, glm::two_pi<float>() / 20.0F, 0.75F}) < 1e-6F);
  CHECK(sent.sea_waves[1] == glm::vec4{1.5F, 0.0F, 0.0F, 0.0F});
  CHECK(glm::distance(sent.sea_waves[2],
                      glm::vec4{-1.0F, 0.0F, glm::two_pi<float>() / 5.0F, -0.1F}) < 1e-6F);
  CHECK(sent.sea_waves[3] == glm::vec4{0.25F, 0.0F, 0.0F, 0.0F});
  CHECK(sent.sea_waves[4] == glm::vec4{0.0F});

  // No more than there is room for, the first ones given.
  std::vector<SeaWave> many(most_sea_waves + 3);
  for (std::size_t train = 0; train < many.size(); ++train) {
    many[train].angle = static_cast<float>(train);
  }
  const FrameConstants full = FrameConstants::from({.sea_waves = many}, Sun{});
  CHECK(full.sea_waves_around.z == static_cast<float>(most_sea_waves));
  CHECK(full.sea_waves[2 * most_sea_waves - 1].x == static_cast<float>(most_sea_waves - 1));

  // Trains that are no wave take up none of that room: a wave after a whole
  // frame's worth of them is still sent. So a frame is sent some waves
  // exactly when is_a_wave is true of any train, which is what the renderer
  // asks to choose how the sea is drawn.
  std::vector<SeaWave> late(most_sea_waves + 1, SeaWave{.rise = 0.0F});
  late.back() = SeaWave{.length = 9.0F};
  CHECK(std::ranges::none_of(late | std::views::take(most_sea_waves), is_a_wave));
  CHECK(is_a_wave(late.back()));
  CHECK(FrameConstants::from({.sea_waves = late}, Sun{}).sea_waves_around.z == 1.0F);
  // And each of the trains above that was not sent is no wave.
  for (std::size_t train = 1; train + 1 < waves.size(); ++train) {
    CAPTURE(train);
    CHECK_FALSE(is_a_wave(waves[train]));
  }
  CHECK(is_a_wave(waves.front()));
  CHECK(is_a_wave(waves.back()));

  // And none where none are given.
  CHECK(FrameConstants::from({}, Sun{}).sea_waves_around == glm::vec4{0.0F});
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
  const SeaBed no_bed{*device, SeaBedSource{}};
  const auto before = memory_usage(*device).allocations;

  {
    // Given no ground under the sea, it makes an empty one of its own.
    const FrameUniforms alone{*device,          *layout,         sky,
                              shadows.source(), no_air.source(), no_shade.source()};
    CHECK(memory_usage(*device).allocations == before + 2);
  }
  {
    FrameUniforms frame{*device,         *layout,           sky,    shadows.source(),
                        no_air.source(), no_shade.source(), &no_bed};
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

TEST_CASE("A frame's values are pointed at the scene's solids where the GPU follows rays",
          "[gfx][frame][solid]") {
  const std::array corners{
      Vertex{.position = {0.0F, 0.0F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}},
      Vertex{.position = {1.0F, 0.0F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}},
      Vertex{.position = {0.0F, 1.0F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}},
  };
  const std::array<std::uint32_t, 3> triangle{0, 1, 2};
  // Told not to follow rays comes first, so that it is tested on every GPU.
  for (const bool follows : {false, true}) {
    const auto device = open_device({.validation = Validation::Required, .trace_rays = follows});
    if (follows && !device->traces_rays()) {
      SKIP("This GPU does not follow rays.");
    }
    const vk::raii::DescriptorSetLayout layout = create_frame_layout(*device);
    const SkyLight sky{*device, Surroundings{}};
    const vk::raii::DescriptorSetLayout material_layout = create_material_layout(*device);
    const SunMap shadows{
        *device,
        {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "shadow.spv"),
         .pixels = 16,
         .frame_layout = *layout,
         .material_layout = *material_layout}};
    const PlainAir no_air{*device};
    const PlainShade no_shade{*device};
    FrameUniforms frame{*device,          *layout,         sky,
                        shadows.source(), no_air.source(), no_shade.source()};
    if (follows) {
      const Mesh mesh{*device, corners, triangle};
      const Solid solid{*device, mesh};
      SolidScene scene{*device};
      const std::array placed{PlacedSolid{.solid = solid.address()}};
      run_commands(*device,
                   [&](const vk::raii::CommandBuffer &commands) { scene.build(commands, placed); });
      frame.show_solids(scene.handle());
      // There is a place for one, but it cannot be pointed at nothing.
      CHECK_THROWS_WITH(frame.show_solids(nullptr), ContainsSubstring("were given none"));
    } else {
      // Its set has no place for one.
      CHECK_THROWS_WITH(frame.show_solids(nullptr), ContainsSubstring("does not follow rays"));
    }
    CHECK(device->validation_message_count() == 0);
  }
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
    // And 5000 s after that the wind has carried the layer one whole width
    // of the picture. The drift the shaders are handed is where it was, but
    // the clouds overhead are those from 40 km upwind, which are others.
    CHECK(watch.next(sun, eye, seconds + 6200.0F) == std::nullopt);
    CHECK(watch.next(sun, eye, seconds + 6200.0F) == 0);
  }
  SECTION("the fine picture's sooner than the wide one's") {
    // A watch each, asked together as the renderer asks them.
    ShadeWatch fine{cloud_shade_fine_across};
    static_cast<void>(fine.next(sun, eye));
    REQUIRE(fine.next(sun, eye) == 0);
    // 300 m is more than a hundredth of a picture 10 km wide, and less than
    // a hundredth of one 40 km wide.
    eye.z += 300.0F;
    CHECK(fine.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 3);
    CHECK(fine.next(sun, eye) == 0);
    // The tallest cloud's shade moved by some 5 m: a quarter of a pixel 20 m
    // wide, and a sixteenth of one 78 m wide.
    sun.towards.x += 0.002F;
    CHECK(fine.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 4);
  }
  SECTION("when a gap in time carries the picture off from under a cloud that stays") {
    sun.clouds->towards = std::numbers::pi_v<float> / 2.0F;
    sun.clouds->speed = 8.0F;
    float seconds = 0.0F;
    CHECK(watch.next(sun, eye, seconds) == std::nullopt);
    // Half a minute of that wind is 240 m: little enough, for a layer alone.
    seconds += 30.0F;
    CHECK(watch.next(sun, eye, seconds) == 0);
    // With one cloud as well, which the wind does not carry, the strips not
    // yet drawn again would hold its shadow 240 m downwind.
    sun.cloud = Cloud{};
    CHECK(watch.next(sun, eye, seconds) == std::nullopt);
    seconds += 30.0F;
    CHECK(watch.next(sun, eye, seconds) == std::nullopt);
    // Frame by frame the picture goes a few centimetres, which is let be.
    for (std::uint32_t frame = 0; frame < 3; ++frame) {
      seconds += 1.0F / 60.0F;
      CHECK(watch.next(sun, eye, seconds) == frame);
    }
  }
  SECTION("when the camera jumps, and not when it flies") {
    // Quicker than anything flies, and up, which moves no shade.
    eye += glm::vec3{50.0F, 9000.0F, -50.0F};
    CHECK(watch.next(sun, eye) == 3);
    eye.z += 5100.0F;
    CHECK(watch.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 0);
    // Half a kilometre at once is past a hundredth of the picture's width
    // (400 m): the ground that came into reach at one edge is kept in pixels
    // that still hold the ground gone out of reach at the other.
    eye.x -= 500.0F;
    CHECK(watch.next(sun, eye) == std::nullopt);
    CHECK(watch.next(sun, eye) == 0);
    // And so is the same by degrees. At 90 m a frame the strip drawn first
    // is 360 m behind after four frames, and 450 m after five.
    for (std::uint32_t frame = 1; frame <= 4; ++frame) {
      eye.x += 90.0F;
      CHECK(watch.next(sun, eye) == frame);
    }
    eye.x += 90.0F;
    CHECK(watch.next(sun, eye) == std::nullopt);
    // Slower than that, each strip is drawn again before it is far behind:
    // 40 m a frame is 320 m in the eight frames a round takes.
    for (std::uint32_t frame = 0; frame < 20; ++frame) {
      eye.x += 40.0F;
      CAPTURE(frame);
      CHECK(watch.next(sun, eye) == frame % cloud_shade_parts);
    }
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

TEST_CASE("A frame is told of the splashes on the sea, and only of those to draw", "[gfx][frame]") {
  STATIC_CHECK(most_sea_splashes == 8);
  const float never = std::numeric_limits<float>::quiet_NaN();
  const std::array splashes{
      SeaSplash{.at = {10.0F, -20.0F}, .age = 0.5F, .size = 3.0F},
      // Over, still to come, of no size, and nowhere: none of these.
      SeaSplash{.age = sea_splash_lasts},
      SeaSplash{.age = -0.1F},
      SeaSplash{.size = 0.0F},
      SeaSplash{.at = {never, 0.0F}},
      SeaSplash{.at = {1.0F, 2.0F}, .age = 4.0F, .size = 1.5F},
  };
  const FrameConstants sent = FrameConstants::from({.sea_splashes = splashes}, Sun{});
  CHECK(sent.sea_waves_around.w == 2.0F);
  CHECK(sent.sea_splashes[0] == glm::vec4{10.0F, -20.0F, 0.5F, 3.0F});
  CHECK(sent.sea_splashes[1] == glm::vec4{1.0F, 2.0F, 4.0F, 1.5F});
  CHECK(sent.sea_splashes[2] == glm::vec4{0.0F});

  // No more than there are places for.
  const std::vector<SeaSplash> many(20, SeaSplash{.age = 1.0F});
  CHECK(FrameConstants::from({.sea_splashes = many}, Sun{}).sea_waves_around.w == 8.0F);
  // And none, when a view has none.
  CHECK(FrameConstants::from({}, Sun{}).sea_waves_around.w == 0.0F);
}
