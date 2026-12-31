module;

// Vulkan Memory Allocator (VMA) is a "single header" library: the header holds
// the declarations and, behind VMA_IMPLEMENTATION, all of the code as well.
// Exactly one file in a program defines that macro before including it. This is
// that file, and the only one that includes the header at all.
//
// The other two macros stop VMA from calling Vulkan's functions by name, which
// would need the Vulkan library at link time. It is given the addresses of the
// two look-up functions the device already loaded and finds the rest itself.
#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#include <vk_mem_alloc.h>

module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

// VMA is a C-style interface: every call returns a Vulkan result code.
void check(VkResult result, std::string_view action) {
  if (result != VK_SUCCESS) {
    throw Error{std::format("Vulkan failed while {}: {}", action,
                            vk::to_string(static_cast<vk::Result>(result)))};
  }
}

VmaAllocator as_allocator(void *allocator) {
  return static_cast<VmaAllocator>(allocator);
}

VmaAllocation as_allocation(void *allocation) {
  return static_cast<VmaAllocation>(allocation);
}

} // namespace

void *create_allocator(const vk::raii::Instance &instance, const vk::raii::PhysicalDevice &gpu,
                       const vk::raii::Device &device, std::uint32_t api_version,
                       bool buffer_addresses) {
  // VMA's structs are plain C ones with no defaults, so each is zeroed with {}
  // and then has the fields that matter assigned.
  VmaVulkanFunctions functions{};
  functions.vkGetInstanceProcAddr = instance.getDispatcher()->vkGetInstanceProcAddr;
  functions.vkGetDeviceProcAddr = device.getDispatcher()->vkGetDeviceProcAddr;
  VmaAllocatorCreateInfo create{};
  create.physicalDevice = static_cast<VkPhysicalDevice>(*gpu);
  create.device = static_cast<VkDevice>(*device);
  create.pVulkanFunctions = &functions;
  create.instance = static_cast<VkInstance>(*instance);
  create.vulkanApiVersion = api_version;
  // A buffer's address on the GPU may only be asked for if its memory was
  // set aside with that in mind, which the allocator does when told the
  // device has the feature (Device::traces_rays is what needs addresses).
  create.flags = buffer_addresses ? VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT : 0;
  VmaAllocator allocator = nullptr;
  check(vmaCreateAllocator(&create, &allocator), "setting up GPU memory");
  return allocator;
}

void AllocatorDeleter::operator()(void *allocator) const noexcept {
  vmaDestroyAllocator(as_allocator(allocator));
}

MemoryUsage memory_usage(const Device &device) {
  // GPU memory comes in a few "heaps": typically the graphics card's own memory
  // and a share of the system's. VMA keeps a running total for each.
  const VmaAllocator allocator = as_allocator(device.allocator());
  const VkPhysicalDeviceMemoryProperties *properties = nullptr;
  vmaGetMemoryProperties(allocator, &properties);
  std::array<VmaBudget, VK_MAX_MEMORY_HEAPS> heaps{};
  vmaGetHeapBudgets(allocator, heaps.data());

  MemoryUsage usage;
  for (const VmaBudget &heap : heaps | std::views::take(properties->memoryHeapCount)) {
    usage.allocations += heap.statistics.allocationCount;
    usage.bytes_used += heap.statistics.allocationBytes;
    usage.bytes_reserved += heap.statistics.blockBytes;
  }
  return usage;
}

Buffer::Buffer(const Device &device, std::size_t size, vk::BufferUsageFlags usage,
               BufferMemory memory)
    : m_allocator{device.allocator()}, m_size{size} {
  if (size == 0) {
    throw Error{"A buffer cannot be empty."};
  }
  const vk::BufferCreateInfo buffer{
      .size = size,
      .usage = usage,
      // Used by one queue family only. We have just the one.
      .sharingMode = vk::SharingMode::eExclusive,
  };
  // "Auto" lets VMA pick the kind of memory from what the buffer is for and
  // from the flags.
  VmaAllocationCreateInfo allocation{};
  // For a buffer written from here the flags say that the CPU will write to
  // it, front to back, and that it should stay mapped (visible at an address
  // in this program) for as long as it exists. With neither flag the
  // allocator picks the GPU's own memory and leaves it unmapped: m_mapped
  // stays null, which is how write() and bytes() know.
  allocation.flags = memory == BufferMemory::Written
                         ? VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                               VMA_ALLOCATION_CREATE_MAPPED_BIT
                         : 0;
  allocation.usage = VMA_MEMORY_USAGE_AUTO;
  VkBuffer handle = VK_NULL_HANDLE;
  VmaAllocation reserved = nullptr;
  VmaAllocationInfo info{};
  check(vmaCreateBuffer(as_allocator(m_allocator), &static_cast<const VkBufferCreateInfo &>(buffer),
                        &allocation, &handle, &reserved, &info),
        "creating a buffer");
  m_buffer = vk::Buffer{handle};
  m_allocation = reserved;
  m_mapped = static_cast<std::byte *>(info.pMappedData);
}

Buffer::~Buffer() {
  release();
}

Buffer::Buffer(Buffer &&other) noexcept
    : m_allocator{other.m_allocator}, m_allocation{std::exchange(other.m_allocation, nullptr)},
      m_buffer{std::exchange(other.m_buffer, nullptr)},
      m_mapped{std::exchange(other.m_mapped, nullptr)}, m_size{std::exchange(other.m_size, 0)} {}

Buffer &Buffer::operator=(Buffer &&other) noexcept {
  if (this != &other) {
    release();
    m_allocator = other.m_allocator;
    m_allocation = std::exchange(other.m_allocation, nullptr);
    m_buffer = std::exchange(other.m_buffer, nullptr);
    m_mapped = std::exchange(other.m_mapped, nullptr);
    m_size = std::exchange(other.m_size, 0);
  }
  return *this;
}

void Buffer::release() noexcept {
  if (m_allocation != nullptr) {
    vmaDestroyBuffer(as_allocator(m_allocator), static_cast<VkBuffer>(m_buffer),
                     as_allocation(m_allocation));
  }
}

std::span<const std::byte> Buffer::bytes() const {
  if (m_mapped == nullptr) {
    throw Error{"A buffer in the GPU's own memory cannot be read from here."};
  }
  // The counterpart of the flush in write(): some GPUs need telling before the
  // CPU can see what they wrote. On the rest this does nothing.
  check(vmaInvalidateAllocation(as_allocator(m_allocator), as_allocation(m_allocation), 0, m_size),
        "reading from a buffer");
  return {m_mapped, m_size};
}

void Buffer::write(std::span<const std::byte> data, std::size_t offset) {
  if (m_mapped == nullptr) {
    throw Error{"A buffer in the GPU's own memory cannot be written from here."};
  }
  // Written this way round so that a huge offset cannot wrap past zero.
  if (offset > m_size || data.size() > m_size - offset) {
    throw Error{std::format("Writing {} bytes at offset {} does not fit in a buffer of {} bytes.",
                            data.size(), offset, m_size)};
  }
  // memmove and not a plain copy, because data may be part of this buffer's own
  // contents (from bytes()), and only memmove allows the two to overlap. An
  // empty span may have no address at all, which memmove must not be given.
  if (!data.empty()) {
    std::memmove(m_mapped + offset, data.data(), data.size());
  }
  // Some GPUs only see the new contents once told which part changed. On the
  // rest this does nothing.
  check(vmaFlushAllocation(as_allocator(m_allocator), as_allocation(m_allocation), offset,
                           data.size()),
        "writing to a buffer");
}

Image::Image(const Device &device, const ImageOptions &options)
    : m_allocator{device.allocator()}, m_extent{options.extent}, m_format{options.format},
      m_mip_levels{options.mip_levels},
      m_layers{options.cube ? 6 : std::max(options.stack, std::uint32_t{1})},
      m_depth{std::max(options.depth, std::uint32_t{1})} {
  if (options.extent.width == 0 || options.extent.height == 0) {
    throw Error{"An image cannot have a width or height of zero."};
  }
  if (options.mip_levels == 0) {
    throw Error{"An image cannot have zero mip levels."};
  }
  if (options.cube && options.extent.width != options.extent.height) {
    throw Error{std::format("The faces of a cube are square, but {} by {} was asked for.",
                            options.extent.width, options.extent.height)};
  }
  if (options.cube && options.stack != 0) {
    throw Error{"An image is a cube or a stack of pictures, not both."};
  }
  if (options.depth != 0 && (options.cube || options.stack != 0 || options.mip_levels != 1)) {
    throw Error{"A 3D image is not a cube or a stack as well, and has one mip level."};
  }
  // A cube map is, to Vulkan, a stack of six ordinary pictures ("array
  // layers") with a flag that allows them to be looked at as a cube.
  const std::uint32_t layers = m_layers;
  const vk::ImageViewType shape = options.cube         ? vk::ImageViewType::eCube
                                  : options.stack != 0 ? vk::ImageViewType::e2DArray
                                  : options.depth != 0 ? vk::ImageViewType::e3D
                                                       : vk::ImageViewType::e2D;
  const vk::ImageCreateInfo image{
      .flags = options.cube ? vk::ImageCreateFlagBits::eCubeCompatible : vk::ImageCreateFlags{},
      .imageType = options.depth != 0 ? vk::ImageType::e3D : vk::ImageType::e2D,
      .format = options.format,
      .extent = {.width = options.extent.width, .height = options.extent.height, .depth = m_depth},
      .mipLevels = options.mip_levels,
      .arrayLayers = layers,
      .samples = vk::SampleCountFlagBits::e1,
      // Lets the driver arrange the pixels however is fastest for the GPU.
      .tiling = vk::ImageTiling::eOptimal,
      .usage = options.usage,
      .sharingMode = vk::SharingMode::eExclusive,
      .initialLayout = vk::ImageLayout::eUndefined,
  };
  // No flags: the CPU never touches this memory, so VMA puts it on the graphics
  // card.
  VmaAllocationCreateInfo allocation{};
  allocation.usage = VMA_MEMORY_USAGE_AUTO;
  VkImage handle = VK_NULL_HANDLE;
  VmaAllocation memory = nullptr;
  check(vmaCreateImage(as_allocator(m_allocator), &static_cast<const VkImageCreateInfo &>(image),
                       &allocation, &handle, &memory, nullptr),
        "creating an image");
  m_image = vk::Image{handle};
  m_allocation = memory;

  try {
    m_view = vk::raii::ImageView{device.handle(),
                                 vk::ImageViewCreateInfo{
                                     .image = m_image,
                                     .viewType = shape,
                                     .format = options.format,
                                     .subresourceRange = {.aspectMask = options.aspect,
                                                          .levelCount = options.mip_levels,
                                                          .layerCount = layers},
                                 }};
  } catch (...) {
    // The destructor does not run for an object whose constructor threw.
    release();
    rethrow_as_gfx_error("creating an image view");
  }
}

Image::~Image() {
  release();
}

Image::Image(Image &&other) noexcept
    : m_allocator{other.m_allocator}, m_allocation{std::exchange(other.m_allocation, nullptr)},
      m_image{std::exchange(other.m_image, nullptr)}, m_view{std::move(other.m_view)},
      m_extent{other.m_extent}, m_format{other.m_format}, m_mip_levels{other.m_mip_levels},
      m_layers{other.m_layers}, m_depth{other.m_depth} {}

Image &Image::operator=(Image &&other) noexcept {
  if (this != &other) {
    release();
    m_allocator = other.m_allocator;
    m_allocation = std::exchange(other.m_allocation, nullptr);
    m_image = std::exchange(other.m_image, nullptr);
    m_view = std::move(other.m_view);
    m_extent = other.m_extent;
    m_format = other.m_format;
    m_mip_levels = other.m_mip_levels;
    m_layers = other.m_layers;
    m_depth = other.m_depth;
  }
  return *this;
}

void Image::release() noexcept {
  // The view refers to the image, so it goes first.
  m_view.clear();
  if (m_allocation != nullptr) {
    vmaDestroyImage(as_allocator(m_allocator), static_cast<VkImage>(m_image),
                    as_allocation(m_allocation));
    m_allocation = nullptr;
  }
}

} // namespace airship::gfx
