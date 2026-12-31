export module airship.gfx:memory;

import std;
import vulkan;
import :device;

export namespace airship::gfx {

// How much GPU memory the device has handed out. The allocator takes memory
// from the driver in large blocks and gives out pieces of them, so there are
// two sizes: what is actually in use, and what has been taken from the driver.
struct MemoryUsage {
  // Buffers and, later, images that currently exist.
  std::uint64_t allocations{};
  // The bytes those occupy.
  std::uint64_t bytes_used{};
  // The bytes of the blocks they were cut from.
  std::uint64_t bytes_reserved{};
};

// Cheap enough to call every frame.
[[nodiscard]] MemoryUsage memory_usage(const Device &device);

// Where a buffer's memory is. `Written` is memory this program can write
// straight into, which is what nearly every buffer wants. `GpuOnly` is the
// GPU's own memory, which only the GPU's own work fills: on a graphics card
// that is the memory it reaches fastest, and it is where the GPU keeps what
// it builds for itself (Solid). It cannot be written or read from here.
enum class BufferMemory { Written, GpuOnly };

// A block of GPU memory holding plain data: the corners of a mesh, the order to
// join them in, or values for a shader. What it holds is fixed at creation by
// its usage flags (vk::BufferUsageFlagBits::eVertexBuffer and so on).
//
// Unless asked otherwise (BufferMemory) a buffer lives in memory the CPU can
// write to directly, which keeps writing to one a plain copy.
// docs/notes/vulkan.md ("GPU memory") says what that costs and when it will
// change.
//
// The device must outlive the buffer, and the GPU must have finished any work
// that uses the buffer before it is destroyed.
class Buffer {
public:
  // Throws Error if size is zero or the memory cannot be had.
  Buffer(const Device &device, std::size_t size, vk::BufferUsageFlags usage,
         BufferMemory memory = BufferMemory::Written);
  ~Buffer();

  // A buffer owns its memory, so it can be moved but not copied. A moved-from
  // buffer is empty and may only be destroyed or assigned to. Assigning to a
  // buffer frees what it held at once, exactly as destroying it would, so the
  // GPU must have finished with that too.
  Buffer(Buffer &&other) noexcept;
  Buffer &operator=(Buffer &&other) noexcept;
  Buffer(const Buffer &) = delete;
  Buffer &operator=(const Buffer &) = delete;

  [[nodiscard]] vk::Buffer handle() const { return m_buffer; }
  [[nodiscard]] std::size_t size() const { return m_size; }

  // Copies data into the buffer, starting `offset` bytes in. Throws Error if it
  // does not fit, or if the buffer is the GPU's only (BufferMemory::GpuOnly).
  // The data may be part of this buffer's own contents. The copy
  // happens at once, so the GPU must not still be reading that part of the
  // buffer for work it has not finished: it would see a mix of old and new.
  void write(std::span<const std::byte> data, std::size_t offset = 0);

  // The buffer's contents, including anything the GPU has copied into it with
  // run_commands. (Commands sent any other way must end with a barrier that
  // hands the GPU's writes to the CPU, as run_commands does.) This memory is
  // set up to be written, and reading it back can be very slow, so this is for
  // tests and debugging. Throws Error for a buffer that is the GPU's only.
  [[nodiscard]] std::span<const std::byte> bytes() const;

private:
  void release() noexcept;

  // The device's allocator and this buffer's piece of memory. Their real types
  // belong to the allocator library and are known only inside memory.cpp.
  void *m_allocator = nullptr;
  void *m_allocation = nullptr;
  vk::Buffer m_buffer;
  // Where the buffer's memory appears in the program's own address space.
  std::byte *m_mapped = nullptr;
  std::size_t m_size = 0;
};

// What an Image is created with.
struct ImageOptions {
  vk::Extent2D extent;
  vk::Format format = vk::Format::eUndefined;
  // What the image will be used for, such as being drawn to as a depth buffer.
  vk::ImageUsageFlags usage;
  // Which part of each pixel the image's view shows: its colour or its depth.
  vk::ImageAspectFlags aspect = vk::ImageAspectFlagBits::eColor;
  // How many copies of the picture to hold, each half the size of the one
  // before, for viewing it from further away ("mip levels"). 1 is the picture
  // alone.
  std::uint32_t mip_levels = 1;
  // Six pictures and not one: the faces of a cube, read by direction (a "cube
  // map", see :environment). The extent is that of one face and must be
  // square. The view shows all six as one cube.
  bool cube = false;
  // A stack of this many pictures of one size, read by a place and a number
  // (an "array"): the sun's maps are one (see :sun_map). The view shows the
  // whole stack, and is a stack to a shader even when it holds one picture,
  // which a plain picture is not. 0 is one plain picture. Not with `cube`.
  std::uint32_t stack = 0;
  // A block of this many slices, read by a place across, down and in (a "3D
  // picture"), which a compute pass can fill (see :compute). Unlike a stack,
  // a read between two slices blends them. 0 is a flat picture. Not with
  // `cube` or `stack`, nor with more than one mip level.
  std::uint32_t depth = 0;
};

// A 2D picture on the GPU, or the six of a cube map, with its memory, and a "view" of it, which is
// the handle that drawing commands actually take. Unlike a Buffer its memory is on the graphics
// card itself and cannot be written from the CPU.
//
// The device must outlive the image, and the GPU must have finished any work
// that uses the image before it is destroyed.
class Image {
public:
  // Throws Error if the image has no area or the memory cannot be had.
  Image(const Device &device, const ImageOptions &options);
  ~Image();

  // Movable but not copyable, like a Buffer.
  Image(Image &&other) noexcept;
  Image &operator=(Image &&other) noexcept;
  Image(const Image &) = delete;
  Image &operator=(const Image &) = delete;

  [[nodiscard]] vk::Image handle() const { return m_image; }
  [[nodiscard]] vk::ImageView view() const { return *m_view; }
  [[nodiscard]] vk::Extent2D extent() const { return m_extent; }
  [[nodiscard]] vk::Format format() const { return m_format; }
  [[nodiscard]] std::uint32_t mip_levels() const { return m_mip_levels; }
  // How many pictures it holds: six for a cube, and one unless it is a stack.
  [[nodiscard]] std::uint32_t layers() const { return m_layers; }
  // How many slices deep it is: 1 unless it is a 3D picture.
  [[nodiscard]] std::uint32_t depth() const { return m_depth; }

private:
  void release() noexcept;

  void *m_allocator = nullptr;
  void *m_allocation = nullptr;
  vk::Image m_image;
  vk::raii::ImageView m_view{nullptr};
  vk::Extent2D m_extent;
  vk::Format m_format = vk::Format::eUndefined;
  std::uint32_t m_mip_levels = 1;
  std::uint32_t m_layers = 1;
  std::uint32_t m_depth = 1;
};

} // namespace airship::gfx
