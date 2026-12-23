module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

constexpr std::uint32_t cube_faces = 6;

// Changes the layout of all six faces of one level. An image's layout is kept
// for each face of each level separately, which is what lets one level be
// drawn to while the others are left as they are.
void change_level(const vk::raii::CommandBuffer &commands, vk::Image image, std::uint32_t level,
                  const vk::ImageMemoryBarrier2 &change) {
  vk::ImageMemoryBarrier2 barrier = change;
  barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
  barrier.image = image;
  barrier.subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                              .baseMipLevel = level,
                              .levelCount = 1,
                              .layerCount = cube_faces};
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

std::uint32_t at_least_one(std::uint32_t samples) {
  if (samples == 0) {
    throw Error{"A blurred picture of the surroundings needs at least one sample for each pixel."};
  }
  return samples;
}

} // namespace

LightCube::LightCube(const Device &device, const LightCubeOptions &options)
    : m_device{&device}, m_cube{device, options.size, options.levels},
      m_faces{cube_face_views(device, m_cube)}, m_sampler{create_cube_sampler(device)},
      m_source_layout{create_screen_source_layout(device, 1)},
      m_pass{device,
             {.code = options.blur_code,
              .target_format = m_cube.format(),
              .source_layout = *m_source_layout,
              .constants_size = sizeof(BlurConstants)}},
      m_samples{at_least_one(options.samples)} {}

ScreenSource LightCube::source_from(vk::ImageView picture) const {
  return ScreenSource{*m_device, *m_source_layout, picture, *m_sampler};
}

void LightCube::blur(const vk::raii::CommandBuffer &commands, const ScreenSource &source) const {
  const std::uint32_t levels = m_cube.mip_levels();
  for (std::uint32_t level = 0; level < levels; ++level) {
    const std::uint32_t side = m_cube.size() >> level;
    // What the level held is not wanted: every pixel is drawn. It may have
    // been read since it was last drawn, by a fragment shader or by a copy (a
    // test copies levels out), and that reading must be over before the
    // drawing starts.
    change_level(commands, m_cube.handle(), level,
                 {.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader |
                                  vk::PipelineStageFlagBits2::eCopy,
                  .dstStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                  .dstAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
                  .oldLayout = vk::ImageLayout::eUndefined,
                  .newLayout = vk::ImageLayout::eColorAttachmentOptimal});
    commands.setViewport(0, vk::Viewport{
                                .width = static_cast<float>(side),
                                .height = static_cast<float>(side),
                                .minDepth = 0.0F,
                                .maxDepth = 1.0F,
                            });
    commands.setScissor(0, vk::Rect2D{.extent = {.width = side, .height = side}});
    const BlurConstants constants{
        .face = 0,
        .size = static_cast<float>(side),
        // The first level is the picture, the last is for a roughness of 1,
        // and the others are spaced evenly between, as blurred_by_roughness
        // has them. A cube of one level is the picture alone.
        .roughness = levels > 1 ? static_cast<float>(level) / static_cast<float>(levels - 1) : 0.0F,
        .samples = m_samples,
    };
    for (std::uint32_t face = 0; face < cube_faces; ++face) {
      const vk::RenderingAttachmentInfo attachment{
          .imageView = *m_faces[(std::size_t{level} * cube_faces) + face],
          .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
          .loadOp = vk::AttachmentLoadOp::eDontCare,
          .storeOp = vk::AttachmentStoreOp::eStore,
      };
      commands.beginRendering(vk::RenderingInfo{
          .renderArea = {.extent = {.width = side, .height = side}},
          .layerCount = 1,
          .colorAttachmentCount = 1,
          .pColorAttachments = &attachment,
      });
      BlurConstants for_face = constants;
      for_face.face = face;
      m_pass.draw(commands, source, std::as_bytes(std::span{&for_face, 1}));
      commands.endRendering();
    }
    change_level(commands, m_cube.handle(), level,
                 {.srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                  .srcAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
                  .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                  .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                  .oldLayout = vk::ImageLayout::eColorAttachmentOptimal,
                  .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
  }
}

} // namespace airship::gfx
