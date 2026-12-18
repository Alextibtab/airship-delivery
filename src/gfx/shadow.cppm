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
//
// In doubles, unlike most of what the renderer holds. A float has about seven
// digits, so a long way from the middle of the world a place can only be
// written down to the nearest few centimetres. A centre rounded like that
// would have moved, by more than a small ball can spare, and the ball would
// no longer hold what it was drawn round.
struct Ball {
  glm::dvec3 centre{0.0};
  double radius = 0.0;
};

// A ball round the part of a view that lies between two distances from the
// eye, measured straight ahead: everything the camera can see there. It is
// the smallest there is for a view that is the same either side of its
// middle, as a camera's is. For one that is off-centre it still holds
// everything, but a smaller ball would.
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

// What a shadow map sees.
// The fewest pixels a shadow map may have along a side. With fewer, the
// pixel to spare each side of the ball would be most of the map.
inline constexpr std::uint32_t least_map_pixels = 8;

struct SunView {
  // Takes a place in the world to its place on the map. Across the map x and
  // y run from -1 to 1, as on any image that is drawn to, and the depth runs
  // from 1, nearest the sun, down to 0: reversed, like the camera's depth, so
  // that one pipeline's depth test serves both. It is the same way round as
  // a camera's matrix too, and not its mirror image, so that a triangle's
  // front is its front in both.
  glm::mat4 world_to_map{1.0F};
  // How wide one pixel of the map is in the world.
  float pixel = 0.0F;
};

// The view from the sun that takes in `covered`, for a square map `pixels`
// on a side. The sun is so far away that its rays are parallel, so this is
// not a view from a place: it is a box, as long as it needs to be, with the
// rays running down it.
//
// `towards_sun` points from the scene towards the sun and may be any length
// but zero. `casters` is how much further towards the sun than the ball
// itself the box reaches, to take in things that are out of the camera's
// sight and still throw a shadow into it.
//
// The box does not follow the ball exactly: it moves over the world in steps
// of one of the map's pixels. A map that slid by less than a pixel would
// take its samples at slightly different places every frame, and the edge of
// every shadow would crawl as the camera moved. The box is a pixel and a half
// wider than the ball each side: room for the step, and a whole pixel left
// between the ball and the map's edge wherever the step puts it.
//
// Throws Error if the sun has no direction, the ball has no size, `pixels`
// is under least_map_pixels, or `casters` is below nothing; and if any of them is not a
// real number.
[[nodiscard]] SunView sun_view(Ball covered, glm::vec3 towards_sun, std::uint32_t pixels,
                               float casters);

// The way a view looks: the direction straight ahead of its eye, one unit
// long. Every distance about shadows is measured along it (Shadows), and not
// along the line from the eye to a place, which is longer for anything off
// to one side. Throws Error if the view is not a perspective one.
[[nodiscard]] glm::vec3 sight_line(const View &view);

// Where each of a view's shadow maps stops, nearest first, as distances from
// the eye straight ahead: `shadows.maps` of them, the last at
// `shadows.farthest`. One map stops there and that is all. With more, the
// first stops at `shadows.first_ends` and each one after it a fixed multiple
// further than the last, so that a map twice as far away covers twice the
// ground: on screen its pixels come out about as large. That is how Bevy
// divides them.
//
// Throws Error unless there are from 1 to most_cascades maps, 0 < nearest <
// farthest, the overlap is from 0 up to (and not) 1, and, with more than one
// map, nearest < first_ends < farthest with room between the last two for
// every map to stop at a distance of its own.
[[nodiscard]] std::vector<float> cascade_ends(const Shadows &shadows);

// How wide the soft edge of a shadow may be, in a map's pixels: the odd
// numbers from the first of these to the second. Narrower than three and a
// map's pixels show as squares; wider than seven costs more reads of the map
// than the frame can spare (lit_share in shaders/mesh.slang).
inline constexpr std::uint32_t narrowest_edge = 3;
inline constexpr std::uint32_t widest_edge = 7;

// How many of a map's pixels wide the soft edge of its shadows is to be, for
// an edge `soft` metres wide on a map whose pixels are `pixel` metres
// across: the narrowest there is that is at least as wide as was asked for,
// and the widest if none is.
//
// Throws Error if `soft` is below nothing or `pixel` is not above it, or
// either is not a number.
[[nodiscard]] std::uint32_t edge_pixels(float soft, float pixel);

// One of the maps a view's shadows are divided among.
struct Cascade {
  // The stretch of the view it covers, as distances from the eye straight
  // ahead. It starts before the one before it stops (Shadows::overlap).
  float from = 0.0F;
  float to = 0.0F;
  // The sun's view of that stretch.
  SunView sun;
  // How many of the map's pixels wide the soft edge of its shadows is: an
  // odd number from narrowest_edge to widest_edge.
  std::uint32_t edge = narrowest_edge;
};

// The maps for a view's shadows, nearest first: for each, the stretch it
// covers and the sun's view of the ball round that stretch (ball_round,
// sun_view), for square maps `pixels` on a side, and how wide its soft edges
// are for edges `shadows.soft` wide in the world (edge_pixels). Together
// they cover everything from `shadows.nearest` to `shadows.farthest`.
//
// Throws Error for whatever cascade_ends, ball_round, sun_view or
// edge_pixels refuse.
[[nodiscard]] std::vector<Cascade> cascades(const View &view, const Shadows &shadows,
                                            glm::vec3 towards_sun, std::uint32_t pixels);

// Shadows fade away over the last part of the distance they reach, so that
// where they stop is not a line across the ground: from this much of
// `farthest` to all of it. Godot's figure.
inline constexpr float shadow_fade_from = 0.8F;

// A frame's values with the sun's maps described in them, for the shader
// that lights surfaces: `maps` are the views the maps were drawn with,
// nearest first, as `cascades` gives them, and `pixels` the size of each.
// Shadows reach as far ahead of the eye as the last map does. `ahead` is the
// way the frame's camera looks (sight_line), of any length but zero; the eye
// is the one already in `constants`.
//
// Throws Error unless there are from 1 to most_cascades maps, each with an
// edge that is an odd number from narrowest_edge to widest_edge, or if
// `ahead` has no length.
[[nodiscard]] FrameConstants shadowed(FrameConstants constants, glm::vec3 ahead,
                                      std::span<const Cascade> maps, std::uint32_t pixels);

} // namespace airship::gfx
