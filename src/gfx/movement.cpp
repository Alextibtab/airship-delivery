module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

const Image &checked(const Image *depths) {
  if (depths == nullptr) {
    throw Error{"The picture of how far things moved needs the scene's depths."};
  }
  if (depths->format() != depth_format) {
    throw Error{"The picture of how far things moved was given depths that are not depths."};
  }
  return *depths;
}

// Changes an image's layout, or with the same layout twice only waits for
// one use of it to finish before the next (renderer.cpp explains layouts and
// barriers).
void change(const vk::raii::CommandBuffer &commands, const Image &image,
            vk::ImageAspectFlags aspect, const vk::ImageMemoryBarrier2 &ends) {
  vk::ImageMemoryBarrier2 barrier = ends;
  barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.image = image.handle();
  barrier.subresourceRange = {.aspectMask = aspect, .levelCount = 1, .layerCount = 1};
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

} // namespace

Movement::Movement(const Device &device, const MovementOptions &options)
    : m_pipeline{device,
                 {.code = options.code,
                  .reads = Corners::PlacesOnly,
                  .movement = true,
                  .target_format = movement_format,
                  .frame_layout = options.frame_layout,
                  .material_layout = options.material_layout}},
      m_depths{&checked(options.depths)},
      m_picture{device,
                {.extent = m_depths->extent(),
                 .format = movement_format,
                 // Drawn to here, and read by the pass that mixes frames. It
                 // can be copied out as well, which is how the tests see what
                 // was drawn.
                 .usage = vk::ImageUsageFlagBits::eColorAttachment |
                          vk::ImageUsageFlagBits::eSampled |
                          vk::ImageUsageFlagBits::eTransferSrc}} {
  // In the layout a shader reads from the start, so a frame that does not
  // draw the picture can still be handed it.
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    change(commands, m_picture, vk::ImageAspectFlagBits::eColor,
           {.srcStageMask = vk::PipelineStageFlagBits2::eNone,
            .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
            .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
            .oldLayout = vk::ImageLayout::eUndefined,
            .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
  });
}

void Movement::draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &values,
                    const Scene &scene) const {
  // The last frame's picture may be thrown away ("undefined" as the old
  // layout). It was last read in a fragment shader, and this waits for that.
  change(commands, m_picture, vk::ImageAspectFlagBits::eColor,
         {.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
          .srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
          .dstStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
          .dstAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
          .oldLayout = vk::ImageLayout::eUndefined,
          .newLayout = vk::ImageLayout::eColorAttachmentOptimal});
  // The depths stay in the layout the scene's pass drew them in. This only
  // waits for that pass to have finished writing them before this one's
  // depth tests read them: two passes are not kept in order by being
  // recorded in order.
  const auto depth_tests = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                           vk::PipelineStageFlagBits2::eLateFragmentTests;
  change(commands, *m_depths, vk::ImageAspectFlagBits::eDepth,
         {.srcStageMask = depth_tests,
          .srcAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
          .dstStageMask = depth_tests,
          .dstAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentRead,
          .oldLayout = vk::ImageLayout::eDepthAttachmentOptimal,
          .newLayout = vk::ImageLayout::eDepthAttachmentOptimal});

  const vk::Extent2D extent = m_picture.extent();
  // The picture starts at nothing: no thing that moved is there.
  const vk::RenderingAttachmentInfo picture_attachment{
      .imageView = m_picture.view(),
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eClear,
      .storeOp = vk::AttachmentStoreOp::eStore,
      .clearValue = vk::ClearValue{vk::ClearColorValue{std::array{0.0F, 0.0F, 0.0F, 0.0F}}},
  };
  // The depths are loaded, where every other pass clears its own, and kept
  // for whoever reads them next.
  const vk::RenderingAttachmentInfo depth_attachment{
      .imageView = m_depths->view(),
      .imageLayout = vk::ImageLayout::eDepthAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eLoad,
      .storeOp = vk::AttachmentStoreOp::eStore,
  };
  commands.beginRendering(vk::RenderingInfo{
      .renderArea = {.extent = extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &picture_attachment,
      .pDepthAttachment = &depth_attachment,
  });
  commands.setViewport(0, vk::Viewport{
                              .width = static_cast<float>(extent.width),
                              .height = static_cast<float>(extent.height),
                              .minDepth = 0.0F,
                              .maxDepth = 1.0F,
                          });
  commands.setScissor(0, vk::Rect2D{.extent = extent});
  m_pipeline.bind(commands);
  values.bind(commands, m_pipeline.layout());
  scene.draw_moved(commands, m_pipeline);
  commands.endRendering();

  change(commands, m_picture, vk::ImageAspectFlagBits::eColor,
         {.srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
          .srcAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
          .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
          .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
          .oldLayout = vk::ImageLayout::eColorAttachmentOptimal,
          .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
}

} // namespace airship::gfx
