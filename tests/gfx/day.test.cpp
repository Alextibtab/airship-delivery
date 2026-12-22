#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

import std;
import glm;
import airship.gfx;

using namespace airship::gfx;
using Catch::Matchers::WithinAbs;

namespace {

bool near(glm::vec3 a, glm::vec3 b) {
  return glm::length(a - b) < 1e-5F;
}

// Fifty degrees north, the cycle's own.
constexpr float latitude = glm::radians(50.0F);

} // namespace

TEST_CASE("At an equinox the sun rises in the east, is south at noon and sets in the west",
          "[gfx][day]") {
  DayCycle cycle{};
  cycle.latitude = latitude;
  cycle.season = 0.0F;
  // On the horizon, due east (+x) at six and due west at six in the evening.
  CHECK(near(sun_at(cycle, 6.0F), {1.0F, 0.0F, 0.0F}));
  CHECK(near(sun_at(cycle, 18.0F), {-1.0F, 0.0F, 0.0F}));
  // At noon due south (+z, north being -z), as high as the equator's plane
  // is over the southern horizon: 90 degrees less the latitude.
  const glm::vec3 noon = sun_at(cycle, 12.0F);
  CHECK(near(noon, {0.0F, std::cos(latitude), std::sin(latitude)}));
  CHECK_THAT(sky_angles(noon).elevation, WithinAbs(glm::radians(40.0), 1e-5));
  // At midnight as far below.
  CHECK_THAT(sky_angles(sun_at(cycle, 0.0F)).elevation, WithinAbs(glm::radians(-40.0), 1e-5));
}

TEST_CASE("The look of a time of day is each part of it at the cycle's hours", "[gfx][day]") {
  const DayCycle cycle{.hours = 18.7F, .moon_age = 4.0F};
  const DayLook look = day_look(cycle);
  const float elevation = sky_angles(sun_at(cycle, 18.7F)).elevation;
  CHECK(look.towards_sun == sun_at(cycle, 18.7F));
  CHECK(look.towards_moon == moon_at(cycle, 18.7F));
  CHECK(look.surroundings == surroundings_at(cycle, elevation));
  CHECK(look.exposure_stops == exposure_at(cycle, elevation));
}

TEST_CASE("At midsummer the sun is higher at noon by the season's angle", "[gfx][day]") {
  DayCycle cycle{};
  cycle.latitude = latitude;
  cycle.season = glm::radians(23.44F);
  CHECK_THAT(sky_angles(sun_at(cycle, 12.0F)).elevation,
             WithinAbs(glm::radians(40.0 + 23.44), 1e-5));
  // And it is up at six, which an equinox's sun is not yet.
  CHECK(sun_at(cycle, 6.0F).y > 0.0F);
}

TEST_CASE("A new moon goes with the sun, and a full moon is south at midnight", "[gfx][day]") {
  DayCycle cycle{};
  cycle.latitude = latitude;
  cycle.season = 0.0F;
  cycle.moon_age = 0.0F;
  for (const float hours : {0.0F, 7.5F, 12.0F, 19.0F}) {
    CHECK(near(moon_at(cycle, hours), sun_at(cycle, hours)));
  }
  cycle.moon_age = lunar_month / 2.0F;
  CHECK(near(moon_at(cycle, 0.0F), {0.0F, std::cos(latitude), std::sin(latitude)}));
}

TEST_CASE("The look follows the sun from night through twilight to day", "[gfx][day]") {
  const DayCycle cycle{};
  CHECK(surroundings_at(cycle, glm::radians(-30.0F)) == cycle.night_surroundings);
  CHECK(surroundings_at(cycle, glm::radians(-4.0F)) == cycle.twilight_surroundings);
  CHECK(surroundings_at(cycle, glm::radians(45.0F)) == cycle.day_surroundings);
  CHECK(exposure_at(cycle, glm::radians(-30.0F)) == cycle.night_exposure);
  CHECK(exposure_at(cycle, glm::radians(-4.0F)) == cycle.twilight_exposure);
  CHECK(exposure_at(cycle, glm::radians(45.0F)) == cycle.day_exposure);
  // Halfway from night to twilight, halfway between their exposures.
  CHECK_THAT(
      exposure_at(cycle, glm::radians(-8.0F)),
      WithinAbs(static_cast<double>(cycle.night_exposure + cycle.twilight_exposure) / 2.0, 1e-5));
}

TEST_CASE("The time of day goes round past midnight", "[gfx][day]") {
  DayCycle cycle{};
  cycle.hours_per_second = 1.0F;
  CHECK_THAT(hours_after(cycle, 23.0F, 2.0F), WithinAbs(1.0, 1e-5));
  CHECK_THAT(hours_after(cycle, 1.0F, -2.0F), WithinAbs(23.0, 1e-5));
  CHECK_THAT(hours_after(cycle, 10.0F, 0.5F), WithinAbs(10.5, 1e-5));
}
