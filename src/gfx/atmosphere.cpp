module airship.gfx;

import std;
import glm;

namespace airship::gfx {

namespace {

// The working-out is in doubles. A place's distance from the planet's centre
// is some 6400 km, and a float keeps that to about half a metre, which is
// too coarse near the ground, where the haze is thickest. So the atmosphere
// is copied into doubles first.
double wide(float number) {
  return static_cast<double>(number);
}

struct Air {
  double ground;
  double top;
  glm::dvec3 rayleigh;
  double rayleigh_height;
  double mie; // scattering and absorption together
  double mie_height;
  glm::dvec3 ozone;
  double ozone_centre;
  double ozone_half_width;
};

Air air_of(const Atmosphere &atmosphere) {
  return {
      .ground = wide(atmosphere.ground_radius),
      .top = wide(atmosphere.top_radius),
      .rayleigh = glm::dvec3{atmosphere.rayleigh_scattering},
      .rayleigh_height = wide(atmosphere.rayleigh_height),
      .mie = wide(atmosphere.mie_scattering) + wide(atmosphere.mie_absorption),
      .mie_height = wide(atmosphere.mie_height),
      .ozone = glm::dvec3{atmosphere.ozone_absorption},
      .ozone_centre = wide(atmosphere.ozone_centre),
      .ozone_half_width = wide(atmosphere.ozone_half_width),
  };
}

struct Ray {
  double radius;     // of the place it starts from, from the planet's centre
  double cos_zenith; // of its direction, from straight up at that place
};

// A place `height` above the ground, held to the air, and a direction.
Ray ray_from(const Air &air, float height, float cos_zenith) {
  return {.radius = std::clamp(air.ground + wide(height), air.ground, air.top),
          .cos_zenith = std::clamp(wide(cos_zenith), -1.0, 1.0)};
}

// How far a ray goes before it leaves the air: where it meets the sphere of
// the top. A place r from the centre, going a distance d along a direction
// whose cosine from straight up is mu, is sqrt(r^2 + 2 r mu d + d^2) from it;
// setting that to the top's radius and solving for d gives this. Inside the
// air the square root's argument is never below 0; it is held there all the
// same, against rounding.
double distance_to_top(double top, Ray ray) {
  const double inside =
      ray.radius * ray.radius * (ray.cos_zenith * ray.cos_zenith - 1.0) + top * top;
  return -ray.radius * ray.cos_zenith + std::sqrt(std::max(inside, 0.0));
}

// Whether a ray meets the ground: it points downwards, and the closest it
// comes to the planet's centre, r sqrt(1 - mu^2), is inside the ground. The
// ray that just grazes the ground is the edge of the transmittance table,
// and a direction is a float, which rounds it by up to a few millimetres
// either way at the ground. So a ray counts as meeting the ground only if it
// goes more than a metre into it.
bool meets_ground(double ground, Ray ray) {
  constexpr double metre = 0.001;
  const double closest =
      ray.radius * std::sqrt(std::max(1.0 - ray.cos_zenith * ray.cos_zenith, 0.0));
  return ray.cos_zenith < 0.0 && closest < ground - metre;
}

glm::dvec3 extinction_at(const Air &air, double height) {
  const double rayleigh = std::exp(-height / air.rayleigh_height);
  const double mie = std::exp(-height / air.mie_height);
  const double ozone =
      std::max(0.0, 1.0 - std::abs(height - air.ozone_centre) / air.ozone_half_width);
  return air.rayleigh * rayleigh + air.mie * mie + air.ozone * ozone;
}

// The distance from the centre of the place a ray from `radius` with
// `cos_zenith` reaches after going `distance`.
double radius_along(Ray ray, double distance) {
  return std::sqrt(ray.radius * ray.radius + 2.0 * ray.radius * ray.cos_zenith * distance +
                   distance * distance);
}

} // namespace

void check(const Atmosphere &atmosphere) {
  const std::array numbers{
      atmosphere.ground_radius,
      atmosphere.top_radius,
      atmosphere.rayleigh_scattering.r,
      atmosphere.rayleigh_scattering.g,
      atmosphere.rayleigh_scattering.b,
      atmosphere.rayleigh_height,
      atmosphere.mie_scattering,
      atmosphere.mie_absorption,
      atmosphere.mie_height,
      atmosphere.ozone_absorption.r,
      atmosphere.ozone_absorption.g,
      atmosphere.ozone_absorption.b,
      atmosphere.ozone_centre,
      atmosphere.ozone_half_width,
      atmosphere.ground_albedo,
      atmosphere.mie_asymmetry,
  };
  if (!std::ranges::all_of(numbers, [](float number) { return std::isfinite(number); })) {
    throw Error{"Every number describing an atmosphere must be an ordinary number."};
  }
  if (!(atmosphere.ground_radius > 0.0F) || !(atmosphere.top_radius > atmosphere.ground_radius)) {
    throw Error{std::format("An atmosphere's ground radius must be more than 0 and its top above "
                            "it; they were {} and {} km.",
                            atmosphere.ground_radius, atmosphere.top_radius)};
  }
  const std::array coefficients{
      atmosphere.rayleigh_scattering.r, atmosphere.rayleigh_scattering.g,
      atmosphere.rayleigh_scattering.b, atmosphere.mie_scattering,
      atmosphere.mie_absorption,        atmosphere.ozone_absorption.r,
      atmosphere.ozone_absorption.g,    atmosphere.ozone_absorption.b,
  };
  if (!std::ranges::all_of(coefficients, [](float coefficient) { return coefficient >= 0.0F; })) {
    throw Error{"How much an atmosphere scatters and absorbs cannot be below 0."};
  }
  if (!(atmosphere.mie_asymmetry > -1.0F) || !(atmosphere.mie_asymmetry < 1.0F)) {
    throw Error{std::format("The haze's asymmetry must be between -1 and 1; it was {}.",
                            atmosphere.mie_asymmetry)};
  }
  if (!(atmosphere.ground_albedo >= 0.0F) || !(atmosphere.ground_albedo <= 1.0F)) {
    throw Error{std::format("The ground's albedo must be from 0 to 1; it was {}.",
                            atmosphere.ground_albedo)};
  }
  // Thinner than 10 m, a layer would need more steps than transmittance_to_top
  // can take to be added up accurately.
  constexpr float thinnest = 0.01F;
  if (!(atmosphere.rayleigh_height >= thinnest) || !(atmosphere.mie_height >= thinnest) ||
      !(atmosphere.ozone_half_width >= thinnest)) {
    throw Error{"The heights over which an atmosphere's layers thin out, and the ozone's half "
                "width, must be at least 10 m (0.01 km)."};
  }
}

glm::vec3 extinction(const Atmosphere &atmosphere, float height) {
  const Air air = air_of(atmosphere);
  // Above the top there is no air, however far the layers' profiles would
  // reach.
  if (wide(height) > air.top - air.ground) {
    return glm::vec3{0.0F};
  }
  return glm::vec3{extinction_at(air, wide(height))};
}

glm::vec3 transmittance_to_top(const Atmosphere &atmosphere, float height, float cos_zenith) {
  // Refused before anything is worked out: a number that is not one would
  // reach the count of steps below, and turning it into an integer is not
  // defined.
  check(atmosphere);
  const Air air = air_of(atmosphere);
  const Ray ray = ray_from(air, height, cos_zenith);
  if (meets_ground(air.ground, ray)) {
    return glm::vec3{0.0F};
  }
  // The air along the ray, added up a step at a time, each step's density
  // taken at its middle ("the midpoint rule"). The rule's error is about the
  // square of a step over a layer's scale height, over 24, so the steps are
  // set by the thinnest layer: as many as would cross the air straight up
  // in steps a 24th of it. For the Earth's air that is 2000, which puts the
  // haze's thickness straight up within a hundred-thousandth of the exact
  // sum. `check` refuses layers thinner than 10 m, which keeps the count
  // within reach.
  const double thinnest = std::min({air.rayleigh_height, air.mie_height, air.ozone_half_width});
  const auto steps = static_cast<int>(
      std::clamp(std::ceil((air.top - air.ground) / (thinnest / 24.0)), 2000.0, 1e7));
  const double length = distance_to_top(air.top, ray);
  const double step = length / static_cast<double>(steps);
  glm::dvec3 depth{0.0};
  for (int index = 0; index < steps; ++index) {
    const double radius = radius_along(ray, (static_cast<double>(index) + 0.5) * step);
    depth += extinction_at(air, radius - air.ground) * step;
  }
  // How much light is left after passing through it: e to the minus "optical
  // depth" (the Beer-Lambert law).
  return glm::vec3{glm::exp(-depth)};
}

glm::vec2 transmittance_table_spot(const Atmosphere &atmosphere, float height, float cos_zenith) {
  const Air air = air_of(atmosphere);
  const double ground = air.ground;
  const double top = air.top;
  Ray ray = ray_from(air, height, cos_zenith);
  // The ray that grazes the ground from here has the cosine -rho / r, where
  // rho is the distance to the horizon. Any lower meets the ground.
  const double to_horizon = std::sqrt(std::max(ray.radius * ray.radius - ground * ground, 0.0));
  ray.cos_zenith = std::max(ray.cos_zenith, -to_horizon / ray.radius);
  // The longest distance to the horizon there can be, from the top of the
  // air.
  const double longest = std::sqrt(top * top - ground * ground);
  const double shortest_to_top = top - ray.radius;
  const double longest_to_top = to_horizon + longest;
  const double across = (distance_to_top(top, ray) - shortest_to_top) /
                        std::max(longest_to_top - shortest_to_top, 1e-12);
  return {static_cast<float>(std::clamp(across, 0.0, 1.0)),
          static_cast<float>(to_horizon / longest)};
}

TablePlace transmittance_table_place(const Atmosphere &atmosphere, glm::vec2 spot) {
  const Air air = air_of(atmosphere);
  const double ground = air.ground;
  const double top = air.top;
  const double across = std::clamp(wide(spot.x), 0.0, 1.0);
  const double down = std::clamp(wide(spot.y), 0.0, 1.0);
  const double longest = std::sqrt(top * top - ground * ground);
  const double to_horizon = longest * down;
  const double radius = std::sqrt(to_horizon * to_horizon + ground * ground);
  const double shortest_to_top = top - radius;
  const double distance = shortest_to_top + across * (to_horizon + longest - shortest_to_top);
  // The sum in distance_to_top, solved for the cosine instead: top^2 =
  // r^2 + 2 r mu d + d^2, with r^2 = rho^2 + ground^2 and top^2 = H^2 +
  // ground^2, where H is the longest distance to the horizon.
  const double cos_zenith =
      distance <= 0.0 ? 1.0
                      : (longest * longest - to_horizon * to_horizon - distance * distance) /
                            (2.0 * radius * distance);
  return {.height = static_cast<float>(radius - ground),
          .cos_zenith = static_cast<float>(std::clamp(cos_zenith, -1.0, 1.0))};
}

} // namespace airship::gfx
