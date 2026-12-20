module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

// The shader's struct is 14 numbers of four bytes, and the pass is built for
// exactly as many bytes as this one has, so nothing may come between them.
static_assert(sizeof(AtmosphereConstants) == 14 * sizeof(float));

// Changes a table's layout (renderer.cpp explains layouts and barriers).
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

// Fills the whole of `table` with one draw of `pass`.
void fill(const vk::raii::CommandBuffer &commands, const ScreenPass &pass, const Image &table,
          std::span<const std::byte> constants) {
  // What the table held is not wanted: every pixel is drawn. It may have been
  // read since it was last filled, by a fragment shader or by a copy (a test
  // copies tables out), and that reading must be over before the drawing
  // starts.
  change_layout(commands, table.handle(), vk::ImageLayout::eUndefined,
                vk::ImageLayout::eColorAttachmentOptimal,
                vk::PipelineStageFlagBits2::eFragmentShader | vk::PipelineStageFlagBits2::eCopy, {},
                vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                vk::AccessFlagBits2::eColorAttachmentWrite);
  const vk::RenderingAttachmentInfo attachment{
      .imageView = table.view(),
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eDontCare,
      .storeOp = vk::AttachmentStoreOp::eStore,
  };
  const vk::Extent2D extent = table.extent();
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
  pass.draw(commands, constants);
  commands.endRendering();
  change_layout(
      commands, table.handle(), vk::ImageLayout::eColorAttachmentOptimal,
      vk::ImageLayout::eShaderReadOnlyOptimal, vk::PipelineStageFlagBits2::eColorAttachmentOutput,
      vk::AccessFlagBits2::eColorAttachmentWrite, vk::PipelineStageFlagBits2::eFragmentShader,
      vk::AccessFlagBits2::eShaderSampledRead);
}

} // namespace

AtmosphereConstants atmosphere_constants(const Atmosphere &atmosphere) {
  return {
      .rayleigh_scattering = atmosphere.rayleigh_scattering,
      .rayleigh_height = atmosphere.rayleigh_height,
      .ozone_absorption = atmosphere.ozone_absorption,
      .mie_height = atmosphere.mie_height,
      .ground_radius = atmosphere.ground_radius,
      .top_radius = atmosphere.top_radius,
      .mie_scattering = atmosphere.mie_scattering,
      .mie_absorption = atmosphere.mie_absorption,
      .ozone_centre = atmosphere.ozone_centre,
      .ozone_half_width = atmosphere.ozone_half_width,
  };
}

SkyTables::SkyTables(const Device &device, const SkyTablesOptions &options)
    : m_transmittance_pass{device,
                           {.code = options.transmittance_code,
                            .target_format = sky_table_format,
                            // It reads no picture: the air is all it needs.
                            .source_layout = {},
                            .constants_size = sizeof(AtmosphereConstants)}},
      m_transmittance{device,
                      {.extent = transmittance_table_extent,
                       .format = sky_table_format,
                       // Drawn to, read by the sky's other passes, and copied
                       // out of by tests.
                       .usage = vk::ImageUsageFlagBits::eColorAttachment |
                                vk::ImageUsageFlagBits::eSampled |
                                vk::ImageUsageFlagBits::eTransferSrc}} {}

void SkyTables::draw(const vk::raii::CommandBuffer &commands, const Atmosphere &atmosphere) const {
  check(atmosphere);
  const AtmosphereConstants constants = atmosphere_constants(atmosphere);
  fill(commands, m_transmittance_pass, m_transmittance, std::as_bytes(std::span{&constants, 1}));
}

} // namespace airship::gfx
