export module airship.gfx:environment;

import std;
import glm;

// The light that reaches a scene from all round it, and what has to be worked
// out from it before a shader can light a surface with it. Everything here is
// arithmetic on the CPU; nothing touches the GPU. docs/notes/materials.md
// ("Light from the surroundings") explains the ideas.
export namespace airship::gfx {

// A picture of everything round a point, painted on the inside of a cube: six
// square faces, in the order every GPU keeps them, +X, -X, +Y, -Y, +Z, -Z. A
// direction picks a point on it, which is how it is read (a "cube map"). Each
// value is light, linear red, green and blue, and may be brighter than 1.
struct CubeImage {
  static constexpr std::size_t faces = 6;

  // Each face is `size` pixels square.
  std::uint32_t size = 0;
  // Face after face, and within a face row after row from its top:
  // 6 * size * size values.
  std::vector<glm::vec3> pixels;

  [[nodiscard]] glm::vec3 &at(std::size_t face, std::uint32_t x, std::uint32_t y) {
    return pixels[(face * size + y) * size + x];
  }
  [[nodiscard]] const glm::vec3 &at(std::size_t face, std::uint32_t x, std::uint32_t y) const {
    return pixels[(face * size + y) * size + x];
  }

  // The light from a direction, which may be any length but zero: blended
  // from the four pixels nearest it on the face it points at. Throws Error if
  // the cube has no pixels, or the direction has no length or is not finite.
  [[nodiscard]] glm::vec3 towards(glm::vec3 direction) const;
};

// The direction, one unit long, from the middle of the cube through a point of
// one face. `u` and `v` run from 0 to 1 across the face and down it, as the
// GPU sees it. This is the rule by which a GPU reads a cube map, backwards.
[[nodiscard]] glm::vec3 cube_direction(std::size_t face, float u, float v);

// A cube of `size` pixels a side, filled by asking `light` what arrives from
// each pixel's direction. Throws Error if the size is zero.
[[nodiscard]] CubeImage make_cube(std::uint32_t size,
                                  const std::function<glm::vec3(glm::vec3)> &light);

// The plainest surroundings there are: one colour straight up, one at the
// horizon and one straight down, blended between. All three the same is light
// that is the same from everywhere.
struct Surroundings {
  glm::vec3 overhead{0.0F};
  glm::vec3 horizon{0.0F};
  glm::vec3 below{0.0F};

  // The light from a direction, which may be any length but zero. +Y is up.
  // Throws Error if the direction has no length or is not finite.
  [[nodiscard]] glm::vec3 towards(glm::vec3 direction) const;

  // Light of one colour from everywhere.
  [[nodiscard]] static Surroundings even(glm::vec3 colour) {
    return {.overhead = colour, .horizon = colour, .below = colour};
  }
  // The same surroundings, so many times as bright.
  [[nodiscard]] Surroundings brightened(float times) const {
    return {.overhead = overhead * times, .horizon = horizon * times, .below = below * times};
  }
  [[nodiscard]] bool operator==(const Surroundings &) const = default;
};

// What a matt surface needs to know of its surroundings: nine numbers for each
// of red, green and blue, from which the light on a surface facing any way
// comes out of one short sum. A matt surface gathers light from the whole half
// of the world it faces, so it cannot tell detail in it; these nine keep
// exactly as much as it can tell ("spherical harmonics", to the second order).
using MattLight = std::array<glm::vec3, 9>;

[[nodiscard]] MattLight matt_light(const CubeImage &surroundings);

// The light a white matt surface gives back when it faces along `normal`,
// which must be one unit long. In even surroundings it is their colour.
[[nodiscard]] glm::vec3 matt_light_on(const MattLight &light, glm::vec3 normal);

// What a shiny surface needs: the surroundings as a perfect mirror would show
// them, and blurred copies for rougher surfaces, which show a blurred
// reflection. `levels` copies, each half the size of the one before: the first
// is `surroundings` itself, for a roughness of 0, the last is for a roughness
// of 1, and the others are spaced evenly between. On the GPU they become the
// mip levels of one cube map, and the roughness picks between them.
//
// Throws Error if there are no levels, or more than the cube can be halved.
[[nodiscard]] std::vector<CubeImage> blurred_by_roughness(const CubeImage &surroundings,
                                                          std::uint32_t levels);

// The same for plain surroundings, as a cube `size` pixels a side, and found
// far faster: plain surroundings are the same all the way round, so the
// blurring need only be done once for each height and not once for each
// pixel. Quick enough to do again while a colour is being dragged in the
// debug panel. Throws Error on the same conditions, and if a direction's
// light cannot be had (Surroundings::towards).
[[nodiscard]] std::vector<CubeImage> blurred_by_roughness(const Surroundings &surroundings,
                                                          std::uint32_t size, std::uint32_t levels);

} // namespace airship::gfx
