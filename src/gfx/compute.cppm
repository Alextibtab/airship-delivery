export module airship.gfx:compute;

import std;
import vulkan;
import :device;

export namespace airship::gfx {

// A compute pass runs a shader that draws nothing: it is handed numbers, not
// pixels of an image, and reads and writes whatever its descriptor set points
// at, by its own choice of place. That is what filling a 3D picture needs,
// which no pass that draws can do in one go, and what later work that is not
// a picture at all will need (docs/notes/vulkan.md, "Compute passes").
struct ComputePassOptions {
  // Compiled shader code holding the entry point (see load_spirv).
  std::span<const std::uint32_t> code;
  const char *entry = "compute_main";
  // What the shader reads and writes: set 0. Must outlive the pass.
  vk::DescriptorSetLayout layout{};
  // How many bytes of settings the shader is sent with each run, as push
  // constants. None for a shader that has no settings.
  std::uint32_t constants_size = 0;
};

// The pipeline of a compute pass.
//
// The device must outlive it, and the GPU must have finished any work that
// uses it before it is destroyed.
class ComputePass {
public:
  // The shader code is only needed during construction. Throws Error if
  // there is no layout or the pipeline cannot be made.
  ComputePass(const Device &device, const ComputePassOptions &options);

  // Records one run. The shader is run once for each of `groups` across,
  // down and in, times the size of a group, which the shader itself declares
  // (`numthreads`): each run is told which it is. Whatever the set points at
  // must be in the layout the shader expects, and it is the caller's to say
  // (with a barrier) when what was written may be read. Not while drawing:
  // between endRendering and the next beginRendering. Throws Error if the
  // settings are more or fewer bytes than the pass was built for, or if any
  // of the three counts is zero.
  void run(const vk::raii::CommandBuffer &commands, vk::DescriptorSet set,
           std::array<std::uint32_t, 3> groups, std::span<const std::byte> constants = {}) const;

private:
  vk::raii::PipelineLayout m_layout{nullptr};
  vk::raii::Pipeline m_pipeline{nullptr};
  std::uint32_t m_constants_size;
};

} // namespace airship::gfx
