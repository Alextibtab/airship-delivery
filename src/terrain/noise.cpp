module airship.terrain;

import std;
import glm;

namespace airship::terrain {

namespace {

// Sixteen directions, evenly round the circle, each one unit long. Written
// out and not worked out with sines, so that they are the same numbers on
// every machine.
constexpr std::array<glm::vec2, 16> directions{{
    {1.0F, 0.0F},
    {0.92387953F, 0.38268343F},
    {0.70710678F, 0.70710678F},
    {0.38268343F, 0.92387953F},
    {0.0F, 1.0F},
    {-0.38268343F, 0.92387953F},
    {-0.70710678F, 0.70710678F},
    {-0.92387953F, 0.38268343F},
    {-1.0F, 0.0F},
    {-0.92387953F, -0.38268343F},
    {-0.70710678F, -0.70710678F},
    {-0.38268343F, -0.92387953F},
    {0.0F, -1.0F},
    {0.38268343F, -0.92387953F},
    {0.70710678F, -0.70710678F},
    {0.92387953F, -0.38268343F},
}};

// A blend from 0 to 1 that starts and ends flat, and whose slope does too
// (Perlin's 6t^5 - 15t^4 + 10t^3): with it the noise has no creases along
// the lines between whole numbers.
float eased(float t) {
  return t * t * t * (t * (t * 6.0F - 15.0F) + 10.0F);
}

void check(const Layers &layers) {
  if (layers.count < 1 || !(layers.finer > 0.0F) || !(layers.weaker > 0.0F)) {
    throw std::invalid_argument{
        "Layered noise needs at least one layer, each finer and weaker than the last by more "
        "than nothing."};
  }
}

// Every layer gets a seed of its own, or each would be the last one shrunk.
std::uint32_t seed_of_layer(std::uint32_t seed, int layer) {
  return seed + 0x9E3779B9U * static_cast<std::uint32_t>(layer + 1);
}

// The number of a cell, from its corner's coordinate, which must be finite.
// A float can hold numbers far too large for 32 bits, and converting one of
// those straight to a whole number is undefined: the compiler may do
// anything. So it is first brought between -2^32 and 2^32 by taking away
// whole times 2^32, which std::fmod does without any rounding. Going to an
// unsigned number then wraps round, and leaves every number that fits in 32
// bits as it was.
std::uint32_t cell_number(float corner) {
  return static_cast<std::uint32_t>(static_cast<std::int64_t>(std::fmod(corner, 4294967296.0F)));
}

} // namespace

std::uint32_t scrambled(std::int32_t x, std::int32_t y, std::uint32_t seed) {
  // Each number is multiplied by a large odd one of its own and the three
  // mixed, then stirred by shifting and multiplying until every bit of the
  // answer depends on every bit that went in (the finishing steps of
  // MurmurHash3). Unsigned sums wrap round and never overflow, so this is
  // the same on every compiler.
  std::uint32_t h = static_cast<std::uint32_t>(x) * 0x9E3779B1U;
  h ^= static_cast<std::uint32_t>(y) * 0x85EBCA77U;
  h ^= seed * 0xC2B2AE3DU;
  h ^= h >> 16U;
  h *= 0x85EBCA6BU;
  h ^= h >> 13U;
  h *= 0xC2B2AE35U;
  h ^= h >> 16U;
  return h;
}

float noise_at(glm::vec2 place, std::uint32_t seed) {
  if (!std::isfinite(place.x) || !std::isfinite(place.y)) {
    return 0.0F;
  }
  const glm::vec2 corner = glm::floor(place);
  const glm::vec2 within = place - corner;
  const std::uint32_t x = cell_number(corner.x);
  const std::uint32_t y = cell_number(corner.y);
  // How far along a corner's direction the place lies from that corner. The
  // sums are unsigned, so the last cell's neighbour is the first.
  const auto along = [&](std::uint32_t across, std::uint32_t down) {
    const std::uint32_t mixed =
        scrambled(static_cast<std::int32_t>(x + across), static_cast<std::int32_t>(y + down), seed);
    const glm::vec2 direction = directions[mixed >> 28U];
    return glm::dot(direction,
                    within - glm::vec2{static_cast<float>(across), static_cast<float>(down)});
  };
  const float blend_x = eased(within.x);
  const float blend_y = eased(within.y);
  const float near = glm::mix(along(0, 0), along(1, 0), blend_x);
  const float far = glm::mix(along(0, 1), along(1, 1), blend_x);
  // Between four corners the blend can reach half the square root of two
  // and no further; times the square root of two, that is 1.
  return std::clamp(glm::mix(near, far, blend_y) * std::numbers::sqrt2_v<float>, -1.0F, 1.0F);
}

float layered_noise(glm::vec2 place, std::uint32_t seed, const Layers &layers) {
  check(layers);
  float total = 0.0F;
  float strength = 1.0F;
  float strengths = 0.0F;
  float scale = 1.0F;
  for (int layer = 0; layer < layers.count; ++layer) {
    total += strength * noise_at(place * scale, seed_of_layer(seed, layer));
    strengths += strength;
    strength *= layers.weaker;
    scale *= layers.finer;
  }
  // Divided by the most the layers could come to, so that the answer stays
  // between -1 and 1 however many there are.
  return total / strengths;
}

float ridged_noise(glm::vec2 place, std::uint32_t seed, const Layers &layers) {
  check(layers);
  float total = 0.0F;
  float strength = 1.0F;
  float strengths = 0.0F;
  float scale = 1.0F;
  for (int layer = 0; layer < layers.count; ++layer) {
    // Folded: 1 where the noise crosses nothing, falling away to 0 on both
    // sides. Squared, which sharpens the crest and widens the hollow.
    const float crest = 1.0F - std::abs(noise_at(place * scale, seed_of_layer(seed, layer)));
    total += strength * crest * crest;
    strengths += strength;
    strength *= layers.weaker;
    scale *= layers.finer;
  }
  return total / strengths;
}

} // namespace airship::terrain
