export module airship.gfx:texture;

import std;
import vulkan;
import :device;
import :environment;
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
  // Colours unless it says otherwise.
  ColourSpace colour_space = ColourSpace::Srgb;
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

// A number as a GPU stores it in half the usual room: 16 bits, of which 10
// hold the digits, against a float's 32 and 23. That is three or four decimal
// digits and a largest value of 65504, which is plenty for light. Numbers too
// big come out as that largest value, never as infinity, so that one runaway
// pixel cannot turn a whole blurred picture infinite.
inline constexpr float largest_half_float = 65504.0F;
[[nodiscard]] std::uint16_t half_float(float value);
[[nodiscard]] float from_half_float(std::uint16_t half);

// A picture of the surroundings on the GPU, which a shader reads by direction:
// a cube map. Its pixels are light, four half-floats each (R16G16B16A16Sfloat),
// so they can be brighter than white, and every GPU can blend between them.
//
// The same rules as a Texture: the device must outlive it, the GPU must have
// finished with it before it is destroyed, and making or reading one stops and
// waits for the GPU on the thread that owns the Device.
class CubeTexture {
public:
  // `levels` are the picture and its smaller copies, each exactly half the
  // size of the one before, as blurred_by_roughness gives them. Unlike a
  // Texture's they are not made here by halving: what each holds is the
  // caller's business. Throws Error if there are none, if one has the wrong
  // size or number of pixels, or if the memory cannot be had.
  CubeTexture(const Device &device, std::span<const CubeImage> levels);
  // An empty one for the GPU to draw into (LightCube): `size` pixels a side,
  // with `levels` levels, each half the size of the one before. What it holds
  // means nothing until every level has been drawn, and it may be neither
  // shown to a shader nor read back before then. Throws Error if the size is
  // zero or cannot be halved into that many levels.
  CubeTexture(const Device &device, std::uint32_t size, std::uint32_t levels);

  // Shows all six faces and every level, as one cube.
  [[nodiscard]] vk::ImageView view() const { return m_image.view(); }
  // The image itself, for making other views of it and for drawing to it.
  [[nodiscard]] vk::Image handle() const { return m_image.handle(); }
  // How many pixels a side each face of the first level is.
  [[nodiscard]] std::uint32_t size() const { return m_image.extent().width; }
  [[nodiscard]] vk::Format format() const { return m_image.format(); }
  [[nodiscard]] std::uint32_t mip_levels() const { return m_image.mip_levels(); }

  // Copies one level back from the GPU. Stops and waits for the GPU, so it is
  // for tests and debugging. Throws Error if there is no such level.
  [[nodiscard]] CubeImage read_back(std::uint32_t level = 0) const;

private:
  const Device *m_device;
  Image m_image;
};

// A view of each face of each level of a cube on its own, to draw to: level
// after level, and within a level face after face. A shader reads a cube map
// through one view of all of it; drawing is to one flat picture at a time, so
// each face of each level needs a view that shows it as that. The cube must
// outlive them. Throws Error if one cannot be made.
[[nodiscard]] std::vector<vk::raii::ImageView> cube_face_views(const Device &device,
                                                               const CubeTexture &cube);

} // namespace airship::gfx
