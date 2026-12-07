export module airship.assets:model;

import std;
import glm;

export namespace airship::assets {

// One corner of a model's surface.
struct ModelVertex {
  // In metres, in the model's own space: +Y is up and the front of the model
  // faces +Z (docs/notes/assets.md, "Models").
  glm::vec3 position{};
  // The direction the surface faces at this corner, for lighting. Length one.
  glm::vec3 normal{};
  // Where on the texture this corner is: (0, 0) is the picture's top left and
  // (1, 1) its bottom right. Zero if the model has none.
  glm::vec2 uv{};
};

// A surface made of triangles. Every three indices pick three vertices, which
// are the corners of one triangle, anticlockwise when seen from the front.
struct ModelMesh {
  std::vector<ModelVertex> vertices;
  std::vector<std::uint32_t> indices;
};

// A named part of a model: where it is, and which meshes are drawn there.
struct ModelNode {
  std::string name;
  // Takes the meshes' positions to the model's space. In the file a node's
  // place is given relative to its parent's; this is the product of them all,
  // so the parts are a flat list. Which part hangs from which is not kept,
  // because nothing moves yet.
  glm::mat4 transform{1.0F};
  // Indices into Model::meshes. Two nodes may share a mesh.
  std::vector<std::size_t> meshes;
};

// A 3D model as read from a file.
struct Model {
  std::vector<ModelMesh> meshes;
  // The parts that have something to draw, parents before their children.
  std::vector<ModelNode> nodes;
};

// The largest model file read, far beyond anything the game ships. Like the
// limits on images, this is there so that a damaged file gives an error message
// and not a crash; it is not a memory budget for files from strangers.
inline constexpr std::size_t max_model_file_bytes = 256 * 1024 * 1024;

// The most memory one model may take once decoded: four times the largest
// file. The size of the file does not limit this by itself. Several meshes may
// use the same vertices in the file, and each gets its own copy here; and
// every node that uses a mesh gets its own list of that mesh's parts.
inline constexpr std::size_t max_model_decoded_bytes = 4 * max_model_file_bytes;

// Decodes the contents of a binary glTF file (.glb). `name` is only used in
// error messages. Throws Error if the bytes are not a model that can be read,
// or if its meshes and nodes would take more than `decoded_byte_limit` bytes;
// docs/notes/assets.md lists what is and is not read.
[[nodiscard]] Model decode_model(std::span<const std::byte> file, std::string_view name = "model",
                                 std::size_t decoded_byte_limit = max_model_decoded_bytes);

// Reads and decodes a .glb file. Throws Error if it cannot be opened or read.
[[nodiscard]] Model load_model(const std::filesystem::path &path);

} // namespace airship::assets
