module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

Image history_picture(const Device &device, const HistoryOptions &options) {
  return Image{device,
               ImageOptions{
                   .extent = options.extent,
                   .format = options.format,
                   // Drawn to by the pass, read by the next frame's
                   // pass and by the pass to the window, and copied
                   // out of by tests.
                   .usage = vk::ImageUsageFlagBits::eColorAttachment |
                            vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferSrc,
               }};
}

ScreenSource history_source(const Device &device, vk::DescriptorSetLayout layout,
                            const HistoryOptions &options, const Image &history) {
  const std::array views{options.fresh, history.view(), options.depth, options.moved};
  return ScreenSource{device, layout, views, options.sampler};
}

// Changes a picture's layout (renderer.cpp explains layouts and barriers).
void change_layout(const vk::raii::CommandBuffer &commands, vk::Image image, vk::ImageLayout from,
                   vk::ImageLayout to, vk::PipelineStageFlags2 stage_before,
                   vk::AccessFlags2 access_before, vk::PipelineStageFlags2 stage_after,
                   vk::AccessFlags2 access_after) {
  const vk::ImageMemoryBarrier2 barrier{
      .srcStageMask = stage_before,
      .srcAccessMask = access_before,
      .dstStageMask = stage_after,
      .dstAccessMask = access_after,
      .oldLayout = from,
      .newLayout = to,
      .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
      .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
      .image = image,
      .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                           .levelCount = 1,
                           .layerCount = 1},
  };
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

} // namespace

History::History(const Device &device, const HistoryOptions &options)
    : m_layout{create_screen_source_layout(device, history_pictures)},
      m_pass{device,
             {.code = options.code,
              .target_format = options.format,
              .source_layout = *m_layout,
              .constants_size = sizeof(HistoryConstants)}},
      m_pictures{history_picture(device, options), history_picture(device, options)},
      m_sources{history_source(device, *m_layout, options, m_pictures[0]),
                history_source(device, *m_layout, options, m_pictures[1])},
      m_extent{options.extent} {
  // A picture that a draw's shader may read has to be in the layout for that
  // when the draw is made, whether or not the shader goes on to read it. The
  // first frame's does not, but its history is bound all the same, so both
  // pictures are put in that layout now. What they hold is whatever was in
  // the memory, which is why the first frame must not read it.
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    for (const Image &picture : m_pictures) {
      change_layout(commands, picture.handle(), vk::ImageLayout::eUndefined,
                    vk::ImageLayout::eShaderReadOnlyOptimal, vk::PipelineStageFlagBits2::eNone, {},
                    vk::PipelineStageFlagBits2::eFragmentShader,
                    vk::AccessFlagBits2::eShaderSampledRead);
    }
  });
}

glm::mat4 back_to(const glm::mat4 &before, const glm::mat4 &now) {
  if (before == now) {
    return glm::mat4{1.0F};
  }
  // Worked out in doubles. A projection's numbers range from the near
  // plane's fraction of a metre to the far distance, and turning one back in
  // floats loses enough digits to move a far place by part of a pixel.
  // A `now` that cannot be turned back divides by nothing here, and what
  // comes out is not numbers; the pass asks for numbers before it uses them.
  return glm::mat4{glm::dmat4{before} * glm::inverse(glm::dmat4{now})};
}

void check_mix(float fresh_share, float spread) {
  if (!(fresh_share > 0.0F) || !(fresh_share <= 1.0F)) {
    throw Error{std::format(
        "The new frame's share of the mix must be more than 0 and at most 1; it was {}.",
        fresh_share)};
  }
  if (!(spread >= 0.0F) || !std::isfinite(spread)) {
    throw Error{std::format(
        "How far the history may be from its surroundings must be a number not below 0; it was {}.",
        spread)};
  }
}

std::size_t History::mix(const vk::raii::CommandBuffer &commands, float fresh_share, float spread,
                         const glm::mat4 &back) {
  check_mix(fresh_share, spread);
  const std::size_t history = m_latest;
  const std::size_t target = 1 - m_latest;
  const HistoryConstants constants{
      .back = back,
      .fresh_share = m_remembers ? fresh_share : 1.0F,
      .spread = spread,
  };
  // The picture drawn to was last read, two frames ago as the history or last
  // frame by the pass to the window. What it holds is not wanted: every pixel
  // is drawn. Saying it comes from no layout in particular lets the GPU drop
  // it.
  change_layout(
      commands, m_pictures.at(target).handle(), vk::ImageLayout::eUndefined,
      vk::ImageLayout::eColorAttachmentOptimal, vk::PipelineStageFlagBits2::eFragmentShader,
      vk::AccessFlagBits2::eShaderSampledRead, vk::PipelineStageFlagBits2::eColorAttachmentOutput,
      vk::AccessFlagBits2::eColorAttachmentWrite);
  const vk::RenderingAttachmentInfo attachment{
      .imageView = m_pictures.at(target).view(),
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eDontCare,
      .storeOp = vk::AttachmentStoreOp::eStore,
  };
  commands.beginRendering(vk::RenderingInfo{
      .renderArea = {.extent = m_extent},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &attachment,
  });
  commands.setViewport(0, vk::Viewport{
                              .width = static_cast<float>(m_extent.width),
                              .height = static_cast<float>(m_extent.height),
                              .minDepth = 0.0F,
                              .maxDepth = 1.0F,
                          });
  commands.setScissor(0, vk::Rect2D{.extent = m_extent});
  m_pass.draw(commands, m_sources.at(history), std::as_bytes(std::span{&constants, 1}));
  commands.endRendering();
  change_layout(
      commands, m_pictures.at(target).handle(), vk::ImageLayout::eColorAttachmentOptimal,
      vk::ImageLayout::eShaderReadOnlyOptimal, vk::PipelineStageFlagBits2::eColorAttachmentOutput,
      vk::AccessFlagBits2::eColorAttachmentWrite, vk::PipelineStageFlagBits2::eFragmentShader,
      vk::AccessFlagBits2::eShaderSampledRead);
  m_latest = target;
  m_remembers = true;
  return target;
}

} // namespace airship::gfx
