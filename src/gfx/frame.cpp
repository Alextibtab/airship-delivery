module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

// `[[vk::binding(0, 0)]]` in shaders/mesh.slang: binding 0 of the frame's set.
constexpr std::uint32_t constants_binding = 0;
// `[[vk::binding(1, 0)]]` in shaders/mesh-inputs.slang: the picture of the
// surroundings, a cube map with its sampler.
constexpr std::uint32_t surroundings_binding = 1;
// `[[vk::binding(2, 0)]]` there: the sun's map, with its sampler.
constexpr std::uint32_t shadow_binding = 2;
// The air in front of the scene (`air_in_front` in the shaders).
constexpr std::uint32_t air_binding = 3;
// The clouds' shade (`cloud_shade` in the shaders).
constexpr std::uint32_t shade_binding = 4;
// The ground under the sea (`ground_heights` in the shaders).
constexpr std::uint32_t bed_binding = 5;
// The scene in the form a ray is followed through (SolidScene). Only in the
// set of a device that follows rays, which is why it is last.
constexpr std::uint32_t solids_binding = 6;

} // namespace

// The same direction, one unit long; or nothing, if it has no length to speak
// of (all zeros) or is not made of real numbers.
//
// The length is worked out with doubles. Squaring a very long or a very short
// float gives infinity or zero, and a direction that is merely long or short
// would be turned away as if it had no length.
std::optional<glm::vec3> one_unit_long(glm::vec3 direction) {
  const auto x = static_cast<double>(direction.x);
  const auto y = static_cast<double>(direction.y);
  const auto z = static_cast<double>(direction.z);
  const double length = std::sqrt(x * x + y * y + z * z);
  // Written this way round so that "not a number" fails it too.
  if (!(length > 0.0) || !std::isfinite(length)) {
    return std::nullopt;
  }
  return glm::vec3{static_cast<float>(x / length), static_cast<float>(y / length),
                   static_cast<float>(z / length)};
}

glm::vec3 direction_towards(SkyAngles angles) {
  // The elevation splits the unit length between "up" and "along the ground",
  // and the bearing splits the ground part between east (+X) and north (-Z).
  const float along_ground = std::cos(angles.elevation);
  return {
      along_ground * std::sin(angles.bearing),
      std::sin(angles.elevation),
      -along_ground * std::cos(angles.bearing),
  };
}

Sun sun_on_scene(const Sun &sun, glm::vec3 eye) {
  if (!sun.air) {
    return sun;
  }
  Sun lit = sun;
  // The world's lengths are metres and the air's kilometres. The same height
  // the sky is drawn from (gfx::Sky).
  const float height = std::max(eye.y, 0.0F) / 1000.0F;
  const std::optional<glm::vec3> towards = one_unit_long(sun.towards);
  if (!towards) {
    throw Error{"The sun needs a direction: its `towards` has no length."};
  }
  const glm::vec3 through = transmittance_to_top(*sun.air, height, towards->y);
  const float amount = std::clamp(sun.style.air_on_sunlight, 0.0F, 1.0F);
  lit.colour = sun.colour * glm::mix(glm::vec3{1.0F}, through, amount);
  const SkyAngles angles = sky_angles(sun.towards);
  if (sun.style.lowest_light > 0.0F && angles.elevation < sun.style.lowest_light) {
    lit.towards =
        direction_towards({.bearing = angles.bearing, .elevation = sun.style.lowest_light});
  }
  return lit;
}

// How bright a colour looks: the share each of red, green and blue has in it
// (Rec. 709's). The same numbers as LUMA in shaders/sky.slang.
constexpr glm::vec3 how_bright{0.2126F, 0.7152F, 0.0722F};

Moonlight moon_on_scene(const Sun &sun, glm::vec3 eye) {
  if (!sun.air || !sun.moon) {
    return {};
  }
  const Moon &moon = *sun.moon;
  const std::optional<glm::vec3> unit = one_unit_long(moon.towards);
  if (!unit) {
    throw Error{"The moon needs a direction: its `towards` has no length."};
  }
  const glm::vec3 towards = *unit;
  const float height = std::max(eye.y, 0.0F) / 1000.0F;
  const glm::vec3 through = transmittance_to_top(*sun.air, height, towards.y);
  // How much the air dims it, colour by colour, or all colours alike by how
  // bright what gets through looks (Moon::air_colour).
  const glm::vec3 seen = glm::mix(glm::vec3{glm::dot(through, how_bright)}, through,
                                  std::clamp(moon.air_colour, 0.0F, 1.0F));
  const float amount = std::clamp(moon.air_on_moonlight, 0.0F, 1.0F);
  return {.towards = towards, .colour = moon.colour * glm::mix(glm::vec3{1.0F}, seen, amount)};
}

float stars_shown(const Stars &stars, float elevation) {
  if (!(stars.gone_above > stars.full_below)) {
    return elevation < stars.gone_above ? 1.0F : 0.0F;
  }
  const float t = std::clamp((stars.gone_above - elevation) / (stars.gone_above - stars.full_below),
                             0.0F, 1.0F);
  return t * t * (3.0F - (2.0F * t));
}

glm::vec2 drift_of(const CloudLayer &layer) {
  if (!std::isfinite(layer.towards) || !std::isfinite(layer.speed)) {
    return glm::vec2{0.0F};
  }
  // The way a bearing points: north is -Z, east +X.
  return std::max(layer.speed, 0.0F) * glm::vec2{std::sin(layer.towards), -std::cos(layer.towards)};
}

ShadePlace shade_place(const Sun &sun, glm::vec3 eye, float seconds) {
  // The ground the picture covers is what is around the camera. Which pixel
  // a place is kept in does not depend on this (a pixel is a fixed piece of
  // the clouds' pattern, read by the ground below it now), so the middle
  // follows the camera exactly and no shadow's edge moves when it does.
  const float pixel = cloud_shade_across / static_cast<float>(cloud_shade_size);
  const glm::vec2 over{eye.x, eye.z};
  const glm::vec2 middle = std::isfinite(over.x) && std::isfinite(over.y) ? over : glm::vec2{0.0F};
  // Beyond the picture's edges the share of the sun that gets through is the
  // share of the sky that is not cloud: a thick cloud lets next to none of
  // the sun through, so that is about what the whole picture comes to.
  float beyond = 1.0F;
  float base = std::numeric_limits<float>::max();
  float top = std::numeric_limits<float>::lowest();
  // How far the wind has carried the layer. Only how far along a tile of
  // the picture that is matters, so whole tiles are taken off: after an
  // hour of an 8 m/s wind the whole distance, as a float, would be good to
  // a few millimetres, and after a week to a metre. It is worked out in
  // doubles for the same reason. One cloud alone stays where it is put.
  glm::vec2 carried{0.0F};
  if (sun.clouds && std::isfinite(sun.clouds->base) && std::isfinite(sun.clouds->height) &&
      std::isfinite(sun.clouds->cover)) {
    if (std::isfinite(seconds)) {
      const glm::dvec2 gone = glm::dvec2{drift_of(*sun.clouds)} * static_cast<double>(seconds);
      const auto across = double{cloud_shade_across};
      carried = glm::vec2{gone - across * glm::floor(gone / across)};
    }
    beyond = 1.0F - std::clamp(sun.clouds->cover, 0.0F, 1.0F);
    base = std::min(base, sun.clouds->base);
    top = std::max(top, sun.clouds->base + std::max(sun.clouds->height, 1.0F));
  }
  if (sun.cloud && std::isfinite(sun.cloud->centre.y) && std::isfinite(sun.cloud->size.y)) {
    const float half = 0.5F * std::max(sun.cloud->size.y, 2.0F);
    base = std::min(base, sun.cloud->centre.y - half);
    top = std::max(top, sun.cloud->centre.y + half);
  }
  if (top <= base) {
    // No clouds: FrameConstants' own "higher than anything".
    const FrameConstants none;
    return {.shade = {middle, 1.0F / cloud_shade_across, 1.0F},
            .heights = {none.cloud_heights.x, none.cloud_heights.y, pixel, 0.0F},
            .drift = glm::vec4{0.0F}};
  }
  // The picture holds only the cloud that is above the ground (the walk in
  // shaders/cloud-shade.slang starts there), so for clouds put partly under
  // the ground that is where their base is taken to be: a place on the
  // ground is under all of what the picture counts, not part of the way up
  // through it. Clouds wholly under the ground keep a base just below their
  // top, so that everything above it is still above them.
  base = std::min(std::max(base, 0.0F), top - 1.0F);
  return {.shade = {middle, 1.0F / cloud_shade_across, beyond},
          .heights = {base, top, pixel, 0.0F},
          .drift = {carried, 0.0F, 0.0F}};
}

std::optional<std::uint32_t> ShadeWatch::next(const Sun &sun, glm::vec3 eye, float seconds) {
  const ShadePlace place = shade_place(sun, eye, seconds);
  const glm::vec2 middle{place.shade.x, place.shade.y};
  // How far along the ground a line to the sun goes for each metre it
  // climbs, as sun_lean in shaders/frame-inputs.slang has it.
  const glm::vec3 towards = one_unit_long(sun.towards).value_or(glm::vec3{0.0F, 1.0F, 0.0F});
  const glm::vec2 lean =
      glm::vec2{towards.x, towards.z} / std::max(towards.y, lowest_sun_for_shade);
  // One strip's share of a round of them: an eighth, with eight strips.
  const float a_strip = 1.0F / static_cast<float>(cloud_shade_parts);
  // A shadow lies as far from under its cloud as the lean times the cloud's
  // height. If that moved by more than a strip's share of a pixel since the
  // last frame, the strips of one round would be a pixel apart by its end.
  const float top = sun.clouds || sun.cloud ? place.heights.y : 0.0F;
  const float pixel = m_across / static_cast<float>(cloud_shade_size);
  const bool sun_races = glm::distance(lean, m_lean) * top > a_strip * pixel;
  // A strip is right for where the camera was when it was drawn: once the
  // camera has gone on by more than cloud_shade_moved_most of the picture's
  // width, what is left of that strip at the picture's edges is another
  // piece of ground's shade and counts for too much to be let be. A jump
  // does that in one frame, and so does flying fast in a few. It is how far
  // the camera has moved over the clouds that counts, since the picture
  // goes with them: a clock put forward an hour leaves the camera under
  // another part of the sky.
  // How far the layer went in between is its speed times the time, and not
  // the change in the drift the shaders are handed: that has whole widths of
  // the picture taken off it, and a clock put forward by just the time the
  // wind takes to cross the picture (83 minutes at 8 m/s) would look like no
  // change at all, though the clouds overhead are others, since their
  // pattern does not come round again with the picture. A time that is not
  // a number counts as the start, as shade_place has it. Clouds that are
  // not the last frame's draw the picture whole in any case (below).
  const double now = std::isfinite(seconds) ? double{seconds} : 0.0;
  const glm::vec2 drifted = sun.clouds
                                ? glm::vec2{glm::dvec2{drift_of(*sun.clouds)} * (now - m_seconds)}
                                : glm::vec2{0.0F};
  m_over += glm::dvec2{middle - m_middle} - glm::dvec2{drifted};
  const double furthest_gone = double{m_across} * double{cloud_shade_moved_most};
  const bool camera_moved_on = std::ranges::any_of(
      m_drawn_over, [&](glm::dvec2 drawn) { return glm::distance(m_over, drawn) > furthest_gone; });
  // One cloud alone does not drift, but the picture does, so beside a layer
  // that drifts its shadow is carried along in the strips not yet drawn
  // again. Frame by frame that is a metre or so and is let be. After a gap
  // (a clock put forward a little) it could be hundreds of metres, so past
  // a strip's share of a pixel the picture is drawn whole.
  const bool cloud_left_behind = sun.cloud.has_value() && glm::length(drifted) > a_strip * pixel;
  // Clouds that have come, gone or been made different: another sky from the
  // debug panel, say. Their drifting is not a change, since it is the time
  // that moves them and not their numbers.
  const bool other_clouds = sun.clouds != m_layer || sun.cloud != m_cloud;
  const bool whole = !m_begun || other_clouds || sun_races || camera_moved_on || cloud_left_behind;
  m_begun = true;
  m_layer = sun.clouds;
  m_cloud = sun.cloud;
  m_lean = lean;
  m_middle = middle;
  m_seconds = now;
  if (whole) {
    m_part = 0;
    m_over = glm::dvec2{0.0};
    m_drawn_over.fill(m_over);
    return std::nullopt;
  }
  const std::uint32_t part = m_part;
  m_drawn_over.at(part) = m_over;
  m_part = (m_part + 1) % cloud_shade_parts;
  return part;
}

SkyAngles sky_angles(glm::vec3 direction) {
  if (!one_unit_long(direction).has_value()) {
    throw Error{"A direction with no length has no angles."};
  }
  // Straight up or down, nothing is left along the ground to take a bearing
  // from.
  float bearing = 0.0F;
  if (direction.x != 0.0F || direction.z != 0.0F) {
    // atan2 gives the angle of a point from its two coordinates, here "how
    // far east" and "how far north", from minus half a turn to plus half a
    // turn.
    bearing = std::atan2(direction.x, -direction.z);
    if (bearing < 0.0F) {
      bearing += glm::two_pi<float>();
    }
  }
  // The height is the angle between "how far up" and "how far along the
  // ground" (hypot gives the length of the ground part). The textbook way,
  // the arcsine of the height of the direction made one unit long, loses its
  // grip near straight up: there the unit height rounds to exactly 1 and what
  // was left along the ground is gone. Doubles keep a very long or very short
  // direction from overflowing or vanishing on the way.
  const double along_ground =
      std::hypot(static_cast<double>(direction.x), static_cast<double>(direction.z));
  const double elevation = std::atan2(static_cast<double>(direction.y), along_ground);
  return {.bearing = bearing, .elevation = static_cast<float>(elevation)};
}

glm::mat4 from_screen_about(const glm::mat4 &view_projection, glm::vec3 eye) {
  // The matrix takes a place in the world to the screen. Its last column is
  // where the world's middle lands, and holds the camera's place, large and
  // already rounded. A matrix for places measured from the camera has there
  // where the camera itself lands instead, which is small: for a camera's
  // matrix, nothing but the near plane's distance. `glm::dmat4` and
  // `glm::dvec4` are GLM's types with 64-bit numbers, sixteen digits where
  // `glm::mat4` has seven, so that taking the two large numbers from each
  // other here loses nothing that was still there.
  glm::dmat4 about_eye{view_projection};
  about_eye[3] = about_eye * glm::dvec4{eye, 1.0};
  return glm::mat4{glm::inverse(about_eye)};
}

namespace {

// A train's shape as a shader is sent it: the way it travels, one unit long,
// east and south; how many radians of its cycle it goes through in a metre;
// and how far its crests rise. Nothing for a train that is no wave, and this
// is the one place that decides which those are.
std::optional<glm::vec4> shape_sent(const SeaWave &wave) {
  const std::optional<glm::vec3> way =
      one_unit_long(glm::vec3{wave.towards.x, 0.0F, wave.towards.y});
  // Written so that a number that is not one fails it too. A train that
  // rises nothing is left out with them: it would tilt nothing.
  if (!way || !(wave.length > 0.0F) || !std::isfinite(wave.length) || !std::isfinite(wave.rise) ||
      wave.rise == 0.0F || !std::isfinite(wave.angle)) {
    return std::nullopt;
  }
  // A length that is more than nothing can still be too short to divide by,
  // and such a train is left out too: the shader would make every pixel of
  // the sea no number at all with it.
  const float tightness = glm::two_pi<float>() / wave.length;
  if (!std::isfinite(tightness)) {
    return std::nullopt;
  }
  return glm::vec4{way->x, way->z, tightness, wave.rise};
}

} // namespace

bool is_a_splash(const SeaSplash &splash) {
  return std::isfinite(splash.at.x) && std::isfinite(splash.at.y) && std::isfinite(splash.size) &&
         splash.size > 0.0F && splash.age >= 0.0F && splash.age < sea_splash_lasts;
}

bool is_a_wave(const SeaWave &wave) {
  return shape_sent(wave).has_value();
}

FrameConstants FrameConstants::from(const View &view, const Sun &sun, const SkyNumbers &sky) {
  const std::optional<glm::vec3> towards = one_unit_long(sun.towards);
  if (!towards) {
    throw Error{"The sun needs a direction: its `towards` has no length."};
  }
  // Written so that a number that is not one fails it too.
  if (!(view.bump_strength >= 0.0F) || !std::isfinite(view.bump_strength)) {
    throw Error{"How strongly bumps are applied must be a number, and not below nothing."};
  }
  std::array<glm::vec4, 9> matt_light{};
  for (std::size_t i = 0; i < matt_light.size(); ++i) {
    matt_light[i] = glm::vec4{sky.matt[i], 0.0F};
  }
  const std::size_t lights = std::min(view.lights.size(), most_point_lights);
  std::array<glm::vec4, most_point_lights> light_places{};
  std::array<glm::vec4, most_point_lights> light_colours{};
  for (std::size_t i = 0; i < lights; ++i) {
    const PointLight &light = view.lights[i];
    // Held to sizes and reaches the shader can divide by.
    light_places.at(i) = glm::vec4{light.place, std::max(light.reach, 1e-3F)};
    light_colours.at(i) =
        glm::vec4{glm::max(light.colour, glm::vec3{0.0F}), std::max(light.size, 1e-3F)};
  }
  const ShadePlace shade = shade_place(sun, view.eye, view.time);
  std::array<glm::vec4, most_sea_waves * 2> sea_waves{};
  std::size_t trains = 0;
  for (const SeaWave &wave : view.sea_waves) {
    if (trains == most_sea_waves) {
      break;
    }
    // Trains that are no wave are passed over and not counted, so the
    // frame holds the first `most_sea_waves` that are waves: it is sent some
    // exactly when any train of the view is one (is_a_wave), which is what
    // the renderer asks to choose how the sea is drawn.
    const std::optional<glm::vec4> shape = shape_sent(wave);
    if (!shape) {
      continue;
    }
    sea_waves.at(2 * trains) = *shape;
    sea_waves.at(2 * trains + 1) = glm::vec4{wave.angle, 0.0F, 0.0F, 0.0F};
    ++trains;
  }
  std::array<glm::vec4, most_sea_splashes> sea_splashes{};
  std::size_t splashes = 0;
  for (const SeaSplash &splash : view.sea_splashes) {
    if (splashes == most_sea_splashes) {
      break;
    }
    if (is_a_splash(splash)) {
      sea_splashes.at(splashes++) = glm::vec4{splash.at, splash.age, splash.size};
    }
  }
  return {
      .view_projection = view.view_projection,
      .towards_sun = glm::vec4{*towards, 0.0F},
      .sun_colour = glm::vec4{sun.colour, 0.0F},
      .eye = glm::vec4{view.eye, 0.0F},
      .time = glm::vec4{view.time, 0.0F, 0.0F, view.colour_stretches ? 1.0F : 0.0F},
      .matt_light = matt_light,
      .roughest_level =
          glm::vec4{static_cast<float>(std::max(sky.levels, 1U) - 1U), 0.0F, 0.0F, 0.0F},
      .bump_strength = glm::vec4{view.bump_strength, 0.0F, 0.0F, 0.0F},
      .view_before = view.view_projection,
      .light_count = glm::vec4{static_cast<float>(lights), 0.0F, 0.0F, 0.0F},
      .light_places = light_places,
      .light_colours = light_colours,
      .air_in_front = glm::vec4{1.0F, std::max(sun.style.air_distance, 0.0F), 0.0F, 0.0F},
      .from_screen = from_screen_about(view.view_projection, view.eye),
      .cloud_shade = shade.shade,
      .cloud_heights = shade.heights,
      .air_takes = sun.air ? glm::vec4{sun.air->rayleigh_scattering, sun.air->rayleigh_height}
                           : glm::vec4{0.0F, 0.0F, 0.0F, 1.0F},
      .haze_takes = sun.air ? glm::vec4{sun.air->mie_scattering + sun.air->mie_absorption,
                                        sun.air->mie_height, sun.air->ozone_half_width,
                                        sun.air->ground_radius}
                            : glm::vec4{0.0F, 1.0F, 1.0F, 6360.0F},
      .ozone_takes =
          sun.air ? glm::vec4{sun.air->ozone_absorption, sun.air->ozone_centre} : glm::vec4{0.0F},
      .sea_waves_around = glm::vec4{view.sea_waves_around, static_cast<float>(trains),
                                    static_cast<float>(splashes)},
      .sea_waves = sea_waves,
      .cloud_drift = shade.drift,
      .sea_splashes = sea_splashes,
  };
}

namespace {

// The functions below are thinning_along, layer_along and what they
// call in shaders/frame-inputs.slang, which explains them: the same sums in
// the same order, so that the two give the same numbers.

// The area of a bell curve's tail from x outwards, as a multiple of the
// curve's height at x.
float bell_tail(float x) {
  const float t = 1.0F / (1.0F + 0.46F * x);
  return t *
         (0.259527208F +
          t * (0.259058854F +
               t * (0.240699236F + t * (0.124332278F + t * (0.243666734F - t * 0.127312877F)))));
}

// How much air there is along a line of sight `km` long that starts `from`
// km up, rises by `climb` for each km along it and has the ground curving
// away under it at `bend`: as so many km of the air at the ground. The air
// falls to 1/e of itself for every `scale_given` km of height.
float thinning_along(float from, float climb, float km, float bend, float scale_given) {
  const float scale = std::max(scale_given, 1e-6F);
  const float to = from + climb * km + bend * km * km;
  const bool dips = climb < 0.0F && -climb / (2.0F * bend) < km;
  const float lowest = from - climb * climb / (4.0F * bend);
  if (std::abs(climb) * km + bend * km * km < 0.1F * scale) {
    const float middle = from + 0.5F * climb * km + 0.25F * bend * km * km;
    return km *
           (std::exp(-from / scale) + 4.0F * std::exp(-middle / scale) + std::exp(-to / scale)) /
           6.0F;
  }
  const float per_km = std::sqrt(bend / scale);
  const float start = climb / (2.0F * scale * per_km);
  const float end = start + per_km * km;
  const float here = std::exp(-from / scale);
  const float there = std::exp(-to / scale);
  const float half_bell = 0.8862269F / per_km;
  if (climb >= 0.0F) {
    return half_bell * (here * bell_tail(start) - there * bell_tail(end));
  }
  if (!dips) {
    return half_bell * (there * bell_tail(std::max(-end, 0.0F)) - here * bell_tail(-start));
  }
  return half_bell * (2.0F * std::exp(-lowest / scale) - here * bell_tail(-start) -
                      there * bell_tail(std::max(end, 0.0F)));
}

// Where along the line it is under a level: from `first` to `second` km
// along it.
std::pair<float, float> under(float from, float climb, float km, float bend, float level) {
  const float start = from - level;
  const float inside = climb * climb - 4.0F * bend * start;
  if (inside <= 0.0F) {
    const float lowest_at = std::clamp(-climb / (2.0F * bend), 0.0F, km);
    return {lowest_at, lowest_at};
  }
  const float t = -0.5F * (climb + (climb >= 0.0F ? 1.0F : -1.0F) * std::sqrt(inside));
  const float one = t / bend;
  const float other = t != 0.0F ? start / t : one;
  return {std::clamp(std::min(one, other), 0.0F, km), std::clamp(std::max(one, other), 0.0F, km)};
}

// The line's height above a level, added up from `begin` to `end` km along
// it, and counted from `begin`.
float above_between(float from, float climb, float bend, float level, float begin, float end) {
  const float length = std::max(end - begin, 0.0F);
  const float at_begin = from - level + (climb + bend * begin) * begin;
  const float slope = climb + 2.0F * bend * begin;
  return ((bend * length / 3.0F + 0.5F * slope) * length + at_begin) * length;
}

// How much of the ozone's layer there is along the line, as so many km of
// the layer's middle: the layer is thickest there and has straight sides
// down to nothing `half_width` above and below (extinction in
// shaders/atmosphere.slang). Only the stretches inside the layer are added
// up.
float layer_along(float from, float climb, float km, float bend, float centre, float half_width) {
  const float width = std::max(half_width, 1e-6F);
  const float foot = centre - width;
  const float top = centre + width;
  const auto under_top = under(from, climb, km, bend, top);
  const auto under_middle = under(from, climb, km, bend, centre);
  const auto under_foot = under(from, climb, km, bend, foot);
  return std::max(
             above_between(from, climb, bend, foot, under_middle.first, under_foot.first) +
                 above_between(from, climb, bend, foot, under_foot.second, under_middle.second) -
                 above_between(from, climb, bend, top, under_top.first, under_middle.first) -
                 above_between(from, climb, bend, top, under_middle.second, under_top.second),
             0.0F) /
         width;
}

} // namespace

glm::vec3 air_lets_through(const Atmosphere &air, float from_height, float to_height,
                           float distance) {
  // The air's numbers are for kilometres.
  const float km = std::max(distance, 0.0F) / 1000.0F;
  const float from = std::max(from_height, 0.0F) / 1000.0F;
  const float climb =
      std::clamp((std::max(to_height, 0.0F) / 1000.0F - from) / std::max(km, 1e-9F), -1.0F, 1.0F);
  const float bend =
      std::max((1.0F - climb * climb) / (2.0F * std::max(air.ground_radius + from, 1.0F)), 1e-9F);
  const glm::vec3 taken = glm::max(
      air.rayleigh_scattering * thinning_along(from, climb, km, bend, air.rayleigh_height) +
          glm::vec3{(air.mie_scattering + air.mie_absorption) *
                    thinning_along(from, climb, km, bend, air.mie_height)} +
          air.ozone_absorption *
              layer_along(from, climb, km, bend, air.ozone_centre, air.ozone_half_width),
      glm::vec3{0.0F});
  return glm::exp(-taken);
}

vk::raii::DescriptorSetLayout create_frame_layout(const Device &device) {
  try {
    const vk::DescriptorSetLayoutBinding constants{
        .binding = constants_binding,
        .descriptorType = vk::DescriptorType::eUniformBuffer,
        .descriptorCount = 1,
        // The vertex shader reads the camera, the fragment shader the sun.
        .stageFlags = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment,
    };
    const vk::DescriptorSetLayoutBinding surroundings{
        .binding = surroundings_binding,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    const vk::DescriptorSetLayoutBinding shadows{
        .binding = shadow_binding,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    const vk::DescriptorSetLayoutBinding air{
        .binding = air_binding,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    const vk::DescriptorSetLayoutBinding shade{
        .binding = shade_binding,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        // Two pictures at the one binding, which the shader sees as a list
        // of two: the wide one and the fine one.
        .descriptorCount = 2,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    // The last is what a shader asks rays of. A GPU that does not follow
    // rays does not know the kind, so its set stops one short.
    const vk::DescriptorSetLayoutBinding bed{
        .binding = bed_binding,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    const vk::DescriptorSetLayoutBinding solids{
        .binding = solids_binding,
        .descriptorType = vk::DescriptorType::eAccelerationStructureKHR,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    const std::array bindings{constants, surroundings, shadows, air, shade, bed, solids};
    const std::size_t count = device.traces_rays() ? bindings.size() : bindings.size() - 1;
    return vk::raii::DescriptorSetLayout{device.handle(),
                                         vk::DescriptorSetLayoutCreateInfo{
                                             .bindingCount = static_cast<std::uint32_t>(count),
                                             .pBindings = bindings.data(),
                                         }};
  } catch (...) {
    rethrow_as_gfx_error("creating the frame layout");
  }
}

FrameUniforms::FrameUniforms(const Device &device, vk::DescriptorSetLayout layout,
                             const SkyLight &sky, ShadowSource shadows, AirSource air,
                             ShadeSource shade, const SeaBed *bed)
    : m_device{&device},
      // Read by shaders, and copied into by the GPU when the sky lights
      // the scene (buffer()).
      m_buffer{device, sizeof(FrameConstants),
               vk::BufferUsageFlagBits::eUniformBuffer | vk::BufferUsageFlagBits::eTransferDst} {
  try {
    // A shader must never read memory nobody has written.
    write(FrameConstants{});

    const vk::raii::Device &handle = device.handle();
    // As many of each kind of thing as the set points at: five pictures,
    // since the clouds' shade is two. The last only on a GPU that follows
    // rays, as in the layout.
    const std::array sizes{
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eUniformBuffer, .descriptorCount = 1},
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eCombinedImageSampler,
                               .descriptorCount = 6},
        vk::DescriptorPoolSize{.type = vk::DescriptorType::eAccelerationStructureKHR,
                               .descriptorCount = 1},
    };
    const std::size_t kinds = device.traces_rays() ? sizes.size() : sizes.size() - 1;
    m_pool = vk::raii::DescriptorPool{
        handle, vk::DescriptorPoolCreateInfo{
                    // Lets a set be freed on its own, which vk::raii does when
                    // m_set is destroyed.
                    .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                    .maxSets = 1,
                    .poolSizeCount = static_cast<std::uint32_t>(kinds),
                    .pPoolSizes = sizes.data(),
                }};
    m_set = std::move(vk::raii::DescriptorSets{
        handle, vk::DescriptorSetAllocateInfo{
                    .descriptorPool = *m_pool,
                    .descriptorSetCount = 1,
                    .pSetLayouts = &layout,
                }}.front());

    // Point the set's first binding at the whole buffer. This is done once: the
    // set refers to the buffer, not to what is in it, so writing new values
    // into the buffer each frame is all that is needed afterwards.
    const vk::DescriptorBufferInfo buffer{
        .buffer = m_buffer.handle(),
        .offset = 0,
        .range = sizeof(FrameConstants),
    };
    handle.updateDescriptorSets(
        vk::WriteDescriptorSet{
            .dstSet = *m_set,
            .dstBinding = constants_binding,
            .descriptorCount = 1,
            .descriptorType = vk::DescriptorType::eUniformBuffer,
            .pBufferInfo = &buffer,
        },
        nullptr);
    show(sky);
    // The sun's map is one image for as long as the renderer lives, so this
    // too is done once.
    const vk::DescriptorImageInfo map{
        .sampler = shadows.sampler,
        .imageView = shadows.depths,
        .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
    };
    handle.updateDescriptorSets(
        vk::WriteDescriptorSet{
            .dstSet = *m_set,
            .dstBinding = shadow_binding,
            .descriptorCount = 1,
            .descriptorType = vk::DescriptorType::eCombinedImageSampler,
            .pImageInfo = &map,
        },
        nullptr);
    show_air(air);
    // The clouds' shade is the same two pictures for as long as the
    // renderer lives, as the sun's map is: the wide one and the fine one,
    // or the one twice where there is no fine one.
    const std::array shaded{
        vk::DescriptorImageInfo{
            .sampler = shade.sampler,
            .imageView = shade.picture,
            .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
        },
        vk::DescriptorImageInfo{
            .sampler = shade.sampler,
            .imageView = shade.fine ? shade.fine : shade.picture,
            .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
        },
    };
    handle.updateDescriptorSets(
        vk::WriteDescriptorSet{
            .dstSet = *m_set,
            .dstBinding = shade_binding,
            .descriptorCount = static_cast<std::uint32_t>(shaded.size()),
            .descriptorType = vk::DescriptorType::eCombinedImageSampler,
            .pImageInfo = shaded.data(),
        },
        nullptr);
    if (bed == nullptr) {
      bed = &m_no_bed.emplace(device, SeaBedSource{});
    }
    show_bed(*bed);
  } catch (...) {
    rethrow_as_gfx_error("creating the frame's uniform buffer");
  }
}

void FrameUniforms::show(const SkyLight &sky) {
  show(sky.reflections().view(), sky.sampler());
}

void FrameUniforms::show(vk::ImageView surroundings, vk::Sampler sampler) {
  const vk::DescriptorImageInfo image{
      .sampler = sampler,
      .imageView = surroundings,
      .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
  };
  m_device->handle().updateDescriptorSets(
      vk::WriteDescriptorSet{
          .dstSet = *m_set,
          .dstBinding = surroundings_binding,
          .descriptorCount = 1,
          .descriptorType = vk::DescriptorType::eCombinedImageSampler,
          .pImageInfo = &image,
      },
      nullptr);
}

void FrameUniforms::show_air(AirSource air) {
  const vk::DescriptorImageInfo image{
      .sampler = air.sampler,
      .imageView = air.table,
      .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
  };
  m_device->handle().updateDescriptorSets(
      vk::WriteDescriptorSet{
          .dstSet = *m_set,
          .dstBinding = air_binding,
          .descriptorCount = 1,
          .descriptorType = vk::DescriptorType::eCombinedImageSampler,
          .pImageInfo = &image,
      },
      nullptr);
}

void FrameUniforms::show_bed(const SeaBed &bed) {
  const vk::DescriptorImageInfo image{
      .sampler = bed.sampler(),
      .imageView = bed.picture(),
      .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
  };
  m_device->handle().updateDescriptorSets(
      vk::WriteDescriptorSet{
          .dstSet = *m_set,
          .dstBinding = bed_binding,
          .descriptorCount = 1,
          .descriptorType = vk::DescriptorType::eCombinedImageSampler,
          .pImageInfo = &image,
      },
      nullptr);
}

void FrameConstants::show_sea_bed(std::span<const SeaBedPatch> patches) {
  if (patches.size() > most_sea_bed_patches) {
    throw Error{std::format("A sea is told of at most {} patches of ground, and was given {}.",
                            most_sea_bed_patches, patches.size())};
  }
  sea_bed = {static_cast<float>(patches.size()), 0.0F, 0.0F, 0.0F};
  sea_bed_patches.fill(glm::vec4{0.0F});
  for (std::size_t patch = 0; patch < patches.size(); ++patch) {
    sea_bed_patches[3 * patch] = patches[patch].across;
    sea_bed_patches[3 * patch + 1] = patches[patch].down;
    sea_bed_patches[3 * patch + 2] = patches[patch].in_picture;
  }
}

void FrameUniforms::show_solids(vk::AccelerationStructureKHR solids) {
  if (!m_device->traces_rays()) {
    throw Error{"This GPU does not follow rays, so a frame has no solids to be pointed at."};
  }
  // Vulkan does not let the set be pointed at nothing.
  if (!solids) {
    throw Error{"A frame's values must be pointed at a scene of solids, and were given none."};
  }
  // What is pointed at is not a buffer or an image, which the write has
  // fields of its own for, so it rides on the write's chain of extras.
  const vk::WriteDescriptorSetAccelerationStructureKHR pointed_at{
      .accelerationStructureCount = 1,
      .pAccelerationStructures = &solids,
  };
  m_device->handle().updateDescriptorSets(
      vk::WriteDescriptorSet{
          .pNext = &pointed_at,
          .dstSet = *m_set,
          .dstBinding = solids_binding,
          .descriptorCount = 1,
          .descriptorType = vk::DescriptorType::eAccelerationStructureKHR,
      },
      nullptr);
}

std::size_t FrameUniforms::matt_light_offset() {
  // How far into the values the nine numbers are: where they are, less where
  // the values start. (`offsetof` would say the same, but it is a macro, and
  // `import std;` brings no macros.)
  const FrameConstants constants{};
  return static_cast<std::size_t>(std::as_bytes(std::span{&constants.matt_light, 1}).data() -
                                  std::as_bytes(std::span{&constants, 1}).data());
}

void FrameUniforms::write(const FrameConstants &constants) {
  m_buffer.write(std::as_bytes(std::span{&constants, 1}));
}

void FrameUniforms::bind(const vk::raii::CommandBuffer &commands,
                         vk::PipelineLayout pipeline_layout) const {
  commands.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipeline_layout, frame_set, *m_set,
                              nullptr);
}

} // namespace airship::gfx
