export module airship.scene:fly_camera;

import std;
import glm;
import :camera;

export namespace airship::scene {

// What the player is asking a free-flying camera to do during one frame.
struct FlyInput {
  // Each from -1 to 1: back or forward, left or right, down or up.
  float forward{};
  float right{};
  float up{};
  // How far the mouse moved, in pixels: right and down are positive.
  float mouse_x{};
  float mouse_y{};
  // Move several times faster, for crossing long distances.
  bool fast{};
};

// Flies a camera around freely, for looking at the scene while developing. It
// is not how the game's own camera will behave.
//
// The direction is kept as two angles, the usual way for a camera that must
// stay level:
//   yaw   - the heading, turning about the vertical axis; 0 faces world_forward
//           and it grows as the camera turns to its left,
//   pitch - looking up (positive) or down, limited to just short of vertical.
// Turning by quaternion steps instead would slowly build up a sideways tilt.
class FlyCamera {
public:
  // Starts from the direction the camera is already facing.
  explicit FlyCamera(const Camera &camera);

  // Turns and moves the camera for one frame that lasted `seconds`.
  void update(Camera &camera, const FlyInput &input, float seconds);

  [[nodiscard]] float yaw() const { return m_yaw; }
  [[nodiscard]] float pitch() const { return m_pitch; }

  // Metres per second, the multiplier that `fast` applies, and how far one
  // pixel of mouse movement turns the camera, in radians.
  float speed = 3.0F;
  float fast_multiplier = 5.0F;
  float sensitivity = 0.0025F;

private:
  float m_yaw;
  float m_pitch;
};

} // namespace airship::scene
