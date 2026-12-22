module airship.gfx;

import std;
import glm;

namespace airship::gfx {

namespace {

// Towards something in the sky that, like the sun, turns round the sky's pole
// once a day: at `hour_angle` radians past its highest (noon, for the sun),
// and `declination` radians above the equator's plane, seen from `latitude`.
// The standard formulas of a place's sky: up is sin(latitude) sin(declination)
// + cos(latitude) cos(declination) cos(hour angle), and so on.
glm::vec3 in_the_sky(float latitude, float declination, float hour_angle) {
  const float east = -std::cos(declination) * std::sin(hour_angle);
  const float north = (std::sin(declination) * std::cos(latitude)) -
                      (std::cos(declination) * std::sin(latitude) * std::cos(hour_angle));
  const float up = (std::sin(declination) * std::sin(latitude)) +
                   (std::cos(declination) * std::cos(latitude) * std::cos(hour_angle));
  return glm::normalize(glm::vec3{east, up, -north});
}

float hour_angle(float hours) {
  return (hours - 12.0F) / 24.0F * 2.0F * std::numbers::pi_v<float>;
}

// 0 below `low`, 1 above `high`, smoothly between.
float step(float low, float high, float value) {
  const float t = std::clamp((value - low) / (high - low), 0.0F, 1.0F);
  return t * t * (3.0F - (2.0F * t));
}

} // namespace

glm::vec3 sun_at(const DayCycle &cycle, float hours) {
  return in_the_sky(cycle.latitude, cycle.season, hour_angle(hours));
}

glm::vec3 moon_at(const DayCycle &cycle, float hours) {
  // A day behind for each month: its age's share of a whole turn.
  const float behind = cycle.moon_age / lunar_month * 2.0F * std::numbers::pi_v<float>;
  // When new it is with the sun, and when full opposite it, on the other
  // side of the equator's plane.
  const float declination = cycle.season * std::cos(behind);
  return in_the_sky(cycle.latitude, declination, hour_angle(hours) - behind);
}

glm::vec3 surroundings_at(const DayCycle &cycle, float elevation) {
  const float twilight = step(glm::radians(-12.0F), glm::radians(-4.0F), elevation);
  const float day = step(glm::radians(-4.0F), glm::radians(10.0F), elevation);
  return glm::mix(glm::mix(cycle.night_surroundings, cycle.twilight_surroundings, twilight),
                  cycle.day_surroundings, day);
}

float exposure_at(const DayCycle &cycle, float elevation) {
  const float twilight = step(glm::radians(-12.0F), glm::radians(-4.0F), elevation);
  const float day = step(glm::radians(-4.0F), glm::radians(10.0F), elevation);
  return std::lerp(std::lerp(cycle.night_exposure, cycle.twilight_exposure, twilight),
                   cycle.day_exposure, day);
}

DayLook day_look(const DayCycle &cycle) {
  const glm::vec3 towards_sun = sun_at(cycle, cycle.hours);
  const float elevation = sky_angles(towards_sun).elevation;
  return {.towards_sun = towards_sun,
          .towards_moon = moon_at(cycle, cycle.hours),
          .surroundings = surroundings_at(cycle, elevation),
          .exposure_stops = exposure_at(cycle, elevation)};
}

float hours_after(const DayCycle &cycle, float hours, float seconds) {
  const float moved = hours + (seconds * cycle.hours_per_second);
  const float kept = std::fmod(moved, 24.0F);
  return kept < 0.0F ? kept + 24.0F : kept;
}

} // namespace airship::gfx
