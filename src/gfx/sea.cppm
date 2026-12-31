export module airship.gfx:sea;

import std;
import glm;
import vulkan;
import :device;
import :frame;
import :memory;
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
  // A sea its waves move is a fan of triangles round the place under the
  // camera, so that there are corners to move: this many spokes going round
  // and this many rings going out, the last of them endlessly far away (the
  // shader has the same two numbers and says how they are spaced). Two
  // triangles lie between each pair of spokes and each pair of rings.
  static constexpr std::uint32_t spokes = 192;
  static constexpr std::uint32_t rings = 320;

  // Which corners make each of the fan's triangles, three numbers a
  // triangle. Corners are numbered ring by ring from the middle and round
  // each ring spoke by spoke, so corner `ring * spokes + spoke` is on that
  // ring and that spoke; ring 0 is the middle itself, whatever the spoke,
  // and ring `rings` is the endless one. Every triangle goes round the same
  // way, anticlockwise seen from above with north at the top, as the four
  // triangles of a sea that is not moved do.
  [[nodiscard]] static std::vector<std::uint32_t> fan();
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
  // at height 0 to the sea's level. Two of them are for a sea alone and are
  // put right by `draw`, which knows what this does not: the third of
  // `emissive` is whether the waves move the surface, which is so only in a
  // frame that was sent some, and the fourth is how many rows the picture
  // has. The shader's SPOKES and RINGS are `spokes` and `rings`, above.
  [[nodiscard]] static DrawConstants constants_for(const Sea &sea);

  // Draws `sea`. Called inside the pass that draws the scene, to its picture
  // and its depths, after the scene: the sea is then worked out only where
  // nothing nearer was drawn. The viewport and the scissor must have been
  // set, and `frame` written with this frame's values.
  // `waves` is whether the frame was sent any: a sea with none has nothing
  // to be moved by, and is drawn as its four triangles whatever it asks.
  // `rows` is how many rows of pixels the picture has. With the camera's
  // matrix that says how much sea one pixel shows, and a wave is not moved
  // where it is too small for the pixels to show.
  void draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame, const Sea &sea,
            bool waves, std::uint32_t rows) const;

private:
  Pipeline m_pipeline;
  // The fan's list of triangles, as the GPU reads it, and how many numbers
  // are in it.
  Buffer m_fan;
  std::uint32_t m_fan_count;
};

} // namespace airship::gfx
