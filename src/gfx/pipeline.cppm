export module airship.gfx:pipeline;

import std;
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
};

// A graphics pipeline: the complete recipe for turning vertices into pixels.
// It fixes which shaders run and every setting between them (how triangles are
// assembled and filled, blending, the format of the image drawn to). The GPU
// driver compiles all of that into one object up front, which takes a while, so
// that drawing with it is fast. Anything that must differ between two draws
// needs a second pipeline, with the exception of the few settings left
// "dynamic", here the viewport and scissor, which are set while drawing.
//
// This first one draws filled triangles from meshes of gfx::Vertex, with no
// depth test and no blending. docs/notes/vulkan.md has the longer explanation.
class Pipeline {
public:
  // The device must outlive the pipeline. The shader code is only needed during
  // construction.
  Pipeline(const Device &device, const PipelineOptions &options);

  [[nodiscard]] vk::Format target_format() const { return m_target_format; }

  // Makes this the pipeline that the draw commands recorded after it use.
  void bind(const vk::raii::CommandBuffer &commands) const;

private:
  // Describes the data a pipeline's shaders read from outside (textures,
  // per-frame values). Empty for now, but Vulkan requires one.
  vk::raii::PipelineLayout m_layout{nullptr};
  vk::raii::Pipeline m_pipeline{nullptr};
  vk::Format m_target_format;
};

} // namespace airship::gfx
