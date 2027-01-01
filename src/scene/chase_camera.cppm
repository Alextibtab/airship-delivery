export module airship.scene:chase_camera;

import std;
import glm;
import :camera;

export namespace airship::scene {

// A camera that follows a thing from behind: it keeps a set distance from a
// place on the thing and looks at it. The mouse carries it round the thing
// and over it, and it goes round with the thing as the thing turns.
struct ChaseCamera {
  // How far round the thing it is from dead astern, in radians clockwise
  // seen from above, and how far above level, from -most_pitch to
  // most_pitch.
  float round = 0.0F;
  float above = 0.2F;
  // How far from the place it looks at, in metres.
  float distance = 55.0F;
  // How far a pixel of mouse movement carries it, in radians.
  float sensitivity = 0.0025F;

  static constexpr float most_pitch = 1.4F;

  // Carries it round by the mouse's movement in pixels: to the right and
  // down are positive, and moving the mouse right swings the view right,
  // which carries the camera round to the left.
  void turn(float mouse_x, float mouse_y);

  // Puts the camera where it belongs for a thing at `target` whose nose is
  // on the bearing `heading` (radians clockwise from north, north being
  // -Z), looking at the target.
  void place(Camera &camera, glm::vec3 target, float heading) const;
};

} // namespace airship::scene
