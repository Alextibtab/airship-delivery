export module airship.gfx:light_cube;

import std;
import vulkan;
import :device;
import :environment;
import :screen;
import :texture;

export namespace airship::gfx {

// What the pass that blurs one face of one level is sent: push constants,
// which must match BlurConstants in shaders/blur-cube.slang.
struct BlurConstants {
  // Which face of the cube is being drawn, as Vulkan numbers them.
  std::uint32_t face = 0;
  // How many pixels a side that face has, at the level being drawn.
  float size = 0.0F;
  // The roughness the level is for.
  float roughness = 0.0F;
  // How many directions each pixel gathers light from.
  std::uint32_t samples = 0;
};

// What a LightCube is built from.
struct LightCubeOptions {
  // Compiled shaders/blur-cube.slang (see load_spirv).
  std::span<const std::uint32_t> blur_code;
  // How many pixels a side the first level is, and how many levels there
  // are: roughness 0, 0.25, 0.5, 0.75 and 1, as SkyLight has them.
  std::uint32_t size = 64;
  std::uint32_t levels = 5;
  // How many directions each blurred pixel gathers light from. The CPU's sum
  // takes 256, which a hard edge between light and dark needs; a sky has no
  // such edge, and a quarter as many is enough for one.
  std::uint32_t samples = 64;
};

// A picture of the surroundings and its blurred copies, made on the GPU: a
// cube map whose levels are filled, by passes recorded here, from any other
// cube map. It is what SkyLight's blurring does once on the CPU, for
// surroundings that keep still, done in a fraction of a millisecond for ones
// that change every frame, as a sky does (docs/notes/materials.md, "Light
// from the surroundings").
//
// The device must outlive it, and the GPU must have finished any work that
// uses it before it is destroyed.
class LightCube {
public:
  // Throws Error if there is no size, more levels than the size can be
  // halved into, or no samples, or if the cube or the pass cannot be made.
  LightCube(const Device &device, const LightCubeOptions &options);

  // What `blur` reads: a cube map, shown whole by `picture`, which must be in
  // the layout for being read by a shader whenever a blur that reads it runs.
  // The picture must outlive what is returned, and so must this LightCube,
  // whose sampler it is read through.
  [[nodiscard]] ScreenSource source_from(vk::ImageView picture) const;

  // Records the passes that fill every level from `source`: the first with
  // the picture itself, taken along each of its pixels' directions, and each
  // one after with the picture as a rougher surface reflects it. Whatever the
  // levels held is dropped. No rendering may be going on. Every level is left
  // in the layout for being read by a fragment shader. The passes set the
  // viewport and the scissor.
  void blur(const vk::raii::CommandBuffer &commands, const ScreenSource &source) const;

  // The cube and its levels, for a shader to read once `blur` has run, and
  // for a test to copy back.
  [[nodiscard]] const CubeTexture &reflections() const { return m_cube; }
  // Blends between pixels and between levels.
  [[nodiscard]] vk::Sampler sampler() const { return *m_sampler; }

private:
  const Device *m_device;
  CubeTexture m_cube;
  // A view of each face of each level on its own, to draw to: level after
  // level, and within a level face after face.
  std::vector<vk::raii::ImageView> m_faces;
  vk::raii::Sampler m_sampler;
  vk::raii::DescriptorSetLayout m_source_layout;
  ScreenPass m_pass;
  std::uint32_t m_samples;
};

} // namespace airship::gfx
