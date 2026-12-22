export module airship.gfx:day;

import std;
import glm;

export namespace airship::gfx {

// A day and a night: where the sun and the moon are at each time of day, and
// how the scene's look follows them (docs/notes/night.md, "Day and night").
// Every number is a dial. The sun's and the moon's paths are the real ones for
// the latitude and the season chosen; the look by time of day is a style.
struct DayCycle {
  // The time of day, in hours from midnight, from 0 up to 24.
  float hours = 10.0F;
  // How fast it goes: hours of the scene's day for each second. 0.2 is a
  // day in two minutes.
  float hours_per_second = 0.2F;
  // Whether it goes at all; stopped, the time is whatever `hours` is set to.
  bool running = true;

  // Where on the planet, in radians north of the equator. 50 degrees is
  // about the south of England. At the equator the sun rises straight up;
  // nearer the poles it climbs at a slant and stays lower.
  float latitude = 0.8727F;
  // The season, as the sun's height above the equator's plane in radians
  // ("declination"): 0.41 at midsummer, 0 at the equinoxes, -0.41 at
  // midwinter. Summer days are longer and the sun higher.
  float season = 0.2F;
  // The moon's age, in days since it was new: 0 new, about 7.4 half, 14.8
  // full, 22 half again. It rises later each day, and its phase follows.
  float moon_age = 10.0F;

  // The light from the surroundings by day, at twilight and at night. Set by
  // hand, a style, until the sky lights the scene itself.
  glm::vec3 day_surroundings{0.06F, 0.075F, 0.11F};
  glm::vec3 twilight_surroundings{0.012F, 0.012F, 0.022F};
  glm::vec3 night_surroundings{0.0012F, 0.0016F, 0.0028F};
  // The exposure, in stops, by day, at twilight and at night: as a camera's
  // would follow the light.
  float day_exposure = 2.0F;
  float twilight_exposure = 3.5F;
  float night_exposure = 4.5F;
};

// The length of a month of the moon's phases, in days.
inline constexpr float lunar_month = 29.53F;

// Towards the sun at `hours` of the day, one unit long, in the world's
// directions: +x east, -z north, +y up.
[[nodiscard]] glm::vec3 sun_at(const DayCycle &cycle, float hours);
// Towards the moon at `hours`, the same way: it keeps behind the sun by its
// age's share of a day.
[[nodiscard]] glm::vec3 moon_at(const DayCycle &cycle, float hours);
// The light from the surroundings and the exposure for a sun `elevation`
// radians above the horizon: the night's below 12 degrees under it, the
// twilight's at 4 under, the day's from 10 above, and smoothly between.
[[nodiscard]] glm::vec3 surroundings_at(const DayCycle &cycle, float elevation);
[[nodiscard]] float exposure_at(const DayCycle &cycle, float elevation);
// Everything the time of day decides, together.
struct DayLook {
  glm::vec3 towards_sun{};
  glm::vec3 towards_moon{};
  // Sun::surroundings_tint and Display::exposure_stops.
  glm::vec3 surroundings{};
  float exposure_stops{};
};
// It at the cycle's own `hours`.
[[nodiscard]] DayLook day_look(const DayCycle &cycle);
// `hours` moved on by `seconds` at the cycle's speed, kept from 0 up to 24.
[[nodiscard]] float hours_after(const DayCycle &cycle, float hours, float seconds);

} // namespace airship::gfx
