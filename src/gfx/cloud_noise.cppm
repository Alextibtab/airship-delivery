export module airship.gfx:cloud_noise;

import std;
import glm;
import vulkan;
import :compute;
import :device;
import :memory;

export namespace airship::gfx {

// The block of noise that cloud shapes are carved from
// (docs/notes/clouds.md): a 3D picture 96 pixels each way that repeats in
// every direction. Its four numbers are four kinds of lumpiness, from big
// and soft to small and sharp:
//
// - red: value noise, four grids of it laid over each other;
// - green, blue and alpha: Worley noise, which makes round billows, at 5, 11
//   and 23 cells across the block.
//
// It is the same every time: there is nothing random in how it is made.
// A compute pass fills it once, when it is constructed, which waits for the
// GPU.
//
// The device must outlive it, and the GPU must have finished any work that
// uses it before it is destroyed.
class CloudNoise {
public:
  // How many pixels the block is each way.
  static constexpr std::uint32_t size = 96;

  // `code` is compiled shaders/cloud-noise.slang (see load_spirv). Throws
  // Error if the picture or the pass cannot be made.
  CloudNoise(const Device &device, std::span<const std::uint32_t> code);

  // The block, in the layout for being read by a shader.
  [[nodiscard]] const Image &picture() const { return m_picture; }
  // A sampler that blends between the block's pixels and, past an edge,
  // goes on from the other side: the block laid end to end.
  [[nodiscard]] vk::Sampler sampler() const { return *m_sampler; }

  // The block brought back from the GPU, each number from 0 to 255: the
  // place `across`, `down`, `in` is at (in * size + down) * size + across.
  // Waits for the GPU, so it is for tests and for looking at.
  [[nodiscard]] std::vector<std::array<std::uint8_t, 4>> read_back() const;

private:
  const Device *m_device;
  Image m_picture;
  vk::raii::Sampler m_sampler{nullptr};
};

// What the block holds at one place, worked out on the CPU: the same sums
// as the shader's, each number from 0 to 1. `place` counts pixels from one
// corner of the block, and goes round: a place `CloudNoise::size` further
// along any way holds the same.
[[nodiscard]] glm::vec4 cloud_noise_at(glm::ivec3 place);

} // namespace airship::gfx
