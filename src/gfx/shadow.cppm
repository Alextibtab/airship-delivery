export module airship.gfx:shadow;

import std;
import glm;
import :device;
import :frame;

export namespace airship::gfx {

// Shadows from the sun are made with a "shadow map": the scene drawn once
// more, from the sun, keeping only how far from the sun the nearest thing in
// each direction is. A place is then in shadow if something was nearer the
// sun than it is. docs/notes/shadows.md has the whole of it. This file is
// the part that needs no GPU: deciding what the map looks at.

// A ball in the world: every place no further than `radius` from `centre`.
struct Ball {
  glm::vec3 centre{0.0F};
  float radius = 0.0F;
};

// The smallest ball round the part of a view that lies between two distances
// from the eye, measured straight ahead: everything the camera can see there.
//
// A ball, and not the tighter box, because a ball is the same size whichever
// way the camera turns. The shadow map is stretched over it, so the size of
// one of the map's pixels in the world stays put, and shadows do not swim as
// the camera looks about.
//
// The view must be a perspective one, as scene::Camera makes: one whose sight
// lines spread from `view.eye`. Throws Error if it is not, or unless
// 0 < nearest < farthest and both are finite.
[[nodiscard]] Ball ball_round(const View &view, float nearest, float farthest);

} // namespace airship::gfx
