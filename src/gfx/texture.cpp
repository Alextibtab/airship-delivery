module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

constexpr std::size_t bytes_per_pixel = 4;

// A change of layout for some of an image's mip levels, and the use of the
// image before and after it. docs/notes/vulkan.md ("Textures") has the order
// these happen in.
struct Transition {
  vk::ImageLayout from;
  vk::ImageLayout to;
  vk::PipelineStageFlags2 stage_before;
  vk::AccessFlags2 access_before;
  vk::PipelineStageFlags2 stage_after;
  vk::AccessFlags2 access_after;
  std::uint32_t first_level = 0;
  std::uint32_t level_count = 1;
};

void transition(const vk::raii::CommandBuffer &commands, vk::Image image,
                const Transition &change) {
  const vk::ImageMemoryBarrier2 barrier{
      .srcStageMask = change.stage_before,
      .srcAccessMask = change.access_before,
      .dstStageMask = change.stage_after,
      .dstAccessMask = change.access_after,
      .oldLayout = change.from,
      .newLayout = change.to,
      .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
      .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
      .image = image,
      .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                           .baseMipLevel = change.first_level,
                           .levelCount = change.level_count,
                           .layerCount = 1},
  };
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

// The steps below all happen in the "transfer" stage: copying, not drawing.
constexpr auto transfer = vk::PipelineStageFlagBits2::eAllTransfer;

Transition written_to_read(std::uint32_t level) {
  return {
      .from = vk::ImageLayout::eTransferDstOptimal,
      .to = vk::ImageLayout::eTransferSrcOptimal,
      .stage_before = transfer,
      .access_before = vk::AccessFlagBits2::eTransferWrite,
      .stage_after = transfer,
      .access_after = vk::AccessFlagBits2::eTransferRead,
      .first_level = level,
  };
}

vk::ImageSubresourceLayers level_of(std::uint32_t level) {
  return {.aspectMask = vk::ImageAspectFlagBits::eColor, .mipLevel = level, .layerCount = 1};
}

// The far corner of a mip level, which with the origin marks out all of it.
std::array<vk::Offset3D, 2> whole(vk::Extent2D extent) {
  return {vk::Offset3D{}, vk::Offset3D{.x = static_cast<std::int32_t>(extent.width),
                                       .y = static_cast<std::int32_t>(extent.height),
                                       .z = 1}};
}

std::size_t byte_count(vk::Extent2D extent) {
  return static_cast<std::size_t>(extent.width) * extent.height * bytes_per_pixel;
}

// What to ask for when creating a texture's image. The pixels are checked
// against the size here, before the image exists, so that a wrong size is
// refused without first asking the GPU for memory.
ImageOptions image_options(std::span<const std::byte> pixels, const TextureOptions &options) {
  // Counted in pixels and not in bytes: width times height always fits in 64
  // bits, and four times that might not. A size too absurd to count in bytes
  // would otherwise come out as a small number, which a short span could match.
  const std::uint64_t pixel_count =
      static_cast<std::uint64_t>(options.extent.width) * options.extent.height;
  if (pixels.size() % bytes_per_pixel != 0 || pixels.size() / bytes_per_pixel != pixel_count) {
    throw Error{std::format("A texture of {} by {} has {} pixels of {} bytes each, but {} bytes "
                            "of pixels were given.",
                            options.extent.width, options.extent.height, pixel_count,
                            bytes_per_pixel, pixels.size())};
  }
  return {
      .extent = options.extent,
      .format = options.colour_space == ColourSpace::Srgb ? vk::Format::eR8G8B8A8Srgb
                                                          : vk::Format::eR8G8B8A8Unorm,
      // Read by shaders, copied into, and copied out of: the smaller copies
      // are made from the larger ones.
      .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst |
               vk::ImageUsageFlagBits::eTransferSrc,
      .mip_levels = options.mipmaps ? full_mip_levels(options.extent) : 1,
  };
}

} // namespace

std::uint32_t full_mip_levels(vk::Extent2D extent) {
  // The number of times the longer side can be halved before reaching one
  // pixel, plus one for the picture itself. bit_width(n) is how many binary
  // digits n has, which is exactly that.
  return static_cast<std::uint32_t>(std::bit_width(std::max({extent.width, extent.height, 1U})));
}

Texture::Texture(const Device &device, std::span<const std::byte> pixels,
                 const TextureOptions &options)
    : m_device{&device}, m_image{device, image_options(pixels, options)} {
  // The image's memory is on the graphics card, where the CPU cannot write. So
  // the pixels go into a buffer the CPU can write (a "staging" buffer), and the
  // GPU is told to copy from that into the image.
  Buffer staging{device, pixels.size(), vk::BufferUsageFlagBits::eTransferSrc};
  staging.write(pixels);

  const vk::Image image = m_image.handle();
  const std::uint32_t levels = m_image.mip_levels();
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    // A new image has no layout. Every level is about to be copied into.
    transition(commands, image,
               {
                   .from = vk::ImageLayout::eUndefined,
                   .to = vk::ImageLayout::eTransferDstOptimal,
                   .stage_before = vk::PipelineStageFlagBits2::eNone,
                   .access_before = vk::AccessFlagBits2::eNone,
                   .stage_after = transfer,
                   .access_after = vk::AccessFlagBits2::eTransferWrite,
                   .level_count = levels,
               });
    commands.copyBufferToImage(staging.handle(), image, vk::ImageLayout::eTransferDstOptimal,
                               vk::BufferImageCopy{
                                   .imageSubresource = level_of(0),
                                   .imageExtent = {.width = options.extent.width,
                                                   .height = options.extent.height,
                                                   .depth = 1},
                               });

    // Each smaller copy is made from the one above it by a "blit": a copy that
    // may change size, here averaging four pixels into one. For an sRGB format
    // the GPU averages the brightness, not the stored numbers, which is the
    // correct way round. Every Vulkan GPU can blit both formats used here.
    for (std::uint32_t level = 1; level < levels; ++level) {
      transition(commands, image, written_to_read(level - 1));
      commands.blitImage(image, vk::ImageLayout::eTransferSrcOptimal, image,
                         vk::ImageLayout::eTransferDstOptimal,
                         vk::ImageBlit{
                             .srcSubresource = level_of(level - 1),
                             .srcOffsets = whole(extent(level - 1)),
                             .dstSubresource = level_of(level),
                             .dstOffsets = whole(extent(level)),
                         },
                         vk::Filter::eLinear);
    }

    // The last level was only written to. Bring it into line with the others,
    // then put the whole image into the layout shaders read from.
    transition(commands, image, written_to_read(levels - 1));
    transition(commands, image,
               {
                   .from = vk::ImageLayout::eTransferSrcOptimal,
                   .to = vk::ImageLayout::eShaderReadOnlyOptimal,
                   .stage_before = transfer,
                   .access_before = vk::AccessFlagBits2::eTransferRead,
                   .stage_after = vk::PipelineStageFlagBits2::eFragmentShader,
                   .access_after = vk::AccessFlagBits2::eShaderSampledRead,
                   .level_count = levels,
               });
  });
}

vk::Extent2D Texture::extent(std::uint32_t level) const {
  if (level >= mip_levels()) {
    throw Error{
        std::format("Mip level {} was asked for, but the texture has {}.", level, mip_levels())};
  }
  // Halved once per level, and never less than one pixel.
  const vk::Extent2D full = m_image.extent();
  return {.width = std::max(full.width >> level, 1U), .height = std::max(full.height >> level, 1U)};
}

std::vector<std::byte> Texture::read_back(std::uint32_t level) const {
  const vk::Extent2D size = extent(level);
  Buffer buffer{*m_device, byte_count(size), vk::BufferUsageFlagBits::eTransferDst};

  const vk::Image image = m_image.handle();
  run_commands(*m_device, [&](const vk::raii::CommandBuffer &commands) {
    transition(commands, image,
               {
                   .from = vk::ImageLayout::eShaderReadOnlyOptimal,
                   .to = vk::ImageLayout::eTransferSrcOptimal,
                   .stage_before = vk::PipelineStageFlagBits2::eFragmentShader,
                   .access_before = vk::AccessFlagBits2::eShaderSampledRead,
                   .stage_after = transfer,
                   .access_after = vk::AccessFlagBits2::eTransferRead,
                   .first_level = level,
               });
    commands.copyImageToBuffer(
        image, vk::ImageLayout::eTransferSrcOptimal, buffer.handle(),
        vk::BufferImageCopy{
            .imageSubresource = level_of(level),
            .imageExtent = {.width = size.width, .height = size.height, .depth = 1},
        });
    transition(commands, image,
               {
                   .from = vk::ImageLayout::eTransferSrcOptimal,
                   .to = vk::ImageLayout::eShaderReadOnlyOptimal,
                   .stage_before = transfer,
                   .access_before = vk::AccessFlagBits2::eTransferRead,
                   .stage_after = vk::PipelineStageFlagBits2::eFragmentShader,
                   .access_after = vk::AccessFlagBits2::eShaderSampledRead,
                   .first_level = level,
               });
  });

  const std::span<const std::byte> bytes = buffer.bytes();
  return {bytes.begin(), bytes.end()};
}

} // namespace airship::gfx
