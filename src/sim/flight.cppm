// An airship flown by hand: where it is, which way it points, and how three
// controls move it. Simple on purpose: it is for getting about the world,
// not yet the game's airship, which will have weight, wind and cargo.
export module airship.sim:flight;

import std;
import glm;

export namespace airship::sim {

// How an airship answers its controls.
struct FlightSettings {
  // How fast it goes ahead with the throttle full open, and astern with it
  // full back, in metres a second.
  float top_speed = 40.0F;
  float astern = 10.0F;
  // How fast it turns with the helm hard over at top speed, in radians a
  // second, and the share of that it still has standing still: an airship's
  // rudder needs air going past it, but one that cannot turn at rest is no
  // good for looking around with.
  float turn = 0.3F;
  float turn_at_rest = 0.35F;
  // How fast it climbs and sinks, in metres a second.
  float climb = 10.0F;
  // How long each of the three takes to close most of the gap to what is
  // asked for, in seconds: after this long, all but about a third of it.
  float speed_takes = 4.0F;
  float turn_takes = 1.2F;
  float climb_takes = 1.5F;
  // The lowest and the highest it goes, in metres.
  float lowest = 15.0F;
  float highest = 6000.0F;
};

// What the pilot asks for, each from -1 to 1: ahead or astern, to starboard
// (right) or to port, and up or down.
struct FlightControls {
  float throttle = 0.0F;
  float helm = 0.0F;
  float lift = 0.0F;
  // How many times its top speed it is asked to make going ahead: more than
  // 1 to cross a sea quickly. It changes the speed asked for and nothing
  // else: the rudder is still measured against the top speed itself.
  float boost = 1.0F;
};

// The airship at one moment.
struct Flight {
  // Where it is, in metres.
  glm::vec3 at{0.0F};
  // The way its nose points, as a bearing: radians clockwise from north
  // seen from above, north being -Z and east +X.
  float heading = 0.0F;
  // How fast it is going the way it points, in metres a second; how fast
  // its heading is changing, in radians a second; and how fast it is
  // climbing, in metres a second.
  float speed = 0.0F;
  float turning = 0.0F;
  float climbing = 0.0F;
};

// The way the airship points, level and one unit long.
[[nodiscard]] glm::vec3 ahead_of(const Flight &flight);

// Moves the airship on by `seconds` with the controls held as they are. Its
// speed, its turning and its climbing each go towards what is asked for and
// get most of the way in the time the settings give; then it moves. Controls
// beyond -1 and 1 count as -1 and 1. Nothing happens in no time or less.
void fly(Flight &flight, const FlightControls &controls, float seconds,
         const FlightSettings &settings = {});

// Where a model of the airship goes: one whose nose is to the north (-Z) and
// whose own origin is the place the flight keeps. It leans into a turn and
// lifts its nose in a climb, a little, for the look of it.
[[nodiscard]] glm::mat4 placement_of(const Flight &flight, const FlightSettings &settings = {});

} // namespace airship::sim
