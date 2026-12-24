// Ground from the terrain module, in the layout the renderer takes: a grid
// of heights made into a mesh. Like everything in the scenes, the colours it
// is given are for looking at it with and are not a look for the game.
export module airship.demo:ground;

import std;
import glm;
import airship.gfx;
import airship.terrain;

export namespace airship::demo {

// How ground is coloured, and how much of it is made, when a field of
// heights becomes a mesh (ground_mesh). Colours are linear red, green and
// blue.
struct GroundLook {
  // Low ground by the water, ordinary ground, and ground too steep for
  // anything to grow on.
  glm::vec3 sand{0.55F, 0.47F, 0.30F};
  glm::vec3 grass{0.13F, 0.21F, 0.07F};
  glm::vec3 rock{0.19F, 0.17F, 0.15F};
  // Up to this many metres above the sea the ground is sand, and over the
  // next `sand_fades` metres it goes over to grass.
  float sand_up_to = 2.5F;
  float sand_fades = 4.0F;
  // How steep the ground is where rock begins to show and where it is all
  // rock: metres climbed for each metre along. 1 is a slope of 45 degrees.
  float rock_from = 0.55F;
  float rock_by = 0.95F;
  // Ground deeper under the sea than this, in metres, is left out of the
  // mesh: the sea is drawn as a surface nothing is seen through, so its
  // floor far from a shore would be triangles nobody sees.
  float deepest_kept = 8.0F;
};

// The ground as a mesh, a metre of it to a metre of the scene: a point of
// the grid at (east, south) metres and so high is the vertex (east, height,
// south), since the scene's north is -Z. Each vertex faces the way the
// ground slopes there and is coloured by how high and how steep it is.
// Squares of the grid whose four corners all lie deeper than
// `look.deepest_kept` are left out, and so are the points only they used.
// Drawn from above only: its triangles are anticlockwise seen from there.
[[nodiscard]] gfx::ModelSource::Mesh ground_mesh(const terrain::HeightField &ground,
                                                 const GroundLook &look = {});

} // namespace airship::demo
