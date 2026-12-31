// A box that falls, floats and is carried about by the sea's waves
// (docs/notes/floating.md): the first thing in the game that asks the sea
// where it is.
//
// It is a box and nothing more particular, because what the game's cargo
// is has not been decided. What is worked out here is what any solid thing
// dropped in the sea needs: its weight pulling it down, the water it pushes
// aside holding it up, and the water it moves through slowing it and
// carrying it along.
export module airship.sim:floating;

import std;
import glm;
import :waves;

export namespace airship::sim {

// What a cubic metre of water weighs, in kilograms. (The sea's is a fortieth
// heavier than fresh water's; a round thousand is near enough for a game.)
inline constexpr float water_weight = 1000.0F;

// Water slows a thing moving through it in two ways, and both are here.
//
// Moving fast, the thing has to shove the water in front of it out of the
// way, and that takes a push that grows with the square of the speed: half
// the water's weight a cubic metre, times the area of the thing's front,
// times the speed squared, times a number for its shape. For a blunt box
// that number is about 1. This is what stops a crate that hits the sea from
// a height within a metre or two, and what sets how fast a sunk one sinks.
inline constexpr float bluntness = 1.0F;
// Moving slowly, that push all but vanishes, and a thing bobbing on the
// water would bob for minutes. What settles a real one is mostly the rings
// of waves it makes, which carry its bobbing away. A sea made of a few set
// trains has no such rings, so in their place the water slows a thing by a
// steady share: left to itself, a thing as heavy as the water it has pushed
// aside loses about two thirds of its speed through the water in this many
// seconds.
inline constexpr float water_slows_in = 0.6F;

// A solid box, the same stuff all through. Lengths in metres, weight in
// kilograms, time in seconds; y is up, as everywhere in the world.
struct Box {
  // How long it is along each of its own three sides.
  glm::vec3 size{1.0F};
  // What it weighs. A box of 1 m each way floats if this is under
  // `water_weight`, and the lighter it is the higher it rides.
  float mass = 300.0F;
  // Where its middle is.
  glm::vec3 at{0.0F};
  // How it is turned from lying square with the world: a quaternion, as the
  // camera's is (docs/notes/maths.md).
  glm::quat turned{1.0F, 0.0F, 0.0F, 0.0F};
  // How its middle is moving, in metres a second.
  glm::vec3 velocity{0.0F};
  // How it is turning: the line it turns about, in the world, as long as
  // the turn is fast, in radians a second.
  glm::vec3 spin{0.0F};
};

// The share of the box that is under the water at this moment: 0 when it is
// clear of the sea, 1 when it is wholly under. `level` is how high the calm
// sea lies, which the waves' own heights are measured from.
[[nodiscard]] float share_under(const Box &box, std::span<const Wave> waves, float level,
                                double seconds);

// Moves the box on by `step` seconds from the moment `seconds`: it falls,
// is held up by the water it is in, and is slowed and carried by that
// water. Made for the game's fixed step of a sixtieth of a second. A box
// light and thin enough to bob faster than such a step can follow has the
// step taken in several shorter ones, so a sheet of foam floats as a crate
// does; only something flimsier than a sheet of paper is beyond it.
//
// A box that cannot be (no weight, no size, or a number that is not one) is
// left as it is, and so is any box when the sea's level, the moment or a
// train of waves is not a number, or when the box is so big, so small or
// so heavy that the sums cannot hold it.
void move(Box &box, std::span<const Wave> waves, float level, double seconds, float step);

} // namespace airship::sim
