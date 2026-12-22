module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

std::uint32_t checked(const Device &device, std::uint32_t pixels) {
  if (pixels < least_map_pixels) {
    throw Error{std::format("A shadow map needs at least {} pixels a side; it was given {}.",
                            least_map_pixels, pixels)};
  }
  // Asked of the GPU here, so that a size from the command line is turned
  // down in words and not by the driver. Two limits: an image's size, and
  // the size of what can be drawn to, which a map also is.
  const vk::PhysicalDeviceLimits limits = device.physical_device().getProperties().limits;
  const std::uint32_t most = std::min(
      {limits.maxImageDimension2D, limits.maxFramebufferWidth, limits.maxFramebufferHeight});
  if (pixels > most) {
    throw Error{
        std::format("A shadow map can have at most {} pixels a side on this GPU; it was given {}.",
                    most, pixels)};
  }
  return pixels;
}

std::uint32_t at_least_one(std::uint32_t maps) {
  if (maps == 0) {
    throw Error{"The sun needs at least one shadow map."};
  }
  return maps;
}

// A view of each picture in a stack on its own. `seen_as` says which part of
// a pixel each of red, green, blue and alpha reads: as it is, by default.
std::vector<vk::raii::ImageView> each_layer(const Device &device, const Image &stack,
                                            const vk::ComponentMapping &seen_as = {}) {
  try {
    std::vector<vk::raii::ImageView> views;
    views.reserve(stack.layers());
    for (std::uint32_t layer = 0; layer < stack.layers(); ++layer) {
      views.emplace_back(device.handle(),
                         vk::ImageViewCreateInfo{
                             .image = stack.handle(),
                             .viewType = vk::ImageViewType::e2D,
                             .format = stack.format(),
                             .components = seen_as,
                             .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eDepth,
                                                  .levelCount = 1,
                                                  .baseArrayLayer = layer,
                                                  .layerCount = 1},
                         });
    }
    return views;
  } catch (...) {
    rethrow_as_gfx_error("creating a view of one of the sun's maps");
  }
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
               {.extent = {.width = checked(device, options.pixels), .height = options.pixels},
                .format = depth_format,
                // Drawn to here, and read by the shader that lights surfaces.
                // It can be copied out as well, which is how the tests see
                // what was drawn.
                .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment |
                         vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferSrc,
                .aspect = vk::ImageAspectFlagBits::eDepth,
                .stack = at_least_one(options.maps)}},
      m_each{each_layer(device, m_depths)}, m_sampler{comparing_sampler(device)} {
  // The pictures for showing are for the debug panel alone, and nothing else
  // waits on them: where they cannot be had, there are none, and the maps
  // work as ever. They are shown through a sampler that blends neighbouring
  // pixels (ImGui's), which a GPU need not be able to do with depths.
  const vk::FormatFeatureFlags features =
      device.physical_device().getFormatProperties(depth_format).optimalTilingFeatures;
  if (features & vk::FormatFeatureFlagBits::eSampledImageFilterLinear) {
    try {
      // A depth is one number, which a view hands to a shader as red, with
      // an alpha of 1. Read as red, green and blue alike it is a grey
      // picture: white nearest the sun, black furthest. Alpha is left as it
      // is: setting it to 1 by name on a depth view is something a GPU need
      // not support.
      m_shown = each_layer(device, m_depths,
                           {.r = vk::ComponentSwizzle::eR,
                            .g = vk::ComponentSwizzle::eR,
                            .b = vk::ComponentSwizzle::eR,
                            .a = vk::ComponentSwizzle::eIdentity});
      for (const vk::raii::ImageView &view : m_shown) {
        m_shown_handles.push_back(*view);
      }
    } catch (const Error &) {
      m_shown.clear();
      m_shown_handles.clear();
    } catch (const std::bad_alloc &) {
      m_shown.clear();
      m_shown_handles.clear();
    }
  }
  // Until something is drawn, every map says that nothing is in shadow, and
  // is in the layout a shader reads: so a frame with no shadows can be drawn
  // with the maps in their place and no pass run for them.
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    record(commands, maps(), [](std::uint32_t) {});
  });
}

void SunMap::draw(const vk::raii::CommandBuffer &commands, std::span<const FrameUniforms> values,
                  const Scene &scene) const {
  if (values.size() > maps()) {
    throw Error{std::format("The sun has {} maps; {} were to be drawn.", maps(), values.size())};
  }
  // Nothing to draw: the maps are left as they were. (Going round the
  // layouts with no pass between would leave them holding anything.)
  if (values.empty()) {
    return;
  }
  record(commands, static_cast<std::uint32_t>(values.size()), [&](std::uint32_t map) {
    m_pipeline.bind(commands);
    values[map].bind(commands, m_pipeline.layout());
    scene.draw_shapes(commands, m_pipeline);
  });
}

void SunMap::record(const vk::raii::CommandBuffer &commands, std::uint32_t count,
                    const std::function<void(std::uint32_t)> &shapes) const {
  // The image goes round between two layouts each frame: one for being drawn
  // to, one for being read by a shader. Each change also waits for the last
  // use to finish (docs/notes/vulkan.md, "Passes"). All the maps change
  // together, drawn to or not: a shader is handed the whole stack, and what
  // it is handed must all be in the layout for reading.
  const auto depth_tests = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                           vk::PipelineStageFlagBits2::eLateFragmentTests;
  const auto change = [&](const vk::ImageMemoryBarrier2 &ends) {
    vk::ImageMemoryBarrier2 barrier = ends;
    barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
    barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
    barrier.image = m_depths.handle();
    barrier.subresourceRange = {
        .aspectMask = vk::ImageAspectFlagBits::eDepth, .levelCount = 1, .layerCount = maps()};
    commands.pipelineBarrier2(
        vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
  };
  // "Undefined" as the old layout says the last frame's maps may be thrown
  // away. They were last read in a fragment shader, and this waits for that.
  change({.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
          .srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
          .dstStageMask = depth_tests,
          .dstAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
          .oldLayout = vk::ImageLayout::eUndefined,
          .newLayout = vk::ImageLayout::eDepthAttachmentOptimal});

  const vk::Extent2D extent = m_depths.extent();
  for (std::uint32_t map = 0; map < count; ++map) {
    // The depth image is the only one drawn to, and unlike the camera's it
    // is kept: it is what the pass is for. It starts at 0, the furthest from
    // the sun there is.
    const vk::RenderingAttachmentInfo depth_attachment{
        .imageView = *m_each[map],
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
    shapes(map);
    commands.endRendering();
  }

  change({.srcStageMask = depth_tests,
          .srcAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
          .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
          .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
          .oldLayout = vk::ImageLayout::eDepthAttachmentOptimal,
          .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
}

} // namespace airship::gfx
