export module airship.scene:camera;

import std;
import glm;

export namespace airship::scene {

// The world's axes. Distances are in metres. The system is right-handed: with
// +X to the right and +Y up, +Z points towards the viewer, so "forward" is -Z.
// docs/notes/maths.md explains these choices and the ones below.
inline constexpr glm::vec3 world_right{1.0F, 0.0F, 0.0F};
inline constexpr glm::vec3 world_up{0.0F, 1.0F, 0.0F};
inline constexpr glm::vec3 world_forward{0.0F, 0.0F, -1.0F};

// A projection matrix: turns positions relative to the camera ("view space")
// into the "clip space" the GPU works in, which is what makes distant things
// small. After the GPU divides by w:
//   x runs from -1 at the left edge of the window to 1 at the right,
//   y runs from -1 at the top to 1 at the bottom (Vulkan's y points down),
//   depth is 1 at the near plane and falls towards 0 with distance.
// There is no far plane: nothing is too distant to draw.
//
// vertical_fov is the angle from the bottom of the view to the top, in radians.
// aspect_ratio is the view's width divided by its height. near_plane is the
// distance, in metres, closer than which nothing is drawn.
// Throws std::invalid_argument if any of them cannot make a view.
[[nodiscard]] glm::mat4 perspective_projection(float vertical_fov, float aspect_ratio,
                                               float near_plane);

// A point of view: where it is, which way it faces and how wide it sees.
struct Camera {
  glm::vec3 position{0.0F};
  // The rotation that turns the camera's own axes into the world's. With no
  // rotation the camera looks along world_forward with world_up above it. A
  // quaternion is a compact way to hold a rotation in 3D; it must be kept at
  // length 1 (glm::normalize).
  glm::quat orientation{1.0F, 0.0F, 0.0F, 0.0F};
  float vertical_fov = glm::radians(60.0F);
  float near_plane = 0.1F;

  // The directions the camera's own axes point in the world.
  [[nodiscard]] glm::vec3 forward() const { return orientation * world_forward; }
  [[nodiscard]] glm::vec3 right() const { return orientation * world_right; }
  [[nodiscard]] glm::vec3 up() const { return orientation * world_up; }

  // Turns the camera to face a point, keeping it level (no roll). Asking it to
  // face its own position changes nothing.
  void look_at(glm::vec3 target);

  // The view matrix: turns world positions into positions relative to the
  // camera, with the camera at the origin looking along -Z.
  [[nodiscard]] glm::mat4 view() const;
  [[nodiscard]] glm::mat4 projection(float aspect_ratio) const {
    return perspective_projection(vertical_fov, aspect_ratio, near_plane);
  }
};

} // namespace airship::scene
