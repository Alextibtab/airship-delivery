export module airship.gfx:pipeline;

import std;
import glm;
import vulkan;
import :device;

export namespace airship::gfx {

// What a Pipeline is built from.
struct PipelineOptions {
  // Compiled shader code holding both entry points (see load_spirv).
  std::span<const std::uint32_t> code = {};
  const char *vertex_entry = "vertex_main";
  const char *fragment_entry = "fragment_main";
  // The pixel format of the image that will be drawn to.
  vk::Format target_format = vk::Format::eUndefined;
  // What the materials drawn with this pipeline hold (create_material_layout).
  // It must outlive the pipeline.
  vk::DescriptorSetLayout material_layout;
};

// The values a draw can change without needing another pipeline. They travel as
// "push constants": a few bytes recorded in the command buffer next to the draw
// command, which is the cheapest way to give a shader a small amount of data.
// The shader declares the same struct (DrawConstants in shaders/mesh.slang), and
// the two must be changed together.
struct DrawConstants {
  // Takes a position on the mesh all the way to clip space: the projection, view
  // and model matrices multiplied together.
  glm::mat4 transform{1.0F};
  // Linear red, green, blue, alpha. Every vertex's colour is multiplied by
  // this, so one mesh can be drawn in any colour, and white leaves it as it
  // is. A glTF material's base colour arrives here.
  glm::vec4 colour{1.0F};
};

// A graphics pipeline: the complete recipe for turning vertices into pixels.
// It fixes which shaders run and every setting between them (how triangles are
// assembled and filled, blending, the format of the image drawn to). The GPU
// driver compiles all of that into one object up front, which takes a while, so
// that drawing with it is fast. Anything that must differ between two draws
// needs a second pipeline, with the exception of the few settings left
// "dynamic", here the viewport and scissor, which are set while drawing.
//
// This first one draws filled triangles from meshes of gfx::Vertex, with a
// depth test and no blending. It must be used while drawing to a colour image
// of target_format and the renderer's depth image. docs/notes/vulkan.md has the longer explanation.
class Pipeline {
public:
  // The device must outlive the pipeline. The shader code is only needed during
  // construction.
  Pipeline(const Device &device, const PipelineOptions &options);

  [[nodiscard]] vk::Format target_format() const { return m_target_format; }
  // Needed to bind a material for this pipeline's draws (Material::bind).
  [[nodiscard]] vk::PipelineLayout layout() const { return *m_layout; }

  // Makes this the pipeline that the draw commands recorded after it use.
  void bind(const vk::raii::CommandBuffer &commands) const;
  // Sets the values the draw commands recorded after it see.
  void push(const vk::raii::CommandBuffer &commands, const DrawConstants &constants) const;

private:
  // Describes the data a pipeline's shaders read from outside. So far that is
  // only the push constants; textures and per-frame values come later.
  vk::raii::PipelineLayout m_layout{nullptr};
  vk::raii::Pipeline m_pipeline{nullptr};
  vk::Format m_target_format;
};

} // namespace airship::gfx
