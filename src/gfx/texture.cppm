export module airship.gfx:texture;

import std;
import vulkan;
import :device;
import :memory;

export namespace airship::gfx {

// How the numbers in a texture are to be read.
enum class ColourSpace {
  // Colours as ordinary picture files store them. The GPU turns them into real
  // brightness each time the texture is read. Use this for anything that is a
  // colour.
  Srgb,
  // Numbers used exactly as they are, for textures that hold data and not
  // colour: surface directions, roughness and the like.
  Linear,
};

struct TextureOptions {
  vk::Extent2D extent;
  ColourSpace colour_space = ColourSpace::Srgb;
  // Also keep smaller copies of the picture, each half the size of the one
  // before, down to a single pixel. The GPU reads from the copy that matches
  // the size the texture appears on screen, which stops distant textures from
  // shimmering. They cost a third more memory.
  bool mipmaps = true;
};

// Pixels in memory on their way to becoming a Texture, in the layout the
// Texture constructor takes.
struct TextureSource {
  vk::Extent2D extent;
  std::span<const std::byte> pixels;
};

// How many copies ("mip levels") a picture of this size has when halved all
// the way down to one pixel, counting the full-size one.
[[nodiscard]] std::uint32_t full_mip_levels(vk::Extent2D extent);

// A picture on the GPU that shaders can read from.
//
// The device must outlive the texture, and the GPU must have finished any work
// that uses the texture before it is destroyed.
//
// Creating a texture and reading one back both send commands to the GPU and
// wait for them (run_commands). So they stop the program for a moment, and
// they belong to the one thread that owns the Device: two threads must not
// create or read back textures on the same device at the same time.
class Texture {
public:
  // `pixels` holds four bytes per pixel (red, green, blue, alpha), row after
  // row from the top: extent.width * extent.height * 4 bytes, which is what
  // assets::Image::pixels holds. Waits for the GPU to take them. Throws Error
  // if the size does not match or the memory cannot be had.
  Texture(const Device &device, std::span<const std::byte> pixels, const TextureOptions &options);

  [[nodiscard]] vk::ImageView view() const { return m_image.view(); }
  [[nodiscard]] vk::Extent2D extent() const { return m_image.extent(); }
  [[nodiscard]] vk::Format format() const { return m_image.format(); }
  [[nodiscard]] std::uint32_t mip_levels() const { return m_image.mip_levels(); }

  // The size of one mip level: level 0 is the full picture.
  [[nodiscard]] vk::Extent2D extent(std::uint32_t level) const;

  // Copies one mip level back from the GPU, in the layout the constructor
  // takes. Stops and waits for the GPU, so it is for tests and debugging.
  [[nodiscard]] std::vector<std::byte> read_back(std::uint32_t level = 0) const;

private:
  const Device *m_device;
  Image m_image;
};

} // namespace airship::gfx
