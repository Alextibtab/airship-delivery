module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

std::vector<std::uint32_t> sides_of(const SeaBedSource &source) {
  if (source.patches.size() > most_sea_bed_patches) {
    throw Error{std::format("A sea is told of at most {} patches of ground, and was given {}.",
                            most_sea_bed_patches, source.patches.size())};
  }
  std::vector<std::uint32_t> sides;
  for (const SeaBedSource::Patch &patch : source.patches) {
    if (patch.side < 2 || !(patch.spacing > 0.0F) ||
        patch.heights.size() != std::size_t{patch.side} * patch.side) {
      throw Error{std::format("A patch of ground under the sea needs two points a side or more, "
                              "points some way apart, and a height for each: {} a side, {} m "
                              "apart and {} heights were given.",
                              patch.side, patch.spacing, patch.heights.size())};
    }
    sides.push_back(patch.side);
  }
  return sides;
}

void change_layout(const vk::raii::CommandBuffer &commands, vk::Image image,
                   const vk::ImageMemoryBarrier2 &change) {
  vk::ImageMemoryBarrier2 barrier = change;
  barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.image = image;
  barrier.subresourceRange = {
      .aspectMask = vk::ImageAspectFlagBits::eColor, .levelCount = 1, .layerCount = 1};
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

ImageOptions picture_of(vk::Extent2D extent) {
  return {.extent = extent,
          .format = vk::Format::eR16Sfloat,
          // Read by the sea's shader, copied into, and copied out of by
          // read_back.
          .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst |
                   vk::ImageUsageFlagBits::eTransferSrc};
}

vk::BufferImageCopy all_of(vk::Extent2D extent) {
  return {
      .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor, .layerCount = 1},
      .imageExtent = {.width = extent.width, .height = extent.height, .depth = 1},
  };
}

} // namespace

SeaBedLayout lay_out_sea_bed(std::span<const std::uint32_t> sides) {
  SeaBedLayout layout{.corners = {}, .extent = {.width = 1, .height = 1}};
  if (sides.empty()) {
    return layout;
  }
  layout.extent.width = sea_bed_across;
  glm::uvec2 next{0, 0};
  std::uint32_t tallest = 0;
  std::uint32_t down = 0;
  for (const std::uint32_t side : sides) {
    if (side > sea_bed_across) {
      throw Error{std::format("A patch of ground under the sea may have {} points a side, and "
                              "one has {}.",
                              sea_bed_across, side)};
    }
    if (next.x + side > sea_bed_across) {
      next = {0, next.y + tallest + 1};
      tallest = 0;
    }
    layout.corners.push_back(next);
    next.x += side + 1;
    tallest = std::max(tallest, side);
    down = std::max(down, next.y + side);
  }
  if (down > sea_bed_most_down) {
    throw Error{std::format("The ground under the sea needs a picture {} pixels down, and it "
                            "may be {}.",
                            down, sea_bed_most_down)};
  }
  layout.extent.height = down;
  return layout;
}

SeaBedPatch sea_bed_patch(const SeaBedSource::Patch &patch, glm::uvec2 corner,
                          vk::Extent2D picture) {
  // From the world to the square's own east and south is the turn undone:
  // glm::rotate about the way up takes the square's east to (cos, -sin) of
  // the world's east and south.
  const float size = patch.spacing * static_cast<float>(patch.side - 1);
  const float cos = std::cos(patch.turned);
  const float sin = std::sin(patch.turned);
  const glm::vec2 east{cos / size, -sin / size};
  const glm::vec2 south{sin / size, cos / size};
  // A point of the grid is the middle of a pixel, so the first is half a
  // pixel in from the patch's corner and the last `side - 1` pixels on.
  const glm::vec2 pixels{static_cast<float>(picture.width), static_cast<float>(picture.height)};
  return {
      .across = {east, 0.5F - glm::dot(east, patch.at), 0.0F},
      .down = {south, 0.5F - glm::dot(south, patch.at), 0.0F},
      .in_picture = {(glm::vec2{corner} + 0.5F) / pixels,
                     glm::vec2{static_cast<float>(patch.side - 1)} / pixels},
  };
}

std::optional<glm::vec2> in_sea_bed(const SeaBedPatch &patch, glm::vec2 place) {
  const glm::vec2 on_patch{glm::dot(glm::vec2{patch.across}, place) + patch.across.z,
                           glm::dot(glm::vec2{patch.down}, place) + patch.down.z};
  if (on_patch.x < 0.0F || on_patch.y < 0.0F || on_patch.x > 1.0F || on_patch.y > 1.0F) {
    return std::nullopt;
  }
  return glm::vec2{patch.in_picture} + on_patch * glm::vec2{patch.in_picture.z, patch.in_picture.w};
}

SeaBed::SeaBed(const Device &device, const SeaBedSource &source)
    : m_device{&device}, m_picture{device, picture_of(lay_out_sea_bed(sides_of(source)).extent)} {
  const SeaBedLayout layout = lay_out_sea_bed(sides_of(source));
  const vk::Extent2D extent = layout.extent;
  // Everywhere starts as no ground, and each patch is copied over its
  // square.
  std::vector<std::uint16_t> pixels(std::size_t{extent.width} * extent.height,
                                    half_float(no_sea_bed));
  for (std::size_t number = 0; number < source.patches.size(); ++number) {
    const SeaBedSource::Patch &patch = source.patches[number];
    const glm::uvec2 corner = layout.corners[number];
    for (std::uint32_t row = 0; row < patch.side; ++row) {
      for (std::uint32_t column = 0; column < patch.side; ++column) {
        const float height = patch.heights[std::size_t{row} * patch.side + column];
        pixels[std::size_t{corner.y + row} * extent.width + corner.x + column] = half_float(
            std::isfinite(height) ? std::clamp(height, no_sea_bed, -no_sea_bed) : no_sea_bed);
      }
    }
    m_patches.push_back(sea_bed_patch(patch, corner, extent));
  }
  try {
    m_sampler =
        vk::raii::Sampler{device.handle(), vk::SamplerCreateInfo{
                                               .magFilter = vk::Filter::eLinear,
                                               .minFilter = vk::Filter::eLinear,
                                               .mipmapMode = vk::SamplerMipmapMode::eNearest,
                                               .addressModeU = vk::SamplerAddressMode::eClampToEdge,
                                               .addressModeV = vk::SamplerAddressMode::eClampToEdge,
                                               .addressModeW = vk::SamplerAddressMode::eClampToEdge,
                                           }};
    // The heights reach the picture by way of a buffer the CPU can write,
    // as a texture's pixels do (Texture's constructor).
    const std::span<const std::byte> bytes = std::as_bytes(std::span{pixels});
    Buffer staging{device, bytes.size(), vk::BufferUsageFlagBits::eTransferSrc};
    staging.write(bytes);
    const vk::Image image = m_picture.handle();
    run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
      change_layout(commands, image,
                    {.dstStageMask = vk::PipelineStageFlagBits2::eCopy,
                     .dstAccessMask = vk::AccessFlagBits2::eTransferWrite,
                     .oldLayout = vk::ImageLayout::eUndefined,
                     .newLayout = vk::ImageLayout::eTransferDstOptimal});
      commands.copyBufferToImage(staging.handle(), image, vk::ImageLayout::eTransferDstOptimal,
                                 all_of(extent));
      change_layout(commands, image,
                    {.srcStageMask = vk::PipelineStageFlagBits2::eCopy,
                     .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
                     .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                     .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                     .oldLayout = vk::ImageLayout::eTransferDstOptimal,
                     .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
    });
  } catch (...) {
    rethrow_as_gfx_error("putting the ground under the sea on the GPU");
  }
}

std::vector<float> SeaBed::read_back() const {
  const vk::Extent2D extent = m_picture.extent();
  const std::size_t count = std::size_t{extent.width} * extent.height;
  Buffer buffer{*m_device, count * sizeof(std::uint16_t), vk::BufferUsageFlagBits::eTransferDst};
  const vk::Image image = m_picture.handle();
  run_commands(*m_device, [&](const vk::raii::CommandBuffer &commands) {
    change_layout(commands, image,
                  {.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                   .srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                   .dstStageMask = vk::PipelineStageFlagBits2::eCopy,
                   .dstAccessMask = vk::AccessFlagBits2::eTransferRead,
                   .oldLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
                   .newLayout = vk::ImageLayout::eTransferSrcOptimal});
    commands.copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, buffer.handle(),
                               all_of(extent));
    change_layout(commands, image,
                  {.srcStageMask = vk::PipelineStageFlagBits2::eCopy,
                   .srcAccessMask = vk::AccessFlagBits2::eTransferRead,
                   .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                   .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                   .oldLayout = vk::ImageLayout::eTransferSrcOptimal,
                   .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
  });
  std::vector<std::uint16_t> halves(count);
  std::memcpy(halves.data(), buffer.bytes().data(), count * sizeof(std::uint16_t));
  std::vector<float> heights(count);
  std::ranges::transform(halves, heights.begin(), from_half_float);
  return heights;
}

} // namespace airship::gfx
