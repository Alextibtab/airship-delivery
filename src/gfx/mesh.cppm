export module airship.gfx:mesh;

import std;
import vulkan;
import :device;
import :memory;

export namespace airship::gfx {

// One corner of a mesh, laid out exactly as it sits in a vertex buffer. The
// pipeline is told this layout (vertex_attributes below) and the shader declares
// matching inputs (VertexInput in shaders/mesh.slang).
struct Vertex {
  std::array<float, 3> position;
  // Linear red, green, blue. Multiplied with the texture's colour, so white
  // leaves the texture as it is.
  std::array<float, 3> colour;
  // Where on the texture this corner is: (0, 0) is the picture's top left and
  // (1, 1) its bottom right.
  std::array<float, 2> uv{};
  // The direction the surface faces at this corner, one unit long (its
  // "normal"). Lighting needs it: a surface is brightest where it faces the
  // light. The default faces +Z, which suits a flat shape drawn in the XY
  // plane.
  std::array<float, 3> normal{0.0F, 0.0F, 1.0F};
  // Which way "to the right across the texture" is on the surface at this
  // corner, one unit long (its "tangent"), and a fourth number, 1 or -1.
  // Together with the normal these say how a picture of bumps is laid on the
  // surface: its red tilts the surface along the tangent, and its green
  // along a third direction at right angles to both, which is
  // cross(normal, tangent) times the fourth number. That number is -1 where
  // the picture is laid on mirrored, as it often is on one half of a
  // symmetrical model. Only a mesh whose material has such a picture needs
  // these (MaterialPictures::normal). The default suits a flat shape drawn
  // in the XY plane with its texture the right way up.
  std::array<float, 4> tangent{1.0F, 0.0F, 0.0F, 1.0F};
};

// A shape made of triangles, held in two buffers on the GPU. The vertex buffer
// holds each distinct corner once. The index buffer holds three numbers per
// triangle, each picking a corner out of the vertex buffer, so that a corner
// shared by several triangles is stored, and worked on by the vertex shader,
// only once.
//
// The device must outlive the mesh.
class Mesh {
public:
  // Throws Error if there are no vertices, if the indices do not make up whole
  // triangles, or if an index refers to a vertex that is not there.
  Mesh(const Device &device, std::span<const Vertex> vertices,
       std::span<const std::uint32_t> indices);

  [[nodiscard]] std::uint32_t index_count() const { return m_index_count; }
  [[nodiscard]] std::uint32_t vertex_count() const { return m_vertex_count; }

  // The two buffers, for what is built from the mesh on the GPU (Solid).
  // Vertices are `Vertex`es and indices 32-bit numbers, three to a triangle.
  [[nodiscard]] const Buffer &vertices() const { return m_vertices; }
  [[nodiscard]] const Buffer &indices() const { return m_indices; }

  // Records the commands that draw the mesh with the pipeline bound at that point.
  void draw(const vk::raii::CommandBuffer &commands) const;

private:
  Buffer m_vertices;
  Buffer m_indices;
  std::uint32_t m_index_count;
  std::uint32_t m_vertex_count;
};

} // namespace airship::gfx

// Not exported: for the pipeline, which needs to know how a Vertex is laid out.
namespace airship::gfx {

// "Binding" 0 is the one vertex buffer a mesh has: how far apart its vertices are.
[[nodiscard]] vk::VertexInputBindingDescription vertex_binding();
// One entry per field of Vertex, in the fields' order: where in the vertex it
// is and what it holds.
[[nodiscard]] std::array<vk::VertexInputAttributeDescription, 5> vertex_attributes();

} // namespace airship::gfx
