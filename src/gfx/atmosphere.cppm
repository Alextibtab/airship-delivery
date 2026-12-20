export module airship.gfx:atmosphere;

import std;
import glm;

export namespace airship::gfx {

// The sky is light from the sun scattered by the air on its way to the eye.
// This file describes the air and works out, on the CPU, how much light gets
// through it along a ray. The GPU does the same into tables that the passes
// drawing the sky read (docs/notes/sky.md has the whole of it). Those tables
// are checked against what is worked out here.
//
// The method is Hillaire's ("A Scalable and Production Ready Sky and
// Atmosphere Rendering Technique", 2020), and the numbers describing the
// Earth's air are his, which he took from Bruneton's.

// The air round a planet, as three layers that each thin out with height and
// each take light out of a ray in their own way. Lengths are in kilometres,
// and the coefficients in "per kilometre": how much of the light is taken
// out over one kilometre where the layer is at its thickest. A coefficient
// has three numbers, for red, green and blue light, where a layer treats
// colours differently.
struct Atmosphere {
  // The planet's radius, and that of the top of the air: above the top there
  // is none.
  float ground_radius = 6360.0F;
  float top_radius = 6460.0F;

  // Molecules of the air itself ("Rayleigh scattering"). They scatter blue
  // light about five times as much as red, which is why the sky is blue and
  // the setting sun red. They do not absorb. Their density halves every
  // 8 ln 2 km or so: it is e^(-height / rayleigh_height).
  glm::vec3 rayleigh_scattering{5.802e-3F, 13.558e-3F, 33.1e-3F};
  float rayleigh_height = 8.0F;

  // Dust and droplets ("Mie scattering"), the haze near the ground. They
  // scatter all colours alike, mostly forwards, and absorb a little. Their
  // density is e^(-height / mie_height).
  float mie_scattering = 3.996e-3F;
  float mie_absorption = 0.444e-3F;
  float mie_height = 1.2F;
  // How much the haze sends light onwards rather than back, from -1 (all
  // back) through 0 (alike every way) to 1 (all onwards): the "asymmetry"
  // of its phase function. Hillaire's 0.8 makes the bright glow round the
  // sun.
  float mie_asymmetry = 0.8F;

  // Ozone, which scatters nothing but absorbs orange and red light. It is what
  // keeps the sky blue overhead at sunset. Its density is a tent: none below
  // ozone_centre - ozone_half_width, rising in a straight line to the full
  // amount at ozone_centre, and back down to none at ozone_centre +
  // ozone_half_width.
  glm::vec3 ozone_absorption{0.650e-3F, 1.881e-3F, 0.085e-3F};
  float ozone_centre = 25.0F;
  float ozone_half_width = 15.0F;

  // The share of the light reaching the ground that it sends back, alike for
  // every colour, from 0 to 1 ("albedo"). Light from the ground lights the
  // air above it again. 0.3 is about the Earth's average.
  float ground_albedo = 0.3F;

  // Two atmospheres are the same if every number is.
  friend bool operator==(const Atmosphere &, const Atmosphere &) = default;
};

// Throws Error unless an atmosphere is one the working-out can use: every
// number an ordinary number, the radii more than 0 with the top above the
// ground, the coefficients not below 0, and the heights and the ozone's half
// width at least 0.01 km: 10 m. A layer thinner than that would take more
// steps to add up than transmittance_to_top can afford. The ground's albedo
// must be from 0 to 1, and the haze's asymmetry between -1 and 1.
void check(const Atmosphere &atmosphere);

// How much light the air takes out of a ray per kilometre at a height above
// the ground, in kilometres: scattered and absorbed, all three layers
// together ("extinction"). Above the top of the air, none.
[[nodiscard]] glm::vec3 extinction(const Atmosphere &atmosphere, float height);

// How much of the light that sets out from a place along a direction reaches
// the top of the air, 1 being all of it, for red, green and blue
// ("transmittance"). The place is `height` km above the ground, taken as 0 if
// below it and as the top if above it. The direction is given by the cosine
// of its angle from straight up ("zenith"): 1 straight up, 0 level, -1
// straight down. A ray that meets the ground first gets no light through: 0.
// Light is the same both ways, so it is also how much of the sun's light
// reaches the place from that direction.
//
// The air along the ray is added up in small steps, each a 24th of the
// thinnest layer's height or less, enough that the result is within a few
// hundred thousandths of the exact one. The GPU's tables take
// fewer, and are checked against this. Throws Error if the atmosphere fails
// `check`.
[[nodiscard]] glm::vec3 transmittance_to_top(const Atmosphere &atmosphere, float height,
                                             float cos_zenith);

// The transmittance table holds transmittance_to_top for every height and
// every direction that reaches the top without meeting the ground. Bruneton's
// layout ("Precomputed Atmospheric Scattering", 2008, as his 2017 code has
// it) puts them in a square from 0 to 1 each way, with more of the table
// where the light changes most: near the ground and near the horizon.
//
// Across, 0 is straight up and 1 the ray that just grazes the ground: the
// distance to the top of the air, from its shortest to its longest at that
// height. Down, 0 is the ground and 1 the top: the distance to the horizon,
// from none to the most there can be.
struct TablePlace {
  float height = 0.0F;
  float cos_zenith = 1.0F;
};
// Where a place and direction is in the table, each part from 0 to 1. The
// height is held to the air as transmittance_to_top holds it, and a direction
// that meets the ground is put at the edge, as the ray that grazes it.
[[nodiscard]] glm::vec2 transmittance_table_spot(const Atmosphere &atmosphere, float height,
                                                 float cos_zenith);
// Which place and direction a spot in the table stands for: the other way
// round. Each part of the spot is held to between 0 and 1.
[[nodiscard]] TablePlace transmittance_table_place(const Atmosphere &atmosphere, glm::vec2 spot);

} // namespace airship::gfx
