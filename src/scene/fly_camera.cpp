module airship.scene;

import std;
import glm;

namespace airship::scene {

namespace {

// Just short of straight up or down. At exactly vertical, "which way is
// forward along the ground" stops meaning anything.
constexpr float pitch_limit = glm::radians(89.0F);

// A direction with yaw y and pitch p is (-sin y cos p, sin p, -cos y cos p).
// These two functions are that, solved for each angle.
float yaw_of(glm::vec3 forward) {
  return std::atan2(-forward.x, -forward.z);
}

float pitch_of(glm::vec3 forward) {
  return std::clamp(std::asin(std::clamp(forward.y, -1.0F, 1.0F)), -pitch_limit, pitch_limit);
}

} // namespace

FlyCamera::FlyCamera(const Camera &camera)
    : m_yaw{yaw_of(camera.forward())}, m_pitch{pitch_of(camera.forward())} {}

void FlyCamera::update(Camera &camera, const FlyInput &input, float seconds) {
  // Moving the mouse right turns the camera right, which is a smaller yaw;
  // moving it down looks down, which is a smaller pitch.
  m_yaw -= input.mouse_x * sensitivity;
  m_pitch = std::clamp(m_pitch - input.mouse_y * sensitivity, -pitch_limit, pitch_limit);
  // Kept within one turn, so that hours of turning one way cannot grow the
  // number until it loses precision.
  m_yaw = std::remainder(m_yaw, glm::two_pi<float>());

  // Heading first, then the tilt up or down about the camera's own right axis.
  camera.orientation = glm::angleAxis(m_yaw, world_up) * glm::angleAxis(m_pitch, world_right);

  // Forward and sideways follow where the camera points; up and down follow
  // the world, which is what feels natural when flying.
  glm::vec3 direction =
      camera.forward() * input.forward + camera.right() * input.right + world_up * input.up;
  const float length = glm::length(direction);
  if (length > 1.0F) {
    // Two keys at once must not be faster than one.
    direction /= length;
  }
  camera.position += direction * speed * (input.fast ? fast_multiplier : 1.0F) * seconds;
}

} // namespace airship::scene
