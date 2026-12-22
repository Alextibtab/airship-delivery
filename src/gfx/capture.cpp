module airship.gfx;

import std;
import vulkan;
import airship.core;

namespace airship::gfx {

namespace {

// Whether the format keeps blue in a pixel's first byte and red in its third.
bool blue_first(vk::Format format) {
  return format == vk::Format::eB8G8R8A8Srgb || format == vk::Format::eB8G8R8A8Unorm;
}

vk::Extent2D checked(vk::Extent2D extent, vk::Format format) {
  if (!can_capture(format)) {
    throw Error{std::format("A frame in the format {} cannot be kept as a picture.",
                            vk::to_string(format))};
  }
  if (extent.width == 0 || extent.height == 0) {
    throw Error{"A frame with no area cannot be kept as a picture."};
  }
  return extent;
}

// The image is one plain picture: its colour, one level, one layer.
constexpr vk::ImageSubresourceRange whole{
    .aspectMask = vk::ImageAspectFlagBits::eColor,
    .levelCount = 1,
    .layerCount = 1,
};

} // namespace

bool can_capture(vk::Format format) {
  return blue_first(format) || format == vk::Format::eR8G8B8A8Srgb ||
         format == vk::Format::eR8G8B8A8Unorm;
}

Capture::Capture(const Device &device, vk::Extent2D extent, vk::Format format)
    : m_image{device, ImageOptions{.extent = checked(extent, format),
                                   .format = format,
                                   // Drawn to, copied from, and read by a shader.
                                   .usage = vk::ImageUsageFlagBits::eColorAttachment |
                                            vk::ImageUsageFlagBits::eTransferSrc |
                                            vk::ImageUsageFlagBits::eSampled}},
      m_copy{device, std::size_t{4} * extent.width * extent.height,
             vk::BufferUsageFlagBits::eTransferDst} {}

void Capture::record(const vk::raii::CommandBuffer &commands, std::array<float, 4> clear,
                     const std::function<void()> &draw) {
  const vk::Extent2D extent = m_image.extent();
  // Each change of layout is a barrier: it also makes the next use wait for
  // the last (renderer.cpp, change_layout, says more). The image may still be
  // being read by a frame that shows the last picture, so the first waits for
  // that. What it held is not wanted: "from undefined" lets the GPU drop it.
  const auto change = [&](vk::ImageLayout from, vk::ImageLayout to,
                          vk::PipelineStageFlags2 stage_before, vk::AccessFlags2 access_before,
                          vk::PipelineStageFlags2 stage_after, vk::AccessFlags2 access_after) {
    const vk::ImageMemoryBarrier2 barrier{
        .srcStageMask = stage_before,
        .srcAccessMask = access_before,
        .dstStageMask = stage_after,
        .dstAccessMask = access_after,
        .oldLayout = from,
        .newLayout = to,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = m_image.handle(),
        .subresourceRange = whole,
    };
    commands.pipelineBarrier2(
        vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
  };
  change(vk::ImageLayout::eUndefined, vk::ImageLayout::eColorAttachmentOptimal,
         vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eShaderSampledRead,
         vk::PipelineStageFlagBits2::eColorAttachmentOutput,
         vk::AccessFlagBits2::eColorAttachmentWrite);

  const vk::RenderingAttachmentInfo attachment{
      .imageView = m_image.view(),
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eClear,
      .storeOp = vk::AttachmentStoreOp::eStore,
      .clearValue = vk::ClearColorValue{clear},
  };
  commands.beginRendering(vk::RenderingInfo{
      .renderArea = {.extent = extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &attachment,
  });
  commands.setViewport(0, vk::Viewport{
                              .width = static_cast<float>(extent.width),
                              .height = static_cast<float>(extent.height),
                              .minDepth = 0.0F,
                              .maxDepth = 1.0F,
                          });
  commands.setScissor(0, vk::Rect2D{.extent = extent});
  if (draw) {
    draw();
  }
  commands.endRendering();

  change(vk::ImageLayout::eColorAttachmentOptimal, vk::ImageLayout::eTransferSrcOptimal,
         vk::PipelineStageFlagBits2::eColorAttachmentOutput,
         vk::AccessFlagBits2::eColorAttachmentWrite, vk::PipelineStageFlagBits2::eCopy,
         vk::AccessFlagBits2::eTransferRead);
  commands.copyImageToBuffer(
      m_image.handle(), vk::ImageLayout::eTransferSrcOptimal, m_copy.handle(),
      vk::BufferImageCopy{
          .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor, .layerCount = 1},
          .imageExtent = {.width = extent.width, .height = extent.height, .depth = 1},
      });
  change(vk::ImageLayout::eTransferSrcOptimal, vk::ImageLayout::eShaderReadOnlyOptimal,
         vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferRead,
         vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eShaderSampledRead);
  // What the GPU wrote to the buffer is handed to the CPU (run_commands says
  // why this cannot be left out).
  const vk::BufferMemoryBarrier2 to_cpu{
      .srcStageMask = vk::PipelineStageFlagBits2::eCopy,
      .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
      .dstStageMask = vk::PipelineStageFlagBits2::eHost,
      .dstAccessMask = vk::AccessFlagBits2::eHostRead,
      .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
      .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
      .buffer = m_copy.handle(),
      .size = vk::WholeSize,
  };
  commands.pipelineBarrier2(
      vk::DependencyInfo{.bufferMemoryBarrierCount = 1, .pBufferMemoryBarriers = &to_cpu});
  m_recorded = true;
}

Pixels Capture::pixels() const {
  if (!m_recorded) {
    throw Error{"No frame has been kept as a picture yet."};
  }
  const vk::Extent2D extent = m_image.extent();
  const std::span<const std::byte> bytes = m_copy.bytes();
  Pixels pixels{
      .size = {.width = static_cast<int>(extent.width), .height = static_cast<int>(extent.height)},
      .rgba = {}};
  // Copied out in one piece first, and put in order after. The buffer's
  // memory is the kind that is quick to write and very slow to read a byte
  // at a time (Buffer::bytes says so); one copy of the whole of it is the
  // quick way through.
  pixels.rgba.resize(bytes.size());
  std::memcpy(pixels.rgba.data(), bytes.data(), bytes.size());
  const bool swap = blue_first(m_image.format());
  for (std::size_t i = 0; i + 3 < pixels.rgba.size(); i += 4) {
    if (swap) {
      std::swap(pixels.rgba[i], pixels.rgba[i + 2]);
    }
    // A picture of a frame is never see-through, whatever was drawn.
    pixels.rgba[i + 3] = 255;
  }
  return pixels;
}

} // namespace airship::gfx
