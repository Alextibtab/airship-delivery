export module airship.terrain:island;

import std;
import glm;
import :height_field;

export namespace airship::terrain {

// What an island is made from (make_island). The same settings always give
// the same island. The numbers are for trying islands with, not a decided
// look.
struct IslandSettings {
  // Which island: every other number the same, another seed is another
  // island of the same kind.
  std::uint32_t seed = 1;
  // The square of sea it is made in: how many metres across, and how many
  // points along each side. The island keeps clear of the square's edge.
  float size = 2400.0F;
  std::uint32_t side = 513;

  // The outline.
  //
  // How big its bays and headlands are, as a share of the square.
  float lump = 0.26F;
  // How much of the outline is the noise's: 0 is a rounded square, the same
  // for every seed; 1 is all noise, with islets and inlets.
  float ragged = 0.72F;
  // How far the coast is pushed about sideways by more noise, as a share of
  // the square: it bends bays into hooks.
  float warp = 0.09F;
  // How much of the square is land: 0.5 is about a third of it, more for
  // more.
  float land = 0.5F;

  // The height, from how far a place is from the coast.
  //
  // How high the middle of a big island rises, in metres, and how far
  // inland it is two thirds of the way there.
  float peak = 260.0F;
  float rise = 420.0F;
  // How flat the shore is: 1 climbs straight from the waterline, more
  // leaves a broader beach before the ground steepens.
  float beach = 1.7F;
  // How far, in metres, the folds in the ground are rounded off. Height
  // goes by the nearest coast, and where which coast is nearest changes,
  // along the middle of a headland or a bay, the ground would fold like
  // paper. Nothing leaves the folds sharp.
  float soften = 90.0F;
  // How much steeper some coasts are than others: 0 the same all round,
  // more for cliffs on one side and long slopes on another.
  float lopsided = 0.6F;
  // How deep the sea floor lies far from the shore, in metres, and how far
  // out it is two thirds of the way there.
  float floor = 45.0F;
  float drop = 160.0F;

  // The relief: ridges and hollows on the island's slopes.
  //
  // How much of a place's height they add or take away at most, from 0
  // (none) to under 1, and how big the largest ridge is, in metres.
  float relief = 0.55F;
  float ridge = 520.0F;
};

// Where the land is: a number for each point of the square's grid, row by
// row as HeightField's are, more than nothing on land and less in the sea.
// It is nothing along the coast, and has no other meaning. Throws
// std::invalid_argument if the settings cannot make an island: fewer than
// two points a side, a size or a lump that is not more than nothing, a size
// so small that the points' spacing rounds to nothing, or a number that is
// not one.
[[nodiscard]] std::vector<float> island_outline(const IslandSettings &settings);

// How far each point of a grid is from the coast, in metres: more than
// nothing on land, less than nothing at sea. `outline` is a number for each
// of `side` by `side` points, `spacing` metres apart, as island_outline
// gives it: the coast is where it crosses nothing, found between points and
// not only at them, so that the coast does not come out in steps. A point
// the coast passes exactly through, or only touches, counts as sea, and is
// no way from it. With no coast at all, every point is as far as the grid is
// wide. Throws std::invalid_argument if the outline is not `side` by `side`
// numbers.
[[nodiscard]] std::vector<float> coast_distances(std::span<const float> outline, std::uint32_t side,
                                                 float spacing);

// How high the ground is at a place `from_coast` metres inland (out to sea
// if less than nothing) before any relief: nothing at the coast, rising to
// the settings' peak inland and falling to their floor out to sea.
[[nodiscard]] float height_from_coast(float from_coast, const IslandSettings &settings);

// An island: its outline from noise, each point's height from its distance
// to the coast, and ridges on its slopes. No point of the grid that is land by
// the outline is put under the sea, and none that is sea above it, whatever
// the other settings. Between points HeightField::height_at blends, so the
// shore it gives is not quite the outline's own: it lies in the same square
// of four points, up to one square away. Throws as island_outline does.
[[nodiscard]] HeightField make_island(const IslandSettings &settings);

} // namespace airship::terrain
