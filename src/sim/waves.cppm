// The sea's waves as something the game can ask about: how high the water is
// at a place and a time, which way its surface faces there and how it is
// moving (docs/notes/waves.md).
//
// The sea is a handful of plain waves added up, each the same shape over and
// over, travelling one way. That is far simpler than a real sea, and is the
// point: its height anywhere, at any time, is one short sum, which this file
// works out for the game and a shader can work out for the picture, so that
// what floats and what is seen agree.
export module airship.sim:waves;

import std;
import glm;

export namespace airship::sim {

// How hard the ground pulls: metres a second, every second.
inline constexpr double gravity = 9.81;

// One train of waves: the same wave again and again across the whole sea,
// travelling one way. Places on the sea are two numbers, metres east (+X)
// and metres south (+Z), as on the ground (airship.terrain).
struct Wave {
  // The way it travels, east and south. Only the direction is used, not the
  // length.
  glm::vec2 towards{1.0F, 0.0F};
  // From one crest to the next, in metres.
  float length = 40.0F;
  // How far a crest rises above the middle of the wave, in metres: half of
  // trough to crest.
  float rise = 0.5F;
  // Where in its cycle it is at the origin when the time is 0, in radians.
  // At 0 a crest is there.
  float phase = 0.0F;
};

// How fast a wave this long travels over deep water, in metres a second:
// the square root of gravity times its length over two pi. Long waves outrun
// short ones, which is why a sea never repeats: its trains slide through
// each other.
[[nodiscard]] double speed_of(float length);

// How long one wave takes to pass a place, in seconds.
[[nodiscard]] double period_of(float length);

// How steep a train is: its rise times two pi over its length, which is the
// steepest slope of a gentle wave. At 1 its crests would be points, and past
// 1 the surface would fold over itself.
[[nodiscard]] double steepness_of(const Wave &wave);

// How steep a sea is: its trains' steepness added up. Kept under 1, no
// surface made of them can fold, whatever their directions.
[[nodiscard]] double steepness_of(std::span<const Wave> waves);

// How many radians of its cycle a train goes through for each metre along
// its way: two pi over its length. The length must be more than nothing, and
// nothing here checks that it is: no length gives a tightness without end,
// and a length that is not a number gives one that is not a number.
[[nodiscard]] double tightness_of(float length);

// Where in its cycle a train is at `place` after `seconds`, in radians, from
// 0 up to a whole turn. At 0 a crest is there, and half a turn on, a trough.
// For a train that is no wave (no length, or no direction) it is 0.
//
// This is the one part of the sums that needs doubles (docs/notes/waves.md,
// "Staying exact"), and it is what a shader, which has none, is sent in its
// place: worked out here for a spot near the camera, so that the shader has
// only to add the small difference from there to each pixel.
[[nodiscard]] double place_in_cycle(const Wave &wave, glm::vec2 place, double seconds);

// How far the bit of water whose place on a calm sea is `rest` has been
// carried from there after `seconds`: east, up and south, in metres.
//
// Water in a wave does not travel with it. Each bit goes round a circle: up
// and forward on a crest, down and back in a trough. So the waves move the
// surface sideways as well as up and down, which crowds the water into the
// crests and makes them narrower than the troughs, as real ones are. (These
// are Gerstner's waves, of 1802.) Because of that, the middle of the circle
// is a little above the sea's own level, by the same amount everywhere,
// which is included, so that the height averaged over the sea is 0.
[[nodiscard]] glm::vec3 carried(std::span<const Wave> waves, glm::vec2 rest, double seconds);

// The water at one place on the map at one moment.
struct Water {
  // How high its surface is there, in metres above the sea's own level.
  float height = 0.0F;
  // The way the surface faces there, one unit long: east, up and south.
  glm::vec3 normal{0.0F, 1.0F, 0.0F};
  // How the water at the surface is moving there, in metres a second: what
  // pushes a thing that floats.
  glm::vec3 velocity{0.0F};
};

// The water over `place` after `seconds`: what something falling into the
// sea there meets, and what something floating there rides on.
//
// `carried` says where a bit of water has gone to, and this asks the other
// way round: which bit is here now? There is no formula for that, so it is
// found by trying: start with the bit that rests here, see where the waves
// have put it, and correct the guess by how far off that is, a few times
// over (Newton's method, which doubles the number of right digits at each
// try). A sea steeper than 1 has places with more than one answer or none;
// there the nearest guess after a dozen tries is what is given.
[[nodiscard]] Water water_at(std::span<const Wave> waves, glm::vec2 place, double seconds);

// A sea to make trains for (make_waves).
struct WaveSettings {
  // Which sea: the same number always gives the same trains.
  std::uint32_t seed = 1;
  // How many trains. More look less regular and cost more to add up.
  int count = 8;
  // The way the wind drives them, as a bearing in radians clockwise from
  // north,
  float towards = 1.2F;
  // and how far to either side of that a train may travel, in radians. The
  // longest keep nearest the wind.
  float spread = 0.6F;
  // The longest train's length, in metres,
  float longest = 60.0F;
  // and each next one's as a share of the one before, give or take a
  // twentieth, so that no train is a whole number of another.
  float shorter = 0.72F;
  // How steep the sea is, as steepness_of gives it: 0.1 is a calm day, 0.35
  // a breezy one and 0.7 rough. Each train has an equal share.
  float steepness = 0.35F;

  [[nodiscard]] bool operator==(const WaveSettings &) const = default;
};

// The steepest sea make_waves makes. Short of 1, so that the surface is in
// no danger of folding.
inline constexpr float steepest = 0.9F;

// The trains of a sea. Throws std::invalid_argument for settings no sea can
// be made from: fewer than one train, a longest length or a share that is
// not more than nothing, a share of 1 or more, a steepness below nothing or
// above `steepest`, or any number that is not one.
[[nodiscard]] std::vector<Wave> make_waves(const WaveSettings &settings);

} // namespace airship::sim
