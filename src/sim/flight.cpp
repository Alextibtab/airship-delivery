module airship.sim;

import std;
import glm;

namespace airship::sim {

namespace {

// `value` moved towards `wanted` as far as it gets in `seconds`, when it
// closes all but 1/e of any gap in `takes` seconds. The same answer whether
// the time is taken in one step or many.
float towards(float value, float wanted, float seconds, float takes) {
  if (!(takes > 0.0F)) {
    return wanted;
  }
  return wanted + (value - wanted) * std::exp(-seconds / takes);
}

// How far the airship leans into its hardest turn, and the most it lifts or
// drops its nose, in radians.
constexpr float most_lean = 0.16F;
constexpr float most_nose = 0.12F;

} // namespace

glm::vec3 ahead_of(const Flight &flight) {
  return {std::sin(flight.heading), 0.0F, -std::cos(flight.heading)};
}

void fly(Flight &flight, const FlightControls &controls, float seconds,
         const FlightSettings &settings) {
  if (!(seconds > 0.0F)) {
    return;
  }
  const float throttle = std::clamp(controls.throttle, -1.0F, 1.0F);
  const float helm = std::clamp(controls.helm, -1.0F, 1.0F);
  const float lift = std::clamp(controls.lift, -1.0F, 1.0F);

  const float boost = std::isfinite(controls.boost) ? std::max(controls.boost, 0.0F) : 1.0F;
  const float wanted_speed =
      throttle * (throttle >= 0.0F ? settings.top_speed * boost : settings.astern);
  flight.speed = towards(flight.speed, wanted_speed, seconds, settings.speed_takes);
  // The rudder bites harder the faster the air goes past it.
  const float bite = settings.top_speed > 0.0F
                         ? std::min(std::abs(flight.speed) / settings.top_speed, 1.0F)
                         : 1.0F;
  const float wanted_turn =
      helm * settings.turn * (settings.turn_at_rest + (1.0F - settings.turn_at_rest) * bite);
  flight.turning = towards(flight.turning, wanted_turn, seconds, settings.turn_takes);
  flight.climbing = towards(flight.climbing, lift * settings.climb, seconds, settings.climb_takes);

  flight.heading = std::remainder(flight.heading + flight.turning * seconds, glm::two_pi<float>());
  flight.at += ahead_of(flight) * (flight.speed * seconds);
  flight.at.y += flight.climbing * seconds;
  // At its floor or its ceiling it stops climbing, and does not store up a
  // climb to be let out later.
  if (flight.at.y < settings.lowest) {
    flight.at.y = settings.lowest;
    flight.climbing = std::max(flight.climbing, 0.0F);
  }
  if (flight.at.y > settings.highest) {
    flight.at.y = settings.highest;
    flight.climbing = std::min(flight.climbing, 0.0F);
  }
}

glm::mat4 placement_of(const Flight &flight, const FlightSettings &settings) {
  const float lean = settings.turn > 0.0F
                         ? most_lean * std::clamp(flight.turning / settings.turn, -1.0F, 1.0F)
                         : 0.0F;
  const float nose = settings.climb > 0.0F
                         ? most_nose * std::clamp(flight.climbing / settings.climb, -1.0F, 1.0F)
                         : 0.0F;
  // Read from the right: lean about the nose, lift the nose, turn to the
  // heading, then move there. A turn about the way up by a positive angle
  // goes anticlockwise seen from above, and a bearing goes clockwise, hence
  // the minus. About +Z, the line from nose to tail, a negative angle drops
  // the starboard side, which is the way to lean in a turn to starboard.
  glm::mat4 placement = glm::translate(glm::mat4{1.0F}, flight.at);
  placement = glm::rotate(placement, -flight.heading, glm::vec3{0.0F, 1.0F, 0.0F});
  placement = glm::rotate(placement, nose, glm::vec3{1.0F, 0.0F, 0.0F});
  placement = glm::rotate(placement, -lean, glm::vec3{0.0F, 0.0F, 1.0F});
  return placement;
}

} // namespace airship::sim
