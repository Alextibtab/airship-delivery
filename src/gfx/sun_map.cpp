module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

std::uint32_t checked(std::uint32_t pixels) {
  if (pixels < least_map_pixels) {
    throw Error{std::format("A shadow map needs at least {} pixels a side; it was given {}.",
                            least_map_pixels, pixels)};
  }
  return pixels;
}

// The rules the sun's map is read by.
vk::raii::Sampler comparing_sampler(const Device &device) {
  try {
    return vk::raii::Sampler{device.handle(),
                             vk::SamplerCreateInfo{
                                 // "Linear" on a sampler that compares does not blend the depths
                                 // it reads. It compares each of the four nearest with the depth
                                 // it was handed and blends the four answers, which is the start
                                 // of a soft edge for nothing. (Vulkan allows a GPU to give the
                                 // nearest pixel's answer alone. Desktop GPUs blend.)
                                 .magFilter = vk::Filter::eLinear,
                                 .minFilter = vk::Filter::eLinear,
                                 .mipmapMode = vk::SamplerMipmapMode::eNearest,
                                 // Off the edge of the map it reads the border, which is depth
                                 // 0: the furthest from the sun, so in no shadow.
                                 .addressModeU = vk::SamplerAddressMode::eClampToBorder,
                                 .addressModeV = vk::SamplerAddressMode::eClampToBorder,
                                 .addressModeW = vk::SamplerAddressMode::eClampToBorder,
                                 // "Is the depth I hand you at least what you read?" With depth
                                 // running from 1 nearest the sun, that is "is this place no
                                 // further from the sun than what the sun sees there?": lit.
                                 .compareEnable = vk::True,
                                 .compareOp = vk::CompareOp::eGreaterOrEqual,
                                 .borderColor = vk::BorderColor::eFloatTransparentBlack,
                             }};
  } catch (...) {
    rethrow_as_gfx_error("creating the sampler for the sun's map");
  }
}

} // namespace

SunMap::SunMap(const Device &device, const SunMapOptions &options)
    : m_pipeline{device,
                 {.code = options.code,
                  .reads = Corners::PlacesOnly,
                  .depth_only = true,
                  .slope_bias = 2.0F,
                  .frame_layout = options.frame_layout,
                  .material_layout = options.material_layout}},
      m_depths{device,
               {.extent = {.width = checked(options.pixels), .height = options.pixels},
                .format = depth_format,
                // Drawn to here, and read by the shader that lights surfaces.
                // It can be copied out as well, which is how the tests see
                // what was drawn.
                .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment |
                         vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferSrc,
                .aspect = vk::ImageAspectFlagBits::eDepth}},
      m_sampler{comparing_sampler(device)} {
  // Until something is drawn, the map says that nothing is in shadow, and is
  // in the layout a shader reads: so a frame with no shadows can be drawn
  // with the map in its place and no pass run for it.
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) { record(commands, [] {}); });
}

void SunMap::draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &values,
                  const Scene &scene) const {
  record(commands, [&] {
    m_pipeline.bind(commands);
    values.bind(commands, m_pipeline.layout());
    scene.draw_shapes(commands, m_pipeline);
  });
}

void SunMap::record(const vk::raii::CommandBuffer &commands,
                    const std::function<void()> &shapes) const {
  // The image goes round between two layouts each frame: one for being drawn
  // to, one for being read by a shader. Each change also waits for the last
  // use to finish (docs/notes/vulkan.md, "Passes").
  const auto depth_tests = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                           vk::PipelineStageFlagBits2::eLateFragmentTests;
  const auto change = [&](const vk::ImageMemoryBarrier2 &ends) {
    vk::ImageMemoryBarrier2 barrier = ends;
    barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
    barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
    barrier.image = m_depths.handle();
    barrier.subresourceRange = {
        .aspectMask = vk::ImageAspectFlagBits::eDepth, .levelCount = 1, .layerCount = 1};
    commands.pipelineBarrier2(
        vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
  };
  // "Undefined" as the old layout says the last frame's map may be thrown
  // away. It was last read in a fragment shader, and this waits for that.
  change({.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
          .srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
          .dstStageMask = depth_tests,
          .dstAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
          .oldLayout = vk::ImageLayout::eUndefined,
          .newLayout = vk::ImageLayout::eDepthAttachmentOptimal});

  // The depth image is the only one drawn to, and unlike the camera's it is
  // kept: it is what the pass is for. It starts at 0, the furthest from the
  // sun there is.
  const vk::Extent2D extent = m_depths.extent();
  const vk::RenderingAttachmentInfo depth_attachment{
      .imageView = m_depths.view(),
      .imageLayout = vk::ImageLayout::eDepthAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eClear,
      .storeOp = vk::AttachmentStoreOp::eStore,
      .clearValue = vk::ClearValue{vk::ClearDepthStencilValue{.depth = 0.0F}},
  };
  commands.beginRendering(vk::RenderingInfo{
      .renderArea = {.extent = extent},
      .layerCount = 1,
      .pDepthAttachment = &depth_attachment,
  });
  commands.setViewport(0, vk::Viewport{
                              .width = static_cast<float>(extent.width),
                              .height = static_cast<float>(extent.height),
                              .minDepth = 0.0F,
                              .maxDepth = 1.0F,
                          });
  commands.setScissor(0, vk::Rect2D{.extent = extent});
  shapes();
  commands.endRendering();

  change({.srcStageMask = depth_tests,
          .srcAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
          .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
          .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
          .oldLayout = vk::ImageLayout::eDepthAttachmentOptimal,
          .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
}

} // namespace airship::gfx
