module airship.sim;

import std;
import glm;

namespace airship::sim {

namespace {

constexpr double turn = 2.0 * std::numbers::pi;

// What all the trains together do to the bit of water that rests at one
// place, and how that changes from place to place and from moment to moment.
struct Sum {
  // How far it has been carried: east, up, south.
  glm::dvec3 carried{0.0};
  // How the carrying sideways changes as the resting place moves: east by
  // east, east by south (which is also south by east) and south by south.
  double east_east = 0.0;
  double east_south = 0.0;
  double south_south = 0.0;
  // How the height changes as the resting place moves east, and south.
  double up_east = 0.0;
  double up_south = 0.0;
  // How fast the bit of water is moving.
  glm::dvec3 velocity{0.0};
};

// A train's way, one unit long, or nothing for a train that has no way or
// no length and so is no wave.
std::optional<glm::dvec2> way_of(const Wave &wave) {
  const glm::dvec2 way{wave.towards};
  const double far = glm::length(way);
  if (!(wave.length > 0.0F) || !(far > 0.0) || !std::isfinite(far)) {
    return std::nullopt;
  }
  return way / far;
}

// Where in its cycle a train going `along` is at a place and a moment, in
// radians, as large as it comes.
//
// Everything is worked out in doubles, whatever the floats it is given and
// gives back: this is a place times a few radians a metre, less a time times
// a few radians a second, and a hundred kilometres out or a week in, a float
// would have no digits left for the part that matters.
double angle_at(const Wave &wave, glm::dvec2 along, glm::dvec2 place, double seconds) {
  // Radians a metre along its way, and radians a second.
  const double tightness = tightness_of(wave.length);
  const double quickness = std::sqrt(gravity * tightness);
  return tightness * glm::dot(along, place) - quickness * seconds + static_cast<double>(wave.phase);
}

Sum sum_at(std::span<const Wave> waves, glm::dvec2 rest, double seconds) {
  Sum sum;
  for (const Wave &wave : waves) {
    const std::optional<glm::dvec2> way = way_of(wave);
    // A train with no length, no rise or no direction is no wave.
    if (!way || !std::isfinite(wave.rise) || wave.rise == 0.0F) {
      continue;
    }
    const glm::dvec2 along = *way;
    const auto rise = static_cast<double>(wave.rise);
    const double tightness = tightness_of(wave.length);
    const double quickness = std::sqrt(gravity * tightness);
    const double angle = angle_at(wave, along, rest, seconds);
    const double sine = std::sin(angle);
    const double cosine = std::cos(angle);
    const double steep = tightness * rise;

    // Round a circle of radius `rise`: back along the wave's way and down
    // in a trough, forward and up on a crest. The last term lifts the
    // circle's middle so that the surface averages the sea's level.
    sum.carried.x -= along.x * rise * sine;
    sum.carried.z -= along.y * rise * sine;
    sum.carried.y += rise * cosine + 0.5 * steep * rise;

    sum.east_east -= along.x * along.x * steep * cosine;
    sum.east_south -= along.x * along.y * steep * cosine;
    sum.south_south -= along.y * along.y * steep * cosine;
    sum.up_east -= along.x * steep * sine;
    sum.up_south -= along.y * steep * sine;

    sum.velocity.x += along.x * rise * quickness * cosine;
    sum.velocity.z += along.y * rise * quickness * cosine;
    sum.velocity.y += rise * quickness * sine;
  }
  return sum;
}

void check(const WaveSettings &settings) {
  const std::array numbers{settings.towards, settings.spread, settings.longest, settings.shorter,
                           settings.steepness};
  if (settings.count < 1 || !(settings.longest > 0.0F) || !(settings.shorter > 0.0F) ||
      !(settings.shorter < 1.0F) || !(settings.steepness >= 0.0F) ||
      !(settings.steepness <= steepest) ||
      !std::ranges::all_of(numbers, [](float number) { return std::isfinite(number); })) {
    throw std::invalid_argument{
        "A sea needs at least one train of waves, a longest length of more than nothing, each "
        "next one a share of the last between nothing and all of it, and a steepness from "
        "nothing to the steepest allowed; and every number must be one."};
  }
}

} // namespace

double speed_of(float length) {
  return std::sqrt(gravity * static_cast<double>(length) / turn);
}

double period_of(float length) {
  return static_cast<double>(length) / speed_of(length);
}

double steepness_of(const Wave &wave) {
  return turn * static_cast<double>(std::abs(wave.rise)) / static_cast<double>(wave.length);
}

double steepness_of(std::span<const Wave> waves) {
  double total = 0.0;
  for (const Wave &wave : waves) {
    total += steepness_of(wave);
  }
  return total;
}

double tightness_of(float length) {
  return turn / static_cast<double>(length);
}

double place_in_cycle(const Wave &wave, glm::vec2 place, double seconds) {
  const std::optional<glm::dvec2> way = way_of(wave);
  if (!way) {
    return 0.0;
  }
  // What is left of the angle after taking whole turns away, which for an
  // angle below nothing is itself below nothing: a turn is added to those.
  const double left = std::fmod(angle_at(wave, *way, glm::dvec2{place}, seconds), turn);
  const double within = left < 0.0 ? left + turn : left;
  // Adding a turn to something a hair below nothing can round to the turn
  // itself, which is the same place as 0.
  return within < turn ? within : 0.0;
}

glm::vec3 carried(std::span<const Wave> waves, glm::vec2 rest, double seconds) {
  return glm::vec3{sum_at(waves, glm::dvec2{rest}, seconds).carried};
}

Water water_at(std::span<const Wave> waves, glm::vec2 place, double seconds) {
  // Near enough, in metres, squared: a thousandth of a millimetre.
  constexpr double near_enough = 1e-12;
  constexpr int tries = 12;
  const glm::dvec2 wanted{place};
  glm::dvec2 rest = wanted;
  Sum sum;
  for (int attempt = 0;; ++attempt) {
    sum = sum_at(waves, rest, seconds);
    const glm::dvec2 miss = rest + glm::dvec2{sum.carried.x, sum.carried.z} - wanted;
    if (glm::dot(miss, miss) < near_enough || attempt == tries) {
      break;
    }
    // How where the water ends up changes as the resting place moves, as
    // two rows of two numbers, and the miss divided by that. Where the
    // surface is about to fold the division is by next to nothing, and the
    // plain correction, the miss itself, is used.
    const double east = 1.0 + sum.east_east;
    const double south = 1.0 + sum.south_south;
    const double both = east * south - sum.east_south * sum.east_south;
    if (both > 1e-3) {
      rest -= glm::dvec2{south * miss.x - sum.east_south * miss.y,
                         east * miss.y - sum.east_south * miss.x} /
              both;
    } else {
      rest -= miss;
    }
  }
  // Two directions that lie in the surface: where the water goes as its
  // resting place moves east, and as it moves south. The surface faces the
  // way that is at right angles to both.
  const glm::dvec3 eastward{1.0 + sum.east_east, sum.up_east, sum.east_south};
  const glm::dvec3 southward{sum.east_south, sum.up_south, 1.0 + sum.south_south};
  const glm::dvec3 facing = glm::cross(southward, eastward);
  const double size = glm::length(facing);
  return {.height = static_cast<float>(sum.carried.y),
          .normal = size > 0.0 ? glm::vec3{facing / size} : glm::vec3{0.0F, 1.0F, 0.0F},
          .velocity = glm::vec3{sum.velocity}};
}

std::vector<Wave> make_waves(const WaveSettings &settings) {
  check(settings);
  // The standard says exactly which numbers this makes from a seed, on every
  // machine. It does not say that of the helpers that turn them into
  // fractions, so that is done here: the top 24 bits, as a number from 0 up
  // to 1.
  std::mt19937 numbers{settings.seed};
  const auto share = [&numbers] { return static_cast<float>(numbers() >> 8U) / 16'777'216.0F; };
  const auto count = static_cast<std::size_t>(settings.count);
  std::vector<Wave> waves(count);
  float length = settings.longest;
  for (std::size_t train = 0; train < count; ++train) {
    // The longest runs nearest the wind and the shorter ones stray further.
    const float stray = settings.spread * (2.0F * share() - 1.0F) * static_cast<float>(train + 1) /
                        static_cast<float>(count);
    const float bearing = settings.towards + stray;
    // North is -Z: a bearing of nothing goes north, a quarter turn east.
    waves[train].towards = {std::sin(bearing), -std::cos(bearing)};
    waves[train].length = length;
    waves[train].rise =
        settings.steepness / static_cast<float>(count) * length / static_cast<float>(turn);
    waves[train].phase = static_cast<float>(turn) * share();
    length *= settings.shorter * (0.95F + 0.1F * share());
  }
  return waves;
}

} // namespace airship::sim
