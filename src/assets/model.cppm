export module airship.assets:model;

import std;
import glm;
import :image;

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
  // Which way the texture's left-to-right runs on the surface at this corner
  // (x, y, z, of any length but none; the shader makes it one unit long),
  // and 1 or -1 in w: what a picture of bumps is laid by
  // (ModelMaterial::normal_image). All zero if the mesh has none, which only
  // a mesh whose material has such a picture must.
  glm::vec4 tangent{};
};

// A surface made of triangles. Every three indices pick three vertices, which
// are the corners of one triangle, anticlockwise when seen from the front.
struct ModelMesh {
  std::vector<ModelVertex> vertices;
  std::vector<std::uint32_t> indices;
  // An index into Model::materials, or nothing if the file gives the mesh no
  // material. Such a mesh is meant to be drawn plain white.
  std::optional<std::size_t> material;
};

// What a surface looks like, in the terms nearly every modelling program and
// renderer now share ("physically based", or PBR): a colour, and two numbers
// for what kind of stuff it is, each with a picture if the file has one, and
// perhaps a picture of bumps. glTF materials can say more than this;
// docs/notes/assets.md lists what is read.
struct ModelMaterial {
  std::string name;
  // Red, green, blue and alpha as real brightness (linear, not sRGB), each
  // from 0 to 1. Multiplied with the texture's colour if there is one.
  glm::vec4 base_colour{1.0F};
  // An index into Model::images: the picture wrapped over the surface, placed
  // by the vertices' texture coordinates.
  std::optional<std::size_t> base_colour_image{};
  // Whether the surface is metal: 0 for everything that is not (paint, wood,
  // cloth, glass), 1 for bare metal. In between is for a blend of the two,
  // such as rust on steel, and is rarely right for a whole surface. A file
  // that does not say means 1, which is glTF's rule.
  float metallic = 1.0F;
  // How rough the surface is at a scale too small to see, from 0, a mirror,
  // to 1, chalk. It decides whether a light's reflection is a sharp glint or
  // a broad sheen. A file that does not say means 1.
  float roughness = 1.0F;
  // An index into Model::images: a picture of the two numbers above for each
  // place on the surface, laid over it as the colour's picture is. Its green
  // is how rough and its blue how metallic, and each is multiplied with the
  // number above. Red and alpha mean nothing here. It is decoded like any
  // picture, but what it holds are plain numbers and not colours: whoever
  // draws it must not treat its bytes as sRGB.
  std::optional<std::size_t> metal_rough_image{};
  // An index into Model::images: a picture of which way the surface faces at
  // each place on it, relative to the mesh's own normal, which gives a flat
  // triangle bumps that catch the light (glTF's "normal texture"). Plain
  // numbers again, not colours. A mesh drawn with such a material has
  // tangents; a file in which one does not is refused.
  std::optional<std::size_t> normal_image{};
  // How strongly that picture tilts the surface: 1 as the picture says.
  // Means nothing without the picture.
  float normal_scale = 1.0F;
  // Light the surface gives off by itself, as a lamp's glass does: linear
  // red, green and blue. Black for nearly everything.
  glm::vec3 emissive{0.0F};
  // Whether the surface is to be seen from behind as well as from in front.
  // glTF says not, unless the material says so: a closed shape's insides are
  // never meant to be seen, and a thin sheet's back is.
  bool double_sided = false;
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

// A camera placed in a model's file, so that the file can say where it is
// seen from (a test scene, say). Only cameras with perspective are read; a
// file's orthographic cameras are left out.
struct ModelCamera {
  std::string name{};
  // Takes the camera's own space to the model's. The camera is at its own
  // origin, looking along its -Z with +Y up, as glTF has it.
  glm::mat4 transform{1.0F};
  // How much it sees from the bottom of the view to the top, in radians.
  float vertical_fov{};
  // Width over height, if the file says; otherwise the window's.
  std::optional<float> aspect{};
  // The nearest it sees, and the furthest if the file says: without one it
  // sees for ever.
  float near{};
  std::optional<float> far{};
};

// What kind of light a file's light is (glTF's KHR_lights_punctual).
enum class LightKind : std::uint8_t {
  // Parallel rays from far away, like the sun's. Where it is does not matter,
  // only which way it shines.
  Directional,
  // Out in every direction from one place.
  Point,
  // Out from one place in a cone.
  Spot,
};

// A light placed in a model's file (the KHR_lights_punctual extension).
struct ModelLight {
  std::string name{};
  LightKind kind = LightKind::Directional;
  // Linear red, green and blue.
  glm::vec3 colour{1.0F};
  // How bright, in the extension's units: lux for a directional light,
  // candela for the others. 1 if the file does not say.
  float intensity = 1.0F;
  // Takes the light's own space to the model's. The light is at its own
  // origin and shines along its -Z.
  glm::mat4 transform{1.0F};
};

// A 3D model as read from a file.
struct Model {
  std::vector<ModelMesh> meshes;
  // The parts that have something to draw, parents before their children.
  std::vector<ModelNode> nodes;
  // The cameras and lights placed in the file's scene, in the order the
  // scene's nodes are walked: parents before their children.
  std::vector<ModelCamera> cameras;
  std::vector<ModelLight> lights;
  std::vector<ModelMaterial> materials;
  // The pictures the materials use, decoded, each once however many materials
  // use it. One used as a base colour holds sRGB bytes, as a PNG file does
  // (docs/notes/assets.md); one used for metal and roughness, or for bumps,
  // holds plain numbers. A picture does not say which it is: the materials
  // that use it do. Pictures in the file that no material uses in any of
  // these ways are not decoded.
  std::vector<Image> images;
};

// The largest model file read, far beyond anything the game ships. Like the
// limits on images, this is there so that a damaged file gives an error message
// and not a crash; it is not a memory budget for files from strangers.
inline constexpr std::size_t max_model_file_bytes = std::size_t{256} * 1024 * 1024;

// The most memory one model may take once decoded: four times the largest
// file. The size of the file does not limit this by itself. Several meshes may
// use the same vertices in the file, and each gets its own copy here; every
// node that uses a mesh gets its own list of that mesh's parts; and a picture
// unpacks to far more than the bytes it has in the file.
inline constexpr std::size_t max_model_decoded_bytes = 4 * max_model_file_bytes;

// Decodes the contents of a binary glTF file (.glb). `name` is only used in
// error messages. Throws Error if the bytes are not a model that can be read,
// or if what is decoded from it would take more than `decoded_byte_limit` bytes;
// docs/notes/assets.md lists what is and is not read.
[[nodiscard]] Model decode_model(std::span<const std::byte> file, std::string_view name = "model",
                                 std::size_t decoded_byte_limit = max_model_decoded_bytes);

// Reads and decodes a .glb file. Throws Error if it cannot be opened or read.
[[nodiscard]] Model load_model(const std::filesystem::path &path);

} // namespace airship::assets
