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

// A 3D model as read from a file.
struct Model {
  // In the order they appear in the file.
  std::vector<ModelMesh> meshes;
};

// The largest model file read, far beyond anything the game ships. Like the
// limits on images, this is there so that a damaged file gives an error message
// and not a crash; it is not a memory budget for files from strangers.
inline constexpr std::size_t max_model_file_bytes = 256 * 1024 * 1024;

// Decodes the contents of a binary glTF file (.glb). `name` is only used in
// error messages. Throws Error if the bytes are not a model that can be read;
// docs/notes/assets.md lists what is and is not read.
[[nodiscard]] Model decode_model(std::span<const std::byte> file, std::string_view name = "model");

// Reads and decodes a .glb file. Throws Error if it cannot be opened or read.
[[nodiscard]] Model load_model(const std::filesystem::path &path);

} // namespace airship::assets
