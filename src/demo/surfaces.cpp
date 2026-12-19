module airship.demo;

import std;
import glm;
import airship.core;

namespace airship::demo {

namespace {

// What a made-up material is at one place on it. Everything else is worked
// out from this.
struct Spot {
  // How far the surface stands out there, in any unit: only differences
  // between neighbours matter, and Pattern::relief says how deep one unit is.
  float height = 0.0F;
  // Linear red, green and blue.
  glm::vec3 colour{1.0F};
  float metallic = 0.0F;
  float roughness = 1.0F;
};

struct Pattern {
  std::string_view name;
  // The surface at a place on the picture: `u` across it and `v` down it,
  // each from 0 to 1. It must come to the same at 1 as at 0, both ways, so
  // that the picture joins up with itself.
  Spot (*at)(float u, float v);
  // How deep one unit of height is, as a share of the picture's width. This
  // is what turns heights into slopes.
  float relief;
};

// A number from 0 to 1 that depends on three whole numbers and looks as if
// it did not: the same every time, and nothing like its neighbours'. The
// multipliers are large odd numbers that mix the bits; nothing depends on
// which ones.
float scattered(int x, int y, int which) {
  auto bits = static_cast<std::uint32_t>(x) * 374761393U +
              static_cast<std::uint32_t>(y) * 668265263U +
              static_cast<std::uint32_t>(which) * 2246822519U;
  bits = (bits ^ (bits >> 13U)) * 1274126177U;
  bits ^= bits >> 16U;
  return static_cast<float>(bits & 0xFFFFFFU) / 16777216.0F;
}

// 0 below `from`, 1 above `to`, and a smooth rise between.
float eased(float from, float to, float value) {
  const float along = std::clamp((value - from) / (to - from), 0.0F, 1.0F);
  return along * along * (3.0F - 2.0F * along);
}

// The remainder that is never negative, for counting round a circle.
int wrapped(int value, int period) {
  return ((value % period) + period) % period;
}

// Smooth noise: a scattered number at each crossing of a grid of `cells`
// squares a side, blended between crossings. The grid wraps, so the noise
// joins up with itself at the picture's edges, and repeats beyond them.
float noise(float u, float v, int cells, int which) {
  const float x = u * static_cast<float>(cells);
  const float y = v * static_cast<float>(cells);
  const auto column = static_cast<int>(std::floor(x));
  const auto row = static_cast<int>(std::floor(y));
  const float across = eased(0.0F, 1.0F, x - static_cast<float>(column));
  const float down = eased(0.0F, 1.0F, y - static_cast<float>(row));
  const auto corner = [&](int right, int below) {
    return scattered(wrapped(column + right, cells), wrapped(row + below, cells), which);
  };
  return glm::mix(glm::mix(corner(0, 0), corner(1, 0), across),
                  glm::mix(corner(0, 1), corner(1, 1), across), down);
}

// Noise with finer noise laid over it, each layer half as strong and twice
// as fine: large shapes with ragged edges, as rust and wear have.
float ragged(float u, float v, int cells, int which) {
  float total = 0.0F;
  float strength = 0.5F;
  int fineness = cells;
  for (int layer = 0; layer < 4; ++layer) {
    total += strength * noise(u, v, fineness, which + layer);
    strength *= 0.5F;
    fineness *= 2;
  }
  return total / 0.9375F;
}

// Iron plates, two across the picture and two down, with a groove where they
// meet and a rivet inside each corner. The plates are polished and the
// grooves dull.
Spot riveted_plates(float u, float v) {
  const float x = glm::fract(u * 2.0F);
  const float y = glm::fract(v * 2.0F);
  const float from_edge = std::min({x, 1.0F - x, y, 1.0F - y});
  const float in_groove = 1.0F - eased(0.012F, 0.03F, from_edge);
  // The nearest of the four rivets, each a little way in from a corner.
  const glm::vec2 to_rivet{std::min(x, 1.0F - x) - 0.1F, std::min(y, 1.0F - y) - 0.1F};
  const float from_rivet = glm::length(to_rivet) / 0.045F;
  const float rivet = from_rivet < 1.0F ? std::sqrt(1.0F - from_rivet * from_rivet) : 0.0F;
  const float wear = ragged(u, v, 8, 11);
  return {
      .height = -in_groove + 1.4F * rivet + 0.06F * wear,
      .colour = glm::vec3{0.56F, 0.57F, 0.58F} * glm::mix(1.0F, 0.35F, in_groove),
      .metallic = 1.0F,
      .roughness = glm::mix(0.22F + 0.2F * wear, 0.85F, in_groove),
  };
}

// Copper beaten all over with a round hammer: a grid of dents, each knocked
// a little out of line, and smoother where the hammer struck.
Spot hammered_copper(float u, float v) {
  constexpr int dents = 7;
  const float x = u * static_cast<float>(dents);
  const float y = v * static_cast<float>(dents);
  const auto column = static_cast<int>(std::floor(x));
  const auto row = static_cast<int>(std::floor(y));
  float depth = 0.0F;
  for (int below = -1; below <= 1; ++below) {
    for (int right = -1; right <= 1; ++right) {
      const int across = wrapped(column + right, dents);
      const int down = wrapped(row + below, dents);
      const glm::vec2 middle{
          static_cast<float>(column + right) + 0.25F + 0.5F * scattered(across, down, 21),
          static_cast<float>(row + below) + 0.25F + 0.5F * scattered(across, down, 22)};
      const float width = 0.55F + 0.2F * scattered(across, down, 23);
      const float away = glm::length(glm::vec2{x, y} - middle) / width;
      depth = std::max(depth, away < 1.0F ? 1.0F - away * away : 0.0F);
    }
  }
  return {
      .height = -depth,
      .colour = glm::vec3{0.955F, 0.637F, 0.538F} * glm::mix(0.8F, 1.0F, depth),
      .metallic = 1.0F,
      .roughness = glm::mix(0.42F, 0.16F, depth),
  };
}

// Steel under blue paint that has come away in patches. The paint is not
// metal and stands a little proud of the steel, which shows as an edge.
Spot chipped_paint(float u, float v) {
  const float painted = eased(0.46F, 0.5F, ragged(u, v, 4, 31));
  const float grain = noise(u, v, 64, 35);
  return {
      .height = painted + 0.08F * grain,
      .colour = glm::mix(glm::vec3{0.56F, 0.57F, 0.58F}, glm::vec3{0.08F, 0.22F, 0.36F}, painted),
      .metallic = 1.0F - painted,
      .roughness = glm::mix(0.3F + 0.25F * grain, 0.55F, painted),
  };
}

// Planks laid across the picture, four down it, each of its own shade, with
// a gap between planks and a grain along them.
Spot planks(float u, float v) {
  constexpr int boards = 4;
  const float down = v * static_cast<float>(boards);
  const auto board = static_cast<int>(std::floor(down));
  const float within = down - static_cast<float>(board);
  const float in_gap = 1.0F - eased(0.02F, 0.06F, std::min(within, 1.0F - within));
  // Each plank is cut somewhere along its length, at a place of its own.
  const float along = glm::fract(u + scattered(board, 0, 41));
  const float in_cut = 1.0F - eased(0.004F, 0.012F, std::min(along, 1.0F - along));
  const float gap = std::max(in_gap, in_cut);
  // Grain: noise much finer down the plank than along it. The noise repeats
  // however far it is followed, so going down it eight times as fast is all
  // that takes.
  const float grain =
      0.6F * noise(u, 8.0F * v, 8, 43 + board) + 0.4F * noise(u, 16.0F * v, 16, 47 + board);
  const float shade = 0.75F + 0.5F * scattered(board, 1, 42);
  return {
      .height = -gap + 0.12F * grain,
      .colour = glm::vec3{0.36F, 0.2F, 0.09F} * shade * glm::mix(0.75F, 1.1F, grain) *
                glm::mix(1.0F, 0.25F, gap),
      .metallic = 0.0F,
      .roughness = glm::mix(0.55F + 0.25F * grain, 0.95F, gap),
  };
}

constexpr std::array patterns{
    Pattern{.name = "Riveted plates", .at = riveted_plates, .relief = 0.012F},
    Pattern{.name = "Hammered copper", .at = hammered_copper, .relief = 0.035F},
    Pattern{.name = "Chipped paint", .at = chipped_paint, .relief = 0.004F},
    Pattern{.name = "Planks", .at = planks, .relief = 0.012F},
};
static_assert(patterns.size() == surface_count);

// A number from 0 to 1 as a byte.
std::byte as_byte(float value) {
  return static_cast<std::byte>(std::lround(std::clamp(value, 0.0F, 1.0F) * 255.0F));
}

// Real brightness to the number a picture file stores for it (sRGB): the
// standard's curve, which gives dark shades more of the 256 steps.
float stored_as(float light) {
  const float limited = std::clamp(light, 0.0F, 1.0F);
  return limited <= 0.0031308F ? 12.92F * limited
                               : 1.055F * std::pow(limited, 1.0F / 2.4F) - 0.055F;
}

Surface made_from(const Pattern &pattern, int size) {
  const auto side = static_cast<std::size_t>(size);
  std::vector<Spot> spots(side * side);
  const auto spot = [&](int x, int y) -> Spot & {
    return spots[static_cast<std::size_t>(wrapped(y, size)) * side +
                 static_cast<std::size_t>(wrapped(x, size))];
  };
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      // The middle of each pixel.
      spot(x, y) = pattern.at((static_cast<float>(x) + 0.5F) / static_cast<float>(size),
                              (static_cast<float>(y) + 0.5F) / static_cast<float>(size));
    }
  }

  const core::Extent extent{.width = size, .height = size};
  Surface surface{.name = pattern.name,
                  .colours = {.size = extent, .pixels = {}},
                  .numbers = {.size = extent, .pixels = {}},
                  .bumps = {.size = extent, .pixels = {}}};
  surface.colours.pixels.reserve(4 * spots.size());
  surface.numbers.pixels.reserve(4 * spots.size());
  surface.bumps.pixels.reserve(4 * spots.size());
  // Added up as doubles. A float holds about seven digits, and a sum over a
  // large picture's pixels grows until each number added to it is rounded
  // to the sum's last digit: at 1024 pixels a side the average came out a
  // hundredth wrong.
  glm::dvec3 colour{0.0};
  double metallic = 0.0;
  double roughness = 0.0;
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      const Spot &here = spot(x, y);
      surface.colours.pixels.insert(surface.colours.pixels.end(),
                                    {as_byte(stored_as(here.colour.r)),
                                     as_byte(stored_as(here.colour.g)),
                                     as_byte(stored_as(here.colour.b)), std::byte{255}});
      surface.numbers.pixels.insert(
          surface.numbers.pixels.end(),
          {std::byte{0}, as_byte(here.roughness), as_byte(here.metallic), std::byte{255}});
      // How steeply the surface climbs to the right and down the picture,
      // from the heights either side, counting round the picture's edges.
      // A surface that climbs to the right faces a little to the left, and
      // so on; and the picture's "up" is the way `y` falls, which is why
      // the second has no minus sign.
      const float per_pixel = 0.5F * static_cast<float>(size) * pattern.relief;
      const float to_the_right = (spot(x + 1, y).height - spot(x - 1, y).height) * per_pixel;
      const float downwards = (spot(x, y + 1).height - spot(x, y - 1).height) * per_pixel;
      const glm::vec3 faces = glm::normalize(glm::vec3{-to_the_right, downwards, 1.0F});
      surface.bumps.pixels.insert(surface.bumps.pixels.end(),
                                  {as_byte(0.5F * faces.x + 0.5F), as_byte(0.5F * faces.y + 0.5F),
                                   as_byte(0.5F * faces.z + 0.5F), std::byte{255}});
      colour += glm::dvec3{here.colour};
      metallic += static_cast<double>(here.metallic);
      roughness += static_cast<double>(here.roughness);
    }
  }
  const auto count = static_cast<double>(spots.size());
  surface.colour = glm::vec3{colour / count};
  surface.metallic = static_cast<float>(metallic / count);
  surface.roughness = static_cast<float>(roughness / count);
  return surface;
}

} // namespace

std::array<Surface, surface_count> make_surfaces(int size) {
  if (size < 2) {
    throw assets::Error{std::format("A picture of a surface must be at least 2 pixels a side, and "
                                    "{} were asked for.",
                                    size)};
  }
  return {made_from(patterns[0], size), made_from(patterns[1], size), made_from(patterns[2], size),
          made_from(patterns[3], size)};
}

} // namespace airship::demo
