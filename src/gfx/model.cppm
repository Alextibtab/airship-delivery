export module airship.gfx:model;

import std;
import glm;
import vulkan;
import :device;
import :material;
import :mesh;
import :pipeline;
import :texture;

export namespace airship::gfx {

// A model in memory on its way to becoming a Model: plain data in the layout
// the renderer draws. airship.gfx does not know about model files; whoever
// loads one (assets::load_model) fills this in.
struct ModelSource {
  struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    // Linear red, green, blue, alpha. Multiplied with the vertices' colours
    // and the texture's, so white leaves them as they are.
    glm::vec4 colour{1.0F};
    // An index into `textures`, or nothing for a mesh with no picture on it.
    std::optional<std::size_t> texture;
    // What the surface is made of (see DrawConstants): how metallic, from 0
    // to 1, and how rough, from 0 to 1. A mesh that says nothing is not metal
    // and is as rough as can be, which is how everything was drawn before
    // these existed.
    float metallic = 0.0F;
    float roughness = 1.0F;
    // Light it gives off by itself: linear red, green and blue.
    glm::vec3 emissive{0.0F};
    // Which shaders draw it.
    Look look = Look::Lit;
  };
  // One mesh, placed. A mesh can be placed more than once.
  struct Part {
    std::size_t mesh{};
    // Takes the mesh's positions to the model's own space.
    glm::mat4 transform{1.0F};
  };

  std::vector<Mesh> meshes;
  // The pixels these point at must stay where they are until the Model has
  // been made, and are not needed afterwards.
  std::vector<TextureSource> textures;
  std::vector<Part> parts;
};

// What every model is drawn with, and so is shared between them.
struct ModelSurroundings {
  // From create_material_layout and create_sampler.
  vk::DescriptorSetLayout material_layout;
  vk::Sampler sampler;
  // The material of a mesh that has no texture: one white pixel.
  const Material *plain = nullptr;
};

// A model on the GPU: its meshes, its textures, and where each part goes.
//
// The device and the surroundings must outlive the model, and the GPU must
// have finished any work that uses it before it is destroyed.
class Model {
public:
  // Copies everything in `source` to the GPU, waiting for it. Throws Error if
  // a part names a mesh, or a mesh a texture, that is not there, or if a mesh
  // or texture cannot be made (see Mesh and Texture).
  Model(const Device &device, const ModelSource &source, const ModelSurroundings &surroundings);

  [[nodiscard]] std::size_t mesh_count() const { return m_meshes.size(); }
  [[nodiscard]] std::size_t texture_count() const { return m_textures.size(); }
  [[nodiscard]] std::size_t part_count() const { return m_parts.size(); }

  // Records the commands that draw every part. `pipelines` holds one for
  // each Look, in the enum's order, and `bound` says which of them is bound
  // at that point; a part with another look binds its own and says so there.
  // The pipelines must have been built against the same frame layout, so
  // that the frame's values stay in place from one to the next. `placement`
  // is where the model is in the world: it takes the model's own space to
  // world space.
  void draw(const vk::raii::CommandBuffer &commands,
            std::span<const Pipeline, look_count> pipelines, Look &bound,
            const glm::mat4 &placement) const;

private:
  struct Surface {
    glm::vec4 colour;
    // How metallic, how rough, and two of padding: DrawConstants::material.
    glm::vec4 made_of;
    glm::vec4 emissive;
    // An index into m_materials, or nothing for the plain material.
    std::optional<std::size_t> material;
    Look look;
  };

  std::vector<Mesh> m_meshes;
  // One for each mesh, in the same order.
  std::vector<Surface> m_surfaces;
  std::vector<Texture> m_textures;
  // One for each texture, in the same order.
  std::vector<Material> m_materials;
  const Material *m_plain;
  std::vector<ModelSource::Part> m_parts;
};

} // namespace airship::gfx
