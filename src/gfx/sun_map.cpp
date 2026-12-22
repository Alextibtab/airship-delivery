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

// The format of the split maps: four 32-bit numbers a pixel, of which three
// are used. The two depths need all 32 bits, as the plain maps' depths do,
// and no format with three such numbers is one every GPU can draw to.
constexpr vk::Format split_format = vk::Format::eR32G32B32A32Sfloat;

// The pass that gathers a map drawn with `samples` depths a pixel into its
// split map. The count is built into the pass's shader, not sent with each
// draw (ScreenPassOptions::built_in_numbers): it never changes, and the
// shader's loops over a pixel's depths are quicker for being a known length.
ScreenPass gathering_pass(const Device &device, std::span<const std::uint32_t> code,
                          vk::DescriptorSetLayout source_layout, std::uint32_t samples) {
  const auto count = static_cast<std::int32_t>(samples);
  return ScreenPass{device,
                    {.code = code,
                     .target_format = split_format,
                     .source_layout = source_layout,
                     .built_in_numbers = std::span{&count, 1}}};
}

std::uint32_t offered(const Device &device, std::uint32_t samples) {
  if (samples < 2 || depth_samples(device, samples) != samples) {
    throw Error{
        std::format("The sun's maps cannot be drawn with {} depths a pixel on this GPU.", samples)};
  }
  return samples;
}

// A view of each picture in a stack on its own. `seen_as` says which part of
// a pixel each of red, green, blue and alpha reads: as it is, by default.
std::vector<vk::raii::ImageView> each_layer(const Device &device, const Image &stack,
                                            vk::ImageAspectFlags aspect,
                                            const vk::ComponentMapping &seen_as = {}) {
  try {
    std::vector<vk::raii::ImageView> views;
    views.reserve(stack.layers());
    for (std::uint32_t layer = 0; layer < stack.layers(); ++layer) {
      views.emplace_back(device.handle(), vk::ImageViewCreateInfo{
                                              .image = stack.handle(),
                                              .viewType = vk::ImageViewType::e2D,
                                              .format = stack.format(),
                                              .components = seen_as,
                                              .subresourceRange = {.aspectMask = aspect,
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

std::uint32_t depth_samples(const Device &device, std::uint32_t wanted) {
  const vk::PhysicalDeviceLimits limits = device.physical_device().getProperties().limits;
  // Drawing to a depth image with a count and reading one in a shader are
  // offered separately. Each is a set of bits, and the bit for a count is
  // the count itself.
  const auto both = static_cast<std::uint32_t>(limits.framebufferDepthSampleCounts &
                                               limits.sampledImageDepthSampleCounts);
  std::uint32_t most = 1;
  for (std::uint32_t count = 2; count <= wanted; count *= 2) {
    if ((both & count) != 0) {
      most = count;
    }
  }
  return most;
}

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
      m_each{each_layer(device, m_depths, vk::ImageAspectFlagBits::eDepth)},
      m_sampler{comparing_sampler(device)}, m_samples{offered(device, options.samples)},
      // The same shader and the same push away from the sun as the plain
      // maps' pipeline, drawing several depths a pixel.
      m_fine_pipeline{device,
                      {.code = options.code,
                       .reads = Corners::PlacesOnly,
                       .depth_only = true,
                       .slope_bias = 2.0F,
                       .samples = m_samples,
                       .frame_layout = options.frame_layout,
                       .material_layout = options.material_layout}},
      m_fine{device,
             {.extent = m_depths.extent(),
              .format = depth_format,
              .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment |
                       vk::ImageUsageFlagBits::eSampled,
              .aspect = vk::ImageAspectFlagBits::eDepth,
              .samples = m_samples}},
      m_splits{device,
               {.extent = m_depths.extent(),
                .format = split_format,
                .usage = vk::ImageUsageFlagBits::eColorAttachment |
                         vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferSrc,
                .stack = options.maps}},
      m_split_each{each_layer(device, m_splits, vk::ImageAspectFlagBits::eColor)},
      m_plain_sampler{create_screen_sampler(device)},
      m_gather_layout{create_screen_source_layout(device)},
      m_gather_source{device, *m_gather_layout, m_fine.view(), *m_plain_sampler},
      m_gather{gathering_pass(device, options.split_code, *m_gather_layout, m_samples)} {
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
      m_shown = each_layer(device, m_depths, vk::ImageAspectFlagBits::eDepth,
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
    record_splits(commands, maps(), [](std::uint32_t) {});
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
  record_splits(commands, static_cast<std::uint32_t>(values.size()), [&](std::uint32_t map) {
    m_fine_pipeline.bind(commands);
    values[map].bind(commands, m_fine_pipeline.layout());
    scene.draw_shapes(commands, m_fine_pipeline);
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

void SunMap::record_splits(const vk::raii::CommandBuffer &commands, std::uint32_t count,
                           const std::function<void(std::uint32_t)> &shapes) const {
  const auto depth_tests = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                           vk::PipelineStageFlagBits2::eLateFragmentTests;
  const auto change = [&](vk::Image image, const vk::ImageSubresourceRange &part,
                          const vk::ImageMemoryBarrier2 &ends) {
    vk::ImageMemoryBarrier2 barrier = ends;
    barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
    barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
    barrier.image = image;
    barrier.subresourceRange = part;
    commands.pipelineBarrier2(
        vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
  };
  const vk::ImageSubresourceRange fine{
      .aspectMask = vk::ImageAspectFlagBits::eDepth, .levelCount = 1, .layerCount = 1};
  const vk::Extent2D extent = m_splits.extent();
  const vk::Viewport viewport{
      .width = static_cast<float>(extent.width),
      .height = static_cast<float>(extent.height),
      .minDepth = 0.0F,
      .maxDepth = 1.0F,
  };
  for (std::uint32_t map = 0; map < count; ++map) {
    // The depths, several a pixel. What the map before left in the image is
    // thrown away ("undefined"); it was last read by the gathering below.
    change(m_fine.handle(), fine,
           {.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
            .srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
            .dstStageMask = depth_tests,
            .dstAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
            .oldLayout = vk::ImageLayout::eUndefined,
            .newLayout = vk::ImageLayout::eDepthAttachmentOptimal});
    const vk::RenderingAttachmentInfo depth_attachment{
        .imageView = m_fine.view(),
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
    commands.setViewport(0, viewport);
    commands.setScissor(0, vk::Rect2D{.extent = extent});
    shapes(map);
    commands.endRendering();
    change(m_fine.handle(), fine,
           {.srcStageMask = depth_tests,
            .srcAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
            .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
            .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
            .oldLayout = vk::ImageLayout::eDepthAttachmentOptimal,
            .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});

    // Gathered into this map's layer of the splits: a full-screen pass, in
    // which each pixel reads the depths of the same pixel. Only this layer
    // changes layout; the maps not drawn stay as a shader reads them.
    const vk::ImageSubresourceRange layer{.aspectMask = vk::ImageAspectFlagBits::eColor,
                                          .levelCount = 1,
                                          .baseArrayLayer = map,
                                          .layerCount = 1};
    change(m_splits.handle(), layer,
           {.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
            .srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
            .dstStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
            .dstAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
            .oldLayout = vk::ImageLayout::eUndefined,
            .newLayout = vk::ImageLayout::eColorAttachmentOptimal});
    const vk::RenderingAttachmentInfo split_attachment{
        .imageView = *m_split_each[map],
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        // Every pixel is written, so there is nothing to clear.
        .loadOp = vk::AttachmentLoadOp::eDontCare,
        .storeOp = vk::AttachmentStoreOp::eStore,
    };
    commands.beginRendering(vk::RenderingInfo{
        .renderArea = {.extent = extent},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &split_attachment,
    });
    commands.setViewport(0, viewport);
    commands.setScissor(0, vk::Rect2D{.extent = extent});
    m_gather.draw(commands, m_gather_source);
    commands.endRendering();
    change(m_splits.handle(), layer,
           {.srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
            .srcAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
            .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
            .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
            .oldLayout = vk::ImageLayout::eColorAttachmentOptimal,
            .newLayout = vk::ImageLayout::eShaderReadOnlyOptimal});
  }
}

} // namespace airship::gfx
