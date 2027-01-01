module airship.terrain;

import std;
import glm;

namespace airship::terrain {

namespace {

// A number from 0 to 1 for the `which`-th thing drawn at random for the
// `number`-th island of a seed: scrambled's whole number, with its top 24
// bits made a fraction, which a float holds exactly.
float chance(std::uint32_t seed, std::uint32_t number, std::uint32_t which) {
  return static_cast<float>(
             scrambled(static_cast<std::int32_t>(number), static_cast<std::int32_t>(which), seed) >>
             8U) /
         16'777'216.0F;
}

// How far from its middle an island's square reaches at most: to a corner.
float reach(const PlacedIsland &island) {
  return 0.5F * std::numbers::sqrt2_v<float> * island.settings.size;
}

// How many places are tried for an island before it is given up.
constexpr std::uint32_t tries = 64;

} // namespace

std::vector<PlacedIsland> scatter_islands(const ArchipelagoSettings &settings,
                                          std::span<const PlacedIsland> taken) {
  // Written so that a number that is not one fails too: it is neither more
  // nor less than anything.
  if (!(settings.size > 0.0F) || !(settings.spacing > 0.0F) || !(settings.smallest > 0.0F) ||
      !(settings.largest >= settings.smallest) || !(settings.largest <= settings.size) ||
      !std::isfinite(settings.size) || !(settings.apart >= 0.0F) ||
      !std::isfinite(settings.apart) || !std::isfinite(settings.middle.x) ||
      !std::isfinite(settings.middle.y) || !(settings.island.size > 0.0F)) {
    throw std::invalid_argument{
        "Islands are scattered over a sea more than nothing across, with points more than "
        "nothing apart, from a smallest island more than nothing across to a largest no smaller "
        "than that and no larger than the sea."};
  }
  const auto count = static_cast<std::uint32_t>(std::max(settings.count, 0));
  // Each island's size first, then the largest first: a large island needs
  // a large gap, and is the one least likely to find it once the small
  // ones are down.
  std::vector<std::pair<float, std::uint32_t>> sizes;
  sizes.reserve(count);
  for (std::uint32_t number = 0; number < count; ++number) {
    // Squared, so that small ones are the commoner.
    const float share = chance(settings.seed, number, 0);
    sizes.emplace_back(glm::mix(settings.smallest, settings.largest, share * share), number);
  }
  std::ranges::sort(sizes, std::greater{});

  std::vector<PlacedIsland> placed;
  placed.reserve(count);
  for (const auto &[size, number] : sizes) {
    PlacedIsland island;
    island.settings = settings.island;
    island.settings.seed = scrambled(static_cast<std::int32_t>(number), 1, settings.seed);
    // A whole number of squares of the spacing asked for, so the island is
    // as near the size drawn as that allows, and never fewer than two
    // points a side.
    const auto squares = std::max(1.0F, std::round(size / settings.spacing));
    island.settings.side = static_cast<std::uint32_t>(squares) + 1;
    island.settings.size = squares * settings.spacing;
    // Everything measured in metres on the island goes with its size.
    const float scale = island.settings.size / settings.island.size;
    island.settings.peak *= scale;
    island.settings.rise *= scale;
    island.settings.soften *= scale;
    island.settings.ridge *= scale;
    island.turned = glm::two_pi<float>() * chance(settings.seed, number, 2);
    // Its middle may be anywhere that keeps its square inside the sea's,
    // however it is turned.
    const float room = 0.5F * settings.size - reach(island);
    if (room < 0.0F) {
      continue;
    }
    for (std::uint32_t attempt = 0; attempt < tries; ++attempt) {
      island.at = settings.middle +
                  room * glm::vec2{2.0F * chance(settings.seed, number, 3 + 2 * attempt) - 1.0F,
                                   2.0F * chance(settings.seed, number, 4 + 2 * attempt) - 1.0F};
      const auto clear_of = [&](const PlacedIsland &other) {
        const float gap = settings.apart * std::max(island.settings.size, other.settings.size);
        return glm::distance(island.at, other.at) >= reach(island) + reach(other) + gap;
      };
      if (std::ranges::all_of(placed, clear_of) && std::ranges::all_of(taken, clear_of)) {
        placed.push_back(island);
        break;
      }
    }
  }
  return placed;
}

float height_at(const PlacedIsland &island, const HeightField &made, glm::vec2 place) {
  // The place as the island's own square sees it: moved to the island's
  // middle and turned back. A turn to the left by `turned` takes east
  // (+x) towards north (-z, which is -y here).
  const glm::vec2 from_middle = place - island.at;
  const float cos = std::cos(island.turned);
  const float sin = std::sin(island.turned);
  return made.height_at(
      {cos * from_middle.x - sin * from_middle.y, sin * from_middle.x + cos * from_middle.y});
}

} // namespace airship::terrain
