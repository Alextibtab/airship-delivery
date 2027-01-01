// Ground from the terrain module, in the layout the renderer takes: a grid
// of heights made into a mesh.
export module airship.demo:ground;

import std;
import glm;
import airship.gfx;
import airship.terrain;

export namespace airship::demo {

// The ground as a mesh, a metre of it to a metre of the scene: a point of
// the grid at (east, south) metres and so high is the vertex (east, height,
// south), since the scene's north is -Z. Each vertex faces the way the
// ground slopes there. The mesh is drawn with gfx::Look::Ground, which works
// the ground's colour out at every pixel from how high and how steep it is
// (shaders/ground.slang); a vertex carries only white, which leaves that
// colour as it is, and where on the whole square it lies, from (0, 0) at the
// north-west corner to (1, 1), for a picture laid over all of it.
//
// Squares of the grid whose four corners all lie more than `deepest_kept`
// metres under the sea are left out, and so are the points only they used:
// the sea is drawn as a surface nothing is seen through, so its floor far
// from a shore would be triangles nobody sees. Drawn from above only: its
// triangles are anticlockwise seen from there.
//
// `every` makes a coarser copy of the same ground, for drawing from far off
// (gfx::SceneSource::Item::coarser): only every so-many-th point of the grid
// each way becomes a vertex, and a square of the mesh is that many squares
// of the grid a side. The last row and column are always used, so the copy
// reaches the ground's edge whether or not its squares divide evenly.
// Nothing is made of an `every` of nothing.
[[nodiscard]] gfx::ModelSource::Mesh
ground_mesh(const terrain::HeightField &ground, float deepest_kept = 8.0F, std::uint32_t every = 1);

} // namespace airship::demo
