export module airship.gfx:gathered_light;

import std;
import glm;
import vulkan;
import :device;
import :environment;
import :memory;
import :screen;

export namespace airship::gfx {

// What a matt surface needs to know of its surroundings, worked out on the
// GPU: the nine numbers of gfx::matt_light, from any cube map, in a picture
// nine pixels wide (docs/notes/materials.md, "Light from the surroundings").
// It is for surroundings that change every frame, as a sky does.
//
// Every pixel of a cube whose side is a multiple of 16, up to 128 pixels, is
// counted evenly, four at a time: the picture is read where four pixels
// meet, and a read is blended from those four. (A side between two
// multiples of 16 is read a little more closely than that: no pixel is left
// out, but one midway between two reads counts for little, so give it a
// cube whose side is a multiple of 16.) So nothing bright and small is
// missed, as it would be by
// reading only here and there, and the light does not flicker as such a
// thing moves. A bigger cube is read at 64 by 64 places a face, between
// which pixels are missed again. It is done in two passes, because a GPU is
// quick at many small sums at once and slow at one long one: the first draws
// the sum in 384 parts, and the second adds the parts up.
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

  // The fewest places a side each face of the cube is read at: a cube of
  // this many pixels a side is read pixel by pixel.
  static constexpr std::uint32_t side = 16;
  // The biggest cube, in pixels a side, of which every pixel is counted:
  // evenly, if its side is a multiple of 16.
  static constexpr std::uint32_t whole_up_to = 128;

  // `gather_code` and `sum_code` are compiled shaders/gather-light.slang and
  // shaders/sum-light.slang (see load_spirv). Throws Error if the pictures or
  // the passes cannot be made.
  GatheredLight(const Device &device, std::span<const std::uint32_t> gather_code,
                std::span<const std::uint32_t> sum_code);

  // What `gather` reads: a cube map, shown whole by `picture`, which must be
  // in the layout for being read by a shader whenever `gather` runs on it.
  // The picture must outlive what is returned, and so must this
  // GatheredLight, whose sampler it is read through.
  [[nodiscard]] ScreenSource source_from(vk::ImageView picture) const;

  // Records the two passes that work the nine numbers out from `source`. No
  // rendering may be going on. The passes set the viewport and the scissor.
  void gather(const vk::raii::CommandBuffer &commands, const ScreenSource &source) const;

  // Records a copy of the numbers `gather` last worked out into `buffer`,
  // `offset` bytes in: `byte_count` bytes, which must fit, in a buffer made to
  // be copied into (vk::BufferUsageFlagBits::eTransferDst). Throws Error,
  // before anything is recorded, if `offset` is not a multiple of 16: a copy
  // out of a picture starts a whole number of its pixels in. Shaders drawn
  // after it in the same commands read the new numbers, if the buffer is one
  // they read.
  void copy_into(const vk::raii::CommandBuffer &commands, vk::Buffer buffer,
                 vk::DeviceSize offset) const;

private:
  const Device *m_device;
  // The sum in parts: nine pixels wide, a number to a column, and 384 high, a
  // part to a row. And the nine numbers: nine pixels in a row. Both as 32-bit
  // floats.
  Image m_parts;
  Image m_numbers;
  // The surroundings are read with blending, the parts pixel by pixel.
  vk::raii::Sampler m_sampler;
  vk::raii::Sampler m_exact;
  vk::raii::DescriptorSetLayout m_source_layout;
  ScreenPass m_gather;
  ScreenPass m_sum;
  // The parts, as the second pass reads them.
  ScreenSource m_parts_source;
};

// The nine numbers as `GatheredLight::copy_into` leaves them in a buffer's
// bytes. Throws Error if there are fewer than `byte_count` bytes.
[[nodiscard]] MattLight matt_light_from(std::span<const std::byte> bytes);

} // namespace airship::gfx
