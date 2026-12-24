export module airship.gfx:sea;

import std;
import glm;
import vulkan;
import :device;
import :frame;
import :pipeline;

export namespace airship::gfx {

struct SeaSurfaceOptions {
  // Compiled shaders/sea.slang (see load_spirv).
  std::span<const std::uint32_t> code;
  // The format of the picture the scene is drawn to.
  vk::Format target_format = vk::Format::eUndefined;
  // From create_frame_layout and create_material_layout: the same two the
  // scene's own pipelines were built against, so that the frame's values
  // bound for the scene stay bound for the sea. Both must outlive this.
  vk::DescriptorSetLayout frame_layout{};
  vk::DescriptorSetLayout material_layout{};
};

// Draws the sea (docs/notes/sea.md): a flat surface at one height, out to the
// horizon whichever way the camera looks, lit as the scene's surfaces are.
//
// It has no mesh. Its shader makes four triangles that meet under the camera
// and whose far corners are endlessly far away, which the GPU can draw like
// any others (shaders/sea.slang says how). So it has no size to choose and
// no edge to hide.
//
// The device must outlive it, and the GPU must have finished any work that
// uses it before it is destroyed.
class SeaSurface {
public:
  // How many corners the shader makes: four triangles.
  static constexpr std::uint32_t corners = 12;
  // The steepest ripples drawn, as a slope: beyond it the surface would be
  // tilted further than a sea of ripples is, and waves that move the
  // surface are what is wanted. And the shortest "largest ripple", in
  // metres, so that nothing is divided by nothing.
  static constexpr float most_ripples = 0.5F;
  static constexpr float least_ripple_size = 0.01F;

  // Throws Error if the pipeline cannot be built.
  SeaSurface(const Device &device, const SeaSurfaceOptions &options);

  // A sea's numbers as the shader is sent them, each held to what can be
  // drawn: no colour below nothing, a roughness from 0 to 1, ripples from
  // none to most_ripples and no shorter than least_ripple_size, and a drift
  // that is no slower than standing still. The matrix lifts a flat surface
  // at height 0 to the sea's level.
  [[nodiscard]] static DrawConstants constants_for(const Sea &sea);

  // Draws `sea`. Called inside the pass that draws the scene, to its picture
  // and its depths, after the scene: the sea is then worked out only where
  // nothing nearer was drawn. The viewport and the scissor must have been
  // set, and `frame` written with this frame's values.
  void draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
            const Sea &sea) const;

private:
  Pipeline m_pipeline;
};

} // namespace airship::gfx
