module airship.gfx;

import std;
import glm;

namespace airship::gfx {

namespace {

// The size of a direction's largest part, if it is one that can be followed:
// every part an ordinary number, and not all of them nothing. Each part is
// asked on its own. Taking the largest first would not do, because "not a
// number" is neither larger nor smaller than anything and a comparison simply
// passes it over.
std::optional<float> largest_part(glm::vec3 direction) {
  if (!std::isfinite(direction.x) || !std::isfinite(direction.y) || !std::isfinite(direction.z)) {
    return std::nullopt;
  }
  const glm::vec3 size_of = glm::abs(direction);
  const float largest = std::max({size_of.x, size_of.y, size_of.z});
  return largest > 0.0F ? std::optional{largest} : std::nullopt;
}

// How much of the whole sphere of directions is seen through the part of a
// cube's face from its corner at (-1, -1) out to (a, b), the face being 2
// across and 1 from the middle of the cube. The share of any rectangle on the
// face comes from four of these, as an area does from four corners.
float share_out_to(float a, float b) {
  return std::atan2(a * b, std::sqrt(a * a + b * b + 1.0F));
}

// How much of the whole sphere of directions one pixel of a cube's face takes
// up: pixel (x, y) of a face `size` pixels a side. Pixels in a face's corners
// look outwards at a slant and take up less than those in its middle. This is
// exact, so the six faces' pixels add up to the whole sphere, 4 pi, however
// few of them there are.
float solid_angle(std::uint32_t x, std::uint32_t y, std::uint32_t size) {
  const float side = 2.0F / static_cast<float>(size);
  const float left = static_cast<float>(x) * side - 1.0F;
  const float top = static_cast<float>(y) * side - 1.0F;
  return share_out_to(left, top) - share_out_to(left + side, top) - share_out_to(left, top + side) +
         share_out_to(left + side, top + side);
}

// The nine shapes the light is measured against, each a simple expression in
// the direction's x, y and z, with the constants that make them comparable.
std::array<float, 9> harmonics(glm::vec3 d) {
  return {
      0.282095F,
      0.488603F * d.y,
      0.488603F * d.z,
      0.488603F * d.x,
      1.092548F * d.x * d.y,
      1.092548F * d.y * d.z,
      0.315392F * (3.0F * d.z * d.z - 1.0F),
      1.092548F * d.x * d.z,
      0.546274F * (d.x * d.x - d.y * d.y),
  };
}

// The `index`th of `count` points spread evenly over a unit square, in an
// order that never bunches (the Hammersley set: the second number is the
// first's binary digits mirrored about the point).
glm::vec2 spread(std::uint32_t index, std::uint32_t count) {
  std::uint32_t bits = index;
  bits = (bits << 16U) | (bits >> 16U);
  bits = ((bits & 0x55555555U) << 1U) | ((bits & 0xAAAAAAAAU) >> 1U);
  bits = ((bits & 0x33333333U) << 2U) | ((bits & 0xCCCCCCCCU) >> 2U);
  bits = ((bits & 0x0F0F0F0FU) << 4U) | ((bits & 0xF0F0F0F0U) >> 4U);
  bits = ((bits & 0x00FF00FFU) << 8U) | ((bits & 0xFF00FF00U) >> 8U);
  return {static_cast<float>(index) / static_cast<float>(count),
          static_cast<float>(bits) * 2.3283064365386963e-10F};
}

// The surroundings as a surface of this roughness reflects them along
// `mirror`: the light from the directions its tiny facets would send that
// way, the likelier a direction the more it counts. The facets are spread as
// the shader's are (GGX), and the eye is taken to be looking straight along
// the reflection, which is the usual simplification.
//
// `light` is asked what arrives from a direction, so that this serves a
// picture of the surroundings and a rule for them alike.
template <typename Light>
glm::vec3 blurred(const Light &light, glm::vec3 mirror, float roughness) {
  // Enough that a hard edge between light and dark comes out within a few
  // hundredths of the true answer (the test compares it with the sum done the
  // other way round); a third as many did not.
  constexpr std::uint32_t samples = 256;
  const float alpha = roughness * roughness;
  // Two directions at right angles to the mirror direction and to each other.
  const glm::vec3 other =
      std::abs(mirror.y) < 0.999F ? glm::vec3{0.0F, 1.0F, 0.0F} : glm::vec3{1.0F, 0.0F, 0.0F};
  const glm::vec3 across = glm::normalize(glm::cross(other, mirror));
  const glm::vec3 along = glm::cross(mirror, across);

  glm::vec3 total{0.0F};
  float weight = 0.0F;
  for (std::uint32_t i = 0; i < samples; ++i) {
    const glm::vec2 point = spread(i, samples);
    // A facet's direction, picked so that likely facets come up often.
    const float turn = glm::two_pi<float>() * point.x;
    const float cosine = std::sqrt((1.0F - point.y) / (1.0F + (alpha * alpha - 1.0F) * point.y));
    const float sine = std::sqrt(std::max(0.0F, 1.0F - cosine * cosine));
    const glm::vec3 facet =
        sine * std::cos(turn) * across + sine * std::sin(turn) * along + cosine * mirror;
    // Where light must come from for that facet to send it along `mirror`.
    const glm::vec3 from = 2.0F * glm::dot(mirror, facet) * facet - mirror;
    const float facing = glm::dot(mirror, from);
    if (facing > 0.0F) {
      total += light(from) * facing;
      weight += facing;
    }
  }
  return weight > 0.0F ? total / weight : light(mirror);
}

} // namespace

glm::vec3 cube_direction(std::size_t face, float u, float v) {
  const float a = 2.0F * u - 1.0F;
  const float b = 2.0F * v - 1.0F;
  switch (face) {
  case 0:
    return glm::normalize(glm::vec3{1.0F, -b, -a});
  case 1:
    return glm::normalize(glm::vec3{-1.0F, -b, a});
  case 2:
    return glm::normalize(glm::vec3{a, 1.0F, b});
  case 3:
    return glm::normalize(glm::vec3{a, -1.0F, -b});
  case 4:
    return glm::normalize(glm::vec3{a, -b, 1.0F});
  case 5:
    return glm::normalize(glm::vec3{-a, -b, -1.0F});
  default:
    throw Error{std::format("A cube has six faces, numbered from 0; there is no face {}.", face)};
  }
}

glm::vec3 CubeImage::towards(glm::vec3 direction) const {
  if (size == 0 || pixels.size() != faces * size * size) {
    throw Error{"A cube image with no pixels cannot be read."};
  }
  // The face is the one the direction's largest part points at, and the other
  // two parts, divided by it, are the place on that face.
  if (!largest_part(direction)) {
    throw Error{"A cube image is read along a direction: this one has no length, or no end."};
  }
  const glm::vec3 size_of = glm::abs(direction);
  std::size_t face = 0;
  float a = 0.0F;
  float b = 0.0F;
  if (size_of.x >= size_of.y && size_of.x >= size_of.z) {
    face = direction.x >= 0.0F ? 0 : 1;
    a = (direction.x >= 0.0F ? -direction.z : direction.z) / size_of.x;
    b = -direction.y / size_of.x;
  } else if (size_of.y >= size_of.z) {
    face = direction.y >= 0.0F ? 2 : 3;
    a = direction.x / size_of.y;
    b = (direction.y >= 0.0F ? direction.z : -direction.z) / size_of.y;
  } else {
    face = direction.z >= 0.0F ? 4 : 5;
    a = (direction.z >= 0.0F ? direction.x : -direction.x) / size_of.z;
    b = -direction.y / size_of.z;
  }
  // In pixels, measured between pixel centres, and kept on the face: at a
  // face's edge the blend is with the edge pixel again, not with the
  // neighbouring face, which is close enough for light this smooth.
  const float limit = static_cast<float>(size - 1);
  const float x = std::clamp((a + 1.0F) * 0.5F * static_cast<float>(size) - 0.5F, 0.0F, limit);
  const float y = std::clamp((b + 1.0F) * 0.5F * static_cast<float>(size) - 0.5F, 0.0F, limit);
  const auto left = static_cast<std::uint32_t>(x);
  const auto top = static_cast<std::uint32_t>(y);
  const std::uint32_t right = std::min(left + 1, size - 1);
  const std::uint32_t bottom = std::min(top + 1, size - 1);
  const float across = x - static_cast<float>(left);
  const float down = y - static_cast<float>(top);
  return glm::mix(glm::mix(at(face, left, top), at(face, right, top), across),
                  glm::mix(at(face, left, bottom), at(face, right, bottom), across), down);
}

CubeImage make_cube(std::uint32_t size, const std::function<glm::vec3(glm::vec3)> &light) {
  if (size == 0) {
    throw Error{"A cube image needs at least one pixel to a side."};
  }
  CubeImage cube{.size = size, .pixels = {}};
  cube.pixels.reserve(CubeImage::faces * size * size);
  for (std::size_t face = 0; face < CubeImage::faces; ++face) {
    for (std::uint32_t y = 0; y < size; ++y) {
      for (std::uint32_t x = 0; x < size; ++x) {
        // Through the middle of the pixel.
        cube.pixels.push_back(
            light(cube_direction(face, (static_cast<float>(x) + 0.5F) / static_cast<float>(size),
                                 (static_cast<float>(y) + 0.5F) / static_cast<float>(size))));
      }
    }
  }
  return cube;
}

glm::vec3 Surroundings::towards(glm::vec3 direction) const {
  // Brought to a size near 1 before its length is taken. A length is found by
  // squaring, and the square of a very long or very short direction does not
  // fit in a float though the direction itself does.
  const std::optional<float> largest = largest_part(direction);
  if (!largest) {
    throw Error{"Light comes from a direction: this one has no length, or no end."};
  }
  const glm::vec3 scaled = direction / *largest;
  // How far up or down the direction points, from 0 at the horizon to 1. The
  // square root makes the colour change fastest near the horizon, as a real
  // sky's does, which gives a reflection a horizon to show.
  const float up = scaled.y / glm::length(scaled);
  return up >= 0.0F ? glm::mix(horizon, overhead, std::sqrt(up))
                    : glm::mix(horizon, below, std::sqrt(-up));
}

MattLight matt_light(const CubeImage &surroundings) {
  if (surroundings.size == 0 ||
      surroundings.pixels.size() != CubeImage::faces * surroundings.size * surroundings.size) {
    throw Error{"A cube image with no pixels has no light to gather."};
  }
  const std::uint32_t size = surroundings.size;
  MattLight light{};
  for (std::size_t face = 0; face < CubeImage::faces; ++face) {
    for (std::uint32_t y = 0; y < size; ++y) {
      for (std::uint32_t x = 0; x < size; ++x) {
        const float u = (static_cast<float>(x) + 0.5F) / static_cast<float>(size);
        const float v = (static_cast<float>(y) + 0.5F) / static_cast<float>(size);
        const std::array<float, 9> shapes = harmonics(cube_direction(face, u, v));
        const float share = solid_angle(x, y, size);
        for (std::size_t i = 0; i < light.size(); ++i) {
          light[i] += surroundings.at(face, x, y) * (shapes[i] * share);
        }
      }
    }
  }
  // A matt surface answers to each of the three orders of shape by a fixed
  // amount (pi, two thirds of pi, a quarter of pi), and gives back one part in
  // pi of the light that falls on it. Both are folded in here, so that
  // matt_light_on and the shader have only to add up.
  constexpr std::array<float, 9> answers{1.0F,  2.0F / 3.0F, 2.0F / 3.0F, 2.0F / 3.0F, 0.25F,
                                         0.25F, 0.25F,       0.25F,       0.25F};
  for (std::size_t i = 0; i < light.size(); ++i) {
    light[i] *= answers[i];
  }
  return light;
}

glm::vec3 matt_light_on(const MattLight &light, glm::vec3 normal) {
  const std::array<float, 9> shapes = harmonics(normal);
  glm::vec3 total{0.0F};
  for (std::size_t i = 0; i < light.size(); ++i) {
    total += light[i] * shapes[i];
  }
  // The nine numbers are an approximation, and where the surroundings are
  // very dark on one side it can dip a little below nothing.
  return glm::max(total, glm::vec3{0.0F});
}

std::vector<CubeImage> blurred_by_roughness(const CubeImage &surroundings, std::uint32_t levels) {
  if (levels == 0) {
    throw Error{"The blurred copies of the surroundings need at least one level."};
  }
  if (surroundings.size == 0 ||
      surroundings.pixels.size() != CubeImage::faces * surroundings.size * surroundings.size) {
    throw Error{"A cube image with no pixels cannot be blurred."};
  }
  // The number of times a size can be halved before nothing is left is the
  // number of binary digits it has. Asked this way, and not by halving it
  // `levels` times to see, because shifting a number by more places than it
  // has is not defined.
  if (levels > static_cast<std::uint32_t>(std::bit_width(surroundings.size))) {
    throw Error{std::format("A cube {} pixels a side cannot be halved into {} levels.",
                            surroundings.size, levels)};
  }
  std::vector<CubeImage> result;
  result.reserve(levels);
  result.push_back(surroundings);
  for (std::uint32_t level = 1; level < levels; ++level) {
    const float roughness = static_cast<float>(level) / static_cast<float>(levels - 1);
    result.push_back(make_cube(surroundings.size >> level, [&](glm::vec3 direction) {
      return blurred([&](glm::vec3 from) { return surroundings.towards(from); }, direction,
                     roughness);
    }));
  }
  return result;
}

std::vector<CubeImage> blurred_by_roughness(const Surroundings &surroundings, std::uint32_t size,
                                            std::uint32_t levels) {
  if (levels == 0) {
    throw Error{"The blurred copies of the surroundings need at least one level."};
  }
  if (levels > static_cast<std::uint32_t>(std::bit_width(size))) {
    throw Error{
        std::format("A cube {} pixels a side cannot be halved into {} levels.", size, levels)};
  }
  const auto light = [&](glm::vec3 from) { return surroundings.towards(from); };
  std::vector<CubeImage> result;
  result.reserve(levels);
  result.push_back(make_cube(size, light));
  for (std::uint32_t level = 1; level < levels; ++level) {
    const float roughness = static_cast<float>(level) / static_cast<float>(levels - 1);
    // Plain surroundings are the same all the way round, and so is any blur
    // of them: what is seen depends only on how high the direction points.
    // So the blur is worked out for a run of heights from straight down to
    // straight up, a few dozen sums and not one for every pixel, and each
    // pixel takes its answer from between the two heights nearest its own.
    constexpr std::size_t heights = 65;
    std::array<glm::vec3, heights> at_height{};
    for (std::size_t i = 0; i < heights; ++i) {
      const float height = 2.0F * static_cast<float>(i) / static_cast<float>(heights - 1) - 1.0F;
      const glm::vec3 direction{std::sqrt(std::max(0.0F, 1.0F - height * height)), height, 0.0F};
      at_height[i] = blurred(light, direction, roughness);
    }
    result.push_back(make_cube(size >> level, [&](glm::vec3 direction) {
      const float place =
          std::clamp((direction.y + 1.0F) * 0.5F, 0.0F, 1.0F) * static_cast<float>(heights - 1);
      const auto below = std::min(static_cast<std::size_t>(place), heights - 2);
      return glm::mix(at_height[below], at_height[below + 1], place - static_cast<float>(below));
    }));
  }
  return result;
}

} // namespace airship::gfx
