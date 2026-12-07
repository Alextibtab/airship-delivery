export module airship.gfx:frame;

import std;
import glm;
import vulkan;
import :device;
import :memory;

export namespace airship::gfx {

// The values that every draw in a frame shares. They are written once per
// frame into a small buffer that the shaders read (a "uniform buffer"), where
// push constants are sent again with every draw. The shader declares the same
// struct (FrameConstants in shaders/mesh.slang), and the two must be changed
// together.
struct FrameConstants {
  // Takes a position in the world to clip space: a camera's projection matrix
  // multiplied by its view matrix.
  glm::mat4 view_projection{1.0F};
};

// Describes what FrameUniforms gives the shaders: one uniform buffer, read by
// the vertex shader. A pipeline is built against this description.
[[nodiscard]] vk::raii::DescriptorSetLayout create_frame_layout(const Device &device);

// The buffer that holds a frame's FrameConstants, and the descriptor set that
// points the shaders at it. docs/notes/vulkan.md ("Values for the whole
// frame") explains the parts.
//
// The device must outlive this, and the GPU must have finished any work that
// uses it before it is destroyed.
class FrameUniforms {
public:
  // `layout` comes from create_frame_layout.
  FrameUniforms(const Device &device, vk::DescriptorSetLayout layout);

  // Replaces the values. The copy happens at once, so the GPU must have
  // finished every frame that read the old ones.
  void write(const FrameConstants &constants);

  // Makes these the frame values that the draw commands recorded after it
  // see. `pipeline_layout` is that of the pipeline they are drawn with.
  void bind(const vk::raii::CommandBuffer &commands, vk::PipelineLayout pipeline_layout) const;

private:
  Buffer m_buffer;
  vk::raii::DescriptorPool m_pool{nullptr};
  vk::raii::DescriptorSet m_set{nullptr};
};

} // namespace airship::gfx
