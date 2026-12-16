// Made-up materials whose pictures are worked out and not drawn by anyone:
// plates, dimples, chipped paint, planks. They are here so that there is
// something to show a material's pictures with before any artist's model has
// them. None of them is a look for the game.
export module airship.demo:surfaces;

import std;
import glm;
import airship.assets;

export namespace airship::demo {

// One made-up material: the three pictures a gfx::Material is made of, and
// what they come to on average.
struct Surface {
  // What it is called in a menu or a note.
  std::string_view name;
  // The surface's colour at each place on it: sRGB bytes, as a picture file
  // holds, and opaque.
  assets::Image colours;
  // What it is made of at each place: green is how rough and blue how
  // metallic, as glTF packs them. Plain numbers.
  assets::Image numbers;
  // Which way it faces at each place, relative to the mesh's own normal (a
  // "normal map"): red leans it to the picture's right, green up the
  // picture, and blue is how much it still faces straight out. Plain numbers.
  assets::Image bumps;
  // The same surface with no pictures: its colour (linear), how metallic and
  // how rough, each averaged over the whole picture. What it would have to
  // be drawn as if one number had to serve for all of it.
  glm::vec3 colour{};
  float metallic = 0.0F;
  float roughness = 0.0F;
};

inline constexpr std::size_t surface_count = 4;
// Pixels along each side of a picture. Every picture is square, and joins up
// with itself at its edges, so it can be repeated across a surface.
inline constexpr int surface_picture_size = 256;

// Works the materials out. The same answer every time: nothing in it is
// random. At the usual size that takes about a quarter of a second in a
// debug build, so it is for a scene to do when it is built and not for every
// frame. Throws assets::Error if the size is not at least two pixels.
[[nodiscard]] std::array<Surface, surface_count> make_surfaces(int size = surface_picture_size);

} // namespace airship::demo
