export module airship.gfx:gathered_light;

import std;
import glm;
import vulkan;
import :device;
import :environment;
import :memory;
import :screen;

export namespace airship::gfx {

// What the pass that gathers the matt light is sent: push constants, which
// must match GatherConstants in shaders/gather-light.slang.
struct GatherConstants {
  // How many pixels a side each face of the picture has.
  std::uint32_t size = 0;
};

// What a matt surface needs to know of its surroundings, worked out on the
// GPU: the nine numbers of gfx::matt_light, from any cube map, in a picture
// nine pixels wide (docs/notes/materials.md, "Light from the surroundings").
// It is for surroundings that change every frame, as a sky does.
//
// The numbers never come back to the CPU, which would mean waiting for the
// GPU. They are copied, on the GPU, into the buffer the shader reads them
// from, in the frame that worked them out.
//
// The device must outlive it, and the GPU must have finished any work that
// uses it before it is destroyed.
class GatheredLight {
public:
  // How many bytes the nine numbers take up in a buffer: nine of red, green,
  // blue and a fourth that is nothing, each a float, as
  // FrameConstants::matt_light holds them.
  static constexpr std::size_t byte_count = 9 * sizeof(glm::vec4);

  // `gather_code` is compiled shaders/gather-light.slang (see load_spirv).
  // Throws Error if the picture or the pass cannot be made.
  GatheredLight(const Device &device, std::span<const std::uint32_t> gather_code);

  // What `gather` reads: a cube map, shown whole by `picture`, which must be
  // in the layout for being read by a shader whenever `gather` runs on it.
  // The picture must outlive what is returned.
  [[nodiscard]] ScreenSource source_from(vk::ImageView picture) const;

  // Records the pass that works the nine numbers out from every pixel of
  // `source`, whose faces are `size` pixels a side. No rendering may be going
  // on. The pass sets the viewport and the scissor. Throws Error if the size
  // is zero.
  void gather(const vk::raii::CommandBuffer &commands, const ScreenSource &source,
              std::uint32_t size) const;

  // Records a copy of the numbers `gather` last worked out into `buffer`,
  // `offset` bytes in: `byte_count` bytes, which must fit, in a buffer made to
  // be copied into (vk::BufferUsageFlagBits::eTransferDst). Shaders drawn
  // after it in the same commands read the new numbers, if the buffer is one
  // they read.
  void copy_into(const vk::raii::CommandBuffer &commands, vk::Buffer buffer,
                 vk::DeviceSize offset) const;

private:
  const Device *m_device;
  // Nine pixels in a row, a number to a pixel, as 32-bit floats.
  Image m_numbers;
  vk::raii::Sampler m_sampler;
  vk::raii::DescriptorSetLayout m_source_layout;
  ScreenPass m_pass;
};

// The nine numbers as `GatheredLight::copy_into` leaves them in a buffer's
// bytes. Throws Error if there are fewer than `byte_count` bytes.
[[nodiscard]] MattLight matt_light_from(std::span<const std::byte> bytes);

} // namespace airship::gfx
