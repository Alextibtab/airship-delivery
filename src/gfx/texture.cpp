module airship.gfx;

import std;
import glm;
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
  // 6 for a cube map, whose faces are layers.
  std::uint32_t layer_count = 1;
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
                           .layerCount = change.layer_count},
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

constexpr std::uint32_t cube_faces = 6;
// Red, green, blue and alpha, two bytes each.
constexpr std::size_t half_floats_per_pixel = 4;

ImageOptions cube_options(std::span<const CubeImage> levels) {
  if (levels.empty()) {
    throw Error{"A cube texture needs at least one level."};
  }
  for (std::size_t level = 0; level < levels.size(); ++level) {
    const std::uint32_t size = level < 32 ? levels[0].size >> level : 0;
    if (size == 0 || levels[level].size != size ||
        levels[level].pixels.size() != static_cast<std::size_t>(cube_faces) * size * size) {
      throw Error{std::format("Level {} of a cube texture {} pixels a side should be {} a side "
                              "with {} pixels, but is {} a side with {}.",
                              level, levels[0].size, size,
                              static_cast<std::size_t>(cube_faces) * size * size,
                              levels[level].size, levels[level].pixels.size())};
    }
  }
  return {
      .extent = {.width = levels[0].size, .height = levels[0].size},
      .format = vk::Format::eR16G16B16A16Sfloat,
      .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst |
               vk::ImageUsageFlagBits::eTransferSrc,
      .mip_levels = static_cast<std::uint32_t>(levels.size()),
      .cube = true,
  };
}

ImageOptions empty_cube_options(std::uint32_t size, std::uint32_t levels) {
  // As blurred_by_roughness asks: a size has as many levels as it has binary
  // digits.
  if (size == 0 || levels == 0 || std::cmp_greater(levels, std::bit_width(size))) {
    throw Error{std::format("A cube {} pixels a side cannot be given {} levels.", size, levels)};
  }
  return {
      .extent = {.width = size, .height = size},
      .format = vk::Format::eR16G16B16A16Sfloat,
      // Drawn to, shown to shaders, and copied out of by tests.
      .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled |
               vk::ImageUsageFlagBits::eTransferSrc,
      .mip_levels = levels,
      .cube = true,
  };
}

vk::ImageSubresourceLayers cube_level(std::uint32_t level) {
  return {
      .aspectMask = vk::ImageAspectFlagBits::eColor, .mipLevel = level, .layerCount = cube_faces};
}

} // namespace

std::uint16_t half_float(float value) {
  // A float is a sign, an exponent (which power of two) and digits. So is a
  // half, with fewer bits for each, and this moves them across, rounding the
  // digits that do not fit to the nearest, and to the even one on a tie.
  const auto bits = std::bit_cast<std::uint32_t>(value);
  const auto sign = static_cast<std::uint16_t>((bits >> 16U) & 0x8000U);
  const std::uint32_t size = bits & 0x7FFFFFFFU;
  if (size > 0x7F800000U) {
    return sign | 0x7E00U; // Not a number stays not a number.
  }
  if (size >= 0x477FF000U) {
    return sign | 0x7BFFU; // 65520 and up, infinity included: the largest half.
  }
  if (size <= 0x33000000U) {
    return sign; // Nearer nothing than the smallest half.
  }
  std::uint32_t half = 0;
  std::uint32_t left_over = 0;
  std::uint32_t tie = 0;
  if (size < 0x38800000U) {
    // Smaller than a half's smallest ordinary number: kept with fewer digits
    // ("subnormal"), by shifting them down.
    const std::uint32_t digits = (size & 0x007FFFFFU) | 0x00800000U;
    const std::uint32_t shift = 126U - (size >> 23U);
    half = digits >> shift;
    left_over = digits & ((1U << shift) - 1U);
    tie = 1U << (shift - 1U);
  } else {
    // The exponent is moved to a half's scale and the top ten digits kept.
    half = (size - 0x38000000U) >> 13U;
    left_over = size & 0x1FFFU;
    tie = 0x1000U;
  }
  if (left_over > tie || (left_over == tie && (half & 1U) != 0)) {
    ++half; // If the digits overflow, this carries into the exponent, rightly.
  }
  return sign | static_cast<std::uint16_t>(half);
}

float from_half_float(std::uint16_t half) {
  const std::uint32_t sign = (half & 0x8000U) << 16U;
  const std::uint32_t exponent = (std::uint32_t{half} >> 10U) & 0x1FU;
  const std::uint32_t digits = half & 0x3FFU;
  if (exponent == 0) {
    // Nothing, or a subnormal: a whole number of steps of 2 to the power -24.
    const float size = std::ldexp(static_cast<float>(digits), -24);
    return sign != 0 ? -size : size;
  }
  if (exponent == 31) {
    return std::bit_cast<float>(sign | 0x7F800000U | (digits << 13U)); // Infinity, or not a number.
  }
  return std::bit_cast<float>(sign | ((exponent + 112U) << 23U) | (digits << 13U));
}

CubeTexture::CubeTexture(const Device &device, std::span<const CubeImage> levels)
    : m_device{&device}, m_image{device, cube_options(levels)} {
  // Every level's pixels in one buffer, one after another, and within a level
  // face after face: the order a copy of six layers at once reads them in.
  std::vector<std::uint16_t> halves;
  std::vector<vk::BufferImageCopy> copies;
  for (std::uint32_t level = 0; level < levels.size(); ++level) {
    copies.push_back({
        .bufferOffset = halves.size() * sizeof(std::uint16_t),
        .imageSubresource = cube_level(level),
        .imageExtent = {.width = levels[level].size, .height = levels[level].size, .depth = 1},
    });
    for (const glm::vec3 pixel : levels[level].pixels) {
      halves.insert(halves.end(), {half_float(pixel.x), half_float(pixel.y), half_float(pixel.z),
                                   half_float(1.0F)});
    }
  }
  const std::span<const std::byte> bytes = std::as_bytes(std::span{halves});
  Buffer staging{device, bytes.size(), vk::BufferUsageFlagBits::eTransferSrc};
  staging.write(bytes);

  const vk::Image image = m_image.handle();
  const auto level_count = static_cast<std::uint32_t>(levels.size());
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    transition(commands, image,
               {
                   .from = vk::ImageLayout::eUndefined,
                   .to = vk::ImageLayout::eTransferDstOptimal,
                   .stage_before = vk::PipelineStageFlagBits2::eNone,
                   .access_before = vk::AccessFlagBits2::eNone,
                   .stage_after = transfer,
                   .access_after = vk::AccessFlagBits2::eTransferWrite,
                   .level_count = level_count,
                   .layer_count = cube_faces,
               });
    commands.copyBufferToImage(staging.handle(), image, vk::ImageLayout::eTransferDstOptimal,
                               copies);
    transition(commands, image,
               {
                   .from = vk::ImageLayout::eTransferDstOptimal,
                   .to = vk::ImageLayout::eShaderReadOnlyOptimal,
                   .stage_before = transfer,
                   .access_before = vk::AccessFlagBits2::eTransferWrite,
                   .stage_after = vk::PipelineStageFlagBits2::eFragmentShader,
                   .access_after = vk::AccessFlagBits2::eShaderSampledRead,
                   .level_count = level_count,
                   .layer_count = cube_faces,
               });
  });
}

CubeTexture::CubeTexture(const Device &device, std::uint32_t size, std::uint32_t levels)
    : m_device{&device}, m_image{device, empty_cube_options(size, levels)} {}

CubeImage CubeTexture::read_back(std::uint32_t level) const {
  if (level >= mip_levels()) {
    throw Error{std::format("Mip level {} was asked for, but the cube texture has {}.", level,
                            mip_levels())};
  }
  const std::uint32_t side = size() >> level;
  const std::size_t pixel_count = static_cast<std::size_t>(cube_faces) * side * side;
  Buffer buffer{*m_device, pixel_count * half_floats_per_pixel * sizeof(std::uint16_t),
                vk::BufferUsageFlagBits::eTransferDst};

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
                   .layer_count = cube_faces,
               });
    commands.copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, buffer.handle(),
                               vk::BufferImageCopy{
                                   .imageSubresource = cube_level(level),
                                   .imageExtent = {.width = side, .height = side, .depth = 1},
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
                   .layer_count = cube_faces,
               });
  });

  CubeImage result{.size = side, .pixels = {}};
  result.pixels.reserve(pixel_count);
  const std::span<const std::byte> bytes = buffer.bytes();
  for (std::size_t pixel = 0; pixel < pixel_count; ++pixel) {
    std::array<std::uint16_t, half_floats_per_pixel> halves{};
    std::memcpy(halves.data(), &bytes[pixel * sizeof(halves)], sizeof(halves));
    result.pixels.emplace_back(from_half_float(halves[0]), from_half_float(halves[1]),
                               from_half_float(halves[2]));
  }
  return result;
}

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

std::vector<vk::raii::ImageView> cube_face_views(const Device &device, const CubeTexture &cube) {
  try {
    std::vector<vk::raii::ImageView> views;
    views.reserve(std::size_t{cube.mip_levels()} * cube_faces);
    for (std::uint32_t level = 0; level < cube.mip_levels(); ++level) {
      for (std::uint32_t face = 0; face < cube_faces; ++face) {
        views.emplace_back(device.handle(),
                           vk::ImageViewCreateInfo{
                               .image = cube.handle(),
                               .viewType = vk::ImageViewType::e2D,
                               .format = cube.format(),
                               .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                                                    .baseMipLevel = level,
                                                    .levelCount = 1,
                                                    .baseArrayLayer = face,
                                                    .layerCount = 1},
                           });
      }
    }
    return views;
  } catch (...) {
    rethrow_as_gfx_error("creating a view of one face of a cube map");
  }
}

} // namespace airship::gfx
