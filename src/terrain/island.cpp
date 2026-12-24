module airship.terrain;

import std;
import glm;

namespace airship::terrain {

namespace {

// Seeds for the island's separate noises, added to its own.
constexpr std::uint32_t outline_seed = 0x0000'1000U;
constexpr std::uint32_t warp_seed = 0x0000'2000U;
constexpr std::uint32_t lopsided_seed = 0x0000'3000U;
constexpr std::uint32_t relief_seed = 0x0000'4000U;

// The share of the square, from its middle, that land may lie in: the rest
// is kept as sea, so that there is room for the sea floor to fall away.
constexpr float land_within = 0.82F;

void check(const IslandSettings &settings) {
  const auto more_than_nothing = [](float number) {
    return std::isfinite(number) && number > 0.0F;
  };
  const std::array others{settings.ragged,   settings.warp,  settings.land,
                          settings.peak,     settings.beach, settings.soften,
                          settings.lopsided, settings.floor, settings.relief};
  // A size can be more than nothing and still too small to share out: the
  // spacing between points then rounds to nothing, and the field made could
  // not say where a place on it is.
  if (settings.side < 2 || !more_than_nothing(settings.size) ||
      !more_than_nothing(settings.size / static_cast<float>(settings.side - 1)) ||
      !more_than_nothing(settings.lump) || !more_than_nothing(settings.rise) ||
      !more_than_nothing(settings.drop) || !more_than_nothing(settings.ridge) ||
      !std::ranges::all_of(others, [](float number) { return std::isfinite(number); })) {
    throw std::invalid_argument{
        "An island needs at least two points a side, and a size, a lump, a rise, a drop and a "
        "ridge of more than nothing; its points must be more than nothing apart; and every "
        "number must be one."};
  }
}

// A place on the grid, from -1 to 1 across the square each way.
glm::vec2 in_square(std::uint32_t east, std::uint32_t south, std::uint32_t side) {
  const auto last = static_cast<float>(side - 1);
  return {2.0F * static_cast<float>(east) / last - 1.0F,
          2.0F * static_cast<float>(south) / last - 1.0F};
}

// The outline's number at a place in the square.
float outline_at(glm::vec2 place, const IslandSettings &settings) {
  // Pushed sideways by two more noises, slower than the outline's own.
  const float lumps = 0.5F / settings.lump;
  const glm::vec2 slow = place * (0.6F * lumps);
  const glm::vec2 pushed =
      place + 2.0F * settings.warp *
                  glm::vec2{layered_noise(slow, settings.seed + warp_seed, {.count = 2}),
                            layered_noise(slow + glm::vec2{31.7F, -12.3F},
                                          settings.seed + warp_seed, {.count = 2})};
  // The noise, from 0 to 1.
  const float noise =
      0.5F + 0.5F * layered_noise(pushed * lumps, settings.seed + outline_seed, {.count = 5});
  // How near the square's edge the place is: 0 at the middle, 1 at the edge
  // of where land may lie and beyond. This shape, (1 - x^2)(1 - y^2) taken
  // from 1, fills a square better than a circle does (Patel, "Island
  // shaping functions").
  const glm::vec2 inside = glm::min(glm::abs(place) / land_within, glm::vec2{1.0F});
  const float edge = 1.0F - (1.0F - inside.x * inside.x) * (1.0F - inside.y * inside.y);
  const float ragged = glm::clamp(settings.ragged, 0.0F, 1.0F);
  // Land is where the mix of the two is over a half. At the edge the round
  // part is 0 and the noise at most 1, so with no more than half of it noise
  // the edge is always sea; with more, the last step sees to it.
  const float mixed = ragged * noise + (1.0F - ragged) * (1.0F - edge) +
                      0.5F * (glm::clamp(settings.land, 0.0F, 1.0F) - 0.5F);
  return glm::min(mixed - 0.5F, 1.0F - edge - 1e-3F);
}

// Each number of a square grid replaced by the average of those within
// `reach` points of it along its row, then the same along its column, three
// times over: which comes close to the bell-shaped blur a lens gives. Past
// an edge the edge's own number is used.
void blur(std::vector<float> &grid, std::uint32_t side, std::uint32_t reach) {
  if (reach == 0) {
    return;
  }
  std::vector<float> line(side);
  const auto along = [&](std::size_t first, std::size_t step) {
    for (std::uint32_t at = 0; at < side; ++at) {
      line[at] = grid[first + at * step];
    }
    const auto held = [&](std::int64_t at) {
      return line[static_cast<std::size_t>(std::clamp<std::int64_t>(at, 0, side - 1))];
    };
    // A running sum: each step takes in the number entering the window and
    // lets go of the one leaving it.
    double sum = 0.0;
    for (std::int64_t at = -std::int64_t{reach}; at <= std::int64_t{reach}; ++at) {
      sum += static_cast<double>(held(at));
    }
    const double window = 2.0 * static_cast<double>(reach) + 1.0;
    for (std::uint32_t at = 0; at < side; ++at) {
      grid[first + at * step] = static_cast<float>(sum / window);
      sum += static_cast<double>(held(std::int64_t{at} + reach + 1)) -
             static_cast<double>(held(std::int64_t{at} - reach));
    }
  };
  for (int pass = 0; pass < 3; ++pass) {
    for (std::uint32_t row = 0; row < side; ++row) {
      along(std::size_t{row} * side, 1);
    }
    for (std::uint32_t column = 0; column < side; ++column) {
      along(column, side);
    }
  }
}

} // namespace

std::vector<float> island_outline(const IslandSettings &settings) {
  check(settings);
  std::vector<float> outline(std::size_t{settings.side} * settings.side);
  for (std::uint32_t south = 0; south < settings.side; ++south) {
    for (std::uint32_t east = 0; east < settings.side; ++east) {
      outline[std::size_t{south} * settings.side + east] =
          outline_at(in_square(east, south, settings.side), settings);
    }
  }
  return outline;
}

std::vector<float> coast_distances(std::span<const float> outline, std::uint32_t side,
                                   float spacing) {
  if (side < 2 || outline.size() != std::size_t{side} * side) {
    throw std::invalid_argument{"An outline is a number for each point of a square grid."};
  }
  const auto index = [side](std::uint32_t east, std::uint32_t south) {
    return std::size_t{south} * side + east;
  };
  const auto land = [&](std::uint32_t east, std::uint32_t south) {
    return outline[index(east, south)] > 0.0F;
  };
  // The coast is drawn as short straight pieces, one across each square of
  // four neighbouring points that it passes through. For each point, the
  // nearest piece found so far and how far off it is, squared, in points.
  // None yet: endlessly far.
  struct Piece {
    glm::vec2 from{};
    glm::vec2 to{};
  };
  constexpr float none = std::numeric_limits<float>::infinity();
  std::vector<Piece> nearest(outline.size());
  std::vector<float> squared(outline.size(), none);
  const auto offer = [&](std::uint32_t east, std::uint32_t south, const Piece &piece) {
    // The nearest place on the piece: the foot of the line dropped on it
    // from the point, or the piece's nearer end if that falls beyond it.
    const glm::vec2 point{static_cast<float>(east), static_cast<float>(south)};
    const glm::vec2 along = piece.to - piece.from;
    const float share = glm::clamp(
        glm::dot(point - piece.from, along) / std::max(glm::dot(along, along), 1e-12F), 0.0F, 1.0F);
    const glm::vec2 from = piece.from + share * along - point;
    const float away = glm::dot(from, from);
    if (away < squared[index(east, south)]) {
      squared[index(east, south)] = away;
      nearest[index(east, south)] = piece;
    }
  };
  // Where the coast crosses the line between two neighbours, one land and
  // one sea: the place along it where the outline, taken to run straight
  // between them, is nothing.
  const auto crossing = [&](std::uint32_t east, std::uint32_t south, std::uint32_t next_east,
                            std::uint32_t next_south) {
    const float here = outline[index(east, south)];
    const float there = outline[index(next_east, next_south)];
    return glm::mix(glm::vec2{static_cast<float>(east), static_cast<float>(south)},
                    glm::vec2{static_cast<float>(next_east), static_cast<float>(next_south)},
                    here / (here - there));
  };
  for (std::uint32_t south = 0; south + 1 < side; ++south) {
    for (std::uint32_t east = 0; east + 1 < side; ++east) {
      // The square's four sides, and whether the coast crosses each ("the
      // marching squares").
      const bool top_left = land(east, south);
      const bool top_right = land(east + 1, south);
      const bool bottom_left = land(east, south + 1);
      const bool bottom_right = land(east + 1, south + 1);
      const bool top = top_left != top_right;
      const bool right = top_right != bottom_right;
      const bool bottom = bottom_left != bottom_right;
      const bool left = top_left != bottom_left;
      if (!top && !right && !bottom && !left) {
        continue;
      }
      const glm::vec2 on_top = crossing(east, south, east + 1, south);
      const glm::vec2 on_right = crossing(east + 1, south, east + 1, south + 1);
      const glm::vec2 on_bottom = crossing(east, south + 1, east + 1, south + 1);
      const glm::vec2 on_left = crossing(east, south, east, south + 1);
      std::array<Piece, 2> pieces{};
      std::size_t count = 0;
      if (top && right && bottom && left) {
        // Opposite corners alike: two pieces, each cutting one corner off.
        // Which two is taken from the square's middle: if it is as the top
        // left is, that corner and its opposite are joined through it.
        const float middle =
            0.25F * (outline[index(east, south)] + outline[index(east + 1, south)] +
                     outline[index(east, south + 1)] + outline[index(east + 1, south + 1)]);
        if ((middle > 0.0F) == top_left) {
          pieces = {Piece{.from = on_top, .to = on_right}, Piece{.from = on_left, .to = on_bottom}};
        } else {
          pieces = {Piece{.from = on_top, .to = on_left}, Piece{.from = on_right, .to = on_bottom}};
        }
        count = 2;
      } else {
        // Two sides crossed: one piece from one to the other.
        std::array<glm::vec2, 2> ends{};
        std::size_t found = 0;
        for (const auto &[crossed, place] :
             {std::pair{top, on_top}, std::pair{right, on_right}, std::pair{bottom, on_bottom},
              std::pair{left, on_left}}) {
          if (crossed && found < 2) {
            ends[found++] = place;
          }
        }
        pieces[0] = Piece{.from = ends[0], .to = ends[1]};
        count = 1;
      }
      for (std::size_t piece = 0; piece < count; ++piece) {
        offer(east, south, pieces[piece]);
        offer(east + 1, south, pieces[piece]);
        offer(east, south + 1, pieces[piece]);
        offer(east + 1, south + 1, pieces[piece]);
      }
    }
  }
  // A point where the outline is exactly nothing is on the coast itself, even
  // with no land beside it and so no crossing to find: it is offered a piece
  // of no length, where it stands.
  for (std::uint32_t south = 0; south < side; ++south) {
    for (std::uint32_t east = 0; east < side; ++east) {
      if (outline[index(east, south)] == 0.0F) {
        const glm::vec2 point{static_cast<float>(east), static_cast<float>(south)};
        offer(east, south, Piece{.from = point, .to = point});
      }
    }
  }
  // Every other point learns its nearest piece from its neighbours: a
  // neighbour's nearest piece is nearly always the point's own or one that
  // is no further. The grid is swept from the top left, each point asking the four
  // neighbours already seen, and then from the bottom right, asking the
  // other four; twice over, which settles all but a few points, and those
  // to within a small part of a spacing (Danielsson's "Euclidean distance
  // mapping", 1980, with pieces of coast where it has points).
  const auto ask = [&](std::uint32_t east, std::uint32_t south, int across, int down) {
    const std::int64_t other_east = std::int64_t{east} + across;
    const std::int64_t other_south = std::int64_t{south} + down;
    // cmp_greater_equal compares a signed number with an unsigned one as
    // the numbers they stand for, which a plain >= does not.
    if (other_east < 0 || other_south < 0 || std::cmp_greater_equal(other_east, side) ||
        std::cmp_greater_equal(other_south, side)) {
      return;
    }
    const std::size_t other =
        index(static_cast<std::uint32_t>(other_east), static_cast<std::uint32_t>(other_south));
    if (squared[other] < none) {
      offer(east, south, nearest[other]);
    }
  };
  for (int sweep = 0; sweep < 2; ++sweep) {
    for (std::uint32_t south = 0; south < side; ++south) {
      for (std::uint32_t east = 0; east < side; ++east) {
        ask(east, south, -1, 0);
        ask(east, south, -1, -1);
        ask(east, south, 0, -1);
        ask(east, south, 1, -1);
      }
    }
    for (std::uint32_t south = side; south-- > 0;) {
      for (std::uint32_t east = side; east-- > 0;) {
        ask(east, south, 1, 0);
        ask(east, south, 1, 1);
        ask(east, south, 0, 1);
        ask(east, south, -1, 1);
      }
    }
  }
  std::vector<float> distances(outline.size());
  const float widest = spacing * static_cast<float>(side - 1);
  for (std::uint32_t south = 0; south < side; ++south) {
    for (std::uint32_t east = 0; east < side; ++east) {
      const float away = squared[index(east, south)];
      const float metres = away < none ? spacing * std::sqrt(away) : widest;
      distances[index(east, south)] = land(east, south) ? metres : -metres;
    }
  }
  return distances;
}

float height_from_coast(float from_coast, const IslandSettings &settings) {
  // Both ways it is the same curve: a start as flat as `beach` says, then
  // steeper, then levelling off towards its end, two thirds of the way
  // there at the distance asked for.
  const float flat = std::max(settings.beach, 1.0F);
  // expm1(x) is e^x - 1, worked out so that it is right for a very small
  // x too, where e^x itself rounds to 1 and would leave nothing.
  const auto towards_end = [flat](float share) { return -std::expm1(-std::pow(share, flat)); };
  if (from_coast >= 0.0F) {
    return std::max(settings.peak, 0.0F) * towards_end(from_coast / settings.rise);
  }
  return -std::max(settings.floor, 0.0F) * towards_end(-from_coast / settings.drop);
}

HeightField make_island(const IslandSettings &settings) {
  const std::vector<float> outline = island_outline(settings);
  const float spacing = settings.size / static_cast<float>(settings.side - 1);
  HeightField island{.side = settings.side,
                     .spacing = spacing,
                     .heights = coast_distances(outline, settings.side, spacing)};
  // The distances blurred, for rounding the folds off: near the coast a
  // place keeps its true distance, so that every point stays land or sea as
  // the outline says, and from there it goes over to the blurred one.
  const float soften = std::max(settings.soften, 0.0F);
  std::vector<float> blurred = island.heights;
  // The blur's reach in points, held to the width of the grid: any further
  // and it would only count the edges' own numbers more times over. No
  // sensible setting comes near that, but a tiny square with a wide softening
  // asks for more points than a whole number can hold, and turning such a
  // number into one is undefined. std::min gives back its first argument
  // unless the second is less, so `side` is also the answer when the spacing
  // rounds to nothing and the division gives infinity, or no number at all.
  const float reach = std::min(static_cast<float>(settings.side), soften / (3.0F * spacing));
  blur(blurred, settings.side, static_cast<std::uint32_t>(reach));
  const float relief = glm::clamp(settings.relief, 0.0F, 0.95F);
  for (std::uint32_t south = 0; south < settings.side; ++south) {
    for (std::uint32_t east = 0; east < settings.side; ++east) {
      float &height = island.heights[std::size_t{south} * settings.side + east];
      const glm::vec2 place = island.place_of(east, south);
      if (soften > 0.0F) {
        // Never across the coast: close to it a blurred distance can have
        // the wrong sign, and there it counts as nothing.
        const float blurred_here = blurred[std::size_t{south} * settings.side + east];
        const float rounded =
            height > 0.0F ? std::max(blurred_here, 0.0F) : std::min(blurred_here, 0.0F);
        height =
            glm::mix(height, rounded, glm::smoothstep(0.25F * soften, soften, std::abs(height)));
      }
      // Distance from the coast counts for more on some sides of the island
      // than on others, by a slow noise: where it counts for more the
      // ground climbs sooner, a steep coast, and where less, a long slope.
      const float counts =
          std::exp(settings.lopsided * layered_noise(place / (0.6F * settings.size),
                                                     settings.seed + lopsided_seed, {.count = 2}));
      height = height_from_coast(height * counts, settings);
      // Ridges on the land, as a share of its height: so they are nothing
      // at the coast, and never put a point of land under the sea.
      if (height > 0.0F) {
        const float ridges =
            ridged_noise(place / settings.ridge, settings.seed + relief_seed, {.count = 6});
        height *= 1.0F + relief * (2.0F * ridges - 1.0F);
      }
    }
  }
  return island;
}

} // namespace airship::terrain
