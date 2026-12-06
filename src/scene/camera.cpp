module airship.scene;

import std;
import glm;

namespace airship::scene {

glm::mat4 perspective_projection(float vertical_fov, float aspect_ratio, float near_plane) {
  // Written as "not (valid)" so that a NaN, which fails every comparison, is
  // refused as well.
  if (!(vertical_fov > 0.0F && vertical_fov < glm::pi<float>()) ||
      !(aspect_ratio > 0.0F && std::isfinite(aspect_ratio)) ||
      !(near_plane > 0.0F && std::isfinite(near_plane))) {
    throw std::invalid_argument{std::format(
        "A projection needs a field of view between 0 and pi, and a positive aspect ratio and "
        "near plane; it was given {}, {} and {}.",
        vertical_fov, aspect_ratio, near_plane)};
  }

  // How much a distance from the centre of the view is scaled so that the edge
  // of the field of view lands on 1.
  const float scale = 1.0F / std::tan(vertical_fov / 2.0F);

  // GLM matrices are indexed [column][row]. Each line below is one term of
  //   clip.x =  x * scale / aspect
  //   clip.y = -y * scale          (flipped: the world's y is up, Vulkan's is down)
  //   clip.z =  near               (so depth = clip.z / clip.w = near / distance)
  //   clip.w = -z                  (the distance in front of the camera)
  glm::mat4 projection{0.0F};
  projection[0][0] = scale / aspect_ratio;
  projection[1][1] = -scale;
  projection[3][2] = near_plane;
  projection[2][3] = -1.0F;
  return projection;
}

void Camera::look_at(glm::vec3 target) {
  const glm::vec3 offset = target - position;
  const float distance = glm::length(offset);
  if (distance < 1e-6F) {
    return;
  }
  const glm::vec3 direction = offset / distance;
  // "Level" is undefined when looking straight up or down, because every
  // heading is then equally level. Any fixed choice will do; this keeps what
  // was world-forward at the top of the view.
  const bool vertical = std::abs(glm::dot(direction, world_up)) > 0.9999F;
  orientation = glm::quatLookAtRH(direction, vertical ? world_forward : world_up);
}

glm::mat4 Camera::view() const {
  // The camera's place in the world is "rotate, then move to position". The
  // view matrix undoes that, so it is the opposite steps in the opposite order:
  // move back, then rotate back. (With matrices the rightmost one applies
  // first, and a unit quaternion's conjugate is its opposite rotation.)
  return glm::mat4_cast(glm::conjugate(orientation)) * glm::translate(glm::mat4{1.0F}, -position);
}

} // namespace airship::scene
