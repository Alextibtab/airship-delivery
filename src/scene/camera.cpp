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

  // "Level" means the camera's right-hand side is horizontal. A horizontal
  // vector at right angles to the direction is the cross product of the
  // direction with straight up, which works out to (-z, 0, x): no subtraction
  // is involved, so it stays accurate however nearly vertical the direction is.
  glm::vec3 right{-direction.z, 0.0F, direction.x};
  const float horizontal = glm::length(right);
  if (horizontal > 1e-6F) {
    right /= horizontal;
  } else {
    // Straight up or straight down: every heading is equally level, so one has
    // to be picked. This is the one a camera facing world-forward has after
    // tipping its nose all the way up or down.
    right = world_right;
  }
  // The camera's own axes, written as the columns of a rotation matrix: where
  // its right, its up and its back (the opposite of forward) point in the world.
  const glm::vec3 up = glm::cross(right, direction);
  orientation = glm::normalize(glm::quat_cast(glm::mat3{right, up, -direction}));
}

glm::mat4 Camera::view() const {
  // The camera's place in the world is "rotate, then move to position". The
  // view matrix undoes that, so it is the opposite steps in the opposite order:
  // move back, then rotate back. (With matrices the rightmost one applies
  // first, and a unit quaternion's conjugate is its opposite rotation.)
  return glm::mat4_cast(glm::conjugate(orientation)) * glm::translate(glm::mat4{1.0F}, -position);
}

} // namespace airship::scene
