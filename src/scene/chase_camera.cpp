module airship.scene;

import std;
import glm;

namespace airship::scene {

void ChaseCamera::turn(float mouse_x, float mouse_y) {
  round = std::remainder(round + mouse_x * sensitivity, glm::two_pi<float>());
  above = std::clamp(above + mouse_y * sensitivity, -most_pitch, most_pitch);
}

void ChaseCamera::place(Camera &camera, glm::vec3 target, float heading) const {
  // The way from the target to the camera: astern of the thing, carried
  // round by `round`, and lifted by `above`.
  const float bearing = heading + glm::pi<float>() + round;
  const glm::vec3 away{std::sin(bearing) * std::cos(above), std::sin(above),
                       -std::cos(bearing) * std::cos(above)};
  camera.position = target + away * distance;
  camera.look_at(target);
}

} // namespace airship::scene
