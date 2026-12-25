export module airship.gfx:model;

import std;
import glm;
import vulkan;
import :device;
import :material;
import :mesh;
import :pipeline;
import :solid;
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
    // The texture must be one of colours (ColourSpace::Srgb).
    std::optional<std::size_t> texture;
    // What the surface is made of (see DrawConstants): how metallic, from 0
    // to 1, and how rough, from 0 to 1. A mesh that says nothing is not metal
    // and is as rough as can be, which is how everything was drawn before
    // these existed.
    float metallic = 0.0F;
    float roughness = 1.0F;
    // An index into `textures`: a picture of the two numbers above for each
    // place on the mesh, green for how rough and blue for how metallic
    // (MaterialPictures::metal_rough). Each is multiplied with its number
    // above, so with a picture those are usually left at 1. The texture must
    // be one of plain numbers (ColourSpace::Linear).
    std::optional<std::size_t> metal_rough_texture{};
    // An index into `textures`: a picture of which way the surface faces at
    // each place on the mesh (MaterialPictures::normal). A mesh that has one
    // must give its vertices tangents. The texture must be one of plain
    // numbers (ColourSpace::Linear).
    std::optional<std::size_t> normal_texture{};
    // How strongly that picture tilts the surface: 1 as the picture says.
    // Means nothing without the picture.
    float normal_scale = 1.0F;
    // Light it gives off by itself: linear red, green and blue.
    glm::vec3 emissive{0.0F};
    // Which shaders draw it.
    Look look = Look::Lit;
    // Whether it is drawn from behind as well as from in front. A lit mesh
    // that is not is drawn with Look::LitFrontOnly. Both sides unless said:
    // the test scenes' shapes are made that way.
    bool double_sided = true;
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
  // One white pixel: what a mesh is given in place of any picture it lacks.
  const Texture *white = nullptr;
  // The material of a mesh that has no pictures at all: `white` for each.
  const Material *plain = nullptr;
};

// A model on the GPU: its meshes, its textures, and where each part goes.
//
// The device and the surroundings must outlive the model, and the GPU must
// have finished any work that uses it before it is destroyed.
class Model {
public:
  // Copies everything in `source` to the GPU, waiting for it, and on a GPU
  // that follows rays builds each mesh's solid there. Throws Error if a part
  // names a mesh, or a mesh a texture, that is not there; if a mesh uses a
  // texture of colours for numbers or one of numbers for colours; or if a
  // mesh, a texture or a solid cannot be made (see Mesh, Texture and Solid).
  Model(const Device &device, const ModelSource &source, const ModelSurroundings &surroundings);

  [[nodiscard]] std::size_t mesh_count() const { return m_meshes.size(); }
  [[nodiscard]] std::size_t texture_count() const { return m_textures.size(); }
  // How a texture is stored on the GPU, which says whether it is read as
  // colours or as plain numbers. Throws Error if there is no such texture.
  [[nodiscard]] vk::Format texture_format(std::size_t texture) const;
  // How many materials were made: one for each different set of pictures its
  // meshes use, not counting the plain one, which is shared.
  [[nodiscard]] std::size_t material_count() const { return m_materials.size(); }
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
  // Records the commands that draw every part's shape and nothing of what
  // it is made of: no material is bound and no pipeline is changed. For a
  // pass that draws only depths, with `pipeline`, which must be bound.
  void draw_shapes(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline,
                   const glm::mat4 &placement) const;
  // The same, for the pass that draws how far things moved: every part's
  // shape, sent where the model is and where it was (`before`). `pipeline`
  // must be bound and built for that (PipelineOptions::movement).
  void draw_moved(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline,
                  const glm::mat4 &placement, const glm::mat4 &before) const;

  // Adds each part's solid to `into`, placed as the part is drawn: what a
  // SolidScene is built from, for following rays through the model. On a GPU
  // that does not follow rays a model has no solids and adds nothing.
  void place_solids(const glm::mat4 &placement, std::vector<PlacedSolid> &into) const;

private:
  struct Surface {
    glm::vec4 colour;
    // How metallic, how rough, how strongly its picture of bumps is applied,
    // and one of padding: DrawConstants::material.
    glm::vec4 made_of;
    glm::vec4 emissive;
    // An index into m_materials, or nothing for the plain material.
    std::optional<std::size_t> material;
    Look look;
  };

  std::vector<Mesh> m_meshes;
  // Each mesh's shape for following rays through, in the same order, on a
  // GPU that follows rays (Device::traces_rays). None on one that does not.
  std::vector<Solid> m_solids;
  // One for each mesh, in the same order.
  std::vector<Surface> m_surfaces;
  std::vector<Texture> m_textures;
  // One for each different set of pictures the meshes use.
  std::vector<Material> m_materials;
  const Material *m_plain;
  std::vector<ModelSource::Part> m_parts;
};

} // namespace airship::gfx
