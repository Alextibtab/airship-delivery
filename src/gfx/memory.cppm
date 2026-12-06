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

// A block of GPU memory holding plain data: the corners of a mesh, the order to
// join them in, or values for a shader. What it holds is fixed at creation by
// its usage flags (vk::BufferUsageFlagBits::eVertexBuffer and so on).
//
// For now every buffer lives in memory the CPU can write to directly, which
// keeps writing to one a plain copy. docs/notes/vulkan.md ("GPU memory") says
// what that costs and when it will change.
//
// The device must outlive the buffer, and the GPU must have finished any work
// that uses the buffer before it is destroyed.
class Buffer {
public:
  // Throws Error if size is zero or the memory cannot be had.
  Buffer(const Device &device, std::size_t size, vk::BufferUsageFlags usage);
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
  // does not fit. The data may be part of this buffer's own contents. The copy
  // happens at once, so the GPU must not still be reading that part of the
  // buffer for work it has not finished: it would see a mix of old and new.
  void write(std::span<const std::byte> data, std::size_t offset = 0);

  // The buffer's contents. This memory is set up to be written, and reading it
  // back can be very slow, so this is for tests and debugging.
  [[nodiscard]] std::span<const std::byte> bytes() const { return {m_mapped, m_size}; }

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

} // namespace airship::gfx
