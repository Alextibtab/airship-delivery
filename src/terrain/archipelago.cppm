export module airship.terrain:archipelago;

import std;
import glm;
import :height_field;
import :island;

export namespace airship::terrain {

// An island and where it stands.
struct PlacedIsland {
  // What it is made from (make_island).
  IslandSettings settings{};
  // Where the middle of its square is: metres east and metres south, as the
  // world's x and z are.
  glm::vec2 at{0.0F};
  // How far its square is turned about the vertical, in radians,
  // anticlockwise seen from above: a turn to the left.
  float turned = 0.0F;
};

// What a scattering of islands is made from (scatter_islands). The same
// settings always give the same islands in the same places. The numbers are
// for trying archipelagos with, not a decided world.
struct ArchipelagoSettings {
  // Which scattering: every other number the same, another seed is other
  // islands in other places.
  std::uint32_t seed = 1;
  // The square of sea they are scattered over: where its middle is, and how
  // many metres across it is. No island's square reaches outside it.
  glm::vec2 middle{0.0F};
  float size = 14'000.0F;
  // How many islands are asked for. Fewer come back if the sea is too small
  // for them all to stand clear of each other.
  int count = 7;
  // The smallest and the largest an island's square of sea may be, in
  // metres across. Small ones are the commoner.
  float smallest = 900.0F;
  float largest = 2800.0F;
  // How many metres lie between the points of an island's grid, whatever
  // its size: a larger island has more points, not coarser ground.
  float spacing = 2400.0F / 512.0F;
  // How much clear sea is kept between two islands' squares, as a share of
  // the larger one's width.
  float apart = 0.35F;
  // What every island is made with, apart from its seed, its size and the
  // number of its points. Its heights and the lengths of its slopes and
  // ridges are for an island `island.size` across, and are scaled to each
  // island's own size, so that a small island is a low one.
  IslandSettings island{};
};

// Islands scattered over a square of sea, none too near another nor too
// near any of `taken`, which are islands already standing there. The
// largest are placed first, each at the first of a fixed number of places
// tried at random that is clear, so a crowded sea gives back fewer islands
// than were asked for and never hangs. Throws std::invalid_argument if the
// numbers cannot make islands: a size, a spacing or a smallest island that
// is not more than nothing, a largest smaller than the smallest or larger
// than the sea, or a number that is not one.
[[nodiscard]] std::vector<PlacedIsland> scatter_islands(const ArchipelagoSettings &settings,
                                                        std::span<const PlacedIsland> taken = {});

// The height of the ground at a place in the world, by an island placed
// there: HeightField::height_at for the place as the island's own square
// sees it. A place off the square has the height of its nearest edge, which
// is sea floor.
[[nodiscard]] float height_at(const PlacedIsland &island, const HeightField &made, glm::vec2 place);

} // namespace airship::terrain
